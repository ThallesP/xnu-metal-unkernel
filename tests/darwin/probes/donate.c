/*
 * Does a high-priority waiter raise the one it waits for? A user-interactive thread (an app's, role UI focal: base 47) waits for a
 * background one (base 4) by each means, with and without a storm of STORM background threads; the owner's priority is sampled (every
 * 2 ms, by a thread at UI priority) while the waiter waits, and the wait is timed.
 *   donate [STORM] [HOLD_MS]        default 200 threads, 60 ms of owner CPU
 * Cases: mach RPC to a dispatch source served on a background queue, dispatch_sync to a busy serial queue, a pthread mutex, an os_unfair_lock, and a synchronous XPC message to a
 * listener whose queue is background. On a Mac all but the raw RPC (it carries no QoS) raise the owner to 47.     cc -O1 -arch arm64 -o donate donate.c
 */
#include <dispatch/dispatch.h>
#include <xpc/xpc.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/message.h>
#include <os/lock.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#ifndef PRIO_DARWIN_ROLE
#define PRIO_DARWIN_ROLE 6
#endif
#ifndef MACH_SEND_SYNC_OVERRIDE
#define MACH_SEND_SYNC_OVERRIDE 0x00100000
#endif
#ifndef MACH_RCV_SYNC_WAIT
#define MACH_RCV_SYNC_WAIT 0x00004000
#endif
extern mach_port_t thread_get_special_reply_port(void);
extern int posix_spawnattr_setprocesstype_np(posix_spawnattr_t *, int);
extern char **environ;
static double tb; static double ms(uint64_t t) { return t * tb; }
static int hold_ms = 60; static char self_path[1024];
static int pri_of(thread_act_t t, int *base) { struct policy_timeshare_info i; mach_msg_type_number_t n = POLICY_TIMESHARE_INFO_COUNT; if (thread_info(t, THREAD_SCHED_TIMESHARE_INFO, (thread_info_t)&i, &n) != KERN_SUCCESS) return -1; if (base) *base = i.base_priority; return i.cur_priority; }
static void spin_cpu_ms(int m) { struct timespec a, b; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a); do { for (volatile int i = 0; i < 2000; i++) { } clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b); } while ((b.tv_sec - a.tv_sec) * 1000.0 + (b.tv_nsec - a.tv_nsec) / 1e6 < m); }
/* the sampler: the owner's priority while the waiter waits */
static _Atomic(thread_act_t) watched; static _Atomic int sample_on; static int maxcur, maxbase, lastbase;
static void *sampler(void *a) { (void)a; pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); while (1) { usleep(2000); thread_act_t t = atomic_load(&watched); if (atomic_load(&sample_on) && t) { int b = 0, c = pri_of(t, &b); if (c > maxcur) maxcur = c; if (b > maxbase) maxbase = b; lastbase = b; } } return NULL; }
static void begin(void) { maxcur = maxbase = lastbase = -1; atomic_store(&sample_on, 1); }
static void report(const char *w, double wait, int base0, const char *storm) { atomic_store(&sample_on, 0); printf("DN %-34s %-9s wait %8.1f ms (owner CPU %d ms), owner base %d before, max base %d max cur %d\n", w, storm, wait, hold_ms, base0, maxbase, maxcur); fflush(stdout); atomic_store(&watched, 0); }
static void die_with_parent(void) {
	dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, (uintptr_t)getppid(), DISPATCH_PROC_EXIT, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0));
	dispatch_source_set_event_handler(s, ^{ _exit(0); }); dispatch_activate(s); if (getppid() == 1) _exit(0);
}
/* ---- the RPC server: a child with a dispatch source at background */
typedef struct { mach_msg_header_t h; mach_msg_body_t b; mach_msg_port_descriptor_t p; mach_msg_trailer_t t; } port_msg;
typedef struct { mach_msg_header_t h; int x; mach_msg_trailer_t t; char pad[64]; } plain_msg;
struct shared { volatile int ready, serving_base, serving_cur_min, serving_cur_max; volatile uint32_t thr; };
static void server(mach_port_t up) {
	die_with_parent();
	mach_port_t svc; mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &svc); mach_port_insert_right(mach_task_self(), svc, svc, MACH_MSG_TYPE_MAKE_SEND);
	port_msg m; memset(&m, 0, sizeof m); m.h.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0); m.h.msgh_size = sizeof m - sizeof m.t; m.h.msgh_remote_port = up; m.h.msgh_id = 1; m.b.msgh_descriptor_count = 1; m.p.name = svc; m.p.disposition = MACH_MSG_TYPE_COPY_SEND; m.p.type = MACH_MSG_PORT_DESCRIPTOR;
	mach_msg(&m.h, MACH_SEND_MSG, m.h.msgh_size, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
	dispatch_queue_t q = dispatch_queue_create("bg", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_BACKGROUND, 0));
	dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, svc, 0, q);
	dispatch_source_set_event_handler(s, ^{
		plain_msg r; memset(&r, 0, sizeof r); if (mach_msg(&r.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof r, svc, 0, MACH_PORT_NULL) != KERN_SUCCESS) return;
		int base0 = 0, c0 = pri_of(mach_thread_self(), &base0);
		spin_cpu_ms(hold_ms);
		int base1 = 0, c1 = pri_of(mach_thread_self(), &base1);
		plain_msg o; memset(&o, 0, sizeof o); o.h.msgh_bits = MACH_MSGH_BITS(MACH_MSGH_BITS_REMOTE(r.h.msgh_bits), 0); o.h.msgh_size = sizeof o.h + sizeof o.x; o.h.msgh_remote_port = r.h.msgh_remote_port; o.h.msgh_id = 2; o.x = base0 | c0 << 8 | base1 << 16 | c1 << 24;
		mach_msg(&o.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, o.h.msgh_size, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
	});
	dispatch_activate(s); dispatch_main();
}
static pid_t server_pid;
static mach_port_t start_server(void) {
	mach_port_t rv; mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &rv); mach_port_insert_right(mach_task_self(), rv, rv, MACH_MSG_TYPE_MAKE_SEND);
	mach_ports_register(mach_task_self(), (mach_port_t[]){ rv, MACH_PORT_NULL, MACH_PORT_NULL }, 3);
	pid_t p; server_pid = 0; char hold[16]; snprintf(hold, sizeof hold, "%d", hold_ms); char *av[] = { (char *)"donate", "server", hold, NULL }; if (posix_spawn(&p, self_path, NULL, NULL, av, environ) != 0) return MACH_PORT_NULL;
	server_pid = p;
	port_msg m; if (mach_msg(&m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof m, rv, 20000, MACH_PORT_NULL) != KERN_SUCCESS) { printf("DN no server\n"); return MACH_PORT_NULL; }
	return m.p.name;
}
static int rpc(mach_port_t svc, int sync, int *info) {
	plain_msg m; memset(&m, 0, sizeof m); m.h.msgh_remote_port = svc; m.h.msgh_id = 7; m.h.msgh_size = sizeof m.h + sizeof m.x;
	mach_msg_return_t k;
	if (sync) {
		mach_port_t rp = thread_get_special_reply_port();
		m.h.msgh_local_port = rp; m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
		k = mach_msg(&m.h, MACH_SEND_MSG | MACH_RCV_MSG | MACH_SEND_SYNC_OVERRIDE | MACH_RCV_SYNC_WAIT | MACH_RCV_TIMEOUT, m.h.msgh_size, sizeof m, rp, 60000, MACH_PORT_NULL);
	} else {
		mach_port_t rp = mig_get_reply_port(); m.h.msgh_local_port = rp; m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
		k = mach_msg(&m.h, MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT, m.h.msgh_size, sizeof m, rp, 60000, MACH_PORT_NULL);
	}
	*info = m.x; return k;
}
static pid_t storm_p;
static void *burn(void *x) { pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0); for (;;) for (volatile int k = 0; k < 100000; k++) { } return x; }
static void storm_main(int n) { die_with_parent(); for (int i = 0; i < n; i++) { pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 1 << 16); pthread_create(&t, &a, burn, NULL); } for (;;) pause(); }
static void storm(int n, int on) {
	if (!on) { if (storm_p) { kill(storm_p, SIGKILL); waitpid(storm_p, NULL, 0); storm_p = 0; } return; }
	char num[16]; snprintf(num, sizeof num, "%d", n); char *av[] = { (char *)"donate", "storm", num, NULL };
	if (posix_spawn(&storm_p, self_path, NULL, NULL, av, environ) == 0) usleep(1500000);
}
/* contended locks: the owner is a background thread that takes the lock, then works HOLD_MS of CPU */
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER; static os_unfair_lock ul = OS_UNFAIR_LOCK_INIT; static dispatch_queue_t dq; static int lfd = -1;
static _Atomic int owner_has; static int which;
static void *owner(void *a) { (void)a; pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0); atomic_store(&watched, mach_thread_self());
	if (which == 0) pthread_mutex_lock(&mtx); else if (which == 1) os_unfair_lock_lock(&ul); 
	atomic_store(&owner_has, 1); spin_cpu_ms(hold_ms);
	if (which == 0) pthread_mutex_unlock(&mtx); else if (which == 1) os_unfair_lock_unlock(&ul); 
	return NULL; }
