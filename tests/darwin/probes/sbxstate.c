/*
 * What the Sandbox policy says about a process that has (or has not) been given a profile: before, after applying
 * one (compiled text, a built-in name, with a container), across fork, exec and posix_spawn, and for a process
 * started with xpcproxy's spawn attributes. Each case is a process of its own. The same program on a Mac (the
 * reference) and in the guest; prints results and errno, paths as given.
 *   cc -arch arm64e -o sbxstate sbxstate.c        (no headers for these: declared here, from the disassembly)
 */
#include <errno.h>
#include <mach/mach.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
extern int __sandbox_ms(const char *, int, void *);
extern int sandbox_init_with_parameters(const char *, uint64_t, const char *const[], char **);
extern int sandbox_check(pid_t, const char *, int, ...);
extern int sandbox_check_by_audit_token(audit_token_t, const char *, int, ...);
extern int sandbox_check_by_reference(int64_t, const char *, int, ...);
extern int64_t sandbox_reference_retain_by_audit_token(audit_token_t);
extern int sandbox_reference_release(int64_t);
extern int sandbox_proc_getprofilename(audit_token_t, char *, size_t *);
extern int sandbox_proc_getcontainer(audit_token_t, char *, size_t *);
extern int sandbox_container_path_for_pid(pid_t, char *, size_t);
extern bool sandbox_builtin_query(const char *);
extern int posix_spawnattr_setmacpolicyinfo_np(const posix_spawnattr_t *, const char *, void *, size_t);
struct spawnattrs { uint32_t zero, size, namelen, containerlen; char name[0x40], container[0x400]; };   /* 0x450 bytes */
_Static_assert(sizeof(struct spawnattrs) == 0x450, "");

