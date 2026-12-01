/*
 * The force-included header of a kernel for several CPUs whose own atomics are real (docs/smp-plan-2.md, S0b and S5):
 * wasm_compat.h with what it makes plain put back. Use:
 *   XNU_COMPAT=port/include/wasm_compat_smp.h  XNU_EXTRA_CFLAGS="-matomics -DXNU_WASM_SMP=1"
 * The one-CPU kernel includes wasm_compat.h alone and is not touched by this file.
 *
 * With -matomics clang emits real atomic instructions for every __atomic_*, __c11_atomic_* and os_atomic_*, and
 * __atomic_thread_fence() (dmb, dsb, isb) is atomic.fence. They also run on a memory that is not shared (only
 * memory.atomic.wait32/64 trap there), so such a kernel boots on one CPU without a shared memory: S0b's comparison.
 * An atomic on an address that is not naturally aligned traps (plain ones did not).
 */
#ifndef XNU_WASM_COMPAT_SMP_H
#define XNU_WASM_COMPAT_SMP_H
#include "wasm_compat.h"

#if !defined(__wasm_atomics__)
#error "wasm_compat_smp.h needs -matomics"
#endif

#ifndef __ASSEMBLER__
#ifdef __cplusplus
extern "C" {
#endif
/* port/smp/xnu_excl.c: this CPU's exclusive monitor (wasm globals: per instance, so per CPU) */
extern void __xnu_smp_monitor_set(unsigned long addr, unsigned long long value);
extern unsigned long long __xnu_smp_monitor_value(unsigned long addr, int *valid);
extern void __xnu_smp_monitor_clear(void);
extern void __xnu_smp_wfe(void);        /* a wait for another CPU: the kernel lock goes to whoever wants it */
extern void __xnu_smp_wfi(void);        /* idle */
extern void __xnu_smp_pause(void);      /* cpu_pause(): as WFE, in the spin loops that have no event to wait for */
#ifdef __cplusplus
}
#endif

/*
 * LDXR / STXR as a load and a compare-and-swap of the value that was loaded (as kwemu's, and QEMU's: a change there and
 * back goes unnoticed). One monitor per CPU; a kernel exception clears it on arm64, here interrupts are taken only at
 * unmask points, which no exclusive sequence contains.
 */
#undef __builtin_arm_ldrex
#undef __builtin_arm_ldaex
#undef __builtin_arm_strex
#undef __builtin_arm_stlex
#undef __builtin_arm_clrex
#define __XNU_SMP_LDX(p, mo) ({ \
	__auto_type __ldx_p = (p); \
	__typeof__(__atomic_load_n(__ldx_p, __ATOMIC_RELAXED)) __ldx_v = __atomic_load_n(__ldx_p, mo); \
	unsigned long long __ldx_u = 0; \
	__builtin_memcpy(&__ldx_u, &__ldx_v, sizeof(__ldx_v)); \
	__xnu_smp_monitor_set((unsigned long)__ldx_p, __ldx_u); \
	__ldx_v; })
#define __XNU_SMP_STX(v, p, mo) ({ \
	__auto_type __stx_p = (p); \
	__typeof__(__atomic_load_n(__stx_p, __ATOMIC_RELAXED)) __stx_o, __stx_n = (v); \
	int __stx_ok; \
	unsigned long long __stx_u = __xnu_smp_monitor_value((unsigned long)__stx_p, &__stx_ok); \
	__builtin_memcpy(&__stx_o, &__stx_u, sizeof(__stx_o)); \
	!(__stx_ok && __atomic_compare_exchange_n(__stx_p, &__stx_o, __stx_n, 0, mo, __ATOMIC_RELAXED)); })
#define __builtin_arm_ldrex(p)    __XNU_SMP_LDX(p, __ATOMIC_RELAXED)
#define __builtin_arm_ldaex(p)    __XNU_SMP_LDX(p, __ATOMIC_ACQUIRE)
#define __builtin_arm_strex(v, p) __XNU_SMP_STX(v, p, __ATOMIC_RELAXED)
#define __builtin_arm_stlex(v, p) __XNU_SMP_STX(v, p, __ATOMIC_RELEASE)
#define __builtin_arm_clrex()     __xnu_smp_monitor_clear()

#undef __builtin_arm_wfe
#undef __builtin_arm_wfi
#undef __builtin_arm_yield
#define __builtin_arm_wfe()   __xnu_smp_wfe()
#define __builtin_arm_wfi()   __xnu_smp_wfi()
#define __builtin_arm_yield() __xnu_smp_pause()
#endif /* !__ASSEMBLER__ */
#endif /* XNU_WASM_COMPAT_SMP_H */
