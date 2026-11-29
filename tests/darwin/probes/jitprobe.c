/* A JIT as QEMU's TCG does it: MAP_JIT memory, pthread_jit_write_protect_np,
 * sys_icache_invalidate, run; then rewrite the same code and run again (stale
 * translated blocks would return the old value).
 * cc -arch arm64 -o work/bin/jitprobe tests/darwin/probes/jitprobe.c */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>
#include <pthread.h>
#include <libkern/OSCacheControl.h>
typedef int (*fn_t)(void);
static uint32_t movw0(int v) { return 0x52800000u | ((uint32_t)(v & 0xffff) << 5); }   /* movz w0, #v */
int main(void) {
	void *p = mmap(NULL, 16384, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
	if (p == MAP_FAILED) { printf("mmap MAP_JIT: %s\n", strerror(errno)); return 1; }
	uint32_t *c = p;
	for (int round = 1; round <= 3; round++) {
		pthread_jit_write_protect_np(0);
		c[0] = movw0(round * 11); c[1] = 0xd65f03c0;   /* ret */
		pthread_jit_write_protect_np(1);
		sys_icache_invalidate(c, 8);
		printf("round %d: jit returned %d (want %d)\n", round, ((fn_t)p)(), round * 11);
	}
	/* RW-then-RX remap, the other JIT style */
	void *q = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
	((uint32_t *)q)[0] = movw0(77); ((uint32_t *)q)[1] = 0xd65f03c0;
	if (mprotect(q, 16384, PROT_READ | PROT_EXEC)) printf("mprotect RX: %s\n", strerror(errno));
	sys_icache_invalidate(q, 8);
	printf("mprotect jit returned %d (want 77)\n", ((fn_t)q)());
	return 0;
}
