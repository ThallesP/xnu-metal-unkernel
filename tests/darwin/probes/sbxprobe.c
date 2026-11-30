/*
 * libsystem_sandbox's calls that hand something back (extension tokens and handles, container paths, profile
 * names, references), from an unsandboxed process: the same program on a Mac (the reference) and in the guest.
 * Prints shapes, results and errno, never token bytes: hex runs become hN (N digits), other text is kept.
 *   cc -arch arm64e -o sbxprobe sbxprobe.c        (no headers for these: declared here, from the disassembly)
 */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern char *sandbox_extension_issue_file(const char *cls, const char *path, uint32_t flags);
extern char *sandbox_extension_issue_mach(const char *cls, const char *name, uint32_t flags);
extern char *sandbox_extension_issue_generic(const char *cls, uint32_t flags);
extern char *sandbox_extension_issue_iokit_registry_entry_class(const char *cls, const char *entry, uint32_t flags);
extern char *sandbox_extension_issue_file_to_process(const char *cls, const char *path, uint32_t flags, audit_token_t t);
extern char *sandbox_extension_issue_mach_to_process(const char *cls, const char *name, uint32_t flags, audit_token_t t);
extern char *sandbox_extension_issue_generic_to_process(const char *cls, uint32_t flags, audit_token_t t);
extern char *sandbox_extension_issue_file_to_process_by_pid(const char *cls, const char *path, uint32_t flags, pid_t p);
extern int64_t sandbox_extension_consume(const char *token);
extern int sandbox_extension_release(int64_t handle);
extern int sandbox_extension_release_file(int64_t handle, const char *path);
extern int sandbox_extension_release_and_detect_last_reference(int64_t handle, bool *last);
extern int sandbox_container_path_for_pid(pid_t p, char *buf, size_t size);
extern int sandbox_container_path_for_audit_token(audit_token_t t, char *buf, size_t size);
extern int sandbox_proc_getprofilename(audit_token_t t, char *buf, size_t *size);
extern int sandbox_proc_getcontainer(audit_token_t t, char *buf, size_t *size);
extern bool sandbox_builtin_query(const char *name);
extern int64_t sandbox_reference_retain_by_audit_token(audit_token_t t);
extern int sandbox_reference_release(int64_t ref);
extern int sandbox_check(pid_t p, const char *op, int type, ...);
extern int sandbox_get_container_expected(bool *a, bool *b);
extern int sandbox_check_protected_app_container(int fd, bool *a, bool *b);
extern int __sandbox_ms(const char *policy, int call, void *arg);

static char out[0x4000];
/* call 5 itself: the flags and limits libsystem_sandbox does not let through or masks */
static void raw(const char *what, const char *cls, uint64_t kind, const char *data, uint64_t flags, uint64_t pid, uint64_t ver) {
	uint64_t q[7] = { (uint64_t)cls, kind, (uint64_t)data, flags, (uint64_t)out, pid, ver };
	memset(out, 0, sizeof(out)); errno = 0;
	int r = __sandbox_ms("Sandbox", 5, q), e = errno;
	char fl[24] = ""; if (r == 0) snprintf(fl, sizeof(fl), " flags %.8s", out + 68);
	const char *base = r == 0 && kind == 0 ? strrchr(out, '/') : NULL;
	printf("sbx: raw %-30s %d errno %d%s%s%s\n", what, r, r ? e : 0, fl, base ? " name " : "", base ? base : "");
}

static void shape(const char *what, const char *t) {
	int e = errno;
	if (!t) { printf("sbx: %-34s NULL errno %d\n", what, e); return; }
	printf("sbx: %-34s len %zu ", what, strlen(t));
	for (const char *p = t; *p;) {
		int n = 0; while (isxdigit((unsigned char)p[n]) && !isupper((unsigned char)p[n])) n++;
		int fld = (p == t || p[-1] == ';') && (p[n] == ';' || !p[n]);   /* only whole hex fields */
		if (n && fld) { int z = 1; for (int i = 0; i < n; i++) z &= p[i] == '0'; printf(z ? "z%d" : "h%d", n); p += n; }
		else { while (*p && *p != ';') putchar(*p++); }
		if (*p == ';') putchar(*p++);
	}
	printf("\n");
}
#define R(what, call) do { errno = 0; long long r_ = (long long)(call); printf("sbx: %-34s %lld errno %d\n", what, r_, r_ == -1 ? errno : 0); } while (0)
#define S(what, call) do { errno = 0; char *t_ = (call); shape(what, t_); free(t_); } while (0)

