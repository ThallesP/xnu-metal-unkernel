/*
 * What priority the kernel gives a thread, and what it gets under load.
 *   qosprobe prio                  base/current/max priority for every QoS class, by pthread, by dispatch queue, by role and by PRIO_DARWIN
 *   qosprobe storm SECONDS NTHREADS [MASK]   NTHREADS busy threads each of background, utility, default and user-initiated, one user-interactive thread
 *                                  that sleeps 5 ms and works 1 ms, and prints shares of CPU time by class and its wake latency
 *                                  MASK of busy classes (1 user-initiated, 2 default, 4 utility, 8 background); a 6th argument sets the foreground role
 *   cc -O1 -arch arm64 -o qosprobe qosprobe.c
 */
#include <dispatch/dispatch.h>
#include <errno.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <pthread/qos.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
static void show(const char *what) {
	thread_act_t t = mach_thread_self();
	struct policy_timeshare_info ts; mach_msg_type_number_t n = POLICY_TIMESHARE_INFO_COUNT;
	kern_return_t k = thread_info(t, THREAD_SCHED_TIMESHARE_INFO, (thread_info_t)&ts, &n);
	struct thread_basic_info b; n = THREAD_BASIC_INFO_COUNT;
	kern_return_t k2 = thread_info(t, THREAD_BASIC_INFO, (thread_info_t)&b, &n);
	printf("Q %-34s base %d cur %d max %d | policy %d suspend %d%s%s\n", what, k ? -1 : ts.base_priority, k ? -1 : ts.cur_priority, k ? -1 : ts.max_priority,
	    k2 ? -1 : b.policy, k2 ? -1 : b.suspend_count, k ? " (no timeshare info)" : "", k2 ? " (no basic info)" : "");
	mach_port_deallocate(mach_task_self(), t);
}
static const struct { qos_class_t c; const char *n; } Q[] = {
	{ QOS_CLASS_USER_INTERACTIVE, "user-interactive" }, { QOS_CLASS_USER_INITIATED, "user-initiated" }, { QOS_CLASS_DEFAULT, "default" },
	{ QOS_CLASS_UTILITY, "utility" }, { QOS_CLASS_BACKGROUND, "background" } };
