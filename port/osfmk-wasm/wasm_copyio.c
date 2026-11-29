/*
 * The copyio primitives under osfmk/arm64/copyio.c (machine_routines_asm.s on
 * arm64: loads and stores with a fault-recovery range). copyio.c validates
 * the range and picks the address space; here a copy runs either
 *
 *   kernel to kernel (the current map is the kernel map): plain linear-memory
 *   access, which cannot fault on wasm, or
 *
 *   against the current user map: each 4 KiB granule is looked up in the
 *   user pmap's page table (the one the emulator walks); a missing or
 *   insufficient mapping is faulted in with vm_fault(), as the arm64 data
 *   abort handler does for a copyio fault, and EFAULT if that fails.
 */
#include <kern/thread.h>
#include <kern/misc_protos.h>
#include <vm/vm_map_xnu.h>
#include <vm/vm_map_internal.h>
#include <vm/vm_fault.h>
#include <vm/pmap.h>
#include <arm/cpu_data_internal.h>
#include <machine/machine_routines.h>
#include <sys/errno.h>
#include <string.h>

extern void *xnu_wasm_user_ptr(pmap_t pmap, vm_map_offset_t va, bool write);

#define GRANULE 4096ULL

/* boot-arg wasm_copyio_debug=1: say why a user copy failed */
static int wasm_copyio_debug = 0;

/* Pointer to `va`, valid up to the end of its 4 KiB granule; NULL: EFAULT. */
static void *
uaccess(vm_map_t map, user_addr_t va, bool write)
{
	if (map->pmap == kernel_pmap) {
		return (void *)(uintptr_t)va;
	}
	for (int tries = 0; tries < 4; tries++) {
		void *p = xnu_wasm_user_ptr(map->pmap, va, write);
		if (p != NULL) {
			return p;
		}
		/* like a copyio data abort: no faulting with preemption or interrupts off */
		if (get_preemption_level() != 0 || !ml_get_interrupts_enabled()) {
			if (wasm_copyio_debug) {
				printf("xnu-wasm: copyio %s 0x%llx: not mapped, cannot fault (preemption %d, interrupts %d)\n",
				    write ? "out" : "in", (unsigned long long)va, get_preemption_level(), ml_get_interrupts_enabled());
			}
			return NULL;
		}
		/* as the data-abort vector: PAN set while the fault is handled (it may
		 * block, and a context switch with PAN clear panics); the caller's
		 * user_access_enable() state comes back afterwards */
		uint64_t pan = __builtin_arm_rsr64("pan");
		__builtin_arm_wsr64("pan", 1);
		kern_return_t kr = vm_fault(map, vm_map_trunc_page(va, PAGE_MASK),
		    write ? (VM_PROT_READ | VM_PROT_WRITE) : VM_PROT_READ,
		    FALSE, VM_KERN_MEMORY_NONE, THREAD_UNINT, NULL, 0);
		__builtin_arm_wsr64("pan", pan ? 1 : 0);
		if (kr != KERN_SUCCESS) {
			if (wasm_copyio_debug) {
				printf("xnu-wasm: copyio %s 0x%llx: vm_fault %d\n", write ? "out" : "in", (unsigned long long)va, kr);
			}
			return NULL;
		}
	}
	return NULL;
}

static int
copy_chunks(user_addr_t ua, char *ka, vm_size_t len, bool to_user)
{
	vm_map_t map = current_map();
	while (len > 0) {
		vm_size_t n = MIN(len, GRANULE - (ua & (GRANULE - 1)));
		char *p = uaccess(map, ua, to_user);
		if (p == NULL) {
			return EFAULT;
		}
		if (to_user) {
			memmove(p, ka, n);
		} else {
			memmove(ka, p, n);
		}
		ua += n;
		ka += n;
		len -= n;
	}
	return 0;
}

int
_bcopyin(const user_addr_t src, char *dst, vm_size_t len)
{
	return copy_chunks(src, dst, len, false);
}

int
_bcopyout(const char *src, user_addr_t dst, vm_size_t len)
{
	return copy_chunks(dst, (char *)(uintptr_t)src, len, true);
}

int
_bcopyinstr(const user_addr_t src, char *dst, vm_size_t max, vm_size_t *actual)
{
	vm_map_t map = current_map();
	vm_size_t done = 0;
	user_addr_t ua = src;
	*actual = 0;
	while (done < max) {
		const char *p = uaccess(map, ua, false);
		if (p == NULL) {
			return EFAULT;
		}
		vm_size_t n = MIN(max - done, GRANULE - (ua & (GRANULE - 1)));
		for (vm_size_t i = 0; i < n; i++) {
			dst[done++] = p[i];
			if (p[i] == '\0') {
				*actual = done;
				return 0;
			}
		}
		ua += n;
	}
	*actual = done;
	return ENAMETOOLONG;
}

/* copyio.c checked the alignment, so an atomic never straddles a granule */
int
_copyin_atomic32(const user_addr_t src, uint32_t *dst)
{
	const uint32_t *p = uaccess(current_map(), src, false);
	if (p == NULL) {
		return EFAULT;
	}
	*dst = __atomic_load_n(p, __ATOMIC_RELAXED);
	return 0;
}

int
_copyin_atomic64(const user_addr_t src, uint64_t *dst)
{
	const uint64_t *p = uaccess(current_map(), src, false);
	if (p == NULL) {
		return EFAULT;
	}
	*dst = __atomic_load_n(p, __ATOMIC_RELAXED);
	return 0;
}

int
_copyout_atomic32(uint32_t u32, user_addr_t dst)
{
	uint32_t *p = uaccess(current_map(), dst, true);
	if (p == NULL) {
		return EFAULT;
	}
	__atomic_store_n(p, u32, __ATOMIC_RELAXED);
	return 0;
}

int
_copyout_atomic64(uint64_t u64, user_addr_t dst)
{
	uint64_t *p = uaccess(current_map(), dst, true);
	if (p == NULL) {
		return EFAULT;
	}
	__atomic_store_n(p, u64, __ATOMIC_RELAXED);
	return 0;
}

/* ldxr + wfe on arm64: one CPU, nothing else can store meanwhile; just compare */
int
_copyin_atomic32_wait_if_equals(const user_addr_t src, uint32_t value)
{
	const uint32_t *p = uaccess(current_map(), src, false);
	if (p == NULL) {
		return EFAULT;
	}
	return __atomic_load_n(p, __ATOMIC_ACQUIRE) == value ? 0 : ESTALE;
}
