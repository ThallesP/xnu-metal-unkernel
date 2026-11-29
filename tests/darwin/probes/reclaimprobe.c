/*
 * The kernel's deferred-reclaim ring (osfmk/vm/vm_reclaim.c) as libmalloc's
 * xzone allocator uses it: allocate a ring, enter freed regions, flush.
 * WindowServer died on a failing mach_vm_reclaim_ring_flush (libmalloc
 * _xzm_reclaim_force_sync -> brk). Prints each call's result.
 *   clang -O1 -o reclaimprobe reclaimprobe.c
 */
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct mach_vm_reclaim_ring_s *mach_vm_reclaim_ring_t;
typedef uint32_t mach_vm_reclaim_count_t;
typedef uint64_t mach_vm_reclaim_id_t;
typedef mach_error_t mach_vm_reclaim_error_t;
enum { VM_RECLAIM_FREE = 1, VM_RECLAIM_DEALLOCATE = 2 };
#define VM_RECLAIM_ID_NULL UINT64_MAX
extern mach_vm_reclaim_error_t mach_vm_reclaim_ring_allocate(mach_vm_reclaim_ring_t *, mach_vm_reclaim_count_t, mach_vm_reclaim_count_t);
extern mach_vm_reclaim_error_t mach_vm_reclaim_ring_capacity(mach_vm_reclaim_ring_t, mach_vm_reclaim_count_t *);
extern mach_vm_reclaim_error_t mach_vm_reclaim_ring_flush(mach_vm_reclaim_ring_t, mach_vm_reclaim_count_t);
extern mach_vm_reclaim_error_t mach_vm_reclaim_try_enter(mach_vm_reclaim_ring_t, mach_vm_address_t, mach_vm_size_t,
    uint8_t, mach_vm_reclaim_id_t *, bool *);
extern mach_vm_reclaim_error_t mach_vm_reclaim_update_kernel_accounting(mach_vm_reclaim_ring_t);
/* macOS 26.4+ (xnu-12377.121.6): + next_deadline */
extern kern_return_t mach_vm_deferred_reclamation_buffer_flush(task_t, mach_vm_reclaim_count_t, mach_vm_size_t *, uint64_t *);

static uint64_t deadline;

/* reclaimprobe stress N: live blocks keep their contents while freed ones go
 * through the ring, the kernel reclaims them (flush) and malloc reuses them */
static int stress(int n) {
	enum { K = 96 };
	unsigned char *p[K] = {0}; size_t sz[K] = {0}; unsigned seed = 1; int bad = 0;
	for (int r = 0; r < n; r++) {
		for (int i = 0; i < K; i++) {
			seed = seed * 1103515245 + 12345;
			if (p[i] && (seed >> 16) % 3 == 0) {
				for (size_t o = 0; o < sz[i]; o += 4093) if (p[i][o] != (unsigned char)(i + sz[i])) { bad++; break; }
				free(p[i]); p[i] = NULL;
			} else if (!p[i]) {
				sz[i] = ((seed >> 8) % 6000 + 1) << 10;   /* 1 KiB .. 6 MiB: small, large and huge chunks */
				p[i] = malloc(sz[i]);
				memset(p[i], (unsigned char)(i + sz[i]), sz[i]);
			}
		}
		mach_vm_size_t bytes = 0;
		kern_return_t kr = mach_vm_deferred_reclamation_buffer_flush(mach_task_self(), 64, &bytes, &deadline);
		if (kr || r % 50 == 0) printf("reclaim: stress round %d flush kr 0x%x bytes %llu bad %d\n", r, kr, (unsigned long long)bytes, bad);
	}
	printf("reclaim: stress %d rounds, %d corrupted blocks\n", n, bad);
	return bad != 0;
}


int main(int argc, char **argv) {
	if (argc > 2 && !strcmp(argv[1], "stress")) return stress(atoi(argv[2]));
	int n = argc > 1 ? atoi(argv[1]) : 64;
	/* libmalloc (xzone) owns the task's one ring when it uses deferred reclaim:
	 * first its path (large frees go into the ring, a full ring forces a flush) */
	mach_vm_size_t bytes = 0;
	kern_return_t kr = mach_vm_deferred_reclamation_buffer_flush(mach_task_self(), 1, &bytes, &deadline);
	printf("reclaim: malloc's ring: raw flush kr 0x%x bytes %llu\n", kr, (unsigned long long)bytes);
	for (int r = 0; r < n; r++) {
		void *p[64];
		for (int i = 0; i < 64; i++) { p[i] = malloc((size_t)(1 + (i % 7)) << 20); memset(p[i], i, 4096); }
		for (int i = 0; i < 64; i++) free(p[i]);
	}
	printf("reclaim: malloc/free %d x 64 large blocks survived\n", n);
	kr = mach_vm_deferred_reclamation_buffer_flush(mach_task_self(), 1, &bytes, &deadline);
	printf("reclaim: malloc's ring: raw flush kr 0x%x bytes %llu\n", kr, (unsigned long long)bytes);
	/* then a ring of our own (fails with a shortage if malloc has one) */
	mach_vm_reclaim_ring_t ring = NULL;
	mach_vm_reclaim_error_t e = mach_vm_reclaim_ring_allocate(&ring, 128, 4096);
	printf("reclaim: allocate 0x%x ring %p\n", e, (void *)ring);
	if (e) { printf("reclaim: done\n"); return 0; }
	mach_vm_reclaim_count_t cap = 0;
	e = mach_vm_reclaim_ring_capacity(ring, &cap);
	printf("reclaim: capacity 0x%x cap %u\n", e, cap);
	int entered = 0;
	for (int i = 0; i < n; i++) {
		mach_vm_address_t a = 0; mach_vm_size_t sz = 1 << 20;
		kern_return_t kr = mach_vm_allocate(mach_task_self(), &a, sz, VM_FLAGS_ANYWHERE);
		if (kr) { printf("reclaim: vm_allocate %d\n", kr); break; }
		memset((void *)a, 0x5a, sz);
		mach_vm_reclaim_id_t id = VM_RECLAIM_ID_NULL; bool upd = false;
		e = mach_vm_reclaim_try_enter(ring, a, sz, i & 1 ? VM_RECLAIM_FREE : VM_RECLAIM_DEALLOCATE, &id, &upd);
		if (e) { printf("reclaim: try_enter %d 0x%x\n", i, e); break; }
		entered++;
		if (upd) {
			e = mach_vm_reclaim_update_kernel_accounting(ring);
			if (e) printf("reclaim: update_kernel_accounting 0x%x\n", e);
		}
	}
	printf("reclaim: entered %d\n", entered);
	kr = mach_vm_deferred_reclamation_buffer_flush(mach_task_self(), entered / 2 ? entered / 2 : 1, &bytes, &deadline);
	printf("reclaim: raw flush kr 0x%x bytes %llu\n", kr, (unsigned long long)bytes);
	e = mach_vm_reclaim_ring_flush(ring, entered ? entered : 1);
	printf("reclaim: ring flush 0x%x\n", e);
	printf("reclaim: done\n");
	return 0;
}
