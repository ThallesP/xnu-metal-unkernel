/*
 * xnu-inputd: the page's keyboard and pointer, into macOS. Reads event
 * records from the kernel's XNUWasmInput (port/iokit-wasm/XNUWasmInput.cpp,
 * which takes them from the host) and posts them with Quartz Event Services
 * (CGEventPost to the HID event tap), so WindowServer sees them as it sees a
 * real keyboard and mouse. A LaunchDaemon (scripts/make-disk.sh installs it
 * on images with WindowServer).
 *   cc -arch arm64e -O2 -o xnu-inputd tools/guest/xnu-inputd.c -framework IOKit -framework CoreGraphics -framework CoreFoundation
 *   xnu-inputd [-v]   (-v: log every event to stderr; -n: log only, post nothing)
 */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/IOKitLib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct rec {        /* XNUWasmInput.cpp's record */
	uint8_t type, flags;
	uint16_t code;
	int32_t x, y, reserved;
};
enum { KEY_DOWN = 1, KEY_UP, POINTER, BUTTON_DOWN, BUTTON_UP, SCROLL };

static int verbose, dry;
static CGPoint cursor;
static int buttons;   /* bit n: button n held */

static CGEventFlags
cg_flags(uint8_t f)
{
	CGEventFlags r = 0;
	if (f & 1) r |= kCGEventFlagMaskShift;
	if (f & 2) r |= kCGEventFlagMaskControl;
	if (f & 4) r |= kCGEventFlagMaskAlternate;
	if (f & 8) r |= kCGEventFlagMaskCommand;
	if (f & 16) r |= kCGEventFlagMaskAlphaShift;
	return r;
}

static int
is_modifier(uint16_t vk)   /* kVK_Command .. kVK_RightControl, kVK_Function */
{
	return (vk >= 0x36 && vk <= 0x3e) || vk == 0x3f;
}

static void
post(CGEventRef e)
{
	if (e == NULL) {
		return;
	}
	CGEventPost(kCGHIDEventTap, e);
	CFRelease(e);
}

static void
handle(const struct rec *r)
{
	if (verbose) {
		fprintf(stderr, "xnu-inputd: type %u flags 0x%x code %u x %d y %d\n", r->type, r->flags, r->code, r->x, r->y);
	}
	if (dry) {
		return;   /* -n: no CoreGraphics at all (creating an event already connects to WindowServer) */
	}
	CGEventRef e = NULL;
	switch (r->type) {
	case KEY_DOWN:
	case KEY_UP:
		e = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)r->code, r->type == KEY_DOWN);
		if (e != NULL) {
			if (is_modifier(r->code)) {
				CGEventSetType(e, kCGEventFlagsChanged);
			}
			CGEventSetFlags(e, cg_flags(r->flags));
		}
		post(e);
		return;
	case POINTER: {
		cursor = CGPointMake(r->x, r->y);
		CGEventType t = (buttons & 1) ? kCGEventLeftMouseDragged : (buttons & 2) ? kCGEventRightMouseDragged :
		    (buttons & ~3) ? kCGEventOtherMouseDragged : kCGEventMouseMoved;
		CGMouseButton b = (buttons & 1) ? kCGMouseButtonLeft : (buttons & 2) ? kCGMouseButtonRight : kCGMouseButtonCenter;
		e = CGEventCreateMouseEvent(NULL, t, cursor, b);
		break;
	}
	case BUTTON_DOWN:
	case BUTTON_UP: {
		int down = r->type == BUTTON_DOWN, n = r->code > 31 ? 31 : r->code;
		buttons = down ? (buttons | (1 << n)) : (buttons & ~(1 << n));
		CGEventType t = n == 0 ? (down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp) :
		    n == 1 ? (down ? kCGEventRightMouseDown : kCGEventRightMouseUp) : (down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp);
		e = CGEventCreateMouseEvent(NULL, t, cursor, n == 0 ? kCGMouseButtonLeft : n == 1 ? kCGMouseButtonRight : (CGMouseButton)n);
		break;
	}
	case SCROLL:
		/* lines * 100 from the page; CG wants pixels for smooth scrolling: 1 line ~ 10 px */
		e = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, (int32_t)(-r->y / 10), (int32_t)(-r->x / 10));
		break;
	default:
		return;
	}
	if (e != NULL) {
		CGEventSetFlags(e, cg_flags(r->flags));
	}
	post(e);
}

int
main(int argc, char **argv)
{
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-v")) verbose = 1;
		else if (!strcmp(argv[i], "-n")) dry = verbose = 1;
	}
	io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceNameMatching("XNUWasmInput"));
	if (!svc) {
		fprintf(stderr, "xnu-inputd: no XNUWasmInput in the registry\n");
		return 1;
	}
	io_connect_t conn = 0;
	kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &conn);
	IOObjectRelease(svc);
	if (kr != KERN_SUCCESS) {
		fprintf(stderr, "xnu-inputd: IOServiceOpen: 0x%x\n", kr);
		return 1;
	}
	if (verbose) {
		fprintf(stderr, "xnu-inputd: reading events%s\n", dry ? " (not posting)" : "");
	}
	for (;;) {
		struct rec buf[64];
		size_t size = sizeof(buf);
		kr = IOConnectCallStructMethod(conn, 0, NULL, 0, buf, &size);
		if (kr != KERN_SUCCESS) {
			fprintf(stderr, "xnu-inputd: read: 0x%x\n", kr);
			sleep(1);
			continue;
		}
		for (size_t i = 0; i < size / sizeof(buf[0]); i++) {
			handle(&buf[i]);
		}
	}
}
