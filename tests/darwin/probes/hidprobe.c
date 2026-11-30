/*
 * The guest's HID path end to end without WindowServer: this process hosts
 * its own IOHIDEventSystem (what WindowServer does: IOKit.framework's event
 * system, its service plug-ins from /System/Library/HIDPlugins, matched to the
 * kernel's IOHIDEventService objects) and prints the services it finds and
 * every event they deliver.
 *   clang -arch arm64e -o hidprobe hidprobe.c -framework IOKit -framework CoreFoundation
 *   hidprobe [seconds]
 * Lines: "hidprobe: service ..." per service, "hidprobe: event T type ..." per
 * event (children indented), "hidprobe: done N events".
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>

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

static int count;

static void show(IOHIDEventRef e, int depth)
{
	uint32_t t = IOHIDEventGetType(e);
	printf("hidprobe: %*sevent %u", depth * 2, "", t);
	for (uint32_t i = 0; i < 4; i++) printf(" i%u=%ld", i, (long)IOHIDEventGetIntegerValue(e, (t << 16) | i));
	for (uint32_t i = 0; i < 2; i++) printf(" f%u=%.4f", i, IOHIDEventGetFloatValue(e, (t << 16) | i));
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
	IOHIDEventSystemRef sys = IOHIDEventSystemCreate(kCFAllocatorDefault);
	if (!sys || !IOHIDEventSystemOpen(sys, callback, NULL, NULL, NULL)) {
		printf("hidprobe: cannot open an event system\n");
		return 1;
	}
	CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, false);
	CFArrayRef services = IOHIDEventSystemCopyServices(sys, NULL);
	CFIndex n = services ? CFArrayGetCount(services) : 0;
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
