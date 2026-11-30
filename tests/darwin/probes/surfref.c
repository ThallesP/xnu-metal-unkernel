/*
 * IOSurface references: the contract IOSurface.framework relies on, through its
 * public API and by raw calls on IOSurfaceRoot (selectors 0 create, 4 lookup by
 * id, 0x22 lookup by port, 0x23 port for a surface; traps 4 and 5, which
 * IOSurfaceClientRelease makes one after the other on the last release).
 * Runs on macOS and in the guest alike; every line is "ok"/"NO" and the exit
 * code counts the NOs. A task that keeps one of two references must keep its mapping.
 *   cc -o work/bin/surfref tests/darwin/probes/surfref.c -framework IOKit -framework CoreFoundation -framework IOSurface -framework CoreVideo
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern kern_return_t IOConnectTrap1(io_connect_t, uint32_t, uintptr_t);
extern kern_return_t IOConnectTrap2(io_connect_t, uint32_t, uintptr_t, uintptr_t);
extern kern_return_t IOConnectTrap3(io_connect_t, uint32_t, uintptr_t, uintptr_t, uintptr_t);
extern CFDataRef IOCFSerialize(CFTypeRef, CFOptionFlags);
extern CFTypeRef IOCFUnserializeWithSize(const char *, size_t, CFAllocatorRef, CFOptionFlags, CFStringRef *);

static int bad;
static sigjmp_buf jb;
static void onsig(int s) { siglongjmp(jb, s); }
static void check(const char *what, int ok) { printf("surfref: %s %s\n", ok ? "ok" : "NO", what); fflush(stdout); bad += !ok; }

/* 1 written and read back, 0 a fault */
static int writable(volatile uint32_t *p)
{
	if (sigsetjmp(jb, 1)) {
		return 0;
	}
	*p = 0x5a5aa5a5;
	return *p == 0x5a5aa5a5;
}

