/*
 * GUI input from the host as a standard HID device: the page's (or Node's)
 * keyboard and pointer events become HID input reports of a composite
 * keyboard + absolute pointer, and Apple's own HID stack takes it from there
 * (IOHIDFamily built into the kernel, tools/xnu-hid: IOHIDDevice ->
 * IOHIDInterface -> IOHIDEventDriver -> IOHIDEventService -> the user-space
 * IOHIDEventSystem in WindowServer/hidd). No HID event layout is written here.
 *
 * XNUWasmHIDDevice polls the host's queue (host import input_events, the
 * records web/main.mjs writes) every 8 ms on its work loop, like a USB HID
 * device's 8 ms interrupt endpoint, and turns each record into a report.
 *
 * Record (16 bytes, little-endian):
 *   u8 type   1 key down, 2 key up (code = HID usage on the keyboard page 7,
 *             web/keymap.mjs from KeyboardEvent.code),
 *             3 pointer at (x, y) display pixels, 4 button down, 5 button up
 *             (code = button: 0 left, 1 right, 2 middle), 6 scroll (x, y = wheel
 *             deltas in lines * 100)
 *   u8 flags  (unused: modifier keys are keys)
 *   u16 code
 *   i32 x, i32 y, i32 reserved
 *
 * Reports (report descriptor below; the usual USB boot keyboard and a
 * QEMU-usb-tablet-style absolute pointer):
 *   ID 1  keyboard: modifier bits (E0-E7), reserved, 6 key usages
 *   ID 2  pointer: 3 buttons, X, Y (0..32767 across the display), wheel, AC pan
 */
#include <IOKit/IOLib.h>
#include <pexpert/pexpert.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/hid/IOHIDDevice.h>
#include <IOKit/hid/IOHIDInterface.h>
#include <IOKit/hid/IOHIDElement.h>
#include <IOKit/hid/IOHIDKeys.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
__attribute__((import_module("xnu_host"), import_name("input_events")))
extern "C" uint32_t xnu_host_input_events(void *records, uint32_t max);

static constexpr uint32_t kRecordSize = 16, kMaxRecords = 64, kPollMS = 8;

