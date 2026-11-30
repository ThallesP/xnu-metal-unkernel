/*
 * Interim Sandbox. Sandbox.kext (closed) is the MAC policy named "Sandbox"
 * that libsystem_sandbox talks to through __mac_syscall("Sandbox", ...):
 * sandbox_init, container setup, sandbox_check... Without a policy of that
 * name every such call fails (ENOENT: "Policy not found") and daemons that
 * sandbox themselves at start abort (applekeystored). This registers a
 * policy with that name and records which processes have been given a profile.
 *
 * NOTHING IS ENFORCED: a profile is not read, so no file, Mach or IOKit access
 * is refused because of one, and sandbox_check() of an operation always says
 * "allowed". What is kept, per process, is that it has been given a profile
 * and the container that came with it: set by calls 0 (compiled profile) and
 * 1 (built-in name) and by the spawn attributes xpcproxy passes
 * (posix_spawnattr_setmacpolicyinfo_np "Sandbox"), inherited by fork and
 * posix_spawn, kept across exec, gone at exit. libxpc, libsecinit and the
 * frameworks ask only that ("am I sandboxed?", sandbox_check with no
 * operation) and for the container path.
 *
 * Not as on a Mac: any name is taken as a profile (the kernel's own list is
 * not here; an unknown name is EINVAL there, and ends a spawned process); a
 * compiled profile is checked only by its header (macOS 26.6's: 198
 * operations); sandbox_check of an unknown operation is EINVAL there; a
 * process's profile name is never reported, nor is it there.
 *
 * Calls that hand something back answer as Sandbox.kext does; a call that
 * succeeded without writing its result left the caller reading its own
 * stack, so those not served refuse (ENOTSUP), and so does every number not
 * listed in wasm_sandbox_syscall, as on a Mac. The ones that are accepted with
 * nothing done (and say so once) take inputs only. The numbers, argument
 * words and limits come from libsystem_sandbox's code and from what the calls
 * do on a Mac (macOS 26.6): tests/darwin/probes/sbxprobe.c, sbxstate.c.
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
#define SBX_APPLY                0
#define SBX_APPLY_NAME           1
#define SBX_CHECK                2
#define SBX_CONTAINER_PATH       4
#define SBX_CONTAINER_EXPECTED   67
#define SBX_EXTENSION_ISSUE      5
#define SBX_EXTENSION_CONSUME    6
#define SBX_EXTENSION_RELEASE    7
#define SBX_REFERENCE_RETAIN     28
#define SBX_REFERENCE_RELEASE    29
#define SBX_PROC_NAME            51
#define SBX_PROTECTED_CONTAINER  77
#define SBX_EXTENSION_LAST       80
#define SBX_PASSTHROUGH_ACCESS   12
#define SBX_BUILTIN_QUERY        22
#define SBX_SET_PATTERN          31
#define SBX_DAEMON_READY         40
#define SBX_BASTION_PROFILE      68
#define SBX_REGISTER_CONTAINER   75
#define SBX_ROOT_TRANSLATION     82
#define SBX_STORAGE_CLASS        261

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

/* call 2's word 5: which process it asks about */
#define CHECK_REFERENCE  0xc0000000u  /* word 6: a reference (call 28) */
#define CHECK_UNIQUEID   0x80000000u  /* word 6: a unique id */
#define CHECK_TOKEN      0x40000000u  /* word 6: the pidversion of word 1's pid */
#define CHECK_WHO        0xc0000000u
#define CHECK_SANDBOXED  1
#define CHECK_NO_PROC    3            /* what a Mac answers for a process that is not there */

/* a compiled profile: byte 4 is the number of operations, 198 in the 174 profiles of macOS 26.6 that compiled on a Mac (byte 5: 0 or 1, not part of it) */
#define PROFILE_NAME     255            /* with the NUL, as on a Mac (255 characters: ENAMETOOLONG) */
#define PROFILE_HEADER   16
#define PROFILE_OPS      198
#define PROFILE_MAX      (4u << 20)

/* sandbox_spawnattrs_*: what xpcproxy gives posix_spawnattr_setmacpolicyinfo_np */
struct sbx_spawnattrs {
	uint32_t zero;
	uint32_t size;                /* 0x450 */
	uint32_t namelen;
	uint32_t containerlen;
	char name[0x40];
	char container[0x400];
};
_Static_assert(sizeof(struct sbx_spawnattrs) == 0x450, "libsystem_sandbox's layout");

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

