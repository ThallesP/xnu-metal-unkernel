/*
 * Interim AMFI. AppleMobileFileIntegrity (closed kext) answers the kernel's
 * entitlement queries and owns code-signing policy. This stands in for its
 * OSEntitlements interface with a developer-VM policy: every boolean
 * entitlement is granted to every process (boot-arg wasm_entitlements=0 to
 * deny them all instead), except the ones that make the kernel treat a
 * process as something it is not (Arcade titles get killed without a
 * subscription check). String and object queries answer what the process's
 * own signature says, nothing more (wasm_entitlements_objects=0: find nothing,
 * as before). Trust
 * caches: the image's static trust cache (wasm_trustcache.c); code in it is
 * platform code. CoreEntitlements stays unset.
 */
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/systm.h>
#include <kern/kern_types.h>
#include <libkern/amfi/amfi.h>
#include <pexpert/pexpert.h>
#include <kern/startup.h>
#include <security/mac_policy.h>
#include <sys/codesign.h>
#include <sys/ubc_internal.h>   /* struct cs_blob */
#include <sys/proc_internal.h>  /* p_textoff */
#include <sys/vnode.h>
#include <kern/cs_blobs.h>
#include <kern/kalloc.h>

static int wasm_entitlements = 1;
static int wasm_entitlements_trace;   /* boot-arg wasm_entitlements_trace=1: log every query */
static int wasm_entitlements_objects = 1;   /* boot-arg wasm_entitlements_objects=0: no string or object entitlement exists */

/* granted to nobody: they change what the kernel does to the process */
static const char *const wasm_entitlements_never[] = {
	"com.apple.developer.arcade-operations",
	"com.apple.developer.on-demand-install-capable",   /* App Clip: NECP denies its sockets */
	"com.apple.private.custom-x18-abi",                /* changes the x18 ABI */
	"com.apple.developer.media-device-discovery-extension",   /* NECP drops its loopback traffic (127.0.0.1: EHOSTUNREACH) */
};

static bool
wasm_grant(const char *name)
{
	bool grant = wasm_entitlements && name != NULL;
	for (unsigned i = 0; grant && i < sizeof(wasm_entitlements_never) / sizeof(wasm_entitlements_never[0]); i++) {
		if (strcmp(name, wasm_entitlements_never[i]) == 0) {
			grant = false;
		}
	}
	if (wasm_entitlements_trace) {
		printf("xnu-wasm: entitlement %s -> %s (pid %d)\n", name ? name : "(null)", grant ? "yes" : "no", proc_selfpid());
	}
	return grant;
}

static kern_return_t
wasm_query_boolean(const void *os_entitlements __unused, const char *name)
{
	return wasm_grant(name) ? KERN_SUCCESS : KERN_FAILURE;
}

static kern_return_t
wasm_query_boolean_proc(const proc_t proc __unused, const char *name)
{
	return wasm_grant(name) ? KERN_SUCCESS : KERN_FAILURE;
}

/*
 * A process's entitlements, from its main binary's signature: the XML blob,
 * which csblob_get_entitlements() checks against its hash in the code
 * directory (the DER blob next to it needs CoreEntitlements, AMFI's parser).
 * csproc_get_blob() is not used: a process need not be CS_SIGNED here.
 * The vnode is held (iocount) while the blob is read, and the blob is copied:
 * nothing of it outlives the call. No process lock is taken: callers may hold
 * theirs. A copy, NUL-terminated; NULL: no entitlements, or not intact ones.
 */
#define WASM_ENTITLEMENTS_MAX (1024 * 1024)

extern vnode_t proc_getexecutablevnode(proc_t);
extern bool xnu_wasm_entitlement_copy(const char *xml, size_t len, const char *name, void **obj);
extern bool xnu_wasm_entitlement_has_string(const char *xml, size_t len, const char *name, const char *value);

static char *
wasm_entitlements_xml(proc_t p, size_t *size)
{
	void *start = NULL;
	size_t length = 0, n;
	char *copy = NULL;

	if (!wasm_entitlements || !wasm_entitlements_objects || p == PROC_NULL) {
		return NULL;
	}
	vnode_t vp = proc_getexecutablevnode(p);
	if (vp == NULLVP) {
		return NULL;
	}
	struct cs_blob *blob = ubc_cs_blob_get(vp, -1, -1, p->p_textoff);
	if (blob != NULL && csblob_get_entitlements(blob, &start, &length) == 0 && start != NULL &&
	    length > sizeof(CS_GenericBlob) && length <= WASM_ENTITLEMENTS_MAX &&
	    ntohl(((const CS_GenericBlob *)start)->magic) == CSMAGIC_EMBEDDED_ENTITLEMENTS) {
		n = length - sizeof(CS_GenericBlob);
		copy = kalloc_data(n + 1, Z_WAITOK);
		if (copy != NULL) {
			memcpy(copy, (const uint8_t *)start + sizeof(CS_GenericBlob), n);
			copy[n] = 0;
			*size = n + 1;
		}
	}
	vnode_put(vp);
	return copy;
}

