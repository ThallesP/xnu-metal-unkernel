/*
 * The IOHIDEvent wire format, measured: for every event type and field the
 * user-space IOHIDEvent code (IOKit.framework) accepts, which bytes of the
 * serialized event (IOHIDEventCreateData, the format the kernel's
 * IOHIDEventServiceQueue carries) a set value lands in. The kernel built into
 * xnu-wasm runs the same experiment on its own IOHIDEvent (XNUWasmHIDDevice's
 * boot-arg wasm_hid_layout=1); the two outputs must be identical.
 *   clang -o hideventlayout hideventlayout.c -framework IOKit -framework CoreFoundation
 *   ./hideventlayout [maxtype]
 * Output lines: "T type len N" per type; "F type index off,off,..." per field
 * set as an integer (0x5a), "D ..." set as a double (1.5): the bytes that changed.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct __IOHIDEvent *IOHIDEventRef;
extern IOHIDEventRef IOHIDEventCreate(CFAllocatorRef, uint32_t type, uint64_t ts, uint32_t options);
extern CFDataRef IOHIDEventCreateData(CFAllocatorRef, IOHIDEventRef);
extern void IOHIDEventSetIntegerValue(IOHIDEventRef, uint32_t field, CFIndex value);
extern CFIndex IOHIDEventGetIntegerValue(IOHIDEventRef, uint32_t field);
extern void IOHIDEventSetDoubleValue(IOHIDEventRef, uint32_t field, double value);

static CFDataRef ser(IOHIDEventRef e) { return IOHIDEventCreateData(kCFAllocatorDefault, e); }

int main(int argc, char **argv)
{
	int maxtype = argc > 1 ? atoi(argv[1]) : 64;
	for (int t = 0; t <= maxtype; t++) {
		IOHIDEventRef e = IOHIDEventCreate(kCFAllocatorDefault, t, 0x1122334455667788ULL, 0);
		if (!e) continue;
		CFDataRef b = ser(e);
		if (!b) { CFRelease(e); continue; }
		CFIndex n = CFDataGetLength(b);
		printf("T %d len %ld\n", t, (long)n);
		for (int i = 0; i < 64; i++) {
			for (int dbl = 0; dbl < 2; dbl++) {
				IOHIDEventRef f = IOHIDEventCreate(kCFAllocatorDefault, t, 0x1122334455667788ULL, 0);
				uint32_t field = ((uint32_t)t << 16) | i;
				if (dbl) IOHIDEventSetDoubleValue(f, field, 1.5); else IOHIDEventSetIntegerValue(f, field, 0x5a);
				CFDataRef d = ser(f);
				if (d && CFDataGetLength(d) == n) {
					const uint8_t *p = CFDataGetBytePtr(b), *q = CFDataGetBytePtr(d);
					char buf[512]; int k = 0;
					for (CFIndex j = 0; j < n && k < 480; j++)
						if (p[j] != q[j]) k += snprintf(buf + k, sizeof buf - k, "%s%ld", k ? "," : "", (long)j);
					if (k) printf("%c %d %d %s\n", dbl ? 'D' : 'F', t, i, buf);
				} else if (d) {
					printf("%c %d %d len %ld\n", dbl ? 'D' : 'F', t, i, (long)CFDataGetLength(d));
				}
				if (d) CFRelease(d);
				CFRelease(f);
			}
		}
		CFRelease(b); CFRelease(e);
	}
	return 0;
}
