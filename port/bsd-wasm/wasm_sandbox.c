/*
 * Interim Sandbox. Sandbox.kext (closed) is the MAC policy named "Sandbox"
 * that libsystem_sandbox talks to through __mac_syscall("Sandbox", ...):
 * sandbox_init, container setup, sandbox_check... Without a policy of that
 * name every such call fails (ENOENT: "Policy not found") and daemons that
 * sandbox themselves at start abort (applekeystored). This registers a
 * policy with that name and no checks: nothing is confined (the developer-VM
 * policy, like the AMFI stand-in).
 *
 * Calls that hand something back answer as Sandbox.kext answers a process
 * that is not sandboxed, which is what every process here is; a call that
 * succeeded without writing its result left the caller reading its own
 * stack. The rest still succeed with nothing done (and say so once). The
 * numbers, argument words and limits come from libsystem_sandbox's code and
 * from what the calls do on a Mac (macOS 26.6): tests/darwin/probes/sbxprobe.c.
 *
 * Extension tokens (issue 5, consume 6, release 7, release-and-detect 80).
 * A token is text: an HMAC over the rest, then what it is for,
 *
 *   hmac;kind;flags;pid;pidversion;class length;class[;data]          mach, iokit
 *   hmac;kind;flags;pid;pidversion;class length;class;exists;fsid;fileid;storage;path   file
 *
 * keyed with 32 random bytes made at the first use in a boot, so consume
 * takes the tokens this kernel issued in this boot, unchanged, and no
 * others (a service may take a token a client hands it as a kernel's word).
 * Nothing is enforced: consuming one adds no right, since no file, Mach or
 * IOKit access is refused for want of one, and the ordinary checks
 * (permissions, code signing) do not look at tokens. So even a forged token
 * could grant nothing, and the HMAC keeps forged ones from being believed.
 * As on a Mac, issuing does not check that the issuer may open the file.
 * consume gives handle 0, what an unsandboxed process gets (the caller
 * tests for -1); there is nothing to count, so release only succeeds.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/proc.h>
#include <sys/proc_internal.h>
#include <sys/kauth.h>
#include <sys/namei.h>
#include <sys/vnode_internal.h>
#include <sys/unistd.h>
#include <kern/kalloc.h>
#include <kern/startup.h>
#include <libkern/OSAtomic.h>
#include <corecrypto/cchmac.h>
#include <corecrypto/ccsha2.h>
#include <security/mac_policy.h>

extern int wasm_mac_trace;   /* boot-arg wasm_mac_trace=1 (wasm_amfi.c) */
extern void proc_selfname(char *buf, int size);
extern void read_random(void *buffer, u_int numbytes);
extern void xnu_wasm_unimpl(const char *fmt, ...) __printflike(1, 2);   /* wasm_unimpl.c */

/* call numbers of __mac_syscall("Sandbox", ...) served below */
#define SBX_CONTAINER_PATH       4
#define SBX_EXTENSION_ISSUE      5
#define SBX_EXTENSION_CONSUME    6
#define SBX_EXTENSION_RELEASE    7
#define SBX_REFERENCE_RETAIN     28
#define SBX_REFERENCE_RELEASE    29
#define SBX_PROC_NAME            51
#define SBX_PROTECTED_CONTAINER  77
#define SBX_EXTENSION_LAST       80

#define EXT_FILE     0
#define EXT_MACH     1
#define EXT_IOKIT    2
#define EXT_GENERIC  3

#define EXT_F_CANONICAL  2            /* EPERM unless the path is the file's own (absolute, no symlinks) */
#define EXT_F_NOFOLLOW   0x20         /* the last component may be a symlink */
#define EXT_F_PID        0x10000      /* for one process */
#define EXT_F_PIDVERSION 0x20000      /* ... of this pidversion */
#define EXT_F_REFUSED    0x8000       /* EPERM on a Mac for every path tried */
#define EXT_F_OK         0x3a07a
#define EXT_F_KEPT       0x32008      /* those the token shows */

#define EXT_CLASS_MAX   255           /* with the NUL */
#define EXT_DATA_MAX    1024
#define EXT_HMAC_HEX    64
#define EXT_TOKEN_MAX   (EXT_HMAC_HEX + 160 + EXT_CLASS_MAX + EXT_DATA_MAX)
#define EXT_TOKEN_READ  0x4000        /* what libsystem_sandbox gives a token, and the most consume reads */

static uint8_t ext_key[32];
static bool ext_key_made;
static LCK_GRP_DECLARE(ext_grp, "wasm_sandbox");
static LCK_MTX_DECLARE(ext_lock, &ext_grp);

