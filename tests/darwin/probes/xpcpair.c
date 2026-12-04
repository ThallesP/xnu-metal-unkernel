/*
 * Priority donation across processes by XPC: an ADAPTIVE launchd job (ProcessType Adaptive) and a client that is a focused app.
 *   xpcpair daemon LABEL           the job (launchd starts it for its Mach service)
 *   xpcpair client LABEL [STORM]   an app-type child with the UI-focal role; its UI thread sends sync messages, alone and under STORM background threads
 * The daemon answers with its handler thread's priority at the start and the end of the work (60 ms of CPU), for a handler on the default queue and
 * on a background queue, its main thread's priority when idle (sampled every 200 ms, printed with the last message), and its boost count is taskinfo's.
 *   job.plist: Label, ProgramArguments [xpcpair, daemon, LABEL], MachServices { LABEL: true }, ProcessType Adaptive
 *   cc -O1 -arch arm64 -fblocks -o xpcpair xpcpair.c
 */
#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <xpc/xpc.h>
#ifndef PRIO_DARWIN_ROLE
#define PRIO_DARWIN_ROLE 6
#endif
extern char **environ; extern int posix_spawnattr_setprocesstype_np(posix_spawnattr_t *, int); extern int _NSGetExecutablePath(char *, uint32_t *);
static char self[1024]; static double tb;
static int pri_of(thread_act_t t, int *base) { struct policy_timeshare_info i; mach_msg_type_number_t n = POLICY_TIMESHARE_INFO_COUNT; if (thread_info(t, THREAD_SCHED_TIMESHARE_INFO, (thread_info_t)&i, &n)) return -1; if (base) *base = i.base_priority; return i.cur_priority; }
static void spin(int m) { struct timespec a, b; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a); do { for (volatile int i = 0; i < 2000; i++) { } clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b); } while ((b.tv_sec - a.tv_sec) * 1000.0 + (b.tv_nsec - a.tv_nsec) / 1e6 < m); }
static double ms(uint64_t t) { return t * tb; }
static void serve(xpc_connection_t peer) {
	xpc_connection_set_event_handler(peer, ^(xpc_object_t m) {
		if (xpc_get_type(m) != XPC_TYPE_DICTIONARY) return;
		int b0 = 0, c0 = pri_of(mach_thread_self(), &b0); spin((int)xpc_dictionary_get_int64(m, "ms")); int b1 = 0, c1 = pri_of(mach_thread_self(), &b1);
		xpc_object_t r = xpc_dictionary_create_reply(m); xpc_dictionary_set_int64(r, "v", b0 | c0 << 8 | b1 << 16 | (int64_t)c1 << 24); xpc_connection_send_message(peer, r);
	});
	xpc_connection_resume(peer);
}
static int idle_base, idle_cur, idle_n;
static void daemon_main(const char *label) {
	dispatch_queue_t bg = dispatch_queue_create("xp.bg", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_BACKGROUND, 0));
	/* one service, two behaviours by message: the peer's handler runs on the connection's target queue; a message with "bg" is re-dispatched to the background queue and answered from there */
	xpc_connection_t l = xpc_connection_create_mach_service(label, NULL, XPC_CONNECTION_MACH_SERVICE_LISTENER);
	xpc_connection_set_event_handler(l, ^(xpc_object_t peer) {
		if (xpc_get_type(peer) != XPC_TYPE_CONNECTION) return; xpc_connection_t p = (xpc_connection_t)peer;
		xpc_connection_set_event_handler(p, ^(xpc_object_t m) {
			if (xpc_get_type(m) != XPC_TYPE_DICTIONARY) return;
			void (^work)(void) = ^{ int b0 = 0, c0 = pri_of(mach_thread_self(), &b0); spin((int)xpc_dictionary_get_int64(m, "ms")); int b1 = 0, c1 = pri_of(mach_thread_self(), &b1);
				xpc_object_t r = xpc_dictionary_create_reply(m); xpc_dictionary_set_int64(r, "v", b0 | c0 << 8 | b1 << 16 | (int64_t)c1 << 24); xpc_dictionary_set_int64(r, "idle", idle_base | idle_cur << 8 | (int64_t)idle_n << 16); xpc_connection_send_message(p, r); };
			if (xpc_dictionary_get_bool(m, "bg")) dispatch_sync(bg, work); else work();
		});
		xpc_connection_resume(p);
	});
	xpc_connection_resume(l);
	dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue()); dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, 0), 200 * NSEC_PER_MSEC, 0);
	dispatch_source_set_event_handler(t, ^{ idle_cur = pri_of(mach_thread_self(), &idle_base); idle_n++; }); dispatch_activate(t); dispatch_main();
}
static pid_t storm_pid;
static void *burn(void *x) { pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0); for (;;) for (volatile int k = 0; k < 100000; k++) { } return x; }
static void storm_main(int n) { setpriority(PRIO_DARWIN_PROCESS, 0, PRIO_DARWIN_BG); for (int i = 0; i < n; i++) { pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 1 << 16); pthread_create(&t, &a, burn, NULL); } for (;;) { if (getppid() == 1) _exit(0); usleep(200000); } }
static void storm(int n, int on) { if (!on) { if (storm_pid) { kill(storm_pid, SIGKILL); waitpid(storm_pid, NULL, 0); storm_pid = 0; } return; } char num[16]; snprintf(num, sizeof num, "%d", n); char *av[] = { "xpcpair", "storm", num, NULL }; if (posix_spawn(&storm_pid, self, NULL, NULL, av, environ) == 0) usleep(1500000); }
static void ask(xpc_connection_t c, const char *what, const char *st, int bg) {
	xpc_object_t m = xpc_dictionary_create(NULL, NULL, 0); xpc_dictionary_set_int64(m, "ms", 60); xpc_dictionary_set_bool(m, "bg", bg); uint64_t t0 = mach_absolute_time(); xpc_object_t r = xpc_connection_send_message_with_reply_sync(c, m); double w = ms(mach_absolute_time() - t0);
	int64_t v = xpc_get_type(r) == XPC_TYPE_DICTIONARY ? xpc_dictionary_get_int64(r, "v") : -1, id = xpc_get_type(r) == XPC_TYPE_DICTIONARY ? xpc_dictionary_get_int64(r, "idle") : 0;
	printf("XP %-26s %-9s wait %8.1f ms  handler base %d cur %d at start, base %d cur %d at end; main thread idle base %d cur %d (%d samples)%s\n", what, st, w, (int)(v & 255), (int)(v >> 8 & 255), (int)(v >> 16 & 255), (int)(v >> 24 & 255), (int)(id & 255), (int)(id >> 8 & 255), (int)(id >> 16), v < 0 ? " ERROR" : ""); fflush(stdout);
}
static const char *g_label; static int g_storm;
static void *client_thread(void *a) { (void)a; pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); usleep(3000); int b, c = pri_of(mach_thread_self(), &b); printf("XP client thread base %d cur %d\n", b, c); fflush(stdout);
	xpc_connection_t x = xpc_connection_create_mach_service(g_label, NULL, 0); xpc_connection_set_event_handler(x, ^(xpc_object_t e) { (void)e; }); xpc_connection_resume(x);
	ask(x, "first message (launches it)", "no storm", 0); for (int i = 0; i < 2; i++) ask(x, "default queue", "no storm", 0); ask(x, "background queue", "no storm", 1); usleep(1200000); ask(x, "after 1.2 s idle", "no storm", 0);
	storm(g_storm, 1); for (int i = 0; i < 2; i++) ask(x, "default queue", "storm", 0); ask(x, "background queue", "storm", 1); usleep(1200000); ask(x, "after 1.2 s idle", "storm", 0); storm(0, 0); return NULL; }
