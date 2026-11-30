/*
 * The guest's HID path end to end without WindowServer: this process hosts
 * its own IOHIDEventSystem (what WindowServer does: IOKit.framework's event
 * system, its service plug-ins from /System/Library/HIDPlugins, matched to the
 * kernel's IOHIDEventService objects) and prints the services it finds and
 * every event they deliver. It needs WindowServer's HID entitlements (hidprobe.entitlements:
 * IOHIDEventServiceUserClient refuses tasks without com.apple.hid.system.user-access-service).
 *   clang -arch arm64e -o hidprobe hidprobe.c -framework IOKit -framework CoreFoundation
 *   hidprobe [seconds | open]
 * Lines: "hidprobe: service ..." per service, "hidprobe: event T type ..." per
 * event (children indented), "hidprobe: done N events".
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>

typedef struct __IOHIDEvent *IOHIDEventRef;
typedef struct __IOHIDEventSystem *IOHIDEventSystemRef;
typedef struct __IOHIDService *IOHIDServiceRef;
typedef void (*IOHIDEventCallback)(void *target, void *refcon, IOHIDServiceRef sender, IOHIDEventRef event);
extern IOHIDEventSystemRef IOHIDEventSystemCreate(CFAllocatorRef);
extern boolean_t IOHIDEventSystemOpen(IOHIDEventSystemRef, IOHIDEventCallback, void *, void *, void *);
extern CFArrayRef IOHIDEventSystemCopyServices(IOHIDEventSystemRef, CFDictionaryRef);
extern CFTypeRef IOHIDServiceCopyProperty(IOHIDServiceRef, CFStringRef);
extern uint32_t IOHIDEventGetType(IOHIDEventRef);
extern CFIndex IOHIDEventGetIntegerValue(IOHIDEventRef, uint32_t);
extern double IOHIDEventGetFloatValue(IOHIDEventRef, uint32_t);
extern CFArrayRef IOHIDEventGetChildren(IOHIDEventRef);
extern uint32_t IOHIDEventGetEventFlags(IOHIDEventRef);
extern double IOHIDEventGetDoubleValue(IOHIDEventRef, uint32_t);
extern CFDataRef IOHIDEventCreateData(CFAllocatorRef, IOHIDEventRef);

extern IOHIDEventRef IOHIDEventCreateWithBytes(CFAllocatorRef, const uint8_t *, CFIndex);
extern void IOHIDEventSetEventFlags(IOHIDEventRef, uint32_t);

/* an absolute pointer event as the kernel's queue carries it (28 bytes, then the event: size, type, options, depth, x, y), size 32 and 48 */
static void parsecheck(void)
{
	for (uint32_t sz = 32; sz <= 48; sz += 16) {
		uint8_t b[28 + 48] = { 0 };
		uint32_t w[] = { 1, 0, 0, 0, 1, 0, 1, sz, 17, 1, 0, 0x1904, 0x215e };
		memcpy(b, w, sizeof(w));
		IOHIDEventRef r = IOHIDEventCreateWithBytes(NULL, b, 28 + sz);
		printf("hidprobe: parse size %u: %s X %.5f Y %.5f\n", sz, r ? "event" : "rejected", r ? IOHIDEventGetDoubleValue(r, (17 << 16) | 0) : 0.0, r ? IOHIDEventGetDoubleValue(r, (17 << 16) | 1) : 0.0);
	}
}

static int count;

static void show(IOHIDEventRef e, int depth)
{
	uint32_t t = IOHIDEventGetType(e);
	printf("hidprobe: %*sevent %u", depth * 2, "", t);
	for (uint32_t i = 0; i < 4; i++) printf(" i%u=%ld", i, (long)IOHIDEventGetIntegerValue(e, (t << 16) | i));
	for (uint32_t i = 0; i < 2; i++) printf(" f%u=%.4f", i, IOHIDEventGetFloatValue(e, (t << 16) | i));
	printf(" flags=0x%x d0=%.5f d1=%.5f", IOHIDEventGetEventFlags(e), IOHIDEventGetDoubleValue(e, (t << 16) | 0), IOHIDEventGetDoubleValue(e, (t << 16) | 1));
	if (t == 17 && depth == 0) {   /* pointer: the serialized bytes */
		CFDataRef d = IOHIDEventCreateData(NULL, e);
		if (d) { printf(" raw="); for (CFIndex j = 0; j < CFDataGetLength(d); j++) printf("%02x", CFDataGetBytePtr(d)[j]); CFRelease(d); }
	}
	printf("\n");
	CFArrayRef ch = IOHIDEventGetChildren(e);
	if (ch) for (CFIndex k = 0; k < CFArrayGetCount(ch); k++) show((IOHIDEventRef)CFArrayGetValueAtIndex(ch, k), depth + 1);
}

static void callback(void *target, void *refcon, IOHIDServiceRef sender, IOHIDEventRef event)
{
	count++;
	show(event, 0);
	fflush(stdout);
}

