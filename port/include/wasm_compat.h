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
/* the kernel base is xnu-12377.121.6 (tools/xnu-port/switch-to-121.sh): port/ code for 12377.1.9 is under !XNU_WASM_BASE_121 */
#define XNU_WASM_BASE_121 1

#if !defined(__wasm__)
#error "wasm_compat.h is for wasm targets"
#endif

/* Darwin target predefines: what clang defines for arm64-apple-macos (the
 * reference build) and not for wasm64. Kept in step with the arm64 side's
 * deployment target (tools/xnu-triage/tri3.py: macos14). */
#define __APPLE_CC__ 6000
#define __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ 140000
#define __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__ 140000
#define TARGET_OS_MAC 1
#define TARGET_OS_OSX 1
#define TARGET_OS_IPHONE 0
#define TARGET_OS_IOS 0
#define TARGET_OS_TV 0
#define TARGET_OS_WATCH 0
#define TARGET_OS_VISION 0
#define TARGET_OS_BRIDGE 0
#define TARGET_OS_MACCATALYST 0
#define TARGET_OS_UIKITFORMAC 0
#define TARGET_OS_SIMULATOR 0
#define TARGET_IPHONE_SIMULATOR 0
#define TARGET_OS_EMBEDDED 0
#define TARGET_OS_NANO 0
#define TARGET_OS_DRIVERKIT 0
#define TARGET_OS_LINUX 0
#define TARGET_OS_UNIX 0
#define TARGET_OS_WIN32 0
#define TARGET_OS_WINDOWS 0
#define TARGET_OS_UEFI 0
/* Darwin-only spellings of the nullability qualifiers. */
#define __nonnull _Nonnull
#define __nullable _Nullable
#define __null_unspecified _Null_unspecified

#ifndef __ASSEMBLER__

/* Host interface (implemented by the JS host / kwemu glue). */
#ifdef __cplusplus
extern "C" {
#endif
#define __XNU_WASM_HOST(n) __attribute__((import_module("xnu_host"), import_name(n)))
__XNU_WASM_HOST("rsr64") extern unsigned long long __xnu_wasm_rsr64(const char *reg);
__XNU_WASM_HOST("wsr64") extern void __xnu_wasm_wsr64(const char *reg, unsigned long long value);
__XNU_WASM_HOST("wfe") extern void __xnu_wasm_wfe(void);
#if XNU_WASM_SMP
extern void __xnu_wasm_wfi(void);       /* idle; WFE is a spin, which hands the kernel lock on (port/raw/wasm_sysreg.c) */
#endif
__XNU_WASM_HOST("trap") extern void __xnu_wasm_trap(unsigned int code, int fatal);
__XNU_WASM_HOST("unimplemented") extern void __xnu_wasm_unimplemented(const char *name);
#ifdef __cplusplus
}
#endif

/* Barriers. One CPU: a compiler/seq-cst fence is all that's needed. */
#define __builtin_arm_dmb(x) __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define __builtin_arm_dsb(x) __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define __builtin_arm_isb(x) __atomic_thread_fence(__ATOMIC_SEQ_CST)

/* Hints. WFE waits for an event: yield to the host. */
#define __builtin_arm_wfe()   __xnu_wasm_wfe()
#if XNU_WASM_SMP
#define __builtin_arm_wfi()   __xnu_wasm_wfi()
#else
#define __builtin_arm_wfi()   __xnu_wasm_wfe()
#endif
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

/*
 * No tail calls: Asyncify (the context-switch fallback where JSPI is
 * missing, e.g. Node 22) cannot transform them, and XNU only uses
 * __attribute__((musttail)) twice as an optimisation. This leaves an empty
 * __attribute__(()) behind.
 */
#define musttail

#define __builtin_arm_trap(code)  __xnu_wasm_trap((code), 1)

/* Non-Emscripten wasm has no return-address builtin (no addressable call
 * stack); XNU uses it for lock owners and backtraces: report "unknown". */
#define __builtin_return_address(n) ((void *)0)
#define __builtin_arm_mrc(...)    0u

/* arm64e's discriminator blend (address in bits 47:0, 16-bit constant in
 * 63:48), for the dyld pager's fixup code (vm_dyld_pager.c, patches/xnu
 * 0018); the signatures themselves are off (arm_user_jop_disabled). */
#define __builtin_ptrauth_blend_discriminator(p, d) \
	((((uintptr_t)(p)) & 0x0000ffffffffffffULL) | ((uint64_t)(d) << 48))

#endif /* !__ASSEMBLER__ */
#endif /* XNU_WASM_COMPAT_H */
