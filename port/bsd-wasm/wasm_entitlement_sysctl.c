/*
 * sysctl kern.wasm_entitlement, for tests (boot-arg wasm_entitlements_trace=1,
 * root): write "PID NAME [VALUE]", read what AMFI's interface
 * (wasm_amfi.c) answers for that process: the boolean query, the string query
 * for VALUE, and the object, serialized. "xml TEXT": what the kernel's plist
 * parser makes of TEXT.
 */
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/systm.h>
#include <kern/kalloc.h>
#include <libkern/amfi/amfi.h>
#include <pexpert/pexpert.h>

extern void xnu_wasm_xml_test(const char *xml, size_t len, char *out, size_t size);
extern bool xnu_wasm_object_serialize(void *obj, char *out, size_t size);   /* XNUWasmEntitlements.cpp; releases obj */

static int
wasm_entitlement_sysctl SYSCTL_HANDLER_ARGS
{
#pragma unused(oidp, arg1, arg2)
	int trace = 0, pid = 0;
	char in[256], *name, *value, *c;
	const size_t osize = 8192;

	if (!PE_parse_boot_argn("wasm_entitlements_trace", &trace, sizeof(trace)) || !trace) {
		return EPERM;
	}
	if (req->newptr == USER_ADDR_NULL || req->newlen == 0 || req->newlen >= sizeof(in)) {
		return EINVAL;
	}
	int error = SYSCTL_IN(req, in, req->newlen);
	if (error) {
		return error;
	}
	in[req->newlen] = 0;
	if (strncmp(in, "xml ", 4) == 0) {
		char *r = kalloc_data(osize, Z_WAITOK | Z_ZERO);
		xnu_wasm_xml_test(in + 4, strlen(in + 4) + 1, r, osize);
		error = SYSCTL_OUT(req, r, strlen(r) + 1);
		kfree_data(r, osize);
		return error;
	}
	for (c = in; *c >= '0' && *c <= '9' && pid < 1000000; c++) {
		pid = pid * 10 + (*c - '0');
	}
	if (*c++ != ' ') {
		return EINVAL;
	}
	name = c;
	value = strchr(name, ' ');
	if (value != NULL) {
		*value++ = 0;
	}
	proc_t p = proc_find(pid);
	if (p == PROC_NULL) {
		return ESRCH;
	}
	void *obj = NULL;
	bool b = amfi->OSEntitlements.queryEntitlementBooleanWithProc(p, name) == KERN_SUCCESS;
	bool str = value != NULL && amfi->OSEntitlements.queryEntitlementStringWithProc(p, name, value) == KERN_SUCCESS;
	bool o = amfi->OSEntitlements.copyEntitlementAsOSObjectWithProc(p, name, &obj) == KERN_SUCCESS;
	proc_rele(p);

	char *out = kalloc_data(osize, Z_WAITOK | Z_ZERO);
	int n = snprintf(out, osize, "bool=%d string=%d object=", b, str);
	if (!o) {
		strlcpy(out + n, "absent", osize - n);
	} else if (!xnu_wasm_object_serialize(obj, out + n, osize - n)) {
		strlcpy(out + n, "(too long)", osize - n);
	}
	error = SYSCTL_OUT(req, out, strlen(out) + 1);
	kfree_data(out, osize);
	return error;
}

SYSCTL_PROC(_kern, OID_AUTO, wasm_entitlement, CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0,
    wasm_entitlement_sysctl, "A", "entitlement query for tests: PID NAME [VALUE]");