/* hex HMAC of `text` */
static void
ext_hmac(const char *text, size_t len, char hex[EXT_HMAC_HEX])
{
	static const char digits[] = "0123456789abcdef";
	uint8_t mac[32];
	lck_mtx_lock(&ext_lock);
	if (!ext_key_made) {
		read_random(ext_key, sizeof(ext_key));
		ext_key_made = true;
	}
	lck_mtx_unlock(&ext_lock);
	cchmac(ccsha256_di(), sizeof(ext_key), ext_key, len, text, mac);
	for (unsigned i = 0; i < sizeof(mac); i++) {
		hex[2 * i] = digits[mac[i] >> 4];
		hex[2 * i + 1] = digits[mac[i] & 15];
	}
}

/* the fields of a file token: ";exists;fsid;fileid;storage;path" */
static int
ext_file_fields(user_addr_t upath, uint32_t flags, char *out, size_t size)
{
	vfs_context_t ctx = vfs_context_current();
	uint32_t follow = (flags & EXT_F_NOFOLLOW) ? 0 : FOLLOW;
	struct nameidata *nd = kalloc_type(struct nameidata, Z_WAITOK | Z_ZERO);
	char *path = kalloc_data(MAXPATHLEN, Z_WAITOK | Z_ZERO);
	struct vnode_attr va;
	vnode_t vp = NULLVP, dvp = NULLVP;
	int len = MAXPATHLEN, sensitive = 1, error;

	/* CREATE: a name that does not exist yet in a directory that does is fine */
	NDINIT(nd, CREATE, OP_LOOKUP, follow | WANTPARENT | AUDITVNPATH1, UIO_USERSPACE64, upath, ctx);
	error = namei(nd);
	if (error == EISDIR || error == EEXIST) {   /* "/" has no parent: an ordinary lookup */
		NDINIT(nd, LOOKUP, OP_LOOKUP, follow, UIO_USERSPACE64, upath, ctx);
		error = namei(nd);
		if (!error) {
			vp = nd->ni_vp;
		}
	} else if (!error) {
		vp = nd->ni_vp;
		dvp = nd->ni_dvp;
	}
	if (error) {
		goto out;
	}
	if (vp) {
		error = vn_getpath(vp, path, &len);
	} else {
		error = vn_getpath(dvp, path, &len);
		if (!error && (strlcat(path, strcmp(path, "/") ? "/" : "", MAXPATHLEN) >= MAXPATHLEN ||
		    strlcat(path, nd->ni_cnd.cn_nameptr, MAXPATHLEN) >= MAXPATHLEN)) {
			error = ENAMETOOLONG;
		}
	}
	if (!error) {
		VATTR_INIT(&va);
		VATTR_WANTED(&va, va_fsid);
		VATTR_WANTED(&va, va_fileid);
		error = vnode_getattr(vp ? vp : dvp, &va, ctx);
	}
	if (!error) {
		if (flags & EXT_F_CANONICAL) {
			char *given = kalloc_data(MAXPATHLEN, Z_WAITOK | Z_ZERO);
			size_t got = 0;
			error = copyinstr(upath, given, MAXPATHLEN, &got);
			if (!error && strcasecmp(given, path) != 0) {
				error = EPERM;
			}
			kfree_data(given, MAXPATHLEN);
		}
	}
	if (!error) {
		/* a volume that does not tell case apart gets the path in lower case */
		if (VNOP_PATHCONF(vp ? vp : dvp, _PC_CASE_SENSITIVE, &sensitive, ctx) == 0 && !sensitive) {
			for (char *c = path; *c; c++) {
				if (*c >= 'A' && *c <= 'Z') {
					*c += 'a' - 'A';
				}
			}
		}
		if ((size_t)snprintf(out, size, ";%02x;%08x;%016llx;%02x;%s", vp ? 1 : 0, va.va_fsid,
		    (unsigned long long)va.va_fileid, 1, path) >= size) {
			error = ENAMETOOLONG;
		}
	}
	if (dvp) {
		vnode_put(dvp);
	}
	if (vp) {
		vnode_put(vp);
	}
	nameidone(nd);
out:
	kfree_data(path, MAXPATHLEN);
	kfree_type(struct nameidata, nd);
	return error;
}

