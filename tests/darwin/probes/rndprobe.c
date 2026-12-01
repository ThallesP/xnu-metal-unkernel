/*
 * Is the kernel's random source any good: N 16-byte reads of getentropy (the kernel's generator), and of arc4random_buf and uuid_generate (seeded by it),
 * how many are distinct, and the distance at which a byte sequence repeats. A Mac: all distinct.   rndprobe [N]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>
#include <uuid/uuid.h>
static int cmp(const void *a, const void *b) { return memcmp(a, b, 16); }
static void count(const char *w, unsigned char *b, int n) { unsigned char *s = malloc((size_t)n * 16); memcpy(s, b, (size_t)n * 16); qsort(s, (size_t)n, 16, cmp); int d = 1; for (int i = 1; i < n; i++) d += memcmp(s + 16 * i, s + 16 * (i - 1), 16) != 0; printf("RN %-22s %d values, %d distinct\n", w, n, d); free(s); }
int main(int c, char **v) {
	int n = c > 1 ? atoi(v[1]) : 4000; unsigned char *b = malloc((size_t)n * 16);
	for (int i = 0; i < n; i++) if (getentropy(b + 16 * i, 16)) { perror("getentropy"); return 1; } count("getentropy", b, n);
	for (int i = 0; i < n; i++) arc4random_buf(b + 16 * i, 16); count("arc4random_buf", b, n);
	for (int i = 0; i < n; i++) uuid_generate_random(b + 16 * i); count("uuid_generate_random", b, n);
	unsigned char *s = malloc(200000); for (int i = 0; i < 200000; i += 256) if (getentropy(s + i, 256 - (i + 256 > 200000 ? i + 256 - 200000 : 0))) break;
	for (int per = 1; per < 5000; per++) { int k = 0; while (k < 64 && s[150000 + k] == s[150000 + k + per]) k++; if (k == 64) { printf("RN getentropy stream repeats with a period of %d bytes (of 200,000 read)\n", per); return 0; } }
	printf("RN getentropy stream: no period below 5000 bytes\n"); return 0;
}
