// For tests/gpu/nocopy.test.mjs, on the Mac: the guest library (m2w_guest.c, linked) with a pretended XNUWasmGPU (-DINTERPOSE) that
// runs the fills and buffer copies of a batch in the arena, after a while, as the host does. A no-copy buffer over ordinary
// memory lies between two pages nothing may touch; whatever address reaches the "host" that is not in the arena is a failure.
#ifdef INTERPOSE
#include <IOKit/IOKitLib.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define IP(n, o) __attribute__((used, section("__DATA,__interpose"))) static struct { const void *a, *b; } ip_##o = { (void *)n, (void *)o }
static char *arena; enum { SIZE = 16 << 20 }; static const uint64_t H = 0x100000;
static struct { uint64_t h, n; } buf[4096];
static char *at(uint64_t h, uint64_t n, const char *what) { if (h < H || h + n > H + SIZE) { printf("host: %s at 0x%llx+%llu is not in the arena\n", what, h, n); fflush(stdout); _exit(3); } return arena + (h - H); }
struct job { uint64_t h, n, seq; };
static void *work(void *p) {
	struct job j = *(struct job *)p; free(p);
	char *c = j.n ? malloc(j.n) : NULL; if (c) memcpy(c, at(j.h, j.n, "a batch"), j.n);
	for (uint64_t p = 0; p + 8 <= j.n;) {
		uint32_t op, len; memcpy(&op, c + p, 4); memcpy(&len, c + p + 4, 4); uint64_t a[8] = {0}; memcpy(a, c + p + 8, len - 8 < 64 ? len - 8 : 64);
		if (op == 1) { at(a[2], a[1], "a buffer"); buf[a[0]].h = a[2]; buf[a[0]].n = a[1]; }
		if (op == 50) { usleep(20000); memset(at(buf[a[0]].h + a[1], a[2], "a fill"), (int)a[3], a[2]); }
		if (op == 51) memmove(at(buf[a[2]].h + a[3], a[4], "a copy"), at(buf[a[0]].h + a[1], a[4], "a copy"), a[4]);
		p += len;
	}
	free(c); *(volatile uint64_t *)(arena + 16) = j.seq; return NULL;
}
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static pthread_t last; static int has;
static void *after(void *p) { void **a = p; pthread_t t = (pthread_t)a[1]; if (a[2]) pthread_join(t, NULL); work(a[0]); free(a); return NULL; }
static io_service_t my_get(mach_port_t p, CFDictionaryRef d) { CFStringRef c = CFDictionaryGetValue(d, CFSTR("IOProviderClass")); if (c && CFEqual(c, CFSTR("XNUWasmGPU"))) { CFRelease(d); return 0x7777; } return IOServiceGetMatchingService(p, d); }
static kern_return_t my_open(io_service_t s, task_port_t t, uint32_t ty, io_connect_t *c) { if (s == 0x7777) { *c = 0x7778; return 0; } return IOServiceOpen(s, t, ty, c); }
static kern_return_t my_rel(io_object_t o) { return o == 0x7777 ? 0 : IOObjectRelease(o); }
static kern_return_t my_map(io_connect_t c, uint32_t t, task_port_t k, mach_vm_address_t *a, mach_vm_size_t *n, IOOptionBits o) { if (c != 0x7778) return IOConnectMapMemory64(c, t, k, a, n, o); arena = aligned_alloc(16384, SIZE); memset(arena, 0, SIZE); *a = (mach_vm_address_t)arena; *n = SIZE; return 0; }
static kern_return_t my_call(io_connect_t c, uint32_t s, const uint64_t *in, uint32_t nin, uint64_t *out, uint32_t *nout) {
	if (c != 0x7778) return IOConnectCallScalarMethod(c, s, in, nin, out, nout);
	if (s == 0) { out[0] = H; out[1] = SIZE; out[2] = getenv("OLD_KERNEL") ? 1 : 2; }
	if (s == 2) out[0] = getenv("OLD_KERNEL") ? 0x9000000 : 0;   // an old kernel: an address of pages that were contiguous for the moment
	if (s == 1) {
		struct job *j = malloc(sizeof *j); j->h = in[0]; j->n = in[1]; j->seq = in[2]; void **a = malloc(3 * sizeof *a);
		pthread_mutex_lock(&m); a[0] = j; a[1] = last; a[2] = (void *)(long)has; pthread_create(&last, NULL, after, a); has = 1; pthread_mutex_unlock(&m);
	}
	return 0;
}
IP(my_get, IOServiceGetMatchingService); IP(my_open, IOServiceOpen); IP(my_rel, IOObjectRelease); IP(my_map, IOConnectMapMemory64); IP(my_call, IOConnectCallScalarMethod);
#else
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
void *xm2v_device_open(const char *, const char *, const char *), *xm2v_buffer_new_no_copy_dealloc(void *, void *, uint64_t, uint64_t, void (*)(void *, uint64_t, void *), void *), *xm2v_buffer_new(void *, uint64_t, uint64_t, const void *);
void *xm2v_queue_new(void *), *xm2v_command_buffer_new(void *), *xm2v_blit_encoder_new(void *), *xm2v_buffer_contents(void *); uint64_t xm2v_buffer_gpu_address(void *);
bool xm2v_blit_encoder_fill_buffer(void *, void *, uint64_t, uint64_t, uint8_t), xm2v_blit_encoder_copy_buffer_to_buffer(void *, void *, uint64_t, void *, uint64_t, uint64_t), xm2v_blit_encoder_end(void *), xm2v_command_buffer_commit(void *), xm2v_command_buffer_wait_until_completed(void *, uint64_t);
void xm2v_buffer_release(void *), xm2v_command_buffer_release(void *); uint32_t xm2v_command_buffer_status(void *);
static int bad, freed; static void gone(void *p, uint64_t n, void *c) { (void)p; (void)n; (void)c; freed++; }
static void ok(const char *what, bool x) { printf("%s %s\n", x ? "ok" : "WRONG", what); bad += !x; }
static bool all(const uint8_t *p, uint8_t v, size_t n) { for (size_t i = 0; i < n; i++) if (p[i] != v) return false; return true; }
static void *fill(void *q, void *b, uint64_t o, uint64_t n, uint8_t v) { void *c = xm2v_command_buffer_new(q), *e = xm2v_blit_encoder_new(c); xm2v_blit_encoder_fill_buffer(e, b, o, n, v); xm2v_blit_encoder_end(e); xm2v_command_buffer_commit(c); return c; }
int main(void) {
	size_t pg = getpagesize(); uint8_t *r = mmap(NULL, 6 * pg, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0), *p = r + pg;
	memset(r, 0xa5, 6 * pg); mprotect(r, pg, PROT_NONE); mprotect(r + 5 * pg, pg, PROT_NONE);   // guards: a touch is a crash
	void *d = xm2v_device_open(NULL, NULL, NULL), *q = xm2v_queue_new(d); uint64_t len = 2 * pg + 4896;   // not whole pages: the end is inside one
	ok("whole pages are left to the plugin (which maps arena pages there)", !xm2v_buffer_new_no_copy_dealloc(d, p, 4 * pg, 0, gone, NULL));
	memset(p, 1, len); void *b = xm2v_buffer_new_no_copy_dealloc(d, p, len, 0, gone, NULL);
	ok("a buffer over ordinary memory; its contents are that memory", b && xm2v_buffer_contents(b) == p);
	void *c = fill(q, b, 64, 1000, 7);
	p[5000] = 9;   // the CPU, elsewhere in it, while the GPU works
	ok("done", xm2v_command_buffer_wait_until_completed(c, 5000));
	ok("the GPU's bytes are there", all(p + 64, 7, 1000)); ok("the CPU's stay", p[5000] == 9 && p[63] == 1 && p[1064] == 1); ok("the rest of the last page is untouched", all(p + len, 0xa5, 4 * pg - len));
	xm2v_command_buffer_release(c);
	p[0] = 3; void *o = xm2v_buffer_new(d, 64, 0, NULL), *c2 = xm2v_command_buffer_new(q), *e = xm2v_blit_encoder_new(c2);
	xm2v_blit_encoder_copy_buffer_to_buffer(e, b, 0, o, 0, 64); xm2v_blit_encoder_end(e); xm2v_command_buffer_commit(c2); xm2v_command_buffer_wait_until_completed(c2, 5000);
	ok("what the CPU wrote between command buffers is read", *(uint8_t *)xm2v_buffer_contents(o) == 3 && ((uint8_t *)xm2v_buffer_contents(o))[1] == 1); xm2v_command_buffer_release(c2);
	void *x = fill(q, b, 0, 100, 4), *y = fill(q, b, len - 50, 50, 5);   // two in flight
	while (xm2v_command_buffer_status(y) != 4) usleep(1000);
	ok("two in flight, seen by status", all(p, 4, 100) && all(p + len - 50, 5, 50) && all(p + len, 0xa5, 4 * pg - len));
	xm2v_command_buffer_release(x); xm2v_command_buffer_release(y);
	void *z = fill(q, b, 0, 10, 6); xm2v_buffer_release(b);
	xm2v_command_buffer_wait_until_completed(z, 5000); ok("released while in flight: the result is there", all(p, 6, 10));
	xm2v_command_buffer_release(z); void *l = fill(q, o, 0, 4, 1); xm2v_command_buffer_wait_until_completed(l, 5000);
	for (int i = 0; i < 200 && !freed; i++) usleep(1000);
	ok("the deallocator ran once, after", freed == 1);
	ok("the last page", all(p + len, 0xa5, 4 * pg - len));
	return bad != 0;
}
#endif