static void lockcase(const char *name, int w, const char *st) {
	which = w; atomic_store(&owner_has, 0); pthread_t t; pthread_create(&t, NULL, owner, NULL); while (!atomic_load(&owner_has)) usleep(500);
	int b0 = 0; pri_of(atomic_load(&watched), &b0); begin(); uint64_t t0 = mach_absolute_time();
	if (w == 0) pthread_mutex_lock(&mtx); else if (w == 1) os_unfair_lock_lock(&ul); 
	double wt = ms(mach_absolute_time() - t0); report(name, wt, b0, st);
	if (w == 0) pthread_mutex_unlock(&mtx); else if (w == 1) os_unfair_lock_unlock(&ul); 
	pthread_join(t, NULL);
}
static void dsync(const char *st) {
	dq = dispatch_queue_create("serial.bg", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_BACKGROUND, 0));
	__block _Atomic int go = 0; dispatch_async(dq, ^{ atomic_store(&watched, mach_thread_self()); atomic_store(&go, 1); spin_cpu_ms(hold_ms); });
	while (!atomic_load(&go)) usleep(500); int b0 = 0; pri_of(atomic_load(&watched), &b0); begin(); uint64_t t0 = mach_absolute_time(); dispatch_sync(dq, ^{ }); report("dispatch_sync on a busy bg queue", ms(mach_absolute_time() - t0), b0, st);
}
static xpc_connection_t lst, cli; static dispatch_queue_t xq;
static void xpc_start(void) {
	xq = dispatch_queue_create("xpc.bg", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_BACKGROUND, 0));
	lst = xpc_connection_create(NULL, xq);
	xpc_connection_set_event_handler(lst, ^(xpc_object_t peer) {
		if (xpc_get_type(peer) != XPC_TYPE_CONNECTION) return;
		xpc_connection_set_event_handler((xpc_connection_t)peer, ^(xpc_object_t m) {
			if (xpc_get_type(m) != XPC_TYPE_DICTIONARY) return;
			thread_act_t me = mach_thread_self(); int b0 = 0, c0 = pri_of(me, &b0); atomic_store(&watched, me); spin_cpu_ms(hold_ms); int b1 = 0, c1 = pri_of(me, &b1);
			xpc_object_t r = xpc_dictionary_create_reply(m); xpc_dictionary_set_int64(r, "v", b0 | c0 << 8 | b1 << 16 | (int64_t)c1 << 24); xpc_connection_send_message((xpc_connection_t)peer, r);
		});
		xpc_connection_resume((xpc_connection_t)peer);
	});
	xpc_connection_resume(lst);
	cli = xpc_connection_create_from_endpoint(xpc_endpoint_create(lst)); xpc_connection_set_event_handler(cli, ^(xpc_object_t e) { (void)e; }); xpc_connection_resume(cli);
}
static void xpccase(const char *st) {
	xpc_object_t m = xpc_dictionary_create(NULL, NULL, 0); xpc_dictionary_set_int64(m, "q", 1); begin(); uint64_t t0 = mach_absolute_time();
	xpc_object_t r = xpc_connection_send_message_with_reply_sync(cli, m); double w = ms(mach_absolute_time() - t0); int64_t v = xpc_get_type(r) == XPC_TYPE_DICTIONARY ? xpc_dictionary_get_int64(r, "v") : -1;
	printf("DN %-34s %-9s wait %8.1f ms (owner CPU %d ms), server base %d cur %d at start, base %d cur %d at end, max sampled base %d cur %d\n", "XPC sync message, bg listener", st, w, hold_ms, (int)(v & 255), (int)(v >> 8 & 255), (int)(v >> 16 & 255), (int)(v >> 24 & 255), maxbase, maxcur); fflush(stdout); atomic_store(&sample_on, 0);
}
static void rpccase(const char *name, mach_port_t svc, int sync, const char *st) { uint64_t t0 = mach_absolute_time(); int info = 0; int k = rpc(svc, sync, &info);
	printf("DN %-34s %-9s wait %8.1f ms (owner CPU %d ms) k 0x%x, the server thread: base %d cur %d at start, base %d cur %d at the end\n", name, st, ms(mach_absolute_time() - t0), hold_ms, k, info & 255, info >> 8 & 255, info >> 16 & 255, info >> 24 & 255); fflush(stdout); }