/* ---- who has been given a profile ---- */

struct sbx_state {
	LIST_ENTRY(sbx_state) link;
	uint64_t uniqueid;              /* proc_uniqueid(): the same across exec */
	char *container;                /* MAXPATHLEN bytes, or NULL */
};
struct sbx_ref {
	LIST_ENTRY(sbx_ref) link;
	int64_t ref;
	uint64_t uniqueid;
};
#define SBX_BUCKETS 64
static LIST_HEAD(, sbx_state) sbx_states[SBX_BUCKETS];
static LIST_HEAD(, sbx_ref) sbx_refs;
static LCK_MTX_DECLARE(sbx_lock, &ext_grp);

static struct sbx_state *
sbx_find_locked(uint64_t uniqueid)
{
	struct sbx_state *s;
	LIST_FOREACH(s, &sbx_states[uniqueid % SBX_BUCKETS], link) {
		if (s->uniqueid == uniqueid) {
			return s;
		}
	}
	return NULL;
}

static bool
sbx_sandboxed(uint64_t uniqueid)
{
	lck_mtx_lock(&sbx_lock);
	bool yes = sbx_find_locked(uniqueid) != NULL;
	lck_mtx_unlock(&sbx_lock);
	return yes;
}

/* uniqueid is sandboxed from now on; a container replaces the one it had */
static void
sbx_set(uint64_t uniqueid, const char *container)
{
	struct sbx_state *fresh = kalloc_type(struct sbx_state, Z_WAITOK | Z_ZERO | Z_NOFAIL), *s;
	char *path = NULL, *old = NULL;
	if (container) {
		path = kalloc_data(MAXPATHLEN, Z_WAITOK | Z_ZERO | Z_NOFAIL);
		strlcpy(path, container, MAXPATHLEN);
	}
	lck_mtx_lock(&sbx_lock);
	s = sbx_find_locked(uniqueid);
	if (s == NULL) {
		s = fresh;
		fresh = NULL;
		s->uniqueid = uniqueid;
		LIST_INSERT_HEAD(&sbx_states[uniqueid % SBX_BUCKETS], s, link);
	}
	if (path) {
		old = s->container;
		s->container = path;
	}
	lck_mtx_unlock(&sbx_lock);
	if (old) {
		kfree_data(old, MAXPATHLEN);
	}
	if (fresh) {
		kfree_type(struct sbx_state, fresh);
	}
}

/* fork: the child has what its parent has */
static void
sbx_inherit(uint64_t parent, uint64_t child)
{
	char *path = NULL;
	bool yes;
	lck_mtx_lock(&sbx_lock);
	struct sbx_state *s = sbx_find_locked(parent);
	yes = s != NULL;
	if (yes && s->container) {
		path = kalloc_data(MAXPATHLEN, Z_NOWAIT);   /* (the lock is held) */
		if (path == NULL) {
			lck_mtx_unlock(&sbx_lock);
			path = kalloc_data(MAXPATHLEN, Z_WAITOK | Z_NOFAIL);
			lck_mtx_lock(&sbx_lock);
			s = sbx_find_locked(parent);
		}
		if (s && s->container) {
			strlcpy(path, s->container, MAXPATHLEN);
		} else {
			kfree_data(path, MAXPATHLEN);
			path = NULL;
		}
	}
	lck_mtx_unlock(&sbx_lock);
	if (yes) {
		sbx_set(child, path);
	}
	if (path) {
		kfree_data(path, MAXPATHLEN);
	}
}

static void
sbx_forget(uint64_t uniqueid)
{
	lck_mtx_lock(&sbx_lock);
	struct sbx_state *s = sbx_find_locked(uniqueid);
	if (s) {
		LIST_REMOVE(s, link);
	}
	lck_mtx_unlock(&sbx_lock);
	if (s) {
		if (s->container) {
			kfree_data(s->container, MAXPATHLEN);
		}
		kfree_type(struct sbx_state, s);
	}
}