int main(void) {
	audit_token_t me; mach_msg_type_number_t n = TASK_AUDIT_TOKEN_COUNT;
	task_info(mach_task_self(), TASK_AUDIT_TOKEN, (task_info_t)&me, &n);
	const char *rd = "com.apple.app-sandbox.read", *rw = "com.apple.app-sandbox.read-write";
	setbuf(stdout, NULL);
	/* issue */
	S("issue_file /tmp", sandbox_extension_issue_file(rd, "/tmp", 0));
	S("issue_file /private/tmp", sandbox_extension_issue_file(rd, "/private/tmp", 0));
	S("issue_file /usr/bin/true rw", sandbox_extension_issue_file(rw, "/usr/bin/true", 0));
	S("issue_file missing", sandbox_extension_issue_file(rd, "/private/var/no/such/file", 0));
	S("issue_file flags 2", sandbox_extension_issue_file(rd, "/usr/bin/true", 2));
	S("issue_file flags 4", sandbox_extension_issue_file(rd, "/usr/bin/true", 4));
	S("issue_file flags 1 (invalid)", sandbox_extension_issue_file(rd, "/usr/bin/true", 1));
	S("issue_file empty class", sandbox_extension_issue_file("", "/usr/bin/true", 0));
	S("issue_file NULL class", sandbox_extension_issue_file(NULL, "/usr/bin/true", 0));
	S("issue_file NULL path", sandbox_extension_issue_file(rd, NULL, 0));
	chdir("/usr"); S("issue_file relative path", sandbox_extension_issue_file(rd, "bin", 0));
	char big[300]; memset(big, 'a', sizeof(big)); big[299] = 0;
	S("issue_generic long class", sandbox_extension_issue_generic(big, 0));
	S("issue_generic", sandbox_extension_issue_generic("com.apple.xnu-wasm.probe", 0));
	S("issue_mach", sandbox_extension_issue_mach("com.apple.security.exception.mach-lookup.global-name", "com.apple.example", 0));
	S("issue_iokit", sandbox_extension_issue_iokit_registry_entry_class("com.apple.iokit", "IOExample", 0));
	S("issue_file_to_process self", sandbox_extension_issue_file_to_process(rd, "/usr/bin/true", 0, me));
	S("issue_mach_to_process self", sandbox_extension_issue_mach_to_process("com.apple.x", "com.apple.example", 0, me));
	S("issue_generic_to_process self", sandbox_extension_issue_generic_to_process("com.apple.x", 0, me));
	S("issue_file_to_process_by_pid", sandbox_extension_issue_file_to_process_by_pid(rd, "/usr/bin/true", 0, getpid()));
	S("issue_..._by_pid none", sandbox_extension_issue_file_to_process_by_pid(rd, "/usr/bin/true", 0, 99999));
	/* consume, release */
	char *a = sandbox_extension_issue_file(rd, "/usr/bin/true", 0), *b = sandbox_extension_issue_generic("com.apple.xnu-wasm.probe", 0);
	int64_t ha = 0, hb = 0, ha2 = 0;
	if (a) { errno = 0; ha = sandbox_extension_consume(a); printf("sbx: consume file                       %s errno %d\n", ha > 0 ? "positive" : ha == 0 ? "zero" : "negative", ha < 0 ? errno : 0); }
	if (a) { ha2 = sandbox_extension_consume(a); printf("sbx: consume file again                 %s, %s\n", ha2 > 0 ? "positive" : ha2 == 0 ? "zero" : "negative", ha2 == ha ? "same handle" : "another handle"); }
	if (b) { errno = 0; hb = sandbox_extension_consume(b); printf("sbx: consume generic                    %s errno %d\n", hb > 0 ? "positive" : hb == 0 ? "zero" : "negative", hb < 0 ? errno : 0); }
	R("consume \"invalid\"", sandbox_extension_consume("invalid"));
	R("consume empty", sandbox_extension_consume(""));
	R("consume garbage", sandbox_extension_consume("garbage"));
	if (a) { char *c = strdup(a); c[0] = c[0] == '0' ? '1' : '0'; R("consume with a changed first digit", sandbox_extension_consume(c)); free(c); }
	if (a) { char *c = strdup(a); size_t l = strlen(c); c[l - 1] ^= 1; R("consume with a changed last byte", sandbox_extension_consume(c)); c[l - 1] = 0; R("consume one byte short", sandbox_extension_consume(c)); free(c); }
	R("release file", sandbox_extension_release(ha));
	R("release file again", sandbox_extension_release(ha));
	R("release generic", sandbox_extension_release(hb));
	R("release 0", sandbox_extension_release(0));
	R("release never issued", sandbox_extension_release(0x7fffffff));
	R("release -1", sandbox_extension_release(-1));
	if (a) { int64_t h = sandbox_extension_consume(a), h2 = sandbox_extension_consume(a); bool last = 7;
		errno = 0; int r = sandbox_extension_release_and_detect_last_reference(h, &last); printf("sbx: release_and_detect 1                %d last %d\n", r, (int)*(unsigned char *)&last);
		last = 7; r = sandbox_extension_release_and_detect_last_reference(h2, &last); printf("sbx: release_and_detect 2                %d last %d\n", r, (int)*(unsigned char *)&last);
		R("release_file bad handle", sandbox_extension_release_file(12345, "/usr/bin/true")); }
	/* what an unsandboxed process is told about itself and others */
	char buf[1100]; size_t sz;
#define B(what, call) do { memset(buf, 'Z', sizeof(buf)); buf[sizeof(buf) - 1] = 0; sz = sizeof(buf); errno = 0; int r_ = (call); printf("sbx: %-34s %d errno %d %s size %s\n", what, r_, r_ ? errno : 0, buf[0] == 'Z' ? "untouched" : buf[0] ? "text" : "empty", sz == sizeof(buf) ? "same" : "changed"); } while (0)
	B("container_path_for_pid self", sandbox_container_path_for_pid(getpid(), buf, sizeof(buf)));
	B("container_path_for_pid 1", sandbox_container_path_for_pid(1, buf, sizeof(buf)));
	B("container_path_for_pid none", sandbox_container_path_for_pid(99999, buf, sizeof(buf)));
	B("container_path_for_audit_token", sandbox_container_path_for_audit_token(me, buf, sizeof(buf)));
	B("proc_getprofilename", sandbox_proc_getprofilename(me, buf, &sz));
	B("proc_getcontainer", sandbox_proc_getcontainer(me, buf, &sz));
	R("sandbox_check self", sandbox_check(getpid(), NULL, 0));
	R("sandbox_check 1", sandbox_check(1, NULL, 0));
	R("sandbox_check none", sandbox_check(99999, NULL, 0));
	R("sandbox_check file-read", sandbox_check(getpid(), "file-read-data", 1, "/private/etc/hosts"));
	R("sandbox_check bad op", sandbox_check(getpid(), "no-such-operation", 0));
	R("builtin_query application", sandbox_builtin_query("application"));
	R("builtin_query no-such", sandbox_builtin_query("no-such-profile"));
	R("builtin_query notifyd", sandbox_builtin_query("com.apple.notifyd"));
	errno = 0; int64_t ref = sandbox_reference_retain_by_audit_token(me);
	printf("sbx: reference_retain                   %s errno %d\n", ref > 0 ? "positive" : ref == 0 ? "zero" : "negative", ref < 0 ? errno : 0);
	if (ref >= 0) R("reference_release", sandbox_reference_release(ref));
	R("reference_release never issued", sandbox_reference_release(0x7ffffff0));
	bool x = 0, y = 0; errno = 0; int r = sandbox_get_container_expected(&x, &y); printf("sbx: get_container_expected              %d errno %d %d %d\n", r, r ? errno : 0, x, y);
	int fd = open("/private/tmp", O_RDONLY); x = y = 0; errno = 0; memset(buf, 0xff, sizeof(buf)); r = sandbox_check_protected_app_container(fd, &x, &y);
	printf("sbx: check_protected_app_container /tmp  %d %d %d\n", r, x, y);
	R("ms no such call", __sandbox_ms("Sandbox", 9999, NULL));
	R("ms issue NULL arg", __sandbox_ms("Sandbox", 5, NULL));
	R("ms consume NULL arg", __sandbox_ms("Sandbox", 6, NULL));
	R("ms issue bad arg pointer", __sandbox_ms("Sandbox", 5, (void *)0x1234));
	uint64_t q[7] = { (uint64_t)rd, 0, (uint64_t) "/usr/bin/true", 0, 0x10, 0, 0 };
	R("ms issue bad out pointer", __sandbox_ms("Sandbox", 5, q));
	q[4] = (uint64_t)buf; q[1] = 77; R("ms issue unknown kind", __sandbox_ms("Sandbox", 5, q));
	mkdir("/private/tmp/sbxprobe.d", 0755); close(open("/private/tmp/sbxprobe.d/File", O_CREAT | O_RDWR, 0644)); symlink("File", "/private/tmp/sbxprobe.d/link");
	char nm[40]; const char *ln = "/private/tmp/sbxprobe.d/link";
	for (int i = 0; i < 20; i++) if (i != 1 && i != 15) { snprintf(nm, sizeof(nm), "flag %x", 1u << i); raw(nm, "c", 0, ln, 1u << i, getpid(), 0); }
	raw("canonical", "c", 0, "/usr/bin/true", 2, 0, 0);
	raw("canonical, through a symlink", "c", 0, ln, 2, 0, 0);
	raw("canonical, itself a symlink", "c", 0, ln, 0x22, 0, 0);
	raw("canonical, relative", "c", 0, "bin/true", 2, 0, 0);
	raw("canonical, missing", "c", 0, "/private/tmp/sbxprobe.d/None", 2, 0, 0);
	raw("flag 8000", "c", 0, "/usr/bin/true", 0x8000, 0, 0);
	raw("missing in dir", "c", 0, "/private/tmp/sbxprobe.d/None", 0, 0, 0);
	raw("missing parent", "c", 0, "/private/tmp/sbxprobe.d/no/none", 0, 0, 0);
	raw("empty path", "c", 0, "", 0, 0, 0);
	raw("through a file", "c", 0, "/private/tmp/sbxprobe.d/File/x", 0, 0, 0);
	raw("trailing slash", "c", 0, "/private/tmp/", 0, 0, 0);
	raw("root", "c", 0, "/", 0, 0, 0);
	raw("generic with data", "c", 3, "zz", 0, 0, 0);
	raw("mach no name", "c", 1, NULL, 0, 0, 0);
	raw("mach empty name", "c", 1, "", 0, 0, 0);
	raw("kind 4", "c", 4, ln, 0, 0, 0); raw("kind 5", "c", 5, "a", 0, 0, 0); raw("kind 6", "c", 6, "a", 0, 0, 0);
	static char lots[2000]; memset(lots, 'a', sizeof(lots) - 1);
	lots[254] = 0; raw("class 254", lots, 3, NULL, 0, 0, 0); lots[254] = 'a'; lots[255] = 0; raw("class 255", lots, 3, NULL, 0, 0, 0); lots[255] = 'a';
	lots[1023] = 0; raw("name 1023", "c", 1, lots, 0, 0, 0); lots[1023] = 'a'; lots[1024] = 0; raw("name 1024", "c", 1, lots, 0, 0, 0);
	raw("pid, no flag", "c", 3, NULL, 0, getpid(), 5);
	raw("pid, wrong version", "c", 3, NULL, 0x30000, getpid(), 5);
	raw("pid 1", "c", 3, NULL, 0x10000, 1, 0);
	raw("no such pid", "c", 3, NULL, 0x10000, 99999, 0);
	uint64_t h = 77, c[3] = { (uint64_t)out, 0, (uint64_t)&h };
	raw("for consume", "c", 3, NULL, 0, 0, 0);
	c[1] = strlen(out); R("ms consume, length without the NUL", __sandbox_ms("Sandbox", 6, c));
	c[1] = 0; R("ms consume, length 0", __sandbox_ms("Sandbox", 6, c));
	c[1] = 1 << 20; R("ms consume, huge length", __sandbox_ms("Sandbox", 6, c));
	c[1] = strlen(out) + 1; c[2] = 16; R("ms consume, bad out pointer", __sandbox_ms("Sandbox", 6, c));
	c[2] = (uint64_t)&h; c[0] = 16; R("ms consume, bad token pointer", __sandbox_ms("Sandbox", 6, c));
	R("ms release, NULL", __sandbox_ms("Sandbox", 7, NULL));
	unlink(ln); unlink("/private/tmp/sbxprobe.d/File"); rmdir("/private/tmp/sbxprobe.d");
	printf("sbx: done\n");
	return 0;
}