static const uint8_t kReportDescriptor[] = {
	/* keyboard, report 1 */
	0x05, 0x01,        /* Usage Page (Generic Desktop) */
	0x09, 0x06,        /* Usage (Keyboard) */
	0xa1, 0x01,        /* Collection (Application) */
	0x85, 0x01,        /*   Report ID (1) */
	0x05, 0x07,        /*   Usage Page (Keyboard/Keypad) */
	0x19, 0xe0,        /*   Usage Minimum (Left Control) */
	0x29, 0xe7,        /*   Usage Maximum (Right GUI) */
	0x15, 0x00,        /*   Logical Minimum (0) */
	0x25, 0x01,        /*   Logical Maximum (1) */
	0x75, 0x01,        /*   Report Size (1) */
	0x95, 0x08,        /*   Report Count (8) */
	0x81, 0x02,        /*   Input (Data, Variable, Absolute): modifiers */
	0x95, 0x01,        /*   Report Count (1) */
	0x75, 0x08,        /*   Report Size (8) */
	0x81, 0x01,        /*   Input (Constant): reserved */
	0x95, 0x05,        /*   Report Count (5) */
	0x75, 0x01,        /*   Report Size (1) */
	0x05, 0x08,        /*   Usage Page (LEDs) */
	0x19, 0x01,        /*   Usage Minimum (Num Lock) */
	0x29, 0x05,        /*   Usage Maximum (Kana) */
	0x91, 0x02,        /*   Output (Data, Variable, Absolute): LEDs */
	0x95, 0x01,        /*   Report Count (1) */
	0x75, 0x03,        /*   Report Size (3) */
	0x91, 0x01,        /*   Output (Constant) */
	0x95, 0x06,        /*   Report Count (6) */
	0x75, 0x08,        /*   Report Size (8) */
	0x15, 0x00,        /*   Logical Minimum (0) */
	0x26, 0xff, 0x00,  /*   Logical Maximum (255) */
	0x05, 0x07,        /*   Usage Page (Keyboard/Keypad) */
	0x19, 0x00,        /*   Usage Minimum (0) */
	0x2a, 0xff, 0x00,  /*   Usage Maximum (255) */
	0x81, 0x00,        /*   Input (Data, Array): keys */
	0xc0,              /* End Collection */
	/* absolute pointer, report 2 */
	0x05, 0x01,        /* Usage Page (Generic Desktop) */
	0x09, 0x02,        /* Usage (Mouse) */
	0xa1, 0x01,        /* Collection (Application) */
	0x85, 0x02,        /*   Report ID (2) */
	0x09, 0x01,        /*   Usage (Pointer) */
	0xa1, 0x00,        /*   Collection (Physical) */
	0x05, 0x09,        /*     Usage Page (Button) */
	0x19, 0x01,        /*     Usage Minimum (1) */
	0x29, 0x03,        /*     Usage Maximum (3) */
	0x15, 0x00,        /*     Logical Minimum (0) */
	0x25, 0x01,        /*     Logical Maximum (1) */
	0x95, 0x03,        /*     Report Count (3) */
	0x75, 0x01,        /*     Report Size (1) */
	0x81, 0x02,        /*     Input (Data, Variable, Absolute) */
	0x95, 0x01,        /*     Report Count (1) */
	0x75, 0x05,        /*     Report Size (5) */
	0x81, 0x01,        /*     Input (Constant) */
	0x05, 0x01,        /*     Usage Page (Generic Desktop) */
	0x09, 0x30,        /*     Usage (X) */
	0x09, 0x31,        /*     Usage (Y) */
	0x15, 0x00,        /*     Logical Minimum (0) */
	0x26, 0xff, 0x7f,  /*     Logical Maximum (32767) */
	0x35, 0x00,        /*     Physical Minimum (0) */
	0x46, 0xff, 0x7f,  /*     Physical Maximum (32767) */
	0x75, 0x10,        /*     Report Size (16) */
	0x95, 0x02,        /*     Report Count (2) */
	0x81, 0x02,        /*     Input (Data, Variable, Absolute) */
	0x05, 0x01,        /*     Usage Page (Generic Desktop) */
	0x09, 0x38,        /*     Usage (Wheel) */
	0x15, 0x81,        /*     Logical Minimum (-127) */
	0x25, 0x7f,        /*     Logical Maximum (127) */
	0x35, 0x00,        /*     Physical Minimum (0) */
	0x45, 0x00,        /*     Physical Maximum (0) */
	0x75, 0x08,        /*     Report Size (8) */
	0x95, 0x01,        /*     Report Count (1) */
	0x81, 0x06,        /*     Input (Data, Variable, Relative) */
	0x05, 0x0c,        /*     Usage Page (Consumer) */
	0x0a, 0x38, 0x02,  /*     Usage (AC Pan) */
	0x95, 0x01,        /*     Report Count (1) */
	0x81, 0x06,        /*     Input (Data, Variable, Relative) */
	0xc0,              /*   End Collection */
	0xc0,              /* End Collection */
};

struct __attribute__((packed)) KeyboardReport { uint8_t id, modifiers, reserved, keys[6]; };
struct __attribute__((packed)) PointerReport { uint8_t id, buttons; uint16_t x, y; int8_t wheel, pan; };

class XNUWasmHIDDevice : public IOHIDDevice
{
	OSDeclareDefaultStructors(XNUWasmHIDDevice);
	IOTimerEventSource *timer;
	IOWorkLoop *loop;
	uint8_t records[kMaxRecords * kRecordSize];
	KeyboardReport kbd;
	PointerReport ptr;
	uint32_t dispW, dispH;
	int scrollAccX, scrollAccY;   /* hundredths of a line not yet sent */
	static void poll(OSObject *owner, IOTimerEventSource *sender);
	void handleRecord(const uint8_t *r);
	void send(const void *report, size_t len);
	void traceElements(const char *when);
public:
	bool handleStart(IOService *provider) APPLE_KEXT_OVERRIDE;
	void handleStop(IOService *provider) APPLE_KEXT_OVERRIDE;
	IOReturn newReportDescriptor(IOMemoryDescriptor **descriptor) const APPLE_KEXT_OVERRIDE;
	OSString *newTransportString() const APPLE_KEXT_OVERRIDE { return OSString::withCString("Virtual"); }
	OSString *newManufacturerString() const APPLE_KEXT_OVERRIDE { return OSString::withCString("xnu-wasm"); }
	OSString *newProductString() const APPLE_KEXT_OVERRIDE { return OSString::withCString("Host Keyboard and Pointer"); }
	OSNumber *newVendorIDNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(0x0627, 32); }  /* QEMU's */
	OSNumber *newProductIDNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(0x0001, 32); }
	OSNumber *newPrimaryUsagePageNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(kHIDPage_GenericDesktop, 32); }
	OSNumber *newPrimaryUsageNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(kHIDUsage_GD_Keyboard, 32); }
	OSNumber *newLocationIDNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(0x14000000, 32); }
	OSNumber *newCountryCodeNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(33, 32); }   /* US: no keyboard setup assistant */
	OSNumber *newReportIntervalNumber() const APPLE_KEXT_OVERRIDE { return OSNumber::withNumber(kPollMS * 1000, 32); }
};
OSDefineMetaClassAndStructors(XNUWasmHIDDevice, IOHIDDevice);

