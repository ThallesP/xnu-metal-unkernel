/*
 * xnu-wasm machine layer: the memory primitives arm64 implements in
 * assembly (osfmk/arm64/bcopy.s, bzero.s). With bulk memory the builtins
 * become memory.copy / memory.fill.
 *
 * Defined under their plain C names on purpose: <machine/string.h> declares
 * bzero_impl with an odd (void *, const void *, size_t) prototype, and on
 * wasm every caller of one symbol must agree on its signature.
 */
#include <stddef.h>

void *
memcpy(void *dst, const void *src, size_t n)
{
	__builtin_memcpy(dst, src, n);
	return dst;
}

void *
memmove(void *dst, const void *src, size_t n)
{
	__builtin_memmove(dst, src, n);
	return dst;
}

void
bcopy(const void *src, void *dst, size_t n)
{
	__builtin_memmove(dst, src, n);
}

void
ovbcopy(const void *src, void *dst, size_t n)
{
	__builtin_memmove(dst, src, n);
}

void *
memset(void *dst, int c, size_t n)
{
	__builtin_memset(dst, c, n);
	return dst;
}

void
bzero(void *dst, size_t n)
{
	__builtin_memset(dst, 0, n);
}

void *
secure_memset(void *dst, int c, size_t n)
{
	volatile unsigned char *p = dst;
	while (n--) {
		*p++ = (unsigned char)c;
	}
	return dst;
}
