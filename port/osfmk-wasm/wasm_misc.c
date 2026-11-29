/*
 * xnu-wasm machine layer: small pieces arm64 implements in assembly.
 *
 * - compiler-rt/libatomic calls clang emits for wasm (generic and 16-byte
 *   atomics): one CPU and no preemption inside a C statement, so plain
 *   memory operations are atomic enough
 * - skywalk's masked compares and the copy+checksum (NEON on arm64)
 * - the per-CPU copy windows and page fills of loose_ends/bcopy (no MMU:
 *   a "window" onto a physical page is the page's kernel address)
 * - hw_lck_ticket_reserve_orig_allow_invalid (machine_routines_asm.s)
 */
#include <kern/kern_types.h>
#include <kern/misc_protos.h>
#include <mach/vm_param.h>
#include <vm/pmap.h>
#include <arm/pmap.h>
#include <string.h>
#include <stdint.h>
#include <kern/ticket_lock.h>
#include <machine/atomic.h>

/* ---- libatomic entry points ---------------------------------------------- */

void wasm_atomic_load(size_t size, const volatile void *src, void *ret, int order) __asm__("__atomic_load");
void wasm_atomic_store(size_t size, volatile void *dst, void *val, int order) __asm__("__atomic_store");
int wasm_atomic_compare_exchange(size_t size, volatile void *ptr, void *expected, void *desired,
    int success, int failure) __asm__("__atomic_compare_exchange");
unsigned __int128 wasm_atomic_fetch_add_16(volatile void *ptr, unsigned __int128 val, int order) __asm__("__atomic_fetch_add_16");
unsigned __int128 wasm_atomic_fetch_sub_16(volatile void *ptr, unsigned __int128 val, int order) __asm__("__atomic_fetch_sub_16");

void
wasm_atomic_load(size_t size, const volatile void *src, void *ret, __unused int order)
{
	__builtin_memcpy(ret, (const void *)src, size);
}

void
wasm_atomic_store(size_t size, volatile void *dst, void *val, __unused int order)
{
	__builtin_memcpy((void *)dst, val, size);
}

int
wasm_atomic_compare_exchange(size_t size, volatile void *ptr, void *expected, void *desired,
    __unused int success, __unused int failure)
{
	if (__builtin_memcmp((const void *)ptr, expected, size) == 0) {
		__builtin_memcpy((void *)ptr, desired, size);
		return 1;
	}
	__builtin_memcpy(expected, (const void *)ptr, size);
	return 0;
}

unsigned __int128
wasm_atomic_fetch_add_16(volatile void *ptr, unsigned __int128 val, __unused int order)
{
	volatile uint64_t *w = ptr;
	uint64_t lo = w[0], hi = w[1];
	uint64_t vlo = (uint64_t)val, vhi = (uint64_t)(val >> 64);
	uint64_t nlo = lo + vlo;
	w[0] = nlo;
	w[1] = hi + vhi + (nlo < lo);
	return ((unsigned __int128)hi << 64) | lo;
}

unsigned __int128
wasm_atomic_fetch_sub_16(volatile void *ptr, unsigned __int128 val, __unused int order)
{
	volatile uint64_t *w = ptr;
	uint64_t lo = w[0], hi = w[1];
	uint64_t vlo = (uint64_t)val, vhi = (uint64_t)(val >> 64);
	w[0] = lo - vlo;
	w[1] = hi - vhi - (lo < vlo);
	return ((unsigned __int128)hi << 64) | lo;
}

/* ---- skywalk masked compares ------------------------------------------------ */

static inline int
memcmp_mask(const uint8_t *a, const uint8_t *b, const uint8_t *m, size_t n)
{
	uint64_t acc = 0;
	for (size_t i = 0; i < n; i += 8) {
		uint64_t x, y, z;
		__builtin_memcpy(&x, a + i, 8);
		__builtin_memcpy(&y, b + i, 8);
		__builtin_memcpy(&z, m + i, 8);
		acc |= (x ^ y) & z;
	}
	return acc != 0;
}

#define MEMCMP_MASK(n) \
	int os_memcmp_mask_##n##B(const uint8_t *src1, const uint8_t *src2, const uint8_t *mask); \
	int os_memcmp_mask_##n##B(const uint8_t *src1, const uint8_t *src2, const uint8_t *mask) \
	{ \
	        return memcmp_mask(src1, src2, mask, n); \
	}
MEMCMP_MASK(16)
MEMCMP_MASK(32)
MEMCMP_MASK(48)
MEMCMP_MASK(64)
MEMCMP_MASK(80)

/* ---- checksums: the generic C in bsd/netinet/cpu_in_cksum_gen.c --------------- */

extern uint32_t os_cpu_in_cksum(const void *data, uint32_t len, uint32_t initial_sum);
uint32_t os_cpu_copy_in_cksum(void *src, void *dst, uint32_t len, uint32_t initial_sum);

uint32_t
os_cpu_copy_in_cksum(void *src, void *dst, uint32_t len, uint32_t initial_sum)
{
	memcpy(dst, src, len);
	return os_cpu_in_cksum(dst, len, initial_sum);
}

/* ---- physical copy windows, page fills -------------------------------------- */