/*
 * The os_entitlements variants get cs_blob->csb_entitlements, which is AMFI's
 * object and NULL here (nothing in the kernel calls them): nothing to answer.
 */
static kern_return_t
wasm_query_string(const void *os_entitlements __unused, const char *name __unused, const char *value __unused)
{
	return KERN_FAILURE;
}

static kern_return_t
wasm_query_string_proc(const proc_t proc, const char *name, const char *value)
{
	size_t size = 0;
	char *xml = (name != NULL && value != NULL) ? wasm_entitlements_xml(proc, &size) : NULL;
	bool found = false;

	if (xml != NULL) {
		found = xnu_wasm_entitlement_has_string(xml, size, name, value);
		kfree_data(xml, size);
	}
	if (wasm_entitlements_trace) {
		printf("xnu-wasm: entitlement %s = \"%s\" -> %s (pid %d)\n", name ? name : "(null)", value ? value : "(null)", found ? "yes" : "no", proc_pid(proc));
	}
	return found ? KERN_SUCCESS : KERN_FAILURE;
}

static kern_return_t
wasm_copy_object(const void *os_entitlements __unused, const char *name __unused, void **obj)
{
	*obj = NULL;
	return KERN_FAILURE;
}

/* a reference the caller releases */
static kern_return_t
wasm_copy_object_proc(const proc_t proc, const char *name, void **obj)
{
	size_t size = 0;
	char *xml = name != NULL ? wasm_entitlements_xml(proc, &size) : NULL;

	*obj = NULL;
	if (xml != NULL) {
		(void)xnu_wasm_entitlement_copy(xml, size, name, obj);
		kfree_data(xml, size);
	}
	if (wasm_entitlements_trace) {
		printf("xnu-wasm: entitlement %s as object -> %s (pid %d)\n", name ? name : "(null)", *obj != NULL ? "found" : "absent", proc_pid(proc));
	}
	return *obj != NULL ? KERN_SUCCESS : KERN_FAILURE;
}

static kern_return_t
wasm_adjust_without_monitor(void *os_entitlements __unused, struct cs_blob *blob __unused)
{
	return KERN_SUCCESS;
}

static amfi_t wasm_amfi;

/* wasm_trustcache.c */
extern TCReturn_t xnu_wasm_tc_query(const TrustCacheRuntime_t *, TCQueryType_t, const uint8_t[kTCEntryHashSize], TrustCacheQueryToken_t *);
extern TCReturn_t xnu_wasm_tc_check_uuid(const TrustCacheRuntime_t *, const uint8_t[kUUIDSize], const TrustCache_t **);
extern TCReturn_t xnu_wasm_tc_query_get_type(const TrustCacheQueryToken_t *, TCType_t *);
extern TCReturn_t xnu_wasm_tc_query_get_hash_type(const TrustCacheQueryToken_t *, uint8_t *);
extern TCReturn_t xnu_wasm_tc_query_get_flags(const TrustCacheQueryToken_t *, uint64_t *);
extern TCReturn_t xnu_wasm_tc_query_get_constraint_category(const TrustCacheQueryToken_t *, uint8_t *);
extern bool xnu_wasm_trust_cache_loaded(void);
extern const uint8_t *xnu_wasm_trust_cache_find(const uint8_t cdhash[kTCEntryHashSize]);

