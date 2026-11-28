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

#endif
