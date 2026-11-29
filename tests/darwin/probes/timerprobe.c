/* Do dispatch and CFRunLoop timers fire on time? (multi-user DHCP never
 * retransmitted: IPConfiguration's run-loop timers looked stuck)
 * cc -arch arm64e -o work/bin/timerprobe tests/darwin/probes/timerprobe.c -framework CoreFoundation */
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <time.h>
static double t0;
static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }
static int fired;
static void cb(CFRunLoopTimerRef t, void *i) {
	(void)t; (void)i;
	printf("timerprobe: CFRunLoopTimer %d at %.2f s\n", ++fired, now() - t0); fflush(stdout);
	if (fired == 3) exit(0);
}
int main(void) {
	t0 = now();
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_global_queue(0, 0), ^{
		printf("timerprobe: dispatch_after(1 s) at %.2f s\n", now() - t0); fflush(stdout);
	});
	CFRunLoopTimerRef t = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + 1, 1, 0, 0, cb, NULL);
	CFRunLoopAddTimer(CFRunLoopGetCurrent(), t, kCFRunLoopDefaultMode);
	printf("timerprobe: start\n"); fflush(stdout);
	CFRunLoopRunInMode(kCFRunLoopDefaultMode, 30, false);
	printf("timerprobe: run loop returned after %.2f s, %d timer firings\n", now() - t0, fired);
	return 1;
}
