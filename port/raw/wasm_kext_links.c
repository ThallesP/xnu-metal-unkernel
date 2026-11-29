/*
 * Symbols the kext linker binds to other names (config/Private.exports:
 * _kalloc_type_impl:_kalloc_type_impl_external) that a compile-time alias
 * (port/include/kext_aliases.gen.h) cannot cover, because XNU's kext-view
 * zalloc.h redefines the name as a macro around the extern. Built without
 * XNU headers (port/raw), so the kernel's own inline of the same name does
 * not get in the way. Used by the built-in pthread kext (libpthread).
 */
typedef unsigned int uint32_t;

extern void *kalloc_type_impl_external(void *kt_view, uint32_t flags);
extern void kfree_type_impl_external(void *kt_view, void *ptr);

void *
kalloc_type_impl(void *kt_view, uint32_t flags)
{
	return kalloc_type_impl_external(kt_view, flags);
}

void
kfree_type_impl(void *kt_view, void *ptr)
{
	kfree_type_impl_external(kt_view, ptr);
}