static void all(mach_port_t svc, const char *st) {
	rpccase("mach RPC", svc, 0, st); dsync(st); lockcase("pthread mutex", 0, st); lockcase("os_unfair_lock", 1, st); xpccase(st);
}
static int nstorm = 200;
static void *client(void *a) { mach_port_t svc = (mach_port_t)(uintptr_t)a; pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); usleep(2000); int b, c = pri_of(mach_thread_self(), &b); printf("DN client thread: base %d cur %d\n", b, c); fflush(stdout);
	xpc_start(); usleep(300000); all(svc, "no storm"); storm(nstorm, 1); all(svc, "storm"); storm(0, 0); return NULL; }
int main(int c, char **v) {
	mach_timebase_info_data_t t; mach_timebase_info(&t); tb = (double)t.numer / t.denom / 1e6;
	uint32_t sz = sizeof self_path; extern int _NSGetExecutablePath(char *, uint32_t *); _NSGetExecutablePath(self_path, &sz);
	if (c > 2 && !strcmp(v[1], "storm")) { setpriority(PRIO_DARWIN_PROCESS, 0, PRIO_DARWIN_BG); storm_main(atoi(v[2])); }
	if (c > 2 && !strcmp(v[1], "server")) { hold_ms = atoi(v[2]); mach_port_t *pp; mach_msg_type_number_t n; if (mach_ports_lookup(mach_task_self(), &pp, &n) != KERN_SUCCESS || n < 1 || pp[0] == MACH_PORT_NULL) { printf("DN server: no port\n"); return 1; } setpriority(PRIO_DARWIN_THREAD, 0, PRIO_DARWIN_BG); server(pp[0]); }
	alarm(170);
	if (c > 1) nstorm = atoi(v[1]); if (c > 2) hold_ms = atoi(v[2]);
	char path[64]; snprintf(path, sizeof path, "/tmp/donate.lock.%d", getpid()); lfd = open(path, O_CREAT | O_RDWR, 0600); unlink(path);
	setpriority(PRIO_DARWIN_ROLE, 0, 1);
	mach_port_t svc = start_server(); if (!svc) return 1;
	pthread_t s, u; pthread_create(&s, NULL, sampler, NULL); pthread_create(&u, NULL, client, (void *)(uintptr_t)svc); pthread_join(u, NULL); if (server_pid) { kill(server_pid, SIGKILL); waitpid(server_pid, NULL, 0); }
	return 0;
}
