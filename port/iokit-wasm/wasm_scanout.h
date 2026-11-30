/*
 * A surface's pixels as the scanout's (BGRA, 8 bits): the display's copy path
 * (XNUWasmDisplay.cpp present). No kernel headers: tests/gpu/scanout-format.test.mjs
 * compiles it on the host. Formats are IOSurface's FourCCs.
 */
#pragma once
#include <stdint.h>

#define SCANOUT_BGRA 0x42475241u   /* 'BGRA': 8 bits each */
#define SCANOUT_RGhA 0x52476841u   /* 'RGhA': 16-bit floats R, G, B, A */

static inline uint32_t
scanout_bytes_per_pixel(uint32_t fmt)
{
	return fmt == SCANOUT_RGhA ? 8 : 4;
}

static inline int
scanout_format_known(uint32_t fmt)
{
	return fmt == SCANOUT_BGRA || fmt == SCANOUT_RGhA;
}

/* a half float as a byte: below 0 and NaN are 0, 1.0 and above (extended range) 255, else rounded */
static inline uint8_t
scanout_half_to_byte(uint16_t h)
{
	uint32_t e = (h >> 10) & 31, m = h & 1023;
	if ((h & 0x8000) || (e == 31 && m)) {
		return 0;
	}
	if (e >= 15) {
		return 255;
	}
	if (e < 6) {                 /* below 2^-9: under half a step (1/510) */
		return 0;
	}
	return (uint8_t)((((1024 + m) * 255) + (1u << (24 - e))) >> (25 - e));
}

/*
 * One row of n pixels. The values of a float surface are taken as display
 * values (already encoded as the 8-bit ones are): its colour space is not looked at.
 */
static inline void
scanout_row(uint8_t *dst, const uint8_t *src, uint32_t n, uint32_t fmt)
{
	if (fmt == SCANOUT_RGhA) {
		for (uint32_t i = 0; i < n; i++, dst += 4, src += 8) {
			dst[0] = scanout_half_to_byte((uint16_t)(src[4] | src[5] << 8));
			dst[1] = scanout_half_to_byte((uint16_t)(src[2] | src[3] << 8));
			dst[2] = scanout_half_to_byte((uint16_t)(src[0] | src[1] << 8));
			dst[3] = 0xff;
		}
		return;
	}
	for (uint32_t i = 0; i < n * 4; i++) {
		dst[i] = src[i];
	}
}
