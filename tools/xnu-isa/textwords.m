/*
 * Dump the distinct 32-bit words of __TEXT,__text of the loaded images whose
 * path matches one of the arguments (substring), with occurrence counts and an
 * example "image+offset": the corpus for kwemu's coverage (tools/xnu-isa/coverage.sh).
 * Loads the GUI-path frameworks itself (dlopen of each argument that is a path).
 *   textwords [-l path...] substr... > words.txt   ("<hex> <count> <image>+0x<off>")
 */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct { uint32_t w; uint32_t n; const char *img; uint32_t off; } ent;
static ent *tab; static size_t cap = 1 << 24, used;

static void add(uint32_t w, const char *img, uint32_t off) {
	size_t h = (w * 2654435761u) & (cap - 1);
	while (tab[h].n && tab[h].w != w) h = (h + 1) & (cap - 1);
	if (!tab[h].n) { tab[h].w = w; tab[h].img = img; tab[h].off = off; used++; }
	tab[h].n++;
}

int main(int argc, char **argv) {
	tab = calloc(cap, sizeof(ent));
	int i = 1;
	for (; i < argc && !strcmp(argv[i], "-l"); i += 2) {
		if (!dlopen(argv[i + 1], RTLD_LAZY)) fprintf(stderr, "dlopen %s: %s\n", argv[i + 1], dlerror());
	}
	uint64_t total = 0;
	for (uint32_t k = 0; k < _dyld_image_count(); k++) {
		const char *name = _dyld_get_image_name(k);
		int want = 0;
		for (int j = i; j < argc; j++) if (strstr(name, argv[j])) want = 1;
		if (!want) continue;
		unsigned long sz = 0;
		const uint32_t *p = (const uint32_t *)getsectiondata((const struct mach_header_64 *)_dyld_get_image_header(k), "__TEXT", "__text", &sz);
		if (!p) continue;
		const char *base = strrchr(name, '/'); base = base ? base + 1 : name;
		for (unsigned long o = 0; o < sz / 4; o++) add(p[o], base, (uint32_t)(o * 4));
		total += sz / 4;
		fprintf(stderr, "%s: %lu words\n", base, sz / 4);
	}
	for (size_t h = 0; h < cap; h++) if (tab[h].n) printf("%08x %u %s+0x%x\n", tab[h].w, tab[h].n, tab[h].img, tab[h].off);
	fprintf(stderr, "%llu words, %zu distinct\n", (unsigned long long)total, used);
	return 0;
}
