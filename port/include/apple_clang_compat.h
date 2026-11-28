/*
 * Upstream LLVM stand-ins for Apple-clang-only extensions XNU uses.
 * Force-included (-include) on every XNU translation unit, arm64 and wasm64 alike:
 * these are toolchain differences, not ISA ones.
 */
#ifndef XNU_WASM_APPLE_CLANG_COMPAT_H
#define XNU_WASM_APPLE_CLANG_COMPAT_H

/* kalloc_type's type-signature system (osfmk/kern/kalloc.h). The signature only
 * feeds zone segregation heuristics; an empty one is safe. */
#ifndef __builtin_xnu_type_signature
#define __builtin_xnu_type_signature(T) ""
#endif
#ifndef __builtin_xnu_type_summary
#define __builtin_xnu_type_summary(T) 0u
#endif
#if !defined(__builtin_xnu_types_compatible)
#if defined(__cplusplus)
#define __builtin_xnu_types_compatible(A, B) __is_same(__remove_cv(A), __remove_cv(B))
#else
#define __builtin_xnu_types_compatible(A, B) __builtin_types_compatible_p(A, B)
#endif
#endif


/* clang < 19 lacks the type-generic bit builtins; XNU uses a few. (Lets the
 * kernel build with older LLVMs, e.g. LLVM 18, whose wasm64 output still
 * uses a 32-bit function table that current Node/V8 can run.) */
#if defined(__has_builtin) && !__has_builtin(__builtin_clzg)
#define __xnu_bitg(f32, f64, x) (sizeof(x) <= 4 ? f32((unsigned int)(x)) : f64((unsigned long long)(x)))
#define __builtin_clzg(x, ...) ((x) ? (sizeof(x) <= 4 ? __builtin_clz((unsigned int)(x)) - (int)(32 - 8 * sizeof(x)) : __builtin_clzll((unsigned long long)(x))) : (__VA_ARGS__ + 0))
#define __builtin_ctzg(x, ...) ((x) ? __xnu_bitg(__builtin_ctz, __builtin_ctzll, x) : (__VA_ARGS__ + 0))
#define __builtin_popcountg(x) __xnu_bitg(__builtin_popcount, __builtin_popcountll, x)
#endif
#endif
