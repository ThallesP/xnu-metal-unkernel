/*
 * The kernel-to-user format of IOHIDEvents, checked: for each event type the
 * kernel's headers describe, an event with one field set (by the same macros
 * IOHIDEvent::setDoubleValue and setIntegerValue expand) is serialized as the
 * kernel does and given to IOHIDEventCreateWithBytesInternal, what
 * IOHIDEventServicePlugin reads the kernel's queue with; the field must read
 * back. (IOHIDEventCreateData's bytes are another format; the layout probe
 * compares that one.)
 *   clang++ -x c++ -std=gnu++20 -w -I$W/hidgen/inc -o layoutwire layoutwire.c -framework IOKit -framework CoreFoundation
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dlfcn.h>
#include <IOKit/IOTypes.h>
#include <CoreFoundation/CoreFoundation.h>
#include "../../port/include/hid/IOHIDFamily_closed.h"
typedef double IOHIDDouble;
#include <IOKit/hid/IOHIDEventTypes.h>
#include <IOKit/hid/IOHIDEventData.h>

#define HDR 28
typedef struct __IOHIDEvent *EV;
extern "C" double IOHIDEventGetDoubleValue(EV, uint32_t);
extern "C" CFIndex IOHIDEventGetIntegerValue(EV, uint32_t);

int main(void)
{
	auto parse = (EV (*)(CFAllocatorRef, const uint8_t *, CFIndex))dlsym(dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", 1), "IOHIDEventCreateWithBytesInternal");
	if (!parse) { printf("layoutwire: no IOHIDEventCreateWithBytesInternal\n"); return 2; }
	/* the types the kernel of this port creates with the fields IOHIDEvent.cpp sets as doubles, and scroll (fixed) */
	static const int types[] = { kIOHIDEventTypeTranslation, kIOHIDEventTypePointer, kIOHIDEventTypeDigitizer, kIOHIDEventTypeScroll };
	int bad = 0, checked = 0;
	for (int t : types) {
		for (int f = 0; f < 40; f++) {
			uint32_t key = ((uint32_t)t << 16) | f, size = 0;
			IOHIDEventGetSize(t, size);
			uint8_t buf[HDR + 4096];
			memset(buf, 0, sizeof(buf));
			IOHIDEventData *e = (IOHIDEventData *)(buf + HDR);
			e->size = size; e->type = (IOHIDEventType)t;
			double want = 0.5, got = -1, zero = 0;
			CFIndex value; (void)value;
			IOHIDEventType fieldEvType = (IOHIDEventType)t;
			uint32_t *w = (uint32_t *)buf;
			w[4] = 1; w[6] = 1;
			EV z = parse(NULL, buf, HDR + size);
			if (z) zero = IOHIDEventGetDoubleValue(z, key);
			{
				uint8_t before[4096];
				memcpy(before, e, size);
				double value = want;
				switch (fieldEvType) { IOHIDEventSetDoubleFieldsMacro(e, key); }
				if (memcmp(before, e, size) == 0) continue;   /* no field with that number, or none set */
			}
			{   /* what the kernel's own getter reads back (bit and integer fields round) */
				double value = 0;
				switch (fieldEvType) { IOHIDEventGetDoubleFieldsMacro(e, key); }
				want = value;
			}
			EV r = parse(NULL, buf, HDR + size);
			got = r ? IOHIDEventGetDoubleValue(r, key) : -9;
			checked++;
			if (fabs(got - want) > 1e-3) { bad++; printf("layoutwire: type %d field %d: kernel reads %.5g, user space %.5g (empty %.5g)\n", t, f, want, got, zero); }
		}
	}
	printf("layoutwire: %d fields, %d wrong\n", checked, bad);
	return bad;
}
