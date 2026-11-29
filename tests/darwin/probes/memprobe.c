/* Memory pressure integrity (tests/macos case memory-pressure): every page must
 * come back as written after the compressor (and swap) had it.
 *   memprobe [-s] [-f FILE_MIB] MIB|ram [PASSES]
 * MIB of anonymous memory (ram: hw.memsize), each 8-byte word = f(index), half
 * of each page zero (compressible); read back PASSES times. -s: enable swap
 * first (what launchd's enable-swap boot task does; /System/Volumes/VM must
 * exist). -f: also a MAP_SHARED file of FILE_MIB in /tmp, written before the
 * pressure (its dirty pages go out through the vnode pager), read back with
 * read(2) after munmap. Prints "memprobe: ok" or "memprobe: BAD ...".
 * cc -arch arm64e -O1 -o work/bin/memprobe tests/darwin/probes/memprobe.c */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <mach/mach.h>
extern int macx_triggers(int hi_water, int low_water, int flags, mach_port_t alert_port);
#define SWAP_COMPACT_ENABLE 0x20   /* osfmk/default_pager/default_pager_types.h */
#define PAGE_WORDS 2048             /* 16 KiB pages */
static double now(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec + tv.tv_usec / 1e6; }
static uint64_t val(uint64_t i, uint64_t salt) { uint64_t x = i * 0x9e3779b97f4a7c15ull + salt; x ^= x >> 29; return x | 1; }
static uint64_t want(uint64_t i, uint64_t salt) { return (i & (PAGE_WORDS - 1)) < PAGE_WORDS / 2 ? val(i, salt) : 0; }
static size_t bad_total;
static void check(const char *what, const uint64_t *p, size_t n, uint64_t salt) {
	size_t bad = 0, badpages = 0, last = (size_t)-1;
	for (size_t i = 0; i < n; i++) {
		if (p[i] == want(i, salt)) continue;
		bad++;
		if (i / PAGE_WORDS != last) {
			if (badpages < 8) printf("memprobe: %s: bad page %zu word %zu: %llx want %llx\n", what, i / PAGE_WORDS, i % PAGE_WORDS,
			    (unsigned long long)p[i], (unsigned long long)want(i, salt));
			badpages++; last = i / PAGE_WORDS;
		}
	}
	printf("memprobe: %s: %zu bad words in %zu of %zu pages\n", what, bad, badpages, n / PAGE_WORDS); fflush(stdout);
	bad_total += bad;
}
int main(int argc, char **argv) {
	int swap = 0; size_t file_mib = 0, opt;
	while ((opt = getopt(argc, argv, "sf:")) != (size_t)-1) {
		if (opt == 's') swap = 1;
		else if (opt == 'f') file_mib = strtoul(optarg, 0, 0);
		else return 2;
	}
	argc -= optind; argv += optind;
	uint64_t memsize = 0; size_t len = sizeof(memsize);
	sysctlbyname("hw.memsize", &memsize, &len, NULL, 0);
	size_t mib = argc > 0 && strcmp(argv[0], "ram") ? strtoul(argv[0], 0, 0) : (size_t)(memsize >> 20);
	size_t passes = argc > 1 ? strtoul(argv[1], 0, 0) : 2;
	if (swap) printf("memprobe: swap on: %d\n", macx_triggers(0, 0, SWAP_COMPACT_ENABLE, MACH_PORT_NULL));
	double t0 = now();
	uint64_t *f = NULL; size_t fn = file_mib << 17; int fd = -1;
	const char *path = "/tmp/memprobe.dat";
	if (fn) {
		fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
		if (fd < 0 || ftruncate(fd, fn * 8)) { perror("memprobe: file"); return 1; }
		f = mmap(0, fn * 8, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (f == MAP_FAILED) { perror("memprobe: mmap file"); return 1; }
		for (size_t i = 0; i < fn; i++) f[i] = want(i, 7);
	}
	size_t n = mib << 17;   /* words */
	uint64_t *p = mmap(0, n * 8, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
	if (p == MAP_FAILED) { perror("memprobe: mmap"); return 1; }
	for (size_t i = 0; i < n; i++) p[i] = want(i, 0);
	printf("memprobe: wrote %zu MiB (RAM %llu MiB)%s in %.1f s\n", mib, (unsigned long long)(memsize >> 20), fn ? " + file" : "", now() - t0); fflush(stdout);
	for (size_t pass = 0; pass < passes; pass++) {
		char what[32]; snprintf(what, sizeof(what), "anon pass %zu", pass);
		check(what, p, n, 0);
	}
	if (fn) {
		check("file mapping", f, fn, 7);
		munmap(f, fn * 8);
		uint64_t *b = malloc(fn * 8);
		if (pread(fd, b, fn * 8, 0) != (ssize_t)(fn * 8)) { perror("memprobe: read"); return 1; }
		check("file read(2)", b, fn, 7);
		free(b); close(fd); unlink(path);
	}
	munmap(p, n * 8);
	printf("memprobe: %s (%zu bad words) in %.1f s\n", bad_total ? "BAD" : "ok", bad_total, now() - t0);
	return bad_total != 0;
}
