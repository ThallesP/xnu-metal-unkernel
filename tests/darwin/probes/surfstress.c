/*
 * IOSurface memory: allocate surfaces until one fails or CAP MiB are held, check that
 * every one still holds what was written (two that overlap would not), free them,
 * and repeat; every second round frees every other one first and refills the holes.
 *   surfstress ROUNDS CAP_MIB
 * One line per round ("SS ..."), then "SS ok" or "SS BAD ...". Runs on macOS and in the guest.
 *   cc -O1 -arch arm64 -o surfstress surfstress.c -framework CoreFoundation -framework IOSurface
 * Sizes: what the desktop asked for (2-42 MB), a GPU arena's 64 MiB, small ones.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOSurface/IOSurfaceRef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static const size_t kSizes[] = { 64u << 20, 31457280, 41943040, 4194304, 2097152, 41943040, 262144, 1u << 20 };
enum { kMax = 4096 };
static IOSurfaceRef surf[kMax];
static size_t size[kMax];

static IOSurfaceRef make(size_t n) {
	int w = 1024, b = 4; int64_t len = (int64_t)n, row = w * b; int h = (int)((n + row - 1) / row); uint32_t fmt = 'BGRA';
	const void *k[6] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow, kIOSurfaceAllocSize, kIOSurfacePixelFormat }, *v[6];
	v[0] = CFNumberCreate(0, kCFNumberIntType, &w); v[1] = CFNumberCreate(0, kCFNumberIntType, &h);
	v[2] = CFNumberCreate(0, kCFNumberIntType, &b); v[3] = CFNumberCreate(0, kCFNumberSInt64Type, &row);
	v[4] = CFNumberCreate(0, kCFNumberSInt64Type, &len); v[5] = CFNumberCreate(0, kCFNumberSInt32Type, &fmt);
	CFDictionaryRef d = CFDictionaryCreate(0, k, v, 6, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	IOSurfaceRef s = IOSurfaceCreate(d);
	CFRelease(d); for (int i = 0; i < 6; i++) CFRelease(v[i]);
	return s;
}
/* first and last 8 bytes: its index; in between, one word a page */
static int put(int i) {
	if (IOSurfaceLock(surf[i], 0, NULL)) return 0;
	uint8_t *p = IOSurfaceGetBaseAddress(surf[i]);
	for (size_t o = 0; o + 8 <= size[i]; o += 16384) *(uint64_t *)(p + o) = (uint64_t)i << 32 | o >> 14;
	*(uint64_t *)(p + size[i] - 8) = (uint64_t)i << 32 | 0xffffffff;
	IOSurfaceUnlock(surf[i], 0, NULL);
	return 1;
}
static int get(int i) {
	if (IOSurfaceLock(surf[i], kIOSurfaceLockReadOnly, NULL)) return 0;
	uint8_t *p = IOSurfaceGetBaseAddress(surf[i]); int ok = 1;
	for (size_t o = 0; o + 8 <= size[i] - 8 && ok; o += 16384) ok = *(uint64_t *)(p + o) == ((uint64_t)i << 32 | o >> 14);
	ok = ok && *(uint64_t *)(p + size[i] - 8) == ((uint64_t)i << 32 | 0xffffffff);
	IOSurfaceUnlock(surf[i], kIOSurfaceLockReadOnly, NULL);
	return ok;
}
int main(int argc, char **argv) {
	int rounds = argc > 1 ? atoi(argv[1]) : 6, bad = 0; size_t cap = (size_t)(argc > 2 ? atoi(argv[2]) : 900) << 20;
	for (int r = 0; r < rounds; r++) {
		int n = 0, dead = 0; size_t total = 0, failed = 0;
		enum { kN = sizeof kSizes / sizeof *kSizes };
		char full[kN] = { 0 };   /* sizes that no longer fit (or pass the cap) */
		for (int k = 0; n < kMax && dead < kN; k = (k + 1) % kN) {
			size_t s = kSizes[k];
			if (full[k]) continue;
			surf[n] = total + s <= cap ? make(s) : NULL;
			if (!surf[n]) {
				if (total + s <= cap && (failed == 0 || s < failed)) failed = s;
				full[k] = 1; dead++;
				continue;
			}
			size[n] = s;
			if (!put(n)) { bad++; printf("SS lock failed, surface %d\n", n); }
			total += s; n++;
		}
		int refilled = 0;
		if (r & 1) {   /* holes */
			for (int i = 0; i < n; i += 2) { CFRelease(surf[i]); surf[i] = make(size[i]); if (surf[i]) { refilled++; put(i); } }
		}
		int wrong = 0;
		for (int i = 0; i < n; i++) if (surf[i] && !get(i)) wrong++;
		printf("SS round %d: %d surfaces, %zu MiB, smallest failure %zu bytes%s%d, %d wrong\n", r, n, total >> 20, failed,
		    (r & 1) ? ", refilled " : ", refilled -", (r & 1) ? refilled : 0, wrong);
		fflush(stdout);
		bad += wrong;
		for (int i = 0; i < n; i++) if (surf[i]) { CFRelease(surf[i]); surf[i] = NULL; }
	}
	printf(bad ? "SS BAD %d\n" : "SS ok\n", bad);
	return bad != 0;
}
