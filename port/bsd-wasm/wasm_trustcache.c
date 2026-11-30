/*
 * The static trust cache, as AMFI's libTrustCache serves it on a Mac
 * (docs/code-signing.md). make-disk writes the cdhashes of every signed
 * Mach-O and dyld shared cache file of the image to WASM_TC_PATH
 * (tools/xnu-amfi/mk-trustcache.py: Apple's trust cache format, version 1 or
 * 2); bsd_init loads it once the root volume is mounted (patches/xnu 0042),
 * before launchd's exec. The kernel's own trust cache queries (the shared
 * region's "in trust cache" check, exec) reach it through the AMFI
 * interface's TrustCache functions (wasm_amfi.c registers these), and the
 * AMFI policy's signature check marks code whose cdhash is here as platform
 * code (CS_PLATFORM_BINARY), as AMFI does.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/vnode.h>
#include <sys/vnode_internal.h>   /* vnode_size */
#include <sys/fcntl.h>
#include <sys/kauth.h>
#include <sys/proc.h>
#include <kern/kalloc.h>
#include <libkern/amfi/amfi.h>
#include <pexpert/pexpert.h>

#define WASM_TC_PATH "/System/Library/xnu-wasm/StaticTrustCache"
#define WASM_TC_MAX (64u << 20)

struct wasm_tc_header {
	uint32_t version;
	uint8_t uuid[16];
	uint32_t num_entries;
} __attribute__((packed));

/* version 1: cdhash, hash type, flags; version 2 adds constraint category + reserved */
static const uint8_t *wasm_tc_entries;
static uint32_t wasm_tc_count, wasm_tc_entry_size;
static uint8_t wasm_tc_uuid[16];
static TrustCache_t wasm_tc_module;

bool
xnu_wasm_trust_cache_loaded(void)
{
	return wasm_tc_entries != NULL;
}

void
xnu_wasm_trust_cache_load(void)
{
	vfs_context_t ctx = vfs_context_kernel();
	vnode_t vp = NULLVP;
	off_t size = 0;
	uint8_t *buf = NULL;
	int resid = 0;
	int error = vnode_open(WASM_TC_PATH, FREAD, 0, 0, &vp, ctx);
	if (error) {
		printf("xnu-wasm: no static trust cache (%s: %d): no code is platform code\n", WASM_TC_PATH, error);
		return;
	}
	error = vnode_size(vp, &size, ctx);
	if (error || size < (off_t)sizeof(struct wasm_tc_header) || size > WASM_TC_MAX) {
		printf("xnu-wasm: static trust cache: bad size %lld (%d)\n", (long long)size, error);
		goto out;
	}
	buf = kalloc_data((vm_size_t)size, Z_WAITOK | Z_ZERO);   /* large: no Z_NOFAIL */
	if (buf == NULL) {
		printf("xnu-wasm: static trust cache: no memory for %lld bytes\n", (long long)size);
		goto out;
	}
	error = vn_rdwr(UIO_READ, vp, (caddr_t)buf, (int)size, 0, UIO_SYSSPACE, IO_NOAUTH,
	    vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
	if (error || resid != 0) {
		printf("xnu-wasm: static trust cache: read failed (%d, %d left)\n", error, resid);
		goto out;
	}
	const struct wasm_tc_header *h = (const struct wasm_tc_header *)buf;
	uint32_t esize = h->version == 1 ? 22 : h->version == 2 ? 24 : 0;
	if (esize == 0 || (uint64_t)h->num_entries * esize + sizeof(*h) > (uint64_t)size) {
		printf("xnu-wasm: static trust cache: version %u, %u entries do not fit %lld bytes\n",
		    h->version, h->num_entries, (long long)size);
		goto out;
	}
	memcpy(wasm_tc_uuid, h->uuid, sizeof(wasm_tc_uuid));
	wasm_tc_entry_size = esize;
	wasm_tc_count = h->num_entries;
	wasm_tc_module.tc_data = buf;
	wasm_tc_module.tc_length = (size_t)size;
	wasm_tc_entries = buf + sizeof(*h);
	buf = NULL;   /* kept for the kernel's lifetime */
	printf("xnu-wasm: static trust cache: %u cdhashes (version %u)\n", wasm_tc_count, h->version);
out:
	if (buf != NULL) {
		kfree_data(buf, (vm_size_t)size);
	}
	vnode_close(vp, FREAD, ctx);
}

/* The entry for `cdhash` (binary search: make-disk sorts them), or NULL. */
const uint8_t *
xnu_wasm_trust_cache_find(const uint8_t cdhash[kTCEntryHashSize])
{
	if (wasm_tc_entries == NULL || cdhash == NULL) {
		return NULL;
	}
	uint32_t lo = 0, hi = wasm_tc_count;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		const uint8_t *e = wasm_tc_entries + (size_t)mid * wasm_tc_entry_size;
		int c = memcmp(cdhash, e, kTCEntryHashSize);
		if (c == 0) {
			return e;
		}
		if (c < 0) {
			hi = mid;
		} else {
			lo = mid + 1;
		}
	}
	return NULL;
}