void
xnu_wasm_amfi_register(void)
{
	PE_parse_boot_argn("wasm_entitlements", &wasm_entitlements, sizeof(wasm_entitlements));
	PE_parse_boot_argn("wasm_entitlements_trace", &wasm_entitlements_trace, sizeof(wasm_entitlements_trace));
	PE_parse_boot_argn("wasm_entitlements_objects", &wasm_entitlements_objects, sizeof(wasm_entitlements_objects));
	wasm_amfi.OSEntitlements.version = OSENTITLEMENTS_INTERFACE_VERSION;
	wasm_amfi.OSEntitlements.adjustContextWithoutMonitor = wasm_adjust_without_monitor;
	wasm_amfi.OSEntitlements.queryEntitlementBoolean = wasm_query_boolean;
	wasm_amfi.OSEntitlements.queryEntitlementBooleanWithProc = wasm_query_boolean_proc;
	wasm_amfi.OSEntitlements.queryEntitlementString = wasm_query_string;
	wasm_amfi.OSEntitlements.queryEntitlementStringWithProc = wasm_query_string_proc;
	wasm_amfi.OSEntitlements.copyEntitlementAsOSObject = wasm_copy_object;
	wasm_amfi.OSEntitlements.copyEntitlementAsOSObjectWithProc = wasm_copy_object_proc;
	/* the static trust cache (wasm_trustcache.c, docs/code-signing.md) */
	wasm_amfi.TrustCache.version = 3;
	wasm_amfi.TrustCache.query = xnu_wasm_tc_query;
	wasm_amfi.TrustCache.checkRuntimeForUUID = xnu_wasm_tc_check_uuid;
	wasm_amfi.TrustCache.queryGetTCType = xnu_wasm_tc_query_get_type;
	wasm_amfi.TrustCache.queryGetHashType = xnu_wasm_tc_query_get_hash_type;
	wasm_amfi.TrustCache.queryGetFlags = xnu_wasm_tc_query_get_flags;
	wasm_amfi.TrustCache.queryGetConstraintCategory = xnu_wasm_tc_query_get_constraint_category;
	amfi_interface_register(&wasm_amfi);
}

/*
 * AMFI's policy syscalls (__mac_syscall("AMFI", ...)), which libSystem and
 * dyld make. Call 90 is amfi_check_dyld_policy_self(in, &out): which dyld
 * features this process may use; without an answer dyld picks the most
 * restrictive policy (no @executable_path, no DYLD_* variables), and e.g.
 * the Command Line Tools' python3 (@executable_path/../Python3) cannot load.
 * Developer-VM policy: everything allowed.
 */
#define WASM_AMFI_DYLD_POLICY 90
/*
 * Call 102: launch constraint / lightweight code requirement match
 * (libxpc's amfi_launch_constraint_matches_process: XPC peer requirements).
 * Its argument (0x40 bytes): audit token, constraint pointer and u32 size at
 * +0x20/+0x28, result pointer and u32 size at +0x30/+0x38; the result is a
 * u32 error code (0: AICMR_MATCH) and a message. ENOTSUP left the caller's
 * zeroed result saying "match" while the call said "no match": libxpc's
 * assertion `matched == (match_result.error_code == AICMR_MATCH)` aborted
 * AirPlayXPCHelper on every launch. Developer-VM policy: every constraint matches.
 */
#define WASM_AMFI_LWCR_MATCH 102
#define WASM_AMFI_DYLD_ALLOW_ALL 0x1ffULL   /* AMFI_DYLD_OUTPUT_ALLOW_* bits 0..8 (dyld DyldProcessConfig.cpp) */

int wasm_mac_trace;
extern void xnu_wasm_unimpl(const char *fmt, ...) __printflike(1, 2);   /* wasm_unimpl.c */
static int
wasm_amfi_syscall(struct proc *p __unused, int call, user_addr_t arg)
{
	if (wasm_mac_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: %s: __mac_syscall(AMFI, %d)%s\n", name, call,
		    call == WASM_AMFI_DYLD_POLICY || call == WASM_AMFI_LWCR_MATCH ? "" : " -> ENOTSUP");
	}
	if (call == WASM_AMFI_DYLD_POLICY) {
		struct { uint64_t in_flags; uint64_t out_ptr; } a;
		int error = copyin(arg, &a, sizeof(a));
		if (error) {
			return error;
		}
		uint64_t out = WASM_AMFI_DYLD_ALLOW_ALL;
		return copyout(&out, (user_addr_t)a.out_ptr, sizeof(out));
	}
	if (call == WASM_AMFI_LWCR_MATCH) {
		struct { uint8_t token[32]; uint64_t lwcr; uint32_t lwcr_size, pad0; uint64_t result; uint32_t result_size, pad1; } a;
		int error = copyin(arg, &a, sizeof(a));
		if (error) {
			return error;
		}
		uint32_t match = 0;   /* AICMR_MATCH */
		return a.result != 0 && a.result_size >= sizeof(match) ? copyout(&match, (user_addr_t)a.result, sizeof(match)) : 0;
	}
	xnu_wasm_unimpl("__mac_syscall(AMFI, %d) (ENOTSUP)", call);
	return ENOTSUP;
}