#define WASM_COPY_WINDOWS 4
static vm_offset_t wasm_copy_window[WASM_COPY_WINDOWS];

unsigned int
pmap_map_cpu_windows_copy(ppnum_t pn, __unused vm_prot_t prot, __unused unsigned int wimg_bits)
{
	for (unsigned int i = 0; i < WASM_COPY_WINDOWS; i++) {
		if (wasm_copy_window[i] == 0) {
			wasm_copy_window[i] = phystokv(ptoa(pn));
			return i;
		}
	}
	panic("xnu-wasm: out of copy windows");
}

void
pmap_unmap_cpu_windows_copy(unsigned int index)
{
	wasm_copy_window[index] = 0;
}

vm_offset_t
pmap_cpu_windows_copy_addr(__unused int cpu_num, unsigned int index)
{
	return wasm_copy_window[index];
}

void
fillPage(ppnum_t pn, unsigned int fill)
{
	uint32_t *p = (uint32_t *)phystokv(ptoa(pn));
	for (size_t i = 0; i < PAGE_SIZE / sizeof(*p); i++) {
		p[i] = fill;
	}
}

void
fill32_dczva(addr64_t addr, vm_size_t len)
{
	bzero((void *)phystokv(addr), len);
}

void
fill32_nt(addr64_t addr, vm_size_t len, uint32_t value)
{
	uint32_t *p = (uint32_t *)phystokv(addr);
	for (size_t i = 0; i < len / sizeof(*p); i++) {
		p[i] = value;
	}
}

/* ---- kernel TLB: none --------------------------------------------------------- */

void
flush_mmu_tlb_region(__unused vm_offset_t va, __unused unsigned length)
{
}

pmap_paddr_t
mmu_kvtop_wpreflight(vm_offset_t va)
{
	return kvtophys(va);
}

tt_entry_t *
arm_kva_to_tte(__unused vm_offset_t va)
{
	return NULL;
}

/* software ref/mod faults: the wasm pmap maps pages fully, so there are none */
kern_return_t
arm_fast_fault(__unused pmap_t pmap, __unused vm_map_address_t va, __unused vm_prot_t fault_type,
    __unused bool was_af_fault, __unused bool from_user)
{
	return KERN_FAILURE;
}

pmap_paddr_t
kdp_vtophys(pmap_t pmap, addr64_t va)
{
	ppnum_t pn = pmap_find_phys(pmap, va);
	return pn ? (ptoa(pn) | (va & PAGE_MASK)) : 0;
}

/*
 * KTRR/CTRR's read-only region: there is no hardware lockdown, so the whole
 * kernel image (where const data, __DATA_CONST and SECURITY_READ_ONLY_LATE
 * variables live) counts as "const memory".
 */
extern unsigned char __heap_base;

bool
rorgn_contains(vm_offset_t addr, vm_size_t size, bool defval)
{
	if (addr >= VM_MIN_KERNEL_ADDRESS && addr + size <= (vm_offset_t)&__heap_base) {
		return true;
	}
	return defval;
}

/* ---- ticket locks ------------------------------------------------------------ */

/*
 * Take a ticket on a lock that may have been destroyed (its valid bit
 * cleared) or freed meanwhile: returns the old lock word, or 0 when the lock
 * is not valid. arm64 catches a fault on freed memory with a copyio
 * recovery range; wasm memory never faults (zone memory stays mapped).
 */
hw_lck_ticket_t
hw_lck_ticket_reserve_orig_allow_invalid(hw_lck_ticket_t *lck)
{
	uint32_t old = os_atomic_load(&lck->lck_value, relaxed);
	for (;;) {
		if (!(old & (1u << HW_LCK_TICKET_LOCK_VALID_BIT))) {
			return (hw_lck_ticket_t){ .lck_value = 0 };
		}
		if (os_atomic_cmpxchgv(&lck->lck_value, old, old + HW_LCK_TICKET_LOCK_INC_WORD, &old, acquire)) {
			return (hw_lck_ticket_t){ .lck_value = old };
		}
	}
}

/*
 * The VM compressor's WKdm codec is arm64 assembly in XNU
 * (osfmk/arm64/WKdm*.s); LZ4 is too under __arm64__. Until there is a C
 * version: every page is "incompressible" (-1), which the compressor handles
 * by storing it as is (tag:WK-INCOMPRESSIBLE) and copying it back without
 * decompressing. Correct, no memory saved.
 */
int
WKdm_compress_16k(__unused void *src, __unused void *dst, __unused void *scratch, __unused unsigned int limit)
{
	return -1;
}

int
WKdm_compress_4k(__unused void *src, __unused void *dst, __unused void *scratch, __unused unsigned int limit)
{
	return -1;
}

void
WKdm_decompress_16k(__unused void *src, __unused void *dst, __unused void *scratch, __unused unsigned int bytes)
{
	panic("xnu-wasm: WKdm_decompress_16k: no page is ever WKdm-compressed here");
}

void
WKdm_decompress_4k(__unused void *src, __unused void *dst, __unused void *scratch, __unused unsigned int bytes)
{
	panic("xnu-wasm: WKdm_decompress_4k: no page is ever WKdm-compressed here");
}
