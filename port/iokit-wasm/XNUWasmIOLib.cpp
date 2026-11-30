/*
 * IOLib entry points that IOLib.h declares for kexts but Apple's source drop
 * of IOLib.cpp does not define (inside the kernel they are macros): the
 * "sharable" data allocations, which HFS's journal uses (hfs.h
 * hfs_malloc_data_shareable). Same meaning as the kernel-side macros.
 * xnu-12377.121 defines them itself (IOLib.cpp IOMallocDataShareable_external,
 * IOFreeDataShareable; IOKit.exports aliases), so this file is empty there.
 */
#if !defined(XNU_WASM_BASE_121)
#include <IOKit/IOLib.h>

static inline void *
wasm_malloc_data_sharable(vm_size_t size)
{
	return IOMallocDataSharable(size);      /* the XNU_KERNEL_PRIVATE macro */
}

#undef IOMallocDataSharable
#undef IOMallocZeroDataSharable

extern "C" void *
IOMallocDataSharable(vm_size_t size)
{
	return wasm_malloc_data_sharable(size);
}

extern "C" void *
IOMallocZeroDataSharable(vm_size_t size)
{
	return __IOMalloc_internal(KHEAP_DATA_SHARED, size, Z_ZERO);
}
#endif /* !XNU_WASM_BASE_121 */
