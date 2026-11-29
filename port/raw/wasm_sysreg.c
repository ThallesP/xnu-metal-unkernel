/*
 * The kernel's system-register and WFE/WFI hooks. XNU's MRS/MSR become calls
 * to __xnu_wasm_rsr64/__xnu_wasm_wsr64 (port/include/wasm_compat.h); this
 * file defines them, so they are wasm functions rather than host imports:
 * after a write (DAIFClr, a timer reload, ...) or a WFI the host may report an
 * unmasked interrupt pending, and the kernel takes it right here, on its own
 * stack (port/osfmk-wasm/wasm_intr.c). A host import cannot do that itself: a
 * context switch on the way back from the interrupt (preemption) must not
 * have a JS frame below it.
 *
 * Built without XNU's headers or wasm_compat.h (tools/xnu-node/boot-iter.sh).
 */
#define HOST(name) __attribute__((import_module("xnu_host"), import_name(name)))

HOST("rsr64") extern unsigned long long host_rsr64(const char *reg);
HOST("wsr64") extern int host_wsr64(const char *reg, unsigned long long value);
HOST("wfe") extern int host_wfe(void);

extern void xnu_wasm_interrupt_check(void);

unsigned long long
__xnu_wasm_rsr64(const char *reg)
{
	return host_rsr64(reg);
}

void
__xnu_wasm_wsr64(const char *reg, unsigned long long value)
{
	if (host_wsr64(reg, value)) {
		xnu_wasm_interrupt_check();
	}
}

void
__xnu_wasm_wfe(void)
{
	if (host_wfe()) {
		xnu_wasm_interrupt_check();
	}
}

/* wasm_intr.c: DAIF without taking what the write unmasks */
void
xnu_wasm_daif_write_raw(unsigned long long daif)
{
	(void)host_wsr64("DAIF", daif);
}

/* any register, without taking what the write unmasks */
void
xnu_wasm_wsr64_raw(const char *reg, unsigned long long value)
{
	(void)host_wsr64(reg, value);
}
