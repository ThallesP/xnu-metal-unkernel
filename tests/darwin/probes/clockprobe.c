/* mach_absolute_time vs gettimeofday vs a host-side stamp: does guest time track wall time?
 * cc -arch arm64e -o work/bin/clockprobe tests/darwin/probes/clockprobe.c */
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/time.h>
#include <mach/mach_time.h>
static double now_tod(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec + tv.tv_usec / 1e6; }
int main(void) {
	mach_timebase_info_data_t tb; mach_timebase_info(&tb);
	printf("timebase %u/%u\n", tb.numer, tb.denom);
	uint64_t a0 = mach_absolute_time(); double t0 = now_tod();
	while (now_tod() - t0 < 2.0) { }                    /* 2 s busy by gettimeofday */
	uint64_t a1 = mach_absolute_time(); double t1 = now_tod();
	sleep(2);                                            /* 2 s asleep */
	uint64_t a2 = mach_absolute_time(); double t2 = now_tod();
	printf("busy: tod %.3f s, mach %.3f s\n", t1 - t0, (a1 - a0) * (double)tb.numer / tb.denom / 1e9);
	printf("sleep: tod %.3f s, mach %.3f s\n", t2 - t1, (a2 - a1) * (double)tb.numer / tb.denom / 1e9);
	printf("tod now %.0f\n", t2);
	return 0;
}
