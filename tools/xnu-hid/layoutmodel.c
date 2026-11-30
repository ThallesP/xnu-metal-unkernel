/*
 * The kernel side of tests/darwin/probes/hideventlayout.c, on the host: the
 * IOHIDEvent wire format as the IOHIDFamily built into the kernel lays it out
 * (the event-definition headers in $W/hidgen/inc, the same field macros
 * IOHIDEvent::setIntegerValue/setDoubleValue expand), printed in the probe's
 * format. `diff` against the probe's output on this Mac = layout mismatches.
 *   clang++ -x c++ -std=gnu++20 -w -I$W/hidgen/inc -o layoutmodel tools/xnu-hid/layoutmodel.c && ./layoutmodel 80
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <IOKit/IOTypes.h>
#include <CoreFoundation/CFBase.h>
#include "../../port/include/hid/IOHIDFamily_closed.h"
typedef double IOHIDDouble;
#include <IOKit/hid/IOHIDEventTypes.h>
#include <IOKit/hid/IOHIDEventData.h>

#define HDR 28   /* IOHIDSystemQueueElement: timeStamp, senderID, options, attributeLength, eventCount */

static int mk(int t, uint8_t **out)
{
	uint32_t size = 0;
	IOHIDEventGetSize(t, size);
	if (!size) return 0;
	IOHIDEventData *e = (IOHIDEventData *)calloc(1, 4096);   /* a field macro writing past size shows as "past" */
	e->size = size; e->type = t;
	*out = (uint8_t *)e;
	return (int)size;
}

int main(int argc, char **argv)
{
	int maxtype = argc > 1 ? atoi(argv[1]) : 64;
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (int t = 0; t <= maxtype; t++) {
		uint8_t *b; int n = mk(t, &b);
		if (!n) continue;
		printf("T %d len %d\n", t, n + HDR);
		for (int i = 0; i < 64; i++) {
			for (int dbl = 0; dbl < 2; dbl++) {
				uint8_t *d; mk(t, &d);
				IOHIDEventData *e = (IOHIDEventData *)d;
				uint32_t key = ((uint32_t)t << 16) | i;
				IOHIDEventType fieldEvType = t;
				if (dbl) {
					double value = 1.5;
					switch (fieldEvType) { IOHIDEventSetDoubleFieldsMacro(e, key); }
				} else {
					CFIndex value = 0x5a;
					switch (fieldEvType) { IOHIDEventSetIntegerFieldsMacro(e, key); }
				}
				char buf[512]; int k = 0;
				for (int j = 0; j < n && k < 480; j++)
					if (b[j] != d[j]) k += snprintf(buf + k, sizeof buf - k, "%s%d", k ? "," : "", j + HDR);
				for (int j = n; j < 4096; j++)
					if (d[j]) { k += snprintf(buf + k, sizeof buf - k, "%spast%d", k ? "," : "", j + HDR); break; }
				if (k) printf("%c %d %d %s\n", dbl ? 'D' : 'F', t, i, buf);
				free(d);
			}
		}
		free(b);
	}
	return 0;
}
