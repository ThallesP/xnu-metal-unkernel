/* SPDX-License-Identifier: MIT
 * Argument buffers' layouts for MTLArgumentEncoder: from the host's reply (M2W_FUNCTION_ARGUMENTS) or from MTLArgumentDescriptors.
 * Plain C: tests/gpu/arguments.test.mjs builds it natively and compares it with a real Metal device's encoders. */
#ifndef M2W_ARGS_H
#define M2W_ARGS_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { M2W_ARG_OTHER, M2W_ARG_BUFFER, M2W_ARG_TEXTURE, M2W_ARG_SAMPLER, M2W_ARG_CONSTANT };
struct m2w_arg { uint32_t id, count, kind, offset, stride, table; };
struct m2w_args_table { uint32_t index, size, align, n; const struct m2w_arg *m; };
struct m2w_args { uint32_t refs, ntables; struct m2w_args_table t[]; /* then their members */ };

/* the host's words (layoutWords in host/gpu.mjs); NULL if they are not what they say */
static struct m2w_args *m2w_args_parse(const uint32_t *w, size_t words) {
	if (!words || w[0] > 4096) return NULL;
	uint32_t nt = w[0]; size_t at = 1, members = 0;
	for (uint32_t i = 0; i < nt; i++) {
		if (at + 4 > words) return NULL;
		uint32_t n = w[at + 3];
		if (n > (words - at - 4) / 6) return NULL;
		members += n; at += 4 + 6 * (size_t)n;
	}
	struct m2w_args *a = calloc(1, sizeof *a + nt * sizeof a->t[0] + members * sizeof(struct m2w_arg));
	if (!a) return NULL;
	struct m2w_arg *m = (struct m2w_arg *)&a->t[nt];
	a->refs = 1; a->ntables = nt; at = 1;
	for (uint32_t i = 0; i < nt; i++) {
		a->t[i] = (struct m2w_args_table){ w[at], w[at + 1], w[at + 2] ? w[at + 2] : 1, w[at + 3], m };
		at += 4;
		memcpy(m, w + at, a->t[i].n * sizeof *m); m += a->t[i].n; at += 6 * (size_t)a->t[i].n;
	}
	return a;
}
/* where argument `id` of a table is (bytes from its start), and what */
static const struct m2w_arg *m2w_args_find(const struct m2w_args *a, uint32_t table, uint32_t id, uint64_t *offset) {
	if (table >= a->ntables) return NULL;
	for (uint32_t i = 0; i < a->t[table].n; i++) {
		const struct m2w_arg *m = &a->t[table].m[i];
		if (id < m->id || id - m->id >= m->count) continue;
		*offset = m->offset + (uint64_t)(id - m->id) * m->stride;
		return m;
	}
	return NULL;
}
/* an MTLDataType's size and alignment in memory, 0 for what has none */
static uint32_t m2w_data_type(uint64_t t, uint32_t *align) {
	static const struct { uint8_t from, to, scalar; } vectors[] = { {3, 6, 4}, {16, 19, 2}, {29, 32, 4}, {33, 36, 4}, {37, 40, 2}, {41, 44, 2},
		{45, 48, 1}, {49, 52, 1}, {53, 56, 1}, {81, 84, 8}, {85, 88, 8}, {121, 124, 2} };
	for (size_t i = 0; i < sizeof vectors / sizeof vectors[0]; i++)
		if (t >= vectors[i].from && t <= vectors[i].to) {
			uint32_t n = (uint32_t)t - vectors[i].from + 1; if (n == 3) n = 4;
			*align = n * vectors[i].scalar; return *align;
		}
	if ((t >= 7 && t <= 15) || (t >= 20 && t <= 28)) {   /* float and half matrices: columns 2..4, rows 2..4 */
		uint32_t s = t < 16 ? 4 : 2, k = (uint32_t)t - (t < 16 ? 7 : 20), col = k / 3 + 2, row = k % 3 + 2;
		*align = s * (row == 3 ? 4 : row); return *align * col;
	}
	if ((t >= 58 && t <= 60) || (t >= 78 && t <= 80) || (t >= 115 && t <= 118)) { *align = 8; return 8; }
	*align = 1; return 0;
}
struct m2w_arg_desc { uint64_t type, index, length, block_align; };
/* MTLArgumentDescriptors, in the order given, each at its type's alignment (constantBlockAlignment moves nothing on a Mac's Metal) */
static struct m2w_args *m2w_args_describe(const struct m2w_arg_desc *d, uint32_t n) {
	struct m2w_args *a = calloc(1, sizeof *a + sizeof a->t[0] + n * sizeof(struct m2w_arg));
	if (!a) return NULL;
	struct m2w_arg *m = (struct m2w_arg *)&a->t[1];
	uint64_t at = 0, most = 1;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t al, size = m2w_data_type(d[i].type, &al), count = d[i].length > 1 ? (uint32_t)d[i].length : 1;
		if (!size) { free(a); return NULL; }
		at = (at + al - 1) / al * al; if (al > most) most = al;
		m[i] = (struct m2w_arg){ (uint32_t)d[i].index, count, d[i].type == 58 ? M2W_ARG_TEXTURE : d[i].type == 59 ? M2W_ARG_SAMPLER : d[i].type == 60 ? M2W_ARG_BUFFER
			: (d[i].type >= 78 && d[i].type <= 80) || (d[i].type >= 115 && d[i].type <= 118) ? M2W_ARG_OTHER : M2W_ARG_CONSTANT, (uint32_t)at, size, 0 };
		at += (uint64_t)size * count;
	}
	a->refs = 1; a->ntables = 1;
	a->t[0] = (struct m2w_args_table){ 0, (uint32_t)((at + most - 1) / most * most), (uint32_t)most, n, m };
	return a;
}
#endif
