/*
 * Taking interrupts. The host keeps the CPU's IRQ line (devices, IPIs) and
 * FIQ line (the virtual timer) and says when an unmasked one is asserted;
 * port/raw/wasm_sysreg.c then calls xnu_wasm_interrupt_check(), which does
 * what the arm64 exception vectors and locore's return path do:
 *
 *   mask IRQ/FIQ, record the interrupted state, sleh_irq() / sleh_fiq(),
 *   then, on the way back, preempt (ast_taken_kernel) if an urgent AST is
 *   pending and preemption is enabled, and restore the interrupt mask.
 *
 * Interrupts are only taken at the points where the kernel unmasks them, waits
 * for them (WFI) or raises one itself (an IPI), the only places code can be
 * stopped on wasm. User code under the emulator returns to the kernel when the
 * timer expires.
 */
#include <kern/ast.h>
#include <kern/misc_protos.h>
#include <arm/cpu_data_internal.h>
#include <arm64/proc_reg.h>
#include <mach/arm/thread_status.h>
#include <machine/machine_routines.h>

__attribute__((import_module("xnu_host"), import_name("intr_pending")))
extern int xnu_host_intr_pending(void);
extern void xnu_wasm_daif_write_raw(unsigned long long daif);
extern void xnu_wasm_wsr64_raw(const char *reg, unsigned long long value);
extern void sleh_irq(arm_saved_state_t *state);
extern void sleh_fiq(arm_saved_state_t *state);

#if XNU_WASM_SMP
uint64_t xnu_wasm_in_interrupt;         /* per CPU through the kernel lock (wasm_smp.c) */
#define wasm_in_interrupt xnu_wasm_in_interrupt
#else
static int wasm_in_interrupt;
#endif

void
xnu_wasm_interrupt_check(void)
{
	int kind;

	if (wasm_in_interrupt) {
		return;         /* a handler unmasked or raised one: taken after it returns */
	}
	while ((kind = xnu_host_intr_pending()) != 0) {
		uint64_t daif = __builtin_arm_rsr64("DAIF");
		uint64_t pan = __builtin_arm_rsr64("pan");
		cpu_data_t *cdp = getCpuDatap();
		arm_context_t ctx;

		/* as the vector entry: A, I, F masked; PAN set (SCTLR_EL1.SPAN = 0), even
		 * when the interrupted code was copying to or from user memory */
		xnu_wasm_daif_write_raw(daif | DAIF_STANDARD_DISABLE);
		xnu_wasm_wsr64_raw("pan", 1);
		bzero(&ctx, sizeof(ctx));
		ctx.ss.ash.flavor = ARM_SAVED_STATE64;
		ctx.ss.ash.count = ARM_SAVED_STATE64_COUNT;
		ctx.ss.ss_64.cpsr = PSR64_KERNEL_DEFAULT & ~DAIF_STANDARD_DISABLE;

		wasm_in_interrupt = 1;
		cdp->cpu_int_state = &ctx.ss;
		if (kind == 2) {
			sleh_fiq(&ctx.ss);
		} else {
			sleh_irq(&ctx.ss);
		}
		cdp->cpu_int_state = NULL;
		wasm_in_interrupt = 0;

		/* locore return_to_kernel: preemption point */
		if (get_preemption_level() == 0) {
#if XNU_WASM_SMP
			extern int xnu_wasm_no_kernel_preemption;       /* port/smp/wasm_smp.c */
			while (!xnu_wasm_no_kernel_preemption && (getCpuDatap()->cpu_pending_ast & AST_URGENT)) {
#else
			while (getCpuDatap()->cpu_pending_ast & AST_URGENT) {
#endif
				ast_taken_kernel();
			}
		}
		xnu_wasm_wsr64_raw("pan", pan ? 1 : 0);
		xnu_wasm_daif_write_raw(daif);
	}
}
