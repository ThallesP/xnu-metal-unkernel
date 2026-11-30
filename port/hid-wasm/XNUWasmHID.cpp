/*
 * The HID side of the wasm machine: Apple's IOHIDFamily is built into the
 * kernel (tools/xnu-hid; sources from apple-oss-distributions/IOHIDFamily),
 * so this only does what loading the kext would: register its IOKit
 * personalities (from its own Info.plists), which brings up IOHIDSystem on
 * IOResources once IOBSD is published (WindowServer's legacy event shared
 * memory, HIDParameters), IOHIDEventDriver on HID interfaces and the user
 * clients' property mergers; then publish the host's keyboard and pointer as
 * a HID device (XNUWasmHIDDevice.cpp).
 *
 * One personality is ours: on macOS 26 mice are driven by the DriverKit
 * AppleUserHIDEventDriver (user space, not in this kernel); its kernel twin
 * IOHIDEventDriver drives our device, matched on its product.
 */
#include <IOKit/IOService.h>
#include <IOKit/IOCatalogue.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSUnserialize.h>
#include "hid_personalities.gen.h"

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern "C" void xnu_wasm_input_publish(IOService *parent);

static const char kOurPersonalities[] =
    "<array><dict>"
    "<key>CFBundleIdentifier</key><string>__kernel__</string>"
    "<key>IOClass</key><string>IOHIDEventDriver</string>"
    "<key>IOProviderClass</key><string>IOHIDInterface</string>"
    "<key>Product</key><string>Host Keyboard and Pointer</string>"
    "<key>IOProbeScore</key><integer>1000</integer>"
    "</dict></array>";

static void
add_personalities(const char *xml, const char *what)
{
	OSString *err = NULL;
	OSObject *o = OSUnserializeXML(xml, &err);
	OSArray *a = OSDynamicCast(OSArray, o);
	if (a == NULL || !gIOCatalogue->addDrivers(a, true)) {
		xnu_wasm_log("xnu-wasm: HID: %s personalities not added (%s)\n", what, err ? err->getCStringNoCopy() : "?");
	} else {
		xnu_wasm_log("xnu-wasm: HID: %u %s personalities\n", a->getCount(), what);
	}
	OSSafeReleaseNULL(o);
	OSSafeReleaseNULL(err);
}

/* XNUWasmPlatform::start -> here */
extern "C" void
xnu_wasm_hid_publish(IOService *parent)
{
	add_personalities(kHIDPersonalities, "IOHIDFamily");
	add_personalities(kOurPersonalities, "host-device");
	xnu_wasm_input_publish(parent);
}
