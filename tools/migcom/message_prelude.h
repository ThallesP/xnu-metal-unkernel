#pragma once
#include <stdint.h>
#include <mach/boolean.h>
#include <mach/kern_return.h>
typedef unsigned int natural_t; typedef int integer_t;
typedef natural_t mach_port_name_t; typedef mach_port_name_t mach_port_t;
typedef natural_t mach_port_msgcount_t; typedef natural_t mach_port_seqno_t; typedef natural_t mach_port_context_t_; typedef uint64_t mach_port_context_t;
typedef integer_t mach_vm_size_t_; typedef uint64_t mach_vm_address_t; typedef uint64_t mach_vm_size_t; typedef uint64_t vm_offset_t; typedef uint64_t vm_size_t; typedef uint64_t vm_address_t;
typedef integer_t audit_token_value_t;
#define __BEGIN_DECLS
#define __END_DECLS
#define __DARWIN_ALIGN_POWER 0
#define __options_decl(n,t,...) typedef t n; enum __VA_ARGS__
#define __enum_decl(n,t,...) typedef t n; enum __VA_ARGS__
#define __enum_closed_decl(n,t,...) typedef t n; enum __VA_ARGS__
#define __options_closed_decl(n,t,...) typedef t n; enum __VA_ARGS__
#define __CAST_AWAY_QUALIFIER(v,q,t) ((t)(v))
#define __unsafe_indexable
#define __counted_by(x)
#define __sized_by(x)
#define __single
#define __kernel_ptr_semantics
#define __XNU_PTRAUTH_SIGNED_PTR(x)
#define MACH_PORT_NULL 0
/* xnu-12377.121+: message.h asserts descriptor sizes (port.h's macros) */
#define xnu_static_assert_struct_size(t, s)
#define xnu_static_assert_struct_size_kernel_user(t, k, u)
#define xnu_static_assert_struct_size_kernel_user64_user32(t, k, u64, u32)