IOReturn
XNUWasmHIDDevice::newReportDescriptor(IOMemoryDescriptor **descriptor) const
{
	IOBufferMemoryDescriptor *d = IOBufferMemoryDescriptor::withBytes(kReportDescriptor, sizeof(kReportDescriptor), kIODirectionNone);
	if (d == NULL) {
		return kIOReturnNoMemory;
	}
	*descriptor = d;
	return kIOReturnSuccess;
}

bool
XNUWasmHIDDevice::handleStart(IOService *provider)
{
	if (!IOHIDDevice::handleStart(provider)) {
		return false;
	}
	bzero(&kbd, sizeof(kbd));
	bzero(&ptr, sizeof(ptr));
	kbd.id = 1;
	ptr.id = 2;
	/* the display's size (XNUWasmDisplay.cpp: boot-arg wasm_fb=WIDTHxHEIGHT, else 1024x768; width a multiple of 16) */
	dispW = 1024;
	dispH = 768;
	char size[32];
	if (PE_parse_boot_argn("wasm_fb", size, sizeof(size))) {
		uint32_t w = 0, h = 0;
		const char *p = size;
		while (*p >= '0' && *p <= '9') {
			w = w * 10 + (uint32_t)(*p++ - '0');
		}
		if (*p == 'x') {
			p++;
		}
		while (*p >= '0' && *p <= '9') {
			h = h * 10 + (uint32_t)(*p++ - '0');
		}
		if (w >= 320 && h >= 200 && w <= 4096 && h <= 4096) {
			dispW = w & ~15u;
			dispH = h;
		}
	}
	loop = IOWorkLoop::workLoop();
	timer = IOTimerEventSource::timerEventSource(this, poll);
	if (loop == NULL || timer == NULL || loop->addEventSource(timer) != kIOReturnSuccess) {
		return false;
	}
	timer->setTimeoutMS(kPollMS);
	xnu_wasm_log("xnu-wasm: HID: host keyboard and pointer (display %ux%u)\n", dispW, dispH);
	return true;
}

void
XNUWasmHIDDevice::handleStop(IOService *provider)
{
	if (timer) {
		timer->cancelTimeout();
		if (loop) {
			loop->removeEventSource(timer);
		}
		OSSafeReleaseNULL(timer);
	}
	OSSafeReleaseNULL(loop);
	IOHIDDevice::handleStop(provider);
}

void
XNUWasmHIDDevice::send(const void *report, size_t len)
{
	IOBufferMemoryDescriptor *m = IOBufferMemoryDescriptor::withBytes(report, len, kIODirectionNone);
	if (m) {
		handleReport(m, kIOHIDReportTypeInput, 0);
		m->release();
	}
}

/* boot-arg wasm_hid_trace=1: after a pointer report, what the kernel's elements of report 2 hold and scale to
 * (the pointer's absolute X and Y came out 0 in its events, 2026-11-30: is the element's value 0, or its scaling?) */
void
XNUWasmHIDDevice::traceElements(const char *when)
{
	static int on = -1, left = 12;
	if (on < 0) {
		uint32_t v = 0;
		on = PE_parse_boot_argn("wasm_hid_trace", &v, sizeof(v)) && v;
	}
	if (!on || left <= 0) {
		return;
	}
	left--;
	OSIterator *it = getClientIterator();
	IOHIDInterface *nub = NULL;
	for (OSObject *o; it && nub == NULL && (o = it->getNextObject());) {
		nub = OSDynamicCast(IOHIDInterface, o);
	}
	OSArray *els = nub ? nub->createMatchingElements(NULL, 0) : NULL;
	for (unsigned i = 0; els && i < els->getCount(); i++) {
		IOHIDElement *e = OSDynamicCast(IOHIDElement, els->getObject(i));
		if (e == NULL || e->getType() > kIOHIDElementTypeInput_ScanCodes || e->getReportID() != 2) {
			continue;
		}
		xnu_wasm_log("xnu-wasm: HID trace %s: report %u page 0x%x usage 0x%x flags 0x%x bits %u logical %u..%u physical %u..%u value 0x%x calibrated 0x%x physical 0x%x\n",
		    when, e->getReportID(), e->getUsagePage(), e->getUsage(), (unsigned)e->getFlags(), e->getReportSize(),
		    e->getLogicalMin(), e->getLogicalMax(), e->getPhysicalMin(), e->getPhysicalMax(), e->getValue(),
		    (unsigned)e->getScaledFixedValue(kIOHIDValueScaleTypeCalibrated), (unsigned)e->getScaledFixedValue(kIOHIDValueScaleTypePhysical));
	}
	OSSafeReleaseNULL(els);
	OSSafeReleaseNULL(it);
}

