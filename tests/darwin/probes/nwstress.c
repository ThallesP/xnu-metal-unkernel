/*
 * NECP flows under stress: PROCS processes, each with CONC connections at a time through Network.framework, to endpoints that answer, refuse, do not answer
 * and whose name does not resolve, cancelled after a random time or closed when they fail, out of order, for SECONDS. Prints counts every 5 s.
 *   nwstress SECONDS [PROCS [CONC [HOST]]]        HOST: a TCP endpoint that answers (default 10.0.2.2); with -k, every cancel happens at once
 *   cc -O1 -arch arm64 -fblocks -framework Network -o nwstress nwstress.c
 */
#include <Network/Network.h>
#include <dispatch/dispatch.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static _Atomic long made, ready, failed, waiting, cancelled, done_;
static int conc = 40; static const char *host = "10.0.2.2"; static dispatch_queue_t q; static double tend;
static double now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }
static void start(void);
static void one(int kind) {
	static const char *const H[] = { NULL, NULL, "192.0.2.1", "10.0.2.9", "no-such-host.invalid", "198.51.100.7" };
	static const char *const P[] = { "80", "443", "80", "81", "443", "9" };
	const char *h = H[kind] ? H[kind] : host;
	nw_endpoint_t e = nw_endpoint_create_host(h, P[kind]);
	nw_parameters_t p = kind == 1 ? nw_parameters_create_secure_tcp(NW_PARAMETERS_DEFAULT_CONFIGURATION, NW_PARAMETERS_DEFAULT_CONFIGURATION) : (kind == 5 ? nw_parameters_create_secure_udp(NW_PARAMETERS_DISABLE_PROTOCOL, NW_PARAMETERS_DEFAULT_CONFIGURATION) : nw_parameters_create_secure_tcp(NW_PARAMETERS_DISABLE_PROTOCOL, NW_PARAMETERS_DEFAULT_CONFIGURATION));
	nw_connection_t c = nw_connection_create(e, p); atomic_fetch_add(&made, 1);
	__block int over = 0;
	nw_connection_set_queue(c, q);
	void (^finish)(void) = ^{ if (over) return; over = 1; atomic_fetch_add(&done_, 1); };
	nw_connection_set_state_changed_handler(c, ^(nw_connection_state_t s, nw_error_t err) { (void)err;
		if (s == nw_connection_state_ready) { atomic_fetch_add(&ready, 1); dispatch_data_t d = dispatch_data_create("GET / HTTP/1.0\r\n\r\n", 18, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT); nw_connection_send(c, d, NW_CONNECTION_FINAL_MESSAGE_CONTEXT, true, ^(nw_error_t e2) { (void)e2; }); nw_connection_receive(c, 1, 4096, ^(dispatch_data_t d2, nw_content_context_t cx, bool complete, nw_error_t e3) { (void)d2; (void)cx; (void)complete; (void)e3; nw_connection_cancel(c); }); }
		else if (s == nw_connection_state_failed) { atomic_fetch_add(&failed, 1); nw_connection_cancel(c); }
		else if (s == nw_connection_state_waiting) { atomic_fetch_add(&waiting, 1); if (arc4random_uniform(3) == 0) nw_connection_restart(c); }
		else if (s == nw_connection_state_cancelled) { atomic_fetch_add(&cancelled, 1); finish(); nw_connection_set_state_changed_handler(c, NULL); if (now() < tend) start(); }
	});
	nw_connection_start(c);
	int ms = (int)(arc4random_uniform(10) < 3 ? arc4random_uniform(5) : arc4random_uniform(900));
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, ms * NSEC_PER_MSEC), q, ^{ if (arc4random_uniform(4)) nw_connection_cancel(c); else nw_connection_force_cancel(c); });
}
static void start(void) { one((int)arc4random_uniform(6)); }
static void worker(double secs) {
	tend = now() + secs; q = dispatch_queue_create("nw", DISPATCH_QUEUE_SERIAL);
	dispatch_async(q, ^{ for (int i = 0; i < conc; i++) start(); });
	for (int t = 0; now() < tend + 3; t++) { sleep(5); if (getenv("NW_TALK")) { printf("NW pid %d: made %ld ready %ld failed %ld waiting %ld cancelled %ld\n", getpid(), atomic_load(&made), atomic_load(&ready), atomic_load(&failed), atomic_load(&waiting), atomic_load(&cancelled)); fflush(stdout); } }
	_exit(0);
}
int main(int c, char **v) {
	double secs = c > 1 ? atof(v[1]) : 30; int procs = c > 2 ? atoi(v[2]) : 4; if (c > 3) conc = atoi(v[3]); if (c > 4) host = v[4];
	pid_t pid[64]; for (int i = 0; i < procs && i < 64; i++) { pid[i] = fork(); if (pid[i] == 0) { if (i == 0) setenv("NW_TALK", "1", 1); worker(secs); } }
	int bad = 0; for (int i = 0; i < procs; i++) { int st; waitpid(pid[i], &st, 0); if (!WIFEXITED(st)) { bad++; printf("NW worker died, signal %d\n", WTERMSIG(st)); } }
	printf("NW end, %d workers died\n", bad); return bad;
}