static void *qthread(void *a) {
	int i = (int)(intptr_t)a; char b[64];
	int e = pthread_set_qos_class_self_np(Q[i].c, 0);
	usleep(1000);   /* a wake recomputes */
	snprintf(b, sizeof b, "pthread %s%s", Q[i].n, e ? " (set failed)" : ""); show(b);
	return NULL;
}
static mach_port_t self_task(void) { return mach_task_self(); }
static void prio(void) {
	show("main");
	for (int i = 0; i < 5; i++) { pthread_t t; pthread_create(&t, NULL, qthread, (void *)(intptr_t)i); pthread_join(t, NULL); }
	for (int i = 0; i < 5; i++) {
		dispatch_semaphore_t s = dispatch_semaphore_create(0);
		dispatch_async(dispatch_get_global_queue(Q[i].c, 0), ^{ char b[64]; snprintf(b, sizeof b, "dispatch global %s", Q[i].n); show(b); dispatch_semaphore_signal(s); });
		dispatch_semaphore_wait(s, DISPATCH_TIME_FOREVER);
	}
	dispatch_queue_t q = dispatch_queue_create_with_target("qp.ui", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0), NULL);
	dispatch_sync(q, ^{ });
	dispatch_semaphore_t s = dispatch_semaphore_create(0);
	dispatch_async(q, ^{ show("dispatch serial user-interactive"); dispatch_semaphore_signal(s); });
	dispatch_semaphore_wait(s, DISPATCH_TIME_FOREVER);
	errno = 0; int r = setpriority(PRIO_DARWIN_THREAD, 0, PRIO_DARWIN_BG); int e = errno; show(r ? "PRIO_DARWIN_THREAD bg (refused)" : "PRIO_DARWIN_THREAD bg"); if (r) printf("Q   errno %d\n", e);
	setpriority(PRIO_DARWIN_THREAD, 0, 0);
	show("PRIO_DARWIN_THREAD back");
	r = setpriority(PRIO_DARWIN_PROCESS, 0, PRIO_DARWIN_BG); e = errno; show(r ? "PRIO_DARWIN_PROCESS bg (refused)" : "PRIO_DARWIN_PROCESS bg");
	setpriority(PRIO_DARWIN_PROCESS, 0, 0);
	show("PRIO_DARWIN_PROCESS back");
	static const struct { int role; const char *n; } R[] = { { TASK_BACKGROUND_APPLICATION, "background application" }, { TASK_FOREGROUND_APPLICATION, "foreground application" },
		{ TASK_NONUI_APPLICATION, "nonUI application" }, { TASK_DEFAULT_APPLICATION, "default application" }, { TASK_DARWINBG_APPLICATION, "darwinbg application" }, { TASK_UNSPECIFIED, "unspecified" } };
	for (int i = 0; i < 6; i++) {
		struct task_category_policy p = { .role = R[i].role };
		kern_return_t k = task_policy_set(self_task(), TASK_CATEGORY_POLICY, (task_policy_t)&p, TASK_CATEGORY_POLICY_COUNT);
		char b[64]; snprintf(b, sizeof b, "role %s%s", R[i].n, k ? " (refused)" : ""); usleep(1000); show(b);
	}
}
struct busy { pthread_t t; int cls; volatile int *stop; uint64_t cpu_ns; };
static void *spin(void *a) {
	struct busy *b = a; pthread_set_qos_class_self_np(Q[b->cls].c, 0);
	while (!*b->stop) { for (volatile int i = 0; i < 2000; i++) { } }
	struct thread_basic_info i; mach_msg_type_number_t n = THREAD_BASIC_INFO_COUNT; thread_act_t t = mach_thread_self();
	if (thread_info(t, THREAD_BASIC_INFO, (thread_info_t)&i, &n) == KERN_SUCCESS) b->cpu_ns = (i.user_time.seconds + i.system_time.seconds) * 1000000000ull + (i.user_time.microseconds + i.system_time.microseconds) * 1000ull;
	mach_port_deallocate(mach_task_self(), t); return NULL;
}
static int cmp(const void *a, const void *b) { uint64_t x = *(uint64_t *)a, y = *(uint64_t *)b; return (x > y) - (x < y); }
static volatile int stop;
static uint64_t lat[20000]; static int nlat; static uint64_t ui_cpu, ui_cpu_want;
static void *ui(void *a) {
	uint64_t end = *(uint64_t *)a; pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
	mach_timebase_info_data_t tb; mach_timebase_info(&tb);
	show("storm's UI thread");
	while (mach_absolute_time() < end) {
		uint64_t t0 = mach_absolute_time(); usleep(5000); uint64_t late = (mach_absolute_time() - t0) * tb.numer / tb.denom; if (nlat < 20000) lat[nlat++] = late > 5000000 ? late - 5000000 : 0;
		uint64_t w0 = mach_absolute_time(); while ((mach_absolute_time() - w0) * tb.numer / tb.denom < 1000000) { }
		ui_cpu_want++;
	}
	stop = 1; struct thread_basic_info i; mach_msg_type_number_t n = THREAD_BASIC_INFO_COUNT; thread_act_t t = mach_thread_self();
	if (thread_info(t, THREAD_BASIC_INFO, (thread_info_t)&i, &n) == KERN_SUCCESS) ui_cpu = (i.user_time.seconds + i.system_time.seconds) * 1000000000ull + (i.user_time.microseconds + i.system_time.microseconds) * 1000ull;
	mach_port_deallocate(mach_task_self(), t); return NULL;
}
int main(int c, char **v) {
	if (c < 2) return 2;
	if (!strcmp(v[1], "prio")) { prio(); return 0; }
	int secs = c > 2 ? atoi(v[2]) : 5, n = c > 3 ? atoi(v[3]) : 4, mask = c > 4 ? atoi(v[4]) : 15;   /* MASK: 1 user-initiated, 2 default, 4 utility, 8 background */
	if (c > 5) { struct task_category_policy p = { .role = TASK_FOREGROUND_APPLICATION }; kern_return_t k = task_policy_set(mach_task_self(), TASK_CATEGORY_POLICY, (task_policy_t)&p, TASK_CATEGORY_POLICY_COUNT); printf("ST role foreground: %d\n", k); }
	mach_timebase_info_data_t tb; mach_timebase_info(&tb);
	if (c > 5) show("main, foreground");
	uint64_t end = mach_absolute_time() + (uint64_t)secs * 1000000000ull * tb.denom / tb.numer;
	struct busy *b = calloc((size_t)n * 4, sizeof *b); int k = 0;
	for (int cls = 1; cls < 5; cls++) for (int i = 0; i < n; i++) { if (!(mask >> (cls - 1) & 1)) continue; b[k].cls = cls; b[k].stop = &stop; pthread_create(&b[k].t, NULL, spin, &b[k]); k++; }
	pthread_t u; pthread_create(&u, NULL, ui, &end); pthread_join(u, NULL);
	for (int i = 0; i < k; i++) pthread_join(b[i].t, NULL);
	uint64_t sum[5] = { 0 }, tot = ui_cpu; for (int i = 0; i < k; i++) { sum[b[i].cls] += b[i].cpu_ns; tot += b[i].cpu_ns; }
	qsort(lat, (size_t)nlat, sizeof lat[0], cmp);
	printf("ST %d s, %d threads a class; CPU used %.2f s; UI ran %llu wakes, its CPU %.2f s\n", secs, n, tot / 1e9, ui_cpu_want, ui_cpu / 1e9);
	for (int cls = 1; cls < 5; cls++) printf("ST   %-16s %.3f s  %5.1f %%\n", Q[cls].n, sum[cls] / 1e9, tot ? 100.0 * sum[cls] / tot : 0);
	printf("ST   user-interactive  %.3f s  %5.1f %%\n", ui_cpu / 1e9, tot ? 100.0 * ui_cpu / tot : 0);
	if (nlat) printf("ST   UI wake latency after 5 ms sleep: p50 %.2f ms p90 %.2f ms p99 %.2f ms max %.2f ms (%d wakes)\n", lat[nlat / 2] / 1e6, lat[nlat * 9 / 10] / 1e6, lat[nlat * 99 / 100] / 1e6, lat[nlat - 1] / 1e6, nlat);
	return 0;
}
