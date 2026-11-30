/* sbxinit: sandbox_init(3) as libxpc calls it for a service's profile, each in a child: which profiles can be entered?
 * Also the kernel's answer to "is this profile built in" (call 22), and how long a name may be. Same program on a Mac and here.
 *   sbxinit [-a] [FILE.sb ...]     -a: every profile of /System/Library/Sandbox/Profiles, by name
 * build: cc -arch arm64e -w -o sbxinit sbxinit.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/time.h>
extern int __sandbox_ms(const char *, int, void *);
extern int sandbox_init(const char *, unsigned long long, char **);
extern int sandbox_check(int, const char *, int, ...);
static void enter(const char *what, const char *profile)
{
	int p[2]; pipe(p); fflush(stdout);
	struct timeval t0, t1; gettimeofday(&t0, 0);
	pid_t c = fork();
	if (!c) { char *e = NULL; errno = 0; int r = sandbox_init(profile, 1, &e); char b[200]; int n = snprintf(b, sizeof b, "%d sandboxed %d %.90s", r, sandbox_check(getpid(), NULL, 0), r ? (e ? e : "?") : ""); write(p[1], b, n); _exit(0); }
	close(p[1]); char b[256] = ""; int n = read(p[0], b, 255); if (n >= 0) b[n] = 0; close(p[0]); int st; waitpid(c, &st, 0); gettimeofday(&t1, 0);
	for (char *q = b; *q; q++) if (*q == '\n') *q = ' ';
	printf("init %s: %s%s\n", what, b, st ? " (child died)" : "");
	fprintf(stderr, "ms %ld %s\n", (t1.tv_sec - t0.tv_sec) * 1000L + (t1.tv_usec - t0.tv_usec) / 1000, what);
}
int main(int argc, char **argv)
{
	static const char *q[] = { "pure-computation", "no-network", "no-internet", "no-write", "no-write-except-temporary", "com.apple.sandboxd", "application", "container", "quicklookd", "com.apple.notifyd", "system", "", 0 };
	for (int i = 0; q[i]; i++) { const char *a = q[i]; errno = 0; int r = __sandbox_ms("Sandbox", 22, &a); printf("query '%s': %d errno %d\n", q[i], r, r ? errno : 0); }
	static const int len[] = { 100, 128, 255, 1024 }; static char s[1100];
	for (int i = 0; i < 4; i++) { memset(s, 0, sizeof s); memset(s, 'x', len[i]); const char *a = s; errno = 0; int r = __sandbox_ms("Sandbox", 22, &a); printf("query length %d: %d errno %d\n", len[i], r, r ? errno : 0); }
	static const int alen[] = { 63, 64, 119, 254, 255, 1023, 1024 };   /* call 1: unknown names, each in a child */
	for (int i = 0; i < 7; i++) { fflush(stdout); pid_t c = fork(); if (!c) { memset(s, 0, sizeof s); memset(s, 'x', alen[i]); unsigned long a[3] = { (unsigned long)s, 0, 0 }; errno = 0; int r = __sandbox_ms("Sandbox", 1, a); printf("apply name length %d: %d errno %d\n", alen[i], r, r ? errno : 0); fflush(stdout); _exit(0); } waitpid(c, 0, 0); }
	int all = argc > 1 && !strcmp(argv[1], "-a");
	for (int i = 1 + all; i < argc; i++) { const char *b = strrchr(argv[i], '/'); enter(b ? b + 1 : argv[i], argv[i]); }
	if (all) {
		struct dirent **l; int n = scandir("/System/Library/Sandbox/Profiles", &l, NULL, alphasort);
		for (int i = 0; i < n; i++) { char *d = strstr(l[i]->d_name, ".sb"); if (!d || d[3]) continue; *d = 0; enter(l[i]->d_name, l[i]->d_name); }
	}
	printf("sbxinit: done\n");
	return 0;
}
