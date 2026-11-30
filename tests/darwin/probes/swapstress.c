/* swapstress run DIR | check DIR: pairs of files and directories swapped with renamex_np(RENAME_SWAP), for killing the machine
 * in the middle; check: every name is there, every pair holds its two contents, no entry is missing or extra.
 * build: cc -arch arm64e -w -o swapstress swapstress.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#define N 60
static char base[900];
static char *nm(int side, int k, int i) { static char b[8][1000]; static int n; n = (n + 1) & 7; snprintf(b[n], 1000, "%s/%s/%s%d", base, side ? "right" : "left", k ? "dir" : "file", i); return b[n]; }
static int what(const char *p, int k) { char q[1100]; snprintf(q, 1100, "%s%s", p, k ? "/id" : ""); char b[32] = ""; int fd = open(q, O_RDONLY); if (fd < 0) return -1; read(fd, b, 31); close(fd); return atoi(b); }
int main(int c, char **v)
{
	if (c < 3) return 2; snprintf(base, sizeof base, "%s", v[2]); setbuf(stdout, NULL);
	if (!strcmp(v[1], "run")) {
		char d[1000]; mkdir(base, 0755); snprintf(d, 1000, "%s/left", base); mkdir(d, 0755); snprintf(d, 1000, "%s/right", base); mkdir(d, 0755);
		for (int s = 0; s < 2; s++) for (int k = 0; k < 2; k++) for (int i = 0; i < N; i++) { char q[1100]; if (k) mkdir(nm(s, k, i), 0755); snprintf(q, 1100, "%s%s", nm(s, k, i), k ? "/id" : ""); int fd = open(q, O_CREAT | O_RDWR, 0644); char b[32]; int n = snprintf(b, 32, "%d", s * 1000 + k * 100 + i); write(fd, b, n); fsync(fd); close(fd); }
		sync(); printf("SW made\n"); unsigned r = 1; for (unsigned long j = 1;; j++) { r = r * 1103515245u + 12345; int k = (r >> 16) & 1, i = (r >> 17) % N; if (renamex_np(nm(0, k, i), nm(1, k, i), RENAME_SWAP)) { printf("SW swap failed errno %d\n", errno); return 1; } if (j % 500 == 0) { printf("SW swaps %lu\n", j); if (j % 1500 == 0) { int fd = open(base, O_RDONLY); fcntl(fd, F_FULLFSYNC); close(fd); } } }
	}
	int bad = 0, swapped = 0;
	for (int k = 0; k < 2; k++) for (int i = 0; i < N; i++) { int a = what(nm(0, k, i), k), b = what(nm(1, k, i), k), x = k * 100 + i, y = 1000 + x; if (a == x && b == y) ; else if (a == y && b == x) swapped++; else { bad++; if (bad < 6) printf("SW bad pair %d %d: %d %d\n", k, i, a, b); } }
	for (int s = 0; s < 2; s++) { char d[1000]; snprintf(d, 1000, "%s/%s", base, s ? "right" : "left"); DIR *q = opendir(d); int n = 0; struct dirent *e; while (q && (e = readdir(q))) n++; if (n != 2 * N + 2) { bad++; printf("SW %s has %d entries, want %d\n", d, n, 2 * N + 2); } struct stat st; stat(d, &st); printf("SW %s links %d\n", s ? "right" : "left", st.st_nlink); }
	printf("SW check: %d pairs swapped, %d bad\n", swapped, bad); return bad != 0;
}