void
XNUWasmHIDDevice::handleRecord(const uint8_t *r)
{
	uint8_t type = r[0];
	uint16_t code = (uint16_t)(r[2] | (r[3] << 8));
	int32_t x, y;
	memcpy(&x, r + 4, 4);
	memcpy(&y, r + 8, 4);
	switch (type) {
	case 1:
	case 2: {
		bool down = type == 1;
		if (code >= 0xe0 && code <= 0xe7) {
			uint8_t bit = (uint8_t)(1 << (code - 0xe0));
			kbd.modifiers = down ? (kbd.modifiers | bit) : (kbd.modifiers & ~bit);
		} else if (code != 0 && code < 0xe0) {
			int i, free = -1;
			for (i = 0; i < 6 && kbd.keys[i] != code; i++) {
				if (kbd.keys[i] == 0 && free < 0) {
					free = i;
				}
			}
			if (down && i == 6 && free >= 0) {
				kbd.keys[free] = (uint8_t)code;
			} else if (!down && i < 6) {
				kbd.keys[i] = 0;
			}
		}
		send(&kbd, sizeof(kbd));
		break;
	}
	case 3:
		if (x < 0) x = 0;
		if (y < 0) y = 0;
		if ((uint32_t)x >= dispW) x = (int32_t)dispW - 1;
		if ((uint32_t)y >= dispH) y = (int32_t)dispH - 1;
		ptr.x = (uint16_t)((uint64_t)x * 32767 / (dispW > 1 ? dispW - 1 : 1));
		ptr.y = (uint16_t)((uint64_t)y * 32767 / (dispH > 1 ? dispH - 1 : 1));
		ptr.wheel = ptr.pan = 0;
		send(&ptr, sizeof(ptr));
		traceElements("pointer");
		break;
	case 4:
	case 5:
		if (code < 3) {
			uint8_t bit = (uint8_t)(1 << code);
			ptr.buttons = type == 4 ? (ptr.buttons | bit) : (ptr.buttons & ~bit);
		}
		ptr.wheel = ptr.pan = 0;
		send(&ptr, sizeof(ptr));
		break;
	case 6: {
		/* lines * 100 -> whole wheel detents (the page sends deltaMode lines); wheel up = positive */
		scrollAccY += -y;
		scrollAccX += x;
		int dy = scrollAccY / 100, dx = scrollAccX / 100;
		scrollAccY -= dy * 100;
		scrollAccX -= dx * 100;
		if (dy || dx) {
			ptr.wheel = (int8_t)(dy > 127 ? 127 : dy < -127 ? -127 : dy);
			ptr.pan = (int8_t)(dx > 127 ? 127 : dx < -127 ? -127 : dx);
			send(&ptr, sizeof(ptr));
			ptr.wheel = ptr.pan = 0;
		}
		break;
	}
	default:
		break;
	}
}

void
XNUWasmHIDDevice::poll(OSObject *owner, IOTimerEventSource *sender)
{
	XNUWasmHIDDevice *me = (XNUWasmHIDDevice *)owner;
	uint32_t n = xnu_host_input_events(me->records, kMaxRecords);
	for (uint32_t i = 0; i < n; i++) {
		me->handleRecord(me->records + i * kRecordSize);
	}
	sender->setTimeoutMS(kPollMS);
}

extern "C" void
xnu_wasm_input_publish(IOService *parent)
{
	XNUWasmHIDDevice *dev = OSTypeAlloc(XNUWasmHIDDevice);
	if (dev == NULL || !dev->init() || !dev->attach(parent) || !dev->start(parent)) {
		panic("xnu-wasm: cannot create XNUWasmHIDDevice");
	}
	/* IOHIDDevice::start published the device and its IOHIDInterface; IOHIDEventDriver matches the interface */
}