/* libTrustCache's query interface over the static trust cache (amfi->TrustCache.*) */
TCReturn_t
xnu_wasm_tc_query(const TrustCacheRuntime_t *rt __unused, TCQueryType_t type,
    const uint8_t cdhash[kTCEntryHashSize], TrustCacheQueryToken_t *token)
{
	const uint8_t *e = (type == kTCQueryTypeLoadable) ? NULL : xnu_wasm_trust_cache_find(cdhash);
	if (e == NULL) {
		return (TCReturn_t){ .error = kTCReturnNotFound };
	}
	if (token != NULL) {
		token->trustCache = &wasm_tc_module;
		token->trustCacheEntry = e;
	}
	return (TCReturn_t){ .error = kTCReturnSuccess };
}

TCReturn_t
xnu_wasm_tc_check_uuid(const TrustCacheRuntime_t *rt __unused, const uint8_t uuid[kUUIDSize],
    const TrustCache_t **tc)
{
	if (wasm_tc_entries == NULL || uuid == NULL || memcmp(uuid, wasm_tc_uuid, kUUIDSize) != 0) {
		return (TCReturn_t){ .error = kTCReturnNotFound };
	}
	if (tc != NULL) {
		*tc = &wasm_tc_module;
	}
	return (TCReturn_t){ .error = kTCReturnSuccess };
}

TCReturn_t
xnu_wasm_tc_query_get_type(const TrustCacheQueryToken_t *token, TCType_t *type)
{
	if (token == NULL || token->trustCache != &wasm_tc_module || type == NULL) {
		return (TCReturn_t){ .error = kTCReturnError };
	}
	*type = kTCTypeStatic;
	return (TCReturn_t){ .error = kTCReturnSuccess };
}

TCReturn_t
xnu_wasm_tc_query_get_hash_type(const TrustCacheQueryToken_t *token, uint8_t *hash_type)
{
	if (token == NULL || token->trustCacheEntry == NULL || hash_type == NULL) {
		return (TCReturn_t){ .error = kTCReturnError };
	}
	*hash_type = ((const uint8_t *)token->trustCacheEntry)[20];
	return (TCReturn_t){ .error = kTCReturnSuccess };
}

TCReturn_t
xnu_wasm_tc_query_get_flags(const TrustCacheQueryToken_t *token, uint64_t *flags)
{
	if (token == NULL || token->trustCacheEntry == NULL || flags == NULL) {
		return (TCReturn_t){ .error = kTCReturnError };
	}
	*flags = ((const uint8_t *)token->trustCacheEntry)[21];
	return (TCReturn_t){ .error = kTCReturnSuccess };
}

TCReturn_t
xnu_wasm_tc_query_get_constraint_category(const TrustCacheQueryToken_t *token, uint8_t *category)
{
	if (token == NULL || token->trustCacheEntry == NULL || category == NULL) {
		return (TCReturn_t){ .error = kTCReturnError };
	}
	*category = wasm_tc_entry_size >= 24 ? ((const uint8_t *)token->trustCacheEntry)[22] : 0;
	return (TCReturn_t){ .error = kTCReturnSuccess };
}