/*
 * Privileges (priv_check_cred): root has them all; for other users the
 * Sandbox kext grants each to processes holding its entitlement (e.g.
 * PRIV_WORK_INTERVAL <- com.apple.private.kernel.work-interval). Every
 * entitlement is granted here, so every privilege is too: WindowServer
 * (_windowserver) failed work_interval_create (EPERM) and dereferenced the
 * NULL work interval in WSInitialize. boot-arg wasm_priv_trace=1 logs grants.
 */
static int wasm_priv_trace;
static int
wasm_priv_grant(kauth_cred_t cred __unused, int priv)
{
	if (wasm_priv_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: privilege %d granted to %s (pid %d)\n", priv, name, proc_selfpid());
	}
	return wasm_entitlements ? 0 : EPERM;
}

/*
 * Code signatures: AMFI marks a validated blob CS_SIGNED (with its signer
 * type) in this hook. Without it no process is CS_SIGNED, csproc_get_blob()
 * finds nothing and csops(CS_OPS_ENTITLEMENTS_BLOB / DER_ENTITLEMENTS_BLOB /
 * CDHASH / VALIDATION_CATEGORY) fail with EBADEXEC: Security's SecTask could
 * not read any process's entitlements (syspolicyd: CloudKit "Couldn't fetch
 * client entitlements ... Code=85", then an uncaught CKException). The DER
 * entitlements csops returns are the binary's own, from its signature.
 */
/*
 * AMFI's verdict on a code signature XNU has parsed and hash-checked (its
 * code directory and page hashes are XNU's own business): accepted code is
 * CS_SIGNED, and code whose cdhash is in the static trust cache is platform
 * code (CS_PLATFORM_BINARY), as on a Mac (docs/code-signing.md). The rest of
 * AMFI's policy flags (CS_HARD, CS_KILL, CS_RESTRICT, CS_REQUIRE_LV) stay
 * off: no process is killed over a page or a library it loads.
 * boot-arg wasm_cs_signed: -1 (default) on when the static trust cache is
 * loaded; 1 always; 0 never (the kernel's status then says CS_VALID only).
 */
static int wasm_cs_signed = -1;
static int
wasm_vnode_check_signature(struct vnode *vp __unused, struct label *label __unused, cpu_type_t cpu_type __unused,
    struct cs_blob *cs_blob, unsigned int *cs_flags, unsigned int *signer_type __unused, int flags __unused,
    unsigned int platform __unused, char **fatal_failure_desc __unused, size_t *fatal_failure_desc_len __unused)
{
	if (wasm_cs_signed == 0 || (wasm_cs_signed < 0 && !xnu_wasm_trust_cache_loaded())) {
		return 0;
	}
	*cs_flags |= CS_SIGNED;
	if (cs_blob != NULL && xnu_wasm_trust_cache_find(csblob_get_cdhash(cs_blob)) != NULL) {
		*cs_flags |= CS_PLATFORM_BINARY;
	}
	if (cs_blob != NULL && cs_blob->csb_entitlements_blob != NULL) {
		*cs_flags |= CS_ENTITLEMENTS_VALIDATED;
	}
	return 0;
}

static struct mac_policy_ops wasm_amfi_ops = {
	.mpo_policy_syscall = wasm_amfi_syscall,
	.mpo_priv_grant = wasm_priv_grant,
	/*
	 * (CS_SIGNED for every process once seemed to corrupt launchd's heap; the
	 * cause is not established. Four multi-user runs with and without it are in
	 * agent-log.md, "Signing A/B": launchd lived in all four, at most 25 min,
	 * on a kernel whose constants kwemu's stack could overwrite.)
	 */
	.mpo_vnode_check_signature = wasm_vnode_check_signature,
};
static struct mac_policy_conf wasm_amfi_conf = {
	.mpc_name = "AMFI",
	.mpc_fullname = "xnu-wasm interim AMFI (developer-VM policy)",
	.mpc_ops = &wasm_amfi_ops,
};
static mac_policy_handle_t wasm_amfi_handle;

static void
wasm_amfi_policy_register(void)
{
	PE_parse_boot_argn("wasm_mac_trace", &wasm_mac_trace, sizeof(wasm_mac_trace));
	PE_parse_boot_argn("wasm_priv_trace", &wasm_priv_trace, sizeof(wasm_priv_trace));
	PE_parse_boot_argn("wasm_cs_signed", &wasm_cs_signed, sizeof(wasm_cs_signed));
	int error = mac_policy_register(&wasm_amfi_conf, &wasm_amfi_handle, NULL);
	printf("xnu-wasm: interim AMFI policy registered (%d)\n", error);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_amfi_policy_register);