static char *self;
static audit_token_t token(void) { audit_token_t t; mach_msg_type_number_t n = TASK_AUDIT_TOKEN_COUNT; task_info(mach_task_self(), TASK_AUDIT_TOKEN, (task_info_t)&t, &n); return t; }
static void show(const char *w) {
	audit_token_t me = token(); char b[1200]; size_t z = sizeof b; int e;
	errno = 0; int c = sandbox_check(getpid(), NULL, 0); errno = 0; int ct = sandbox_check_by_audit_token(me, NULL, 0);
	memset(b, 'Z', sizeof b); b[sizeof b - 1] = 0; errno = 0; int r = sandbox_proc_getprofilename(me, b, &z); e = r ? errno : 0;
	printf("%s: check %d token %d | name %d errno %d '%s' size %zu", w, c, ct, r, e, b[0] == 'Z' ? "-" : b, z);
	memset(b, 'Z', sizeof b); b[sizeof b - 1] = 0; errno = 0; r = sandbox_container_path_for_pid(getpid(), b, sizeof b - 1); e = r ? errno : 0;
	printf(" | container %d errno %d '%s'", r, e, b[0] == 'Z' ? "-" : b);
	memset(b, 'Z', sizeof b); b[sizeof b - 1] = 0; z = sizeof b; errno = 0; r = sandbox_proc_getcontainer(me, b, &z); e = r ? errno : 0;
	printf(" | getcontainer %d errno %d '%s'\n", r, e, b[0] == 'Z' ? "-" : b);
	fflush(stdout);
}
static int run(const char *child, posix_spawnattr_t *at) {   /* posix_spawn(self child ...) */
	pid_t p; char *av[] = { self, (char *)child, 0 }; int r = posix_spawn(&p, self, 0, at, av, environ), st = 0;
	if (r) { printf("  spawn %s -> %d (%s)\n", child, r, strerror(r)); return r; }
	waitpid(p, &st, 0); if (WIFSIGNALED(st)) printf("  child ended by signal %d\n", WTERMSIG(st)); return 0;
}
static const char *const none[] = { 0 };
static const char kProfile[] = "(version 1)(allow default)";
#define CASE(name) if (fflush(stdout), fork() == 0) { printf("[" name "]\n");
#define END fflush(stdout); _exit(0); } else wait(NULL)
static int spawnattr(const char *name, const char *container, size_t len) {
	posix_spawnattr_t at; posix_spawnattr_init(&at);
	struct spawnattrs s = { 0, 0x450 };
	if (name) { s.namelen = (uint32_t)strlen(name); snprintf(s.name, sizeof s.name, "%s", name); }
	if (container) { s.containerlen = (uint32_t)strlen(container); snprintf(s.container, sizeof s.container, "%s", container); }
	int r = posix_spawnattr_setmacpolicyinfo_np(&at, "Sandbox", &s, len); if (r) printf("  setmacpolicyinfo -> %d\n", r);
	return run("show", &at);
}
/* call 0 with a compiled profile and a container; struct sandbox_profile { char *builtin; void *data; size_t size } */
extern void *dlopen(const char *, int); extern void *dlsym(void *, const char *);
static int apply(const char *container, int call) {
	void *h = dlopen("/usr/lib/libsandbox.1.dylib", 2); char *err = 0;
	struct pr { char *builtin; void *data; size_t size; } *(*comp)(const char *, void *, char **) = dlsym(h, "sandbox_compile_string"), *p;
	p = comp(kProfile, NULL, &err); if (!p) { printf("  compile: %s\n", err); return -1; }
	uint64_t a[4] = { (uint64_t)p->data, p->size, (uint64_t)container, container ? strlen(container) + 1 : 0 };
	errno = 0; int r = __sandbox_ms("Sandbox", call, a); printf("  apply -> %d errno %d\n", r, r ? errno : 0); return r;
}
int main(int argc, char **argv) {
	char path[1024]; uint32_t n = sizeof path; extern int _NSGetExecutablePath(char *, uint32_t *); _NSGetExecutablePath(path, &n); self = path;
	if (argc > 1) { if (!strcmp(argv[1], "show")) show("  spawned"); else if (!strcmp(argv[1], "exec")) show("  exec'd"); return 0; }
	setbuf(stdout, NULL);
	CASE("nothing applied") show("self"); END;
	CASE("compiled text") char *e = 0; int r = sandbox_init_with_parameters(kProfile, 0, none, &e); printf("  init -> %d %s\n", r, e ? e : ""); show("self");
		if (fork() == 0) { show("  forked"); execl(self, self, "exec", (char *)0); _exit(1); } wait(NULL); run("show", NULL);
		r = sandbox_init_with_parameters(kProfile, 0, none, &e); printf("  init again -> %d\n", r); show("self");
		audit_token_t me = token(); int64_t ref = sandbox_reference_retain_by_audit_token(me); printf("  by reference %d\n", sandbox_check_by_reference(ref, NULL, 0)); sandbox_reference_release(ref);
		printf("  file-write-data %d, file-read-data %d, unknown op %d errno %d\n", sandbox_check(getpid(), "file-write-data", 1, "/private/etc/hosts"), sandbox_check(getpid(), "file-read-data", 1, "/private/etc/hosts"), (errno = 0, sandbox_check(getpid(), "no-such-op", 0)), errno); END;
	CASE("built-in names") const char *nm[] = { "no-network", "pure-computation", "no-internet", "com.apple.cloudd", "no-such-profile-xyz" };
		for (unsigned i = 0; i < sizeof nm / sizeof *nm; i++) { printf("  %s: query %d\n", nm[i], sandbox_builtin_query(nm[i])); if (fork() == 0) { char *e = 0; errno = 0; int r = sandbox_init_with_parameters(nm[i], 2, none, &e); printf("  named builtin %s -> %d errno %d %s\n", nm[i], r, r ? errno : 0, e ? e : ""); show("  self"); _exit(0); } wait(NULL); } END;
	CASE("container with call 0") apply("/private/tmp/sbx-container", 0); show("self"); run("show", NULL); END;
	CASE("no container with call 0") apply(NULL, 0); show("self"); END;
	CASE("checked from outside") pid_t p = fork(); if (p == 0) { char *e = 0; sandbox_init_with_parameters(kProfile, 0, none, &e); usleep(900000); _exit(0); } usleep(400000);
		printf("  sandboxed child, seen by its parent: %d\n", sandbox_check(p, NULL, 0)); printf("  itself %d, pid 1 %d\n", sandbox_check(getpid(), NULL, 0), sandbox_check(1, NULL, 0)); waitpid(p, NULL, 0);
		errno = 0; printf("  after it exited: %d errno %d\n", sandbox_check(p, NULL, 0), errno); END;
	CASE("bad calls") char g[64]; memset(g, 7, sizeof g); uint64_t a[4] = { (uint64_t)g, sizeof g, 0, 0 }; errno = 0;
		int r = __sandbox_ms("Sandbox", 0, a); printf("  apply garbage -> %d errno %d\n", r, r ? errno : 0); errno = 0; r = __sandbox_ms("Sandbox", 0, NULL); printf("  apply NULL -> %d errno %d\n", r, r ? errno : 0);
		a[0] = 16; errno = 0; r = __sandbox_ms("Sandbox", 0, a); printf("  apply bad pointer -> %d errno %d\n", r, r ? errno : 0); a[1] = 0; a[0] = (uint64_t)g; errno = 0; r = __sandbox_ms("Sandbox", 0, a); printf("  apply length 0 -> %d errno %d\n", r, r ? errno : 0); show("self"); END;
	CASE("spawn attributes, no-network") spawnattr("no-network", NULL, 0x450); END;
	CASE("spawn attributes, no-network and a container") spawnattr("no-network", "/private/tmp/sbx-container", 0x450); END;
	CASE("spawn attributes, container only") spawnattr(NULL, "/private/tmp/sbx-container", 0x450); END;
	CASE("spawn attributes, empty") spawnattr(NULL, NULL, 0x450); END;
	CASE("spawn attributes, unknown name") spawnattr("no-such-profile-xyz", NULL, 0x450); END;
	CASE("spawn attributes, short") spawnattr("no-network", NULL, 0x40); END;
	CASE("spawn attributes from a sandboxed process") char *e = 0; sandbox_init_with_parameters(kProfile, 0, none, &e); spawnattr("no-network", NULL, 0x450); END;
	printf("sbxstate: done\n");
	return 0;
}