/* {class, kind, data (a path, a service's or a class's name), flags, token out, pid, pidversion} */
static int
ext_issue(user_addr_t arg)
{
	uint64_t a[7];
	uint32_t kind, flags, pid = 0, pidversion = 0;
	size_t got = 0, n;
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	kind = (uint32_t)a[1];
	flags = (uint32_t)a[3];
	if (a[0] == 0 || kind > 6 || (flags & ~EXT_F_OK & ~4u)) {
		return EINVAL;
	}
	if (flags & 4) {
		return ENOTSUP;
	}
	if (flags & EXT_F_REFUSED) {
		xnu_wasm_unimpl("sandbox extension flag 0x%x (EPERM)", EXT_F_REFUSED);
		return EPERM;
	}
	if (kind > EXT_GENERIC) {   /* refused without an entitlement on a Mac; what they carry is not known */
		xnu_wasm_unimpl("sandbox extension kind %u (EPERM)", kind);
		return EPERM;
	}
	if (kind != EXT_GENERIC && a[2] == 0) {
		return EINVAL;
	}
	if ((flags & EXT_F_PIDVERSION) && !(flags & EXT_F_PID)) {
		return EINVAL;
	}
	if (flags & EXT_F_PID) {
		proc_t t = proc_find((int)a[5]);
		if (t == PROC_NULL) {
			return ESRCH;
		}
		pid = (uint32_t)proc_pid(t);
		pidversion = (uint32_t)proc_pidversion(t);
		proc_rele(t);
		if ((flags & EXT_F_PIDVERSION) && pidversion != (uint32_t)a[6]) {
			return ESRCH;
		}
		flags |= EXT_F_PIDVERSION;
	}

	char *cls = kalloc_data(EXT_CLASS_MAX, Z_WAITOK | Z_ZERO);
	char *data = kalloc_data(EXT_DATA_MAX + 64, Z_WAITOK | Z_ZERO);
	char *token = kalloc_data(EXT_TOKEN_MAX, Z_WAITOK | Z_ZERO);
	error = copyinstr(a[0], cls, EXT_CLASS_MAX, &got);
	if (!error && kind == EXT_FILE) {
		error = ext_file_fields(a[2], flags, data, EXT_DATA_MAX + 64);
	} else if (!error && kind != EXT_GENERIC) {
		data[0] = ';';
		error = copyinstr(a[2], data + 1, EXT_DATA_MAX, &got);
	}
	if (!error) {
		n = (size_t)snprintf(token + EXT_HMAC_HEX, EXT_TOKEN_MAX - EXT_HMAC_HEX, ";%02x;%08x;%08x;%08x;%016llx;%s%s",
		    kind, flags & EXT_F_KEPT, pid, pidversion, (unsigned long long)strlen(cls), cls, data);
		if (n >= EXT_TOKEN_MAX - EXT_HMAC_HEX) {
			error = ENAMETOOLONG;
		} else {
			ext_hmac(token + EXT_HMAC_HEX, n, token);
			error = copyout(token, a[4], EXT_HMAC_HEX + n + 1);
		}
	}
	kfree_data(token, EXT_TOKEN_MAX);
	kfree_data(data, EXT_DATA_MAX + 64);
	kfree_data(cls, EXT_CLASS_MAX);
	return error;
}

/* {token, its length with the NUL, handle out} */
static int
ext_consume(user_addr_t arg)
{
	uint64_t a[3], handle = 0;
	char want[EXT_HMAC_HEX];
	size_t got = 0;
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	if (a[1] == 0) {
		return EINVAL;
	}
	size_t max = (size_t)MIN(a[1], EXT_TOKEN_READ);
	char *token = kalloc_data(max, Z_WAITOK | Z_ZERO);
	error = copyinstr(a[0], token, max, &got);
	if (!error) {
		if (got < EXT_HMAC_HEX + 2 || token[EXT_HMAC_HEX] != ';') {
			error = EINVAL;
		} else {
			ext_hmac(token + EXT_HMAC_HEX, got - 1 - EXT_HMAC_HEX, want);
			error = timingsafe_bcmp(want, token, EXT_HMAC_HEX) ? EINVAL : 0;
		}
	}
	kfree_data(token, max);
	return error ? error : copyout(&handle, a[2], sizeof(handle));
}

/* {handle, 0, path, bool out (80 only: was that the last reference)} */
static int
ext_release(user_addr_t arg, bool detect)
{
	uint64_t a[4] = { 0 };
	uint8_t last = 0;
	int error = copyin(arg, a, (detect ? 4 : 3) * sizeof(a[0]));
	if (!error && detect && a[3]) {
		error = copyout(&last, a[3], sizeof(last));
	}
	return error;
}

/*
 * Nobody has a profile, a container or a profile's name: ENOTSUP (4) and
 * ENODATA (51), the buffer untouched, as for an unsandboxed process. 51
 * answering 0 made secinitd take its own stack for the profile's name. The
 * pid is the first word of 4 and the second of 51.
 */