/* {compiled profile, its length, container, its length with the NUL} (0), {name, container, its length} (1) */
static int
sbx_apply(proc_t p, user_addr_t arg, bool named)
{
	uint64_t a[4] = { 0 };
	uint8_t head[PROFILE_HEADER];
	char name[PROFILE_NAME];
	size_t got = 0;
	char *path = NULL;
	int error = copyin(arg, a, named ? 3 * sizeof(a[0]) : sizeof(a));
	if (error) {
		return error;
	}
	user_addr_t container = named ? a[1] : a[2];
	if (named) {
		/* can be a .sb file's path (SBX_BUILTIN_QUERY) */
		error = copyinstr(a[0], name, sizeof(name), &got);
		if (!error && name[0] == '\0') {
			error = EINVAL;
		}
	} else if (a[1] < PROFILE_HEADER || a[1] > PROFILE_MAX) {
		error = EINVAL;
	} else {
		error = copyin(a[0], head, sizeof(head));
		if (!error && head[4] != PROFILE_OPS) {
			xnu_wasm_unimpl("sandbox profile header with %u operations (EINVAL)", head[4]);
			error = EINVAL;
		}
	}
	if (error) {
		return error;
	}
	if (container) {
		path = kalloc_data(MAXPATHLEN, Z_WAITOK | Z_ZERO);
		error = copyinstr(container, path, MAXPATHLEN, &got);
		if (!error && path[0] != '/') {
			error = EINVAL;
		}
	}
	if (!error) {
		sbx_set(proc_uniqueid(p), path);
	}
	if (path) {
		kfree_data(path, MAXPATHLEN);
	}
	return error;
}

/*
 * sandbox_check*: {result out, pid, operation, filter type, filter, flags,
 * pidversion or unique id or reference}. No operation: is it sandboxed? An
 * operation: allowed (nothing is enforced).
 */
static int
sbx_check(user_addr_t arg)
{
	uint64_t a[7], result = 0, who;
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	bool there = true;
	uint64_t id = 0;
	switch ((uint32_t)a[5] & CHECK_WHO) {
	case CHECK_REFERENCE: {
		struct sbx_ref *r;
		there = false;
		lck_mtx_lock(&sbx_lock);
		LIST_FOREACH(r, &sbx_refs, link) {
			if (r->ref == (int64_t)a[6]) {
				id = r->uniqueid;
				there = true;
				break;
			}
		}
		lck_mtx_unlock(&sbx_lock);
		break;
	}
	case CHECK_UNIQUEID:
		id = a[6];
		break;
	default: {
		proc_t t = proc_find((int)a[1]);
		if (t == PROC_NULL) {
			there = false;
			break;
		}
		id = proc_uniqueid(t);
		there = ((uint32_t)a[5] & CHECK_WHO) != CHECK_TOKEN || (uint32_t)proc_pidversion(t) == (uint32_t)a[6];
		proc_rele(t);
		break;
	}
	}
	if (!there) {
		result = CHECK_NO_PROC;
	} else if (a[2] == 0 && sbx_sandboxed(id)) {
		result = CHECK_SANDBOXED;
	}
	who = a[0];
	return copyout(&result, who, sizeof(result));
}

/* {pid, 0 (or pidversion), buffer, size}: its container, or ENOTSUP when it has none */
static int
sbx_container_path(user_addr_t arg)
{
	uint64_t a[5];
	char *path = NULL;
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	proc_t t = proc_find((int)a[0]);
	if (t == PROC_NULL) {
		return ESRCH;
	}
	uint64_t id = proc_uniqueid(t);
	proc_rele(t);
	path = kalloc_data(MAXPATHLEN, Z_WAITOK | Z_ZERO);
	lck_mtx_lock(&sbx_lock);
	struct sbx_state *s = sbx_find_locked(id);
	if (s && s->container) {
		strlcpy(path, s->container, MAXPATHLEN);
	}
	lck_mtx_unlock(&sbx_lock);
	size_t n = strlen(path) + 1;
	if (n == 1) {
		error = ENOTSUP;
	} else if (n > a[3]) {
		error = ENAMETOOLONG;
	} else {
		error = copyout(path, a[2], n);
	}
	kfree_data(path, MAXPATHLEN);
	return error;
}

/* {which, pid, pidversion, buffer, size in and out}: nobody's profile name is told (ENODATA), as on a Mac */
static int
sbx_proc_name(user_addr_t arg)
{
	uint64_t a[5];
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	proc_t t = proc_find((int)a[1]);
	if (t == PROC_NULL) {
		return ESRCH;
	}
	proc_rele(t);
	return ENODATA;
}

