/*
 * Entitlement values as OSObjects, from a signature's XML entitlements
 * (port/bsd-wasm/wasm_amfi.c: a private, NUL-terminated copy). The kernel's
 * own plist parser; anything that is not a dictionary, or does not parse,
 * has no entitlements.
 */
#include <libkern/c++/OSUnserialize.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSSerialize.h>
#include <libkern/c++/OSSharedPtr.h>
#include <IOKit/IOLib.h>

extern "C" bool xnu_wasm_entitlement_copy(const char *xml, size_t len, const char *name, void **obj);
extern "C" bool xnu_wasm_entitlement_has_string(const char *xml, size_t len, const char *name, const char *value);
extern "C" bool xnu_wasm_object_serialize(void *obj, char *out, size_t size);

static OSDictionary *
copy_entitlements(const char *xml, size_t len)
{
	OSString *err = NULL;
	OSObject *o = OSUnserializeXML(xml, len, &err);
	OSDictionary *d = OSDynamicCast(OSDictionary, o);
	if (d == NULL) {
		IOLog("xnu-wasm: entitlements ignored: %s\n", err != NULL ? err->getCStringNoCopy() : o != NULL ? "not a dictionary" : "not a property list");
		OSSafeReleaseNULL(o);
	}
	OSSafeReleaseNULL(err);
	return d;       /* o's reference */
}

extern "C" bool
xnu_wasm_entitlement_copy(const char *xml, size_t len, const char *name, void **obj)
{
	OSDictionary *d = copy_entitlements(xml, len);
	OSObject *v = d != NULL ? d->getObject(name) : NULL;
	if (v != NULL) {
		v->retain();
	}
	OSSafeReleaseNULL(d);
	*obj = v;
	return v != NULL;
}

/* the entitlement is this string, or an array that has it (com.apple.security.fatal-exceptions is an array, and task.c asks for "jit" this way) */
extern "C" bool
xnu_wasm_entitlement_has_string(const char *xml, size_t len, const char *name, const char *value)
{
	OSDictionary *d = copy_entitlements(xml, len);
	OSObject *v = d != NULL ? d->getObject(name) : NULL;
	bool found = false;

	if (OSString *s = OSDynamicCast(OSString, v)) {
		found = s->isEqualTo(value);
	} else if (OSArray *a = OSDynamicCast(OSArray, v)) {
		for (unsigned i = 0; !found && i < a->getCount(); i++) {
			OSString *e = OSDynamicCast(OSString, a->getObject(i));
			found = e != NULL && e->isEqualTo(value);
		}
	}
	OSSafeReleaseNULL(d);
	return found;
}

/* for sysctl kern.wasm_entitlement; takes the caller's reference */
extern "C" bool
xnu_wasm_object_serialize(void *obj, char *out, size_t size)
{
	OSObject *o = (OSObject *)obj;
	OSSerialize *s = OSSerialize::withCapacity(1024);
	bool ok = s != NULL && o->serialize(s) && strlcpy(out, s->text(), size) < size;
	OSSafeReleaseNULL(s);
	OSSafeReleaseNULL(o);
	return ok;
}

extern "C" void
xnu_wasm_xml_test(const char *xml, size_t len, char *out, size_t size)
{
	OSString *err = NULL;
	OSObject *o = OSUnserializeXML(xml, len, &err);
	if (o == NULL) {
		snprintf(out, size, "error: %s", err != NULL ? err->getCStringNoCopy() : "(none)");
	} else if (!xnu_wasm_object_serialize(o, out, size)) {
		strlcpy(out, "(too long)", size);
	}
	OSSafeReleaseNULL(err);
}