static void pstr(IOHIDServiceRef s, const char *key)
{
	CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	CFTypeRef v = IOHIDServiceCopyProperty(s, k);
	char buf[256] = "-";
	if (v && CFGetTypeID(v) == CFStringGetTypeID()) CFStringGetCString(v, buf, sizeof buf, kCFStringEncodingUTF8);
	else if (v && CFGetTypeID(v) == CFNumberGetTypeID()) { long n = 0; CFNumberGetValue(v, kCFNumberLongType, &n); snprintf(buf, sizeof buf, "%ld", n); }
	printf(" %s=%s", key, buf);
	if (v) CFRelease(v);
	CFRelease(k);
}

int main(int argc, char **argv)
{
	double secs = argc > 1 ? atof(argv[1]) : 30;
	setvbuf(stdout, NULL, _IOLBF, 0);
	parsecheck();
	/* the kernel side: event services and what the user-space plug-in matches on */
	io_iterator_t it = 0;
	if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOHIDEventService"), &it) == KERN_SUCCESS) {
		io_service_t sv;
		while ((sv = IOIteratorNext(it))) {
			io_name_t cls; IOObjectGetClass(sv, cls);
			CFTypeRef hs = IORegistryEntryCreateCFProperty(sv, CFSTR("HIDServiceSupport"), NULL, 0);
			CFTypeRef uc = IORegistryEntryCreateCFProperty(sv, CFSTR("IOUserClientClass"), NULL, 0);
			char ucs[128] = "-";
			if (uc && CFGetTypeID(uc) == CFStringGetTypeID()) CFStringGetCString(uc, ucs, sizeof ucs, kCFStringEncodingUTF8);
			printf("hidprobe: kernel service %s HIDServiceSupport=%s IOUserClientClass=%s\n", cls, hs == kCFBooleanTrue ? "yes" : "no", ucs);
			io_connect_t c = 0;
			kern_return_t kr = IOServiceOpen(sv, mach_task_self(), 'esuc', &c);   /* kIOHIDEventServiceUserClientType, as the plug-in does */
			printf("hidprobe: IOServiceOpen('esuc') = 0x%x, connect 0x%x\n", kr, c);
			if (kr == KERN_SUCCESS) IOServiceClose(c);
			if (hs) CFRelease(hs);
			if (uc) CFRelease(uc);
			IOObjectRelease(sv);
		}
		IOObjectRelease(it);
	}
	if (argc > 1 && argv[1][0] == 'o') return 0;   /* hidprobe open: only the direct open above */
	DIR *d = opendir("/System/Library/HIDPlugins/ServicePlugins");
	struct dirent *de;
	while (d && (de = readdir(d))) if (de->d_name[0] != '.') printf("hidprobe: plug-in %s\n", de->d_name);
	if (d) closedir(d); else printf("hidprobe: no /System/Library/HIDPlugins/ServicePlugins\n");
	/* the plug-in that talks to kernel event services: does it load here? */
	CFURLRef pu = CFURLCreateWithFileSystemPath(NULL, CFSTR("/System/Library/HIDPlugins/ServicePlugins/IOHIDEventServicePlugin.plugin"), kCFURLPOSIXPathStyle, true);
	CFBundleRef pb = pu ? CFBundleCreate(NULL, pu) : NULL;
	CFErrorRef perr = NULL;
	if (pb && CFBundleLoadExecutableAndReturnError(pb, &perr)) {
		printf("hidprobe: IOHIDEventServicePlugin loads\n");
	} else {
		char eb[512] = "?";
		CFStringRef d = perr ? CFErrorCopyDescription(perr) : NULL;
		if (d) { CFStringGetCString(d, eb, sizeof eb, kCFStringEncodingUTF8); CFRelease(d); }
		printf("hidprobe: IOHIDEventServicePlugin does not load: %s\n", pb ? eb : "no bundle");
	}
	IOHIDEventSystemRef sys = IOHIDEventSystemCreate(kCFAllocatorDefault);
	if (!sys || !IOHIDEventSystemOpen(sys, callback, NULL, NULL, NULL)) {
		printf("hidprobe: cannot open an event system\n");
		return 1;
	}
	/* discovery runs on the event system's own queue and takes a while in the guest */
	CFArrayRef services = NULL;
	CFIndex n = 0;
	for (int t = 0; t < 180; t++) {
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, false);
		if (services) CFRelease(services);
		services = IOHIDEventSystemCopyServices(sys, NULL);
		n = services ? CFArrayGetCount(services) : 0;
		if (n > 0) { printf("hidprobe: services after %d s\n", t + 1); break; }
	}
	printf("hidprobe: %ld services\n", (long)n);
	for (CFIndex i = 0; i < n; i++) {
		IOHIDServiceRef s = (IOHIDServiceRef)CFArrayGetValueAtIndex(services, i);
		printf("hidprobe: service");
		pstr(s, "Product"); pstr(s, "PrimaryUsagePage"); pstr(s, "PrimaryUsage"); pstr(s, "IOClass");
		printf("\n");
	}
	printf("hidprobe: ready\n");
	CFRunLoopRunInMode(kCFRunLoopDefaultMode, secs, false);
	printf("hidprobe: done %d events\n", count);
	return 0;
}
