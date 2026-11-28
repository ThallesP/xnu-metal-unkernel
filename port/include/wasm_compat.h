/*
 * Force-included (-include) on every XNU translation unit built for wasm64.
 *
 * XNU's portable code still says __arm64__ (wasm64 keeps the LP64 arm64 types
 * and headers); this header supplies what the arm64 compiler would have:
 * ACLE builtins. Machine-dependent macros that need real code (traps, DTrace
 * probes, speculation guards) are patched in-tree under __XNU_WASM__
 * (patches/xnu/).
 *
 * Model: one CPU, no preemption between host calls (the kernel switches
 * threads only at explicit points), so exclusives and barriers degrade to
 * plain accesses and compiler fences.
 */
#ifndef XNU_WASM_COMPAT_H
#define XNU_WASM_COMPAT_H

#if !defined(__wasm__)
#error "wasm_compat.h is for wasm targets"
#endif

#ifndef __ASSEMBLER__

/* Host interface (implemented by the JS host / kwemu glue). */
extern unsigned long long __xnu_wasm_rsr64(const char *reg);
extern void __xnu_wasm_wsr64(const char *reg, unsigned long long value);
extern void __xnu_wasm_wfe(void);
extern void __xnu_wasm_trap(unsigned int code, int fatal);

/* Barriers. One CPU: a compiler/seq-cst fence is all that's needed. */
#define __builtin_arm_dmb(x) __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define __builtin_arm_dsb(x) __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define __builtin_arm_isb(x) __atomic_thread_fence(__ATOMIC_SEQ_CST)

/* Hints. WFE waits for an event: yield to the host. */
#define __builtin_arm_wfe()   __xnu_wasm_wfe()
#define __builtin_arm_wfi()   __xnu_wasm_wfe()
#define __builtin_arm_sev()   ((void)0)
#define __builtin_arm_sevl()  ((void)0)
#define __builtin_arm_yield() ((void)0)

/* System registers: the host models the few XNU reads (counters, IDs). */
#define __builtin_arm_rsr64(r)    __xnu_wasm_rsr64(r)
#define __builtin_arm_rsr(r)      ((unsigned int)__xnu_wasm_rsr64(r))
#define __builtin_arm_rsrp(r)     ((void *)(unsigned long)__xnu_wasm_rsr64(r))
#define __builtin_arm_wsr64(r, v) __xnu_wasm_wsr64((r), (unsigned long long)(v))
#define __builtin_arm_wsr(r, v)   __xnu_wasm_wsr64((r), (unsigned long long)(v))
#define __builtin_arm_wsrp(r, v)  __xnu_wasm_wsr64((r), (unsigned long long)(unsigned long)(v))

/* Exclusives (LL/SC loops). No other CPU and no preemption inside the loop:
 * the store always succeeds (strex returns 0). */
#define __builtin_arm_ldrex(p)    __atomic_load_n((p), __ATOMIC_RELAXED)
#define __builtin_arm_ldaex(p)    __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define __builtin_arm_strex(v, p) (__atomic_store_n((p), (v), __ATOMIC_RELAXED), 0)
#define __builtin_arm_stlex(v, p) (__atomic_store_n((p), (v), __ATOMIC_RELEASE), 0)
#define __builtin_arm_clrex()     ((void)0)

#define __builtin_arm_trap(code)  __xnu_wasm_trap((code), 1)
#define __builtin_arm_mrc(...)    0u

#endif /* !__ASSEMBLER__ */
#endif /* XNU_WASM_COMPAT_H */
