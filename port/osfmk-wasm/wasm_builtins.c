/*
 * xnu-wasm: the compiler-rt helpers wasm64 code calls for 128-bit integers
 * (wasm has no 128-bit ops). Written on 64-bit halves so they do not call
 * themselves; only the ones the kernel uses.
 */
#include <stdint.h>

typedef union {
	__int128 all;
	struct { uint64_t lo; uint64_t hi; } s;   /* little-endian */
} twords;

__int128 __multi3(__int128 a, __int128 b);
__int128 __ashlti3(__int128 a, int b);
__int128 __lshrti3(__int128 a, int b);

static inline void
mul64x64(uint64_t a, uint64_t b, uint64_t *lo, uint64_t *hi)
{
	uint64_t a0 = (uint32_t)a, a1 = a >> 32, b0 = (uint32_t)b, b1 = b >> 32;
	uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
	uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
	*lo = (mid << 32) | (uint32_t)p00;
	*hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

__int128
__multi3(__int128 a, __int128 b)
{
	twords x = { .all = a }, y = { .all = b }, r;
	mul64x64(x.s.lo, y.s.lo, &r.s.lo, &r.s.hi);
	r.s.hi += x.s.hi * y.s.lo + x.s.lo * y.s.hi;
	return r.all;
}

__int128
__ashlti3(__int128 a, int b)
{
	twords x = { .all = a }, r;
	if (b & 64) {
		r.s.lo = 0;
		r.s.hi = x.s.lo << (b - 64);
	} else if (b == 0) {
		return a;
	} else {
		r.s.lo = x.s.lo << b;
		r.s.hi = (x.s.hi << b) | (x.s.lo >> (64 - b));
	}
	return r.all;
}

__int128
__lshrti3(__int128 a, int b)
{
	twords x = { .all = a }, r;
	if (b & 64) {
		r.s.hi = 0;
		r.s.lo = x.s.hi >> (b - 64);
	} else if (b == 0) {
		return a;
	} else {
		r.s.hi = x.s.hi >> b;
		r.s.lo = (x.s.hi << (64 - b)) | (x.s.lo >> b);
	}
	return r.all;
}