static CFDictionaryRef props(void)
{
	int v[] = { 64, 64, 4 };
	CFNumberRef n[3];
	for (int i = 0; i < 3; i++) {
		n[i] = CFNumberCreate(NULL, kCFNumberIntType, &v[i]);
	}
	const void *k[] = { CFSTR("IOSurfaceWidth"), CFSTR("IOSurfaceHeight"), CFSTR("IOSurfaceBytesPerElement") };
	return CFDictionaryCreate(NULL, k, (const void **)n, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}

static void api(void)
{
	IOSurfaceRef s = IOSurfaceCreate(props());
	check("IOSurfaceCreate", s != NULL);
	if (!s) {
		return;
	}
	uint32_t *p = IOSurfaceGetBaseAddress(s);
	check("its memory is writable", writable(p));
	mach_port_t port = IOSurfaceCreateMachPort(s);
	IOSurfaceRef t = IOSurfaceLookupFromMachPort(port);
	check("a lookup from its port", t != NULL);
	check("gives the same memory", t && IOSurfaceGetBaseAddress(t) == p);
	if (t) {
		CFRelease(t);
	}
	check("after releasing the lookup, the creator's memory is still there", writable(p));
	IOSurfaceRef u = IOSurfaceLookup(IOSurfaceGetID(s));
	check("a lookup by id", u != NULL);
	if (u) {
		CFRelease(u);
	}
	check("after releasing that too", writable(p));
	IOSurfaceRef a = IOSurfaceLookupFromMachPort(port), b = IOSurfaceLookupFromMachPort(port);
	if (a) {
		CFRelease(a);
	}
	CFRelease(s);
	check("creator and one of two lookups released: the other keeps the memory", b && writable(IOSurfaceGetBaseAddress(b)));
	if (b) {
		CFRelease(b);
	}
	check("the last reference gone: unmapped", !writable(p));
	mach_port_deallocate(mach_task_self(), port);
}

static void raw(void)
{
	static uint8_t r[0xc68];
	io_connect_t c = 0;
	io_service_t sv = IOServiceGetMatchingService(0, IOServiceMatching("IOSurfaceRoot"));
	check("raw: open", IOServiceOpen(sv, mach_task_self(), 0, &c) == 0);
	CFDataRef ser = IOCFSerialize(props(), 1);
	uint64_t in0 = 0, out = 0;
	size_t n = sizeof(r);
	kern_return_t k = IOConnectCallMethod(c, 0, &in0, 1, CFDataGetBytePtr(ser), CFDataGetLength(ser), NULL, NULL, r, &n);
	uint64_t addr = *(uint64_t *)r;
	uint64_t id = *(uint32_t *)(r + 0x18);
	check("raw: create", k == 0 && writable((uint32_t *)addr));
	n = sizeof(r);
	check("raw: a lookup by id while held fails with 0xe00002c2", IOConnectCallMethod(c, 4, &id, 1, NULL, 0, NULL, NULL, r, &n) == (kern_return_t)0xe00002c2);
	uint64_t pin[2] = { id, 0 };
	uint32_t np = 1;
	check("raw: a port", IOConnectCallMethod(c, 0x23, pin, 2, NULL, 0, &out, &np, NULL, NULL) == 0);
	n = sizeof(r);
	memset(r, 0, sizeof(r));
	k = IOConnectCallMethod(c, 0x22, &out, 1, NULL, 0, NULL, NULL, r, &n);
	check("raw: a lookup by port while held: address -1 and the id", k == 0 && *(uint64_t *)r == ~0ULL && *(uint32_t *)(r + 0x18) == id);
	check("raw: trap 4 leaves it mapped", IOConnectTrap1(c, 4, id) == 0 && writable((uint32_t *)addr));
	n = sizeof(r);
	memset(r, 0, sizeof(r));
	k = IOConnectCallMethod(c, 4, &id, 1, NULL, 0, NULL, NULL, r, &n);
	check("raw: after trap 4 a lookup by id gives the same address", k == 0 && *(uint64_t *)r == addr);
	check("raw: the first release's trap 5, the surface looked up again meanwhile: still mapped", IOConnectTrap1(c, 5, id) == 0 && writable((uint32_t *)addr));
	check("raw: trap 5 of a visible surface fails with 0xe00002c2", IOConnectTrap1(c, 5, id) == (kern_return_t)0xe00002c2 && writable((uint32_t *)addr));
	check("raw: trap 4", IOConnectTrap1(c, 4, id) == 0);
	check("raw: a second trap 4 fails with 0xe00002c2", IOConnectTrap1(c, 4, id) == (kern_return_t)0xe00002c2);
	check("raw: trap 5 unmaps it", IOConnectTrap1(c, 5, id) == 0 && !writable((uint32_t *)addr));
	check("raw: traps 4 and 5 of a surface not held fail with 0xe00002c2",
	    IOConnectTrap1(c, 4, id) == (kern_return_t)0xe00002c2 && IOConnectTrap1(c, 5, id) == (kern_return_t)0xe00002c2);
	n = sizeof(r);
	k = IOConnectCallMethod(c, 4, &id, 1, NULL, 0, NULL, NULL, r, &n);
	uint64_t none = 0x7ffffff, task = mach_task_self(), pn[2] = { none, 0 };
	n = sizeof(r);
	check("raw: an unknown id fails with 0xe00002c2", IOConnectCallMethod(c, 4, &none, 1, NULL, 0, NULL, NULL, r, &n) == (kern_return_t)0xe00002c2);
	np = 1;
	check("raw: so does a port for one", IOConnectCallMethod(c, 0x23, pn, 2, NULL, 0, &out, &np, NULL, NULL) == (kern_return_t)0xe00002c2);
	n = sizeof(r);
	check("raw: a port that is no surface's fails with 0xe00002bf", IOConnectCallMethod(c, 0x22, &task, 1, NULL, 0, NULL, NULL, r, &n) == (kern_return_t)0xe00002bf);
	IOServiceClose(c);
}

/* use counts and seeds: what IOSurfaceIsInUse and IOSurfaceGetSeed read in the shared page (traps 0-3) */
static void uses(void)
{
	IOSurfaceRef f = IOSurfaceCreate(props());
	check("api: a new surface is not in use", !IOSurfaceIsInUse(f) && IOSurfaceGetSeed(f) == 0);
	IOSurfaceIncrementUseCount(f);
	check("api: in use after an increment", IOSurfaceIsInUse(f) && IOSurfaceGetUseCount(f) == 1);
	IOSurfaceDecrementUseCount(f);
	check("api: not after the decrement", !IOSurfaceIsInUse(f));
	uint32_t s0;
	IOSurfaceLock(f, 0, &s0);
	check("api: a write lock changes the seed", s0 == 1 && IOSurfaceGetSeed(f) == 1);
	IOSurfaceUnlock(f, 0, &s0);
	IOSurfaceLock(f, kIOSurfaceLockReadOnly, &s0);
	IOSurfaceUnlock(f, kIOSurfaceLockReadOnly, &s0);
	check("api: an unlock and a read-only lock do not", IOSurfaceGetSeed(f) == 1);
	CFRelease(f);

	static uint8_t r[0xc68], q[0xc68];
	io_connect_t c = 0, e = 0;
	io_service_t sv = IOServiceGetMatchingService(0, IOServiceMatching("IOSurfaceRoot"));
	IOServiceOpen(sv, mach_task_self(), 0, &c);
	IOServiceOpen(sv, mach_task_self(), 0, &e);
	CFDataRef ser = IOCFSerialize(props(), 1);
	uint64_t in0 = 0;
	size_t n = sizeof(r);
	IOConnectCallMethod(c, 0, &in0, 1, CFDataGetBytePtr(ser), CFDataGetLength(ser), NULL, NULL, r, &n);
	uint64_t id = *(uint32_t *)(r + 0x18);
	volatile uint32_t *sh = (volatile uint32_t *)*(uint64_t *)(r + 8);
	n = sizeof(q);
	IOConnectCallMethod(e, 4, &id, 1, NULL, 0, NULL, NULL, q, &n);
	check("raw: unused, seed 0", sh[6] == 0 && sh[7] == 0 && sh[3] == 0);
	IOConnectTrap2(c, 0, id, 0);
	IOConnectTrap2(c, 0, id, 0);
	check("raw: nested uses count once per client", sh[6] == 1);
	IOConnectTrap2(c, 0, id, 1);
	IOConnectTrap2(e, 0, id, 0);
	check("raw: other category, other client", sh[6] == 2 && sh[7] == 1);
	IOConnectTrap2(c, 1, id, 0);
	check("raw: the nested one ends: still used", sh[6] == 2);
	IOConnectTrap2(c, 1, id, 0);
	IOConnectTrap2(c, 1, id, 0);
	check("raw: a client's last decrement, and one more than it has", sh[6] == 1);
	IOConnectTrap2(c, 1, id, 1);
	check("raw: category 1", sh[7] == 0);
	check("raw: category 2 fails with 0xe00002c2", IOConnectTrap2(c, 0, id, 2) == (kern_return_t)0xe00002c2);
	check("raw: so does a surface not held", IOConnectTrap2(c, 0, 0x7ffffff, 0) == (kern_return_t)0xe00002c2);
	IOConnectTrap1(e, 4, id);
	IOConnectTrap1(e, 5, id);
	check("raw: releasing the surface ends the client's use", sh[6] == 0);
	uint32_t sd = 0;
	IOConnectTrap3(c, 2, id, 0, (uintptr_t)&sd);
	check("raw: a write lock: seed 1, +0x10 0", sd == 1 && sh[3] == 1 && sh[4] == 0);
	IOConnectTrap3(c, 3, id, 0, (uintptr_t)&sd);
	check("raw: the unlock: +0x10 1", sh[3] == 1 && sh[4] == 1);
	IOConnectTrap3(c, 2, id, 1, (uintptr_t)&sd);
	IOConnectTrap3(c, 3, id, 1, (uintptr_t)&sd);
	check("raw: read-only changes neither", sh[3] == 1 && sh[4] == 1);
	n = sizeof(q);
	IOConnectCallMethod(e, 4, &id, 1, NULL, 0, NULL, NULL, q, &n);
	IOConnectTrap2(e, 0, id, 0);
	check("raw: used by the other client again", sh[6] == 1);
	IOServiceClose(e);
	for (int i = 0; i < 200 && sh[6]; i++) {
		usleep(10000);
	}
	check("raw: closing a connection ends its uses", sh[6] == 0);
	IOServiceClose(c);
}

/* values and attachments: their generation and bulk area in the shared page, selectors 5, 9, 0xa, 0xb, 0x1b, trap 9 */
static int has_value(io_connect_t c, uint32_t id, const char *key)
{
	uint8_t q[0xd] = { 0 };
	static uint8_t rep[0x4000];
	size_t rs = sizeof(rep);
	*(uint32_t *)q = id;
	memset(rep, 0, sizeof(rep));
	if (IOConnectCallMethod(c, 0xa, NULL, 0, q, sizeof(q), NULL, NULL, rep, &rs)) {
		return -1;
	}
	CFDictionaryRef u = IOCFUnserializeWithSize((char *)rep + 12, rs - 12, NULL, 0, NULL);
	CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	int r = u && CFDictionaryContainsKey(u, k);
	CFRelease(k);
	return r;
}

static void values(void)
{
	IOSurfaceRef f = IOSurfaceCreate(props());
	IOSurfaceSetValue(f, CFSTR("XNUProbe"), CFSTR("w"));
	CFTypeRef v = IOSurfaceCopyValue(f, CFSTR("XNUProbe"));
	check("api: a value set is copied back", v && CFEqual(v, CFSTR("w")));
	IOSurfaceRemoveValue(f, CFSTR("XNUProbe"));
	check("api: and removed", IOSurfaceCopyValue(f, CFSTR("XNUProbe")) == NULL);
	CFRelease(f);
	CVPixelBufferRef pb = NULL;
	CFDictionaryRef none = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	const void *k = kCVPixelBufferIOSurfacePropertiesKey;
	CFDictionaryRef at = CFDictionaryCreate(NULL, &k, (const void **)&none, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CVPixelBufferCreate(NULL, 128, 128, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, at, &pb);
	CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_601_4, kCVAttachmentMode_ShouldPropagate);
	mach_port_t port = IOSurfaceCreateMachPort(CVPixelBufferGetIOSurface(pb));
	CVPixelBufferRef pb2 = NULL;
	IOSurfaceRef t = IOSurfaceLookupFromMachPort(port);
	CVPixelBufferCreateWithIOSurface(NULL, t, NULL, &pb2);
	CFTypeRef m = pb2 ? CVBufferCopyAttachment(pb2, kCVImageBufferYCbCrMatrixKey, NULL) : NULL;
	check("api: a pixel buffer made from the surface has its YCbCr matrix", m && CFEqual(m, kCVImageBufferYCbCrMatrix_ITU_R_601_4));

	static uint8_t r[0xc68];
	io_connect_t c = 0;
	IOServiceOpen(IOServiceGetMatchingService(0, IOServiceMatching("IOSurfaceRoot")), mach_task_self(), 0, &c);
	CFDataRef ser = IOCFSerialize(props(), 1);
	uint64_t in0 = 0;
	size_t n = sizeof(r);
	IOConnectCallMethod(c, 0, &in0, 1, CFDataGetBytePtr(ser), CFDataGetLength(ser), NULL, NULL, r, &n);
	uint32_t id = *(uint32_t *)(r + 0x18);
	volatile uint32_t *sh = (volatile uint32_t *)*(uint64_t *)(r + 8);
	volatile uint8_t *b = (volatile uint8_t *)sh;
	check("raw: a new surface: generation 1, values 0x1000", sh[8] == 1 && sh[10] == 0x1000 && sh[11] == 1);
	check("raw: its creation properties are a value", has_value(c, id, "CreationProperties") == 1 && has_value(c, id, "K1") == 0);
	const void *vk[] = { CFSTR("v1"), CFSTR("K1") };
	CFDataRef one = IOCFSerialize(CFArrayCreate(NULL, vk, 2, &kCFTypeArrayCallBacks), 1);
	size_t l = CFDataGetLength(one);
	uint8_t *msg = calloc(1, l + 12);
	*(uint32_t *)msg = id;
	memcpy(msg + 12, CFDataGetBytePtr(one), l);
	uint32_t out = 0;
	n = 4;
	kern_return_t kr = IOConnectCallMethod(c, 9, NULL, 0, msg, l + 12, NULL, NULL, &out, &n);
	check("raw: [value, key]: generation 3, and it comes back", kr == 0 && out == 3 && sh[8] == 3 && has_value(c, id, "K1") == 1);
	uint8_t rm[16] = { 0 };
	*(uint32_t *)rm = id;
	memcpy(rm + 12, "K1", 3);
	n = 4;
	kr = IOConnectCallMethod(c, 0xb, NULL, 0, rm, 15, NULL, NULL, &out, &n);
	check("raw: removed: generation 5", kr == 0 && out == 5 && sh[8] == 5 && has_value(c, id, "K1") == 0);
	n = 4;
	check("raw: a removal without a key fails with 0xe00002c2", IOConnectCallMethod(c, 0xb, NULL, 0, rm, 12, NULL, NULL, &out, &n) == (kern_return_t)0xe00002c2);
	uint8_t q[0xd] = { 0 }, tiny[0x20];
	*(uint32_t *)q = id;
	n = sizeof(tiny);
	check("raw: a small buffer: 0xe00002db", IOConnectCallMethod(c, 0xa, NULL, 0, q, sizeof(q), NULL, NULL, tiny, &n) == (kern_return_t)0xe00002db);
	uint8_t bm[0xa0] = { 0 };
	memset(bm, 0x55, 0x84);
	*(uint64_t *)(bm + 0x88) = 0x84;
	*(uint64_t *)(bm + 0x90) = 1 << 5;
	*(uint32_t *)(bm + 0x98) = id;
	kr = IOConnectCallMethod(c, 0x1b, NULL, 0, bm, sizeof(bm), NULL, NULL, NULL, NULL);
	check("raw: bulk field 5 is the matrix, only it", kr == 0 && b[0x6e] == 0x55 && b[0x6d] == 0 && b[0x34] == 0 && sh[8] == 5);
	*(uint64_t *)(bm + 0x90) = ~0ull;
	IOConnectCallMethod(c, 0x1b, NULL, 0, bm, sizeof(bm), NULL, NULL, NULL, NULL);
	check("raw: all fields", b[0x34] == 0x55 && b[0x6c] == 0x55 && b[0x9c] == 0x55 && b[0xb7] == 0x55 && b[0xb8] == 0 && b[0x9b] == 0);
	uint64_t mx[2] = { id, 7 };
	check("raw: selector 5 sets the matrix", IOConnectCallMethod(c, 5, mx, 2, NULL, 0, NULL, NULL, NULL, NULL) == 0 && b[0x6e] == 7);
	check("raw: trap 9 clears a field, and only it", IOConnectTrap2(c, 9, id, 1 << 5) == 0 && b[0x6e] == 0 && b[0x6c] == 0x55);
	*(uint32_t *)(bm + 0x98) = 0x7ffffff;
	check("raw: an unknown id fails with 0xe00002c2", IOConnectCallMethod(c, 0x1b, NULL, 0, bm, sizeof(bm), NULL, NULL, NULL, NULL) == (kern_return_t)0xe00002c2);
	IOServiceClose(c);
}

int main(void)
{
	struct sigaction sa = { .sa_handler = onsig, .sa_flags = SA_NODEFER };
	sigaction(SIGSEGV, &sa, NULL);
	sigaction(SIGBUS, &sa, NULL);
	api();
	raw();
	uses();
	values();
	printf("surfref: %d wrong\nsurfref: done\n", bad);
	return bad;
}