static int
sbx_no_answer(user_addr_t arg, unsigned pid_word, int why)
{
	uint64_t a[5];
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	proc_t t = proc_find((int)a[pid_word]);
	if (t == PROC_NULL) {
		return ESRCH;
	}
	proc_rele(t);
	return why;
}

/* {pid, pidversion, reference out}: a name for a process's sandbox that outlives it; checks by it allow */
static int
sbx_reference_retain(user_addr_t arg)
{
	static int64_t next;
	uint64_t a[3];
	int64_t ref;
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	proc_t t = proc_find((int)a[0]);
	if (t == PROC_NULL) {
		return ESRCH;
	}
	error = (uint32_t)proc_pidversion(t) == (uint32_t)a[1] ? 0 : ESRCH;
	proc_rele(t);
	if (error) {
		return error;
	}
	ref = OSIncrementAtomic64(&next) + 1;
	return copyout(&ref, a[2], sizeof(ref));
}

/* {fd, flag byte out}: bit 0 and bit 1 are what the caller asked about; no container is protected */
static int
sbx_protected_container(user_addr_t arg)
{
	uint64_t a[3];
	uint8_t flags = 0;
	int error = copyin(arg, a, sizeof(a));
	return error ? error : copyout(&flags, a[1], sizeof(flags));
}

static int
wasm_sandbox_syscall(struct proc *p __unused, int call, user_addr_t arg)
{
	if (wasm_mac_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: %s: __mac_syscall(Sandbox, %d)\n", name, call);
	}
	switch (call) {
	case SBX_EXTENSION_ISSUE:
		return ext_issue(arg);
	case SBX_EXTENSION_CONSUME:
		return ext_consume(arg);
	case SBX_EXTENSION_RELEASE:
		return ext_release(arg, false);
	case SBX_EXTENSION_LAST:
		return ext_release(arg, true);
	case SBX_CONTAINER_PATH:
		return sbx_no_answer(arg, 0, ENOTSUP);
	case SBX_PROC_NAME:
		return sbx_no_answer(arg, 1, ENODATA);
	case SBX_REFERENCE_RETAIN:
		return sbx_reference_retain(arg);
	case SBX_REFERENCE_RELEASE:
		return 0;
	case SBX_PROTECTED_CONTAINER:
		return sbx_protected_container(arg);
	}
	xnu_wasm_unimpl("__mac_syscall(Sandbox, %d) (0, nothing done)", call);
	return 0;
}

static struct mac_policy_ops wasm_sandbox_ops = {
	.mpo_policy_syscall = wasm_sandbox_syscall,
};

static struct mac_policy_conf wasm_sandbox_conf = {
	.mpc_name = "Sandbox",
	.mpc_fullname = "xnu-wasm interim Sandbox (allows everything)",
	.mpc_labelnames = NULL,
	.mpc_labelname_count = 0,
	.mpc_ops = &wasm_sandbox_ops,
	.mpc_loadtime_flags = 0,
	.mpc_field_off = NULL,
	.mpc_runtime_flags = 0,
};

static mac_policy_handle_t wasm_sandbox_handle;

/*
 * Interim Quarantine: Quarantine.kext (closed) is the MAC policy "Quarantine"
 * behind libquarantine (qtn_proc_apply_to_self, qtn_file_*). cfprefsd marks
 * itself at start and exits with the error when there is no such policy
 * (exit 254), and everything that reads preferences then waits on it.
 * Every call succeeds and nothing is recorded.
 */
static int
wasm_quarantine_syscall(struct proc *p __unused, int call, user_addr_t arg __unused)
{
	if (wasm_mac_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: %s: __mac_syscall(Quarantine, %d)\n", name, call);
	}
	xnu_wasm_unimpl("__mac_syscall(Quarantine, %d) (0, nothing done)", call);
	return 0;
}

static struct mac_policy_ops wasm_quarantine_ops = {
	.mpo_policy_syscall = wasm_quarantine_syscall,
};

static struct mac_policy_conf wasm_quarantine_conf = {
	.mpc_name = "Quarantine",
	.mpc_fullname = "xnu-wasm interim Quarantine (records nothing)",
	.mpc_ops = &wasm_quarantine_ops,
};

static mac_policy_handle_t wasm_quarantine_handle;

static void
wasm_sandbox_register(void)
{
	int error = mac_policy_register(&wasm_sandbox_conf, &wasm_sandbox_handle, NULL);
	printf("xnu-wasm: interim Sandbox policy registered (%d)\n", error);
	error = mac_policy_register(&wasm_quarantine_conf, &wasm_quarantine_handle, NULL);
	printf("xnu-wasm: interim Quarantine policy registered (%d)\n", error);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_sandbox_register);
