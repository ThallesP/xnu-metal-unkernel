/*
 * Interim AMFI. AppleMobileFileIntegrity (closed kext) answers the kernel's
 * entitlement queries and owns code-signing policy. This stands in for its
 * OSEntitlements interface with a developer-VM policy: every boolean
 * entitlement is granted to every process (boot-arg wasm_entitlements=0 to
 * deny them all instead), except the ones that make the kernel treat a
 * process as something it is not (Arcade titles get killed without a
 * subscription check); string and object queries find nothing. Trust
 * caches and CoreEntitlements stay unset (kern_trustcache.c skips them).
 */
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/systm.h>
#include <kern/kern_types.h>
#include <libkern/amfi/amfi.h>
#include <pexpert/pexpert.h>

static int wasm_entitlements = 1;

/* granted to nobody: they change what the kernel does to the process */
static const char *const wasm_entitlements_never[] = {
	"com.apple.developer.arcade-operations",
};

static bool
wasm_grant(const char *name)
{
	if (!wasm_entitlements || name == NULL) {
		return false;
	}
	for (unsigned i = 0; i < sizeof(wasm_entitlements_never) / sizeof(wasm_entitlements_never[0]); i++) {
		if (strcmp(name, wasm_entitlements_never[i]) == 0) {
			return false;
		}
	}
	return true;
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

static kern_return_t
wasm_query_string(const void *os_entitlements __unused, const char *name __unused, const char *value __unused)
{
	return KERN_FAILURE;
}

static kern_return_t
wasm_query_string_proc(const proc_t proc __unused, const char *name __unused, const char *value __unused)
{
	return KERN_FAILURE;
}

static kern_return_t
wasm_copy_object(const void *os_entitlements __unused, const char *name __unused, void **obj)
{
	*obj = NULL;
	return KERN_FAILURE;
}

static kern_return_t
wasm_copy_object_proc(const proc_t proc __unused, const char *name __unused, void **obj)
{
	*obj = NULL;
	return KERN_FAILURE;
}

static kern_return_t
wasm_adjust_without_monitor(void *os_entitlements __unused, struct cs_blob *blob __unused)
{
	return KERN_SUCCESS;
}

static amfi_t wasm_amfi;

void
xnu_wasm_amfi_register(void)
{
	PE_parse_boot_argn("wasm_entitlements", &wasm_entitlements, sizeof(wasm_entitlements));
	wasm_amfi.OSEntitlements.version = OSENTITLEMENTS_INTERFACE_VERSION;
	wasm_amfi.OSEntitlements.adjustContextWithoutMonitor = wasm_adjust_without_monitor;
	wasm_amfi.OSEntitlements.queryEntitlementBoolean = wasm_query_boolean;
	wasm_amfi.OSEntitlements.queryEntitlementBooleanWithProc = wasm_query_boolean_proc;
	wasm_amfi.OSEntitlements.queryEntitlementString = wasm_query_string;
	wasm_amfi.OSEntitlements.queryEntitlementStringWithProc = wasm_query_string_proc;
	wasm_amfi.OSEntitlements.copyEntitlementAsOSObject = wasm_copy_object;
	wasm_amfi.OSEntitlements.copyEntitlementAsOSObjectWithProc = wasm_copy_object_proc;
	amfi_interface_register(&wasm_amfi);
}