static void client_child(void) { setpriority(PRIO_DARWIN_ROLE, 0, 1); pthread_t t; pthread_create(&t, NULL, client_thread, NULL); pthread_join(t, NULL); }
int main(int c, char **v) {
	uint32_t sz = sizeof self; _NSGetExecutablePath(self, &sz); mach_timebase_info_data_t ti; mach_timebase_info(&ti); tb = (double)ti.numer / ti.denom / 1e6; alarm(170);
	if (c > 2 && !strcmp(v[1], "daemon")) { alarm(0); daemon_main(v[2]); }
	if (c > 2 && !strcmp(v[1], "storm")) storm_main(atoi(v[2]));
	if (c > 2 && !strcmp(v[1], "child")) { g_label = v[2]; g_storm = c > 3 ? atoi(v[3]) : 200; client_child(); return 0; }
	if (c > 2 && !strcmp(v[1], "client")) { posix_spawnattr_t at; posix_spawnattr_init(&at); posix_spawnattr_setprocesstype_np(&at, 0x100); pid_t p; char *av[] = { "xpcpair", "child", v[2], c > 3 ? v[3] : "200", NULL }; int e = posix_spawn(&p, self, NULL, &at, av, environ), st; if (e) { printf("XP spawn %d\n", e); return 1; } waitpid(p, &st, 0); return 0; }
	return 2;
}