/* {word out, word out}: what the caller's container is expected to be: nothing, for anyone (a Mac says 0 0 of a plain process) */
static int
sbx_container_expected(user_addr_t arg)
{
	uint64_t a[2], zero = 0;
	int error = copyin(arg, a, sizeof(a));
	if (!error && a[0]) {
		error = copyout(&zero, a[0], sizeof(zero));
	}
	if (!error && a[1]) {
		error = copyout(&zero, a[1], sizeof(zero));
	}
	return error;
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
	uint64_t id = proc_uniqueid(t);
	proc_rele(t);
	if (error) {
		return error;
	}
	ref = OSIncrementAtomic64(&next) + 1;
	struct sbx_ref *r = kalloc_type(struct sbx_ref, Z_WAITOK | Z_ZERO | Z_NOFAIL);
	r->ref = ref;
	r->uniqueid = id;
	lck_mtx_lock(&sbx_lock);
	LIST_INSERT_HEAD(&sbx_refs, r, link);
	lck_mtx_unlock(&sbx_lock);
	return copyout(&ref, a[2], sizeof(ref));
}

/* {reference}: no such one is no error */
static int
sbx_reference_release(user_addr_t arg)
{
	uint64_t a[1];
	struct sbx_ref *r;
	int error = copyin(arg, a, sizeof(a));
	if (error) {
		return error;
	}
	lck_mtx_lock(&sbx_lock);
	LIST_FOREACH(r, &sbx_refs, link) {
		if (r->ref == (int64_t)a[0]) {
			LIST_REMOVE(r, link);
			break;
		}
	}
	lck_mtx_unlock(&sbx_lock);
	if (r) {
		kfree_type(struct sbx_ref, r);
	}
	return 0;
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
wasm_sandbox_syscall(struct proc *p, int call, user_addr_t arg)
{
	if (wasm_mac_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: %s: __mac_syscall(Sandbox, %d)\n", name, call);
	}
	switch (call) {
	case SBX_APPLY:
		return sbx_apply(p, arg, false);
	case SBX_APPLY_NAME:
		return sbx_apply(p, arg, true);
	case SBX_CHECK:
		return sbx_check(arg);
	case SBX_CONTAINER_EXPECTED:
		return sbx_container_expected(arg);
	case SBX_EXTENSION_ISSUE:
		return ext_issue(arg);
	case SBX_EXTENSION_CONSUME:
		return ext_consume(arg);
	case SBX_EXTENSION_RELEASE:
		return ext_release(arg, false);
	case SBX_EXTENSION_LAST:
		return ext_release(arg, true);
	case SBX_CONTAINER_PATH:
		return sbx_container_path(arg);
	case SBX_PROC_NAME:
		return sbx_proc_name(arg);
	case SBX_REFERENCE_RETAIN:
		return sbx_reference_retain(arg);
	case SBX_REFERENCE_RELEASE:
		return sbx_reference_release(arg);
	case SBX_PROTECTED_CONTAINER:
		return sbx_protected_container(arg);
	/* accepted, nothing done: their argument words are inputs only (libsystem_sandbox's and sandboxd's code) */
	case SBX_PASSTHROUGH_ACCESS:    /* {fd, operation} */
	/*
	 * {name}: 0 says "built in", of any name, on purpose. libsandbox's
	 * sandbox_compile_named() (sandbox_init by name) then does not compile the
	 * profile but gives call 1 the name or the .sb file's path. What a
	 * profile says is not used here, so compiling it would be time in every
	 * daemon's start and one more way to fail. A Mac says yes to six names
	 * (no-network, ..., com.apple.sandboxd) and ENOENT to the 511 profiles
	 * in /System/Library/Sandbox.
	 */
	case SBX_BUILTIN_QUERY:
	case SBX_SET_PATTERN:           /* sandboxd: {which, bytes, length} */
	case SBX_DAEMON_READY:          /* sandboxd: no argument (what it does on a Mac is not known) */
	case SBX_BASTION_PROFILE:       /* {bytes, length, 0, 0}; all 0 removes it */
	case SBX_REGISTER_CONTAINER:    /* {fd} */
	case SBX_ROOT_TRANSLATION:      /* no argument */
	case SBX_STORAGE_CLASS:         /* {fd, class name} */
		xnu_wasm_unimpl("__mac_syscall(Sandbox, %d) (0, nothing done)", call);
		return 0;
	/* everything else, with or without results (bulk check, message filters, sandboxd's queues), is not served */
	default:
		xnu_wasm_unimpl("__mac_syscall(Sandbox, %d) (ENOTSUP)", call);
		return ENOTSUP;
	}
}

/* ---- fork, exec, exit ---- */

static void
wasm_sandbox_fork(kauth_cred_t cred __unused, proc_t child)
{
	proc_t parent = current_proc();   /* fork and posix_spawn run in the parent */
	if (parent != PROC_NULL && proc_uniqueid(parent) != proc_uniqueid(child)) {
		sbx_inherit(proc_uniqueid(parent), proc_uniqueid(child));
	}
}

/* the spawn attributes: 0 none, 1 a profile's name (and container), -1 not what libsystem_sandbox makes */
static int
sbx_spawnattr(const void *data, size_t len, const struct sbx_spawnattrs **out)
{
	const struct sbx_spawnattrs *s = data;
	if (data == NULL) {
		return 0;
	}
	if (len != sizeof(*s) || s->size != sizeof(*s) || s->namelen >= sizeof(s->name) || s->containerlen >= sizeof(s->container) ||
	    s->name[s->namelen] != '\0' || s->container[s->containerlen] != '\0') {
		return -1;
	}
	*out = s;
	return s->namelen != 0;
}

/* a process that is sandboxed cannot give another profile to what it starts */
static int
wasm_sandbox_check_exec(kauth_cred_t cred __unused, struct vnode *vp __unused, struct vnode *scriptvp __unused,
    struct label *vnodelabel __unused, struct label *scriptlabel __unused, struct label *execlabel __unused,
    struct componentname *cnp __unused, u_int *csflags __unused, void *attr, size_t attrlen)
{
	const struct sbx_spawnattrs *s;
	if (sbx_spawnattr(attr, attrlen, &s) == 1 && sbx_sandboxed(proc_uniqueid(current_proc()))) {
		return EPERM;
	}
	return 0;
}

/*
 * Every exec, with the process it is for. Attributes that are not a profile's
 * end the process, as on a Mac (nonzero here asks for the update below, whose
 * error does that); otherwise the state is recorded and no label changes.
 */
static int
wasm_sandbox_check_update_execve(kauth_cred_t old __unused, struct vnode *vp __unused, off_t offset __unused,
    struct vnode *scriptvp __unused, struct label *vnodelabel __unused, struct label *scriptlabel __unused,
    struct label *execlabel __unused, struct proc *p, void *attr, size_t attrlen)
{
	const struct sbx_spawnattrs *s = NULL;
	int kind = sbx_spawnattr(attr, attrlen, &s);
	if (kind == 1) {
		sbx_set(proc_uniqueid(p), s->containerlen ? s->container : NULL);
	}
	return kind < 0;
}

static int
wasm_sandbox_update_execve(kauth_cred_t old __unused, kauth_cred_t new __unused, struct proc *p __unused, struct vnode *vp __unused,
    off_t offset __unused, struct vnode *scriptvp __unused, struct label *vnodelabel __unused, struct label *scriptlabel __unused,
    struct label *execlabel __unused, u_int *csflags __unused, void *attr, size_t attrlen, int *disjoint __unused)
{
	const struct sbx_spawnattrs *s;
	return sbx_spawnattr(attr, attrlen, &s) < 0 ? EINVAL : 0;
}

static void
wasm_sandbox_exit(struct proc *p)
{
	sbx_forget(proc_uniqueid(p));
}

static struct mac_policy_ops wasm_sandbox_ops = {
	.mpo_policy_syscall = wasm_sandbox_syscall,
	.mpo_cred_label_associate_fork = wasm_sandbox_fork,
	.mpo_vnode_check_exec = wasm_sandbox_check_exec,
	.mpo_cred_check_label_update_execve = wasm_sandbox_check_update_execve,
	.mpo_cred_label_update_execve = wasm_sandbox_update_execve,
	.mpo_proc_notify_exit = wasm_sandbox_exit,
};

static struct mac_policy_conf wasm_sandbox_conf = {
	.mpc_name = "Sandbox",
	.mpc_fullname = "xnu-wasm interim Sandbox (records profiles, enforces nothing)",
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
