/*
 * The priority of a user-interactive thread in an app-type process and by its role: what RunningBoard gives a focused app.
 * posix_spawns itself as an app (POSIX_SPAWN_PROC_TYPE_APP_DEFAULT), then sets roles on itself with setpriority(PRIO_DARWIN_ROLE).
 *   cc -O1 -arch arm64 -o qosapp qosapp.c
 */
#include <errno.h>
#include <mach/mach.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#include <sys/wait.h>
#ifndef PRIO_DARWIN_ROLE
#define PRIO_DARWIN_ROLE 6      /* bsd/sys/resource_private.h */
#endif
extern char **environ;
extern int posix_spawnattr_setprocesstype_np(posix_spawnattr_t *, int);
static void *ui(void *a) {
	pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); usleep(2000);
	struct policy_timeshare_info ts; mach_msg_type_number_t n = POLICY_TIMESHARE_INFO_COUNT; thread_act_t t = mach_thread_self();
	thread_info(t, THREAD_SCHED_TIMESHARE_INFO, (thread_info_t)&ts, &n);
	printf("QA %-28s UI thread base %d cur %d max %d\n", (const char *)a, ts.base_priority, ts.cur_priority, ts.max_priority); fflush(stdout);
	return NULL;
}
static void run(const char *w) { pthread_t t; pthread_create(&t, NULL, ui, (void *)w); pthread_join(t, NULL); }
int main(int c, char **v) {
	if (c > 1 && !strcmp(v[1], "child")) {
		run("as spawned");
		static const struct { int r; const char *n; } R[] = { { 1, "role UI focal" }, { 2, "role UI" }, { 4, "role UI non-focal" }, { 3, "role non-UI" }, { 5, "role TAL launch" }, { 0, "role default" } };
		for (int i = 0; i < 6; i++) { errno = 0; int e = setpriority(PRIO_DARWIN_ROLE, 0, R[i].r); char b[64]; snprintf(b, sizeof b, "%s (%s)", R[i].n, e ? strerror(errno) : "set"); run(strdup(b)); }
		return 0;
	}
	posix_spawnattr_t at; posix_spawnattr_init(&at); pid_t p; char *a[] = { v[0], "child", NULL };
	static const struct { int t; const char *n; } T[] = { { 0x100, "app default" }, { 0x200, "app non-UI" }, { 0x300, "daemon standard" }, { 0x400, "daemon interactive" }, { 0x500, "daemon background" }, { 0x600, "daemon adaptive" } };
	for (int i = 0; i < 6; i++) {
		posix_spawnattr_init(&at); int e = posix_spawnattr_setprocesstype_np(&at, T[i].t); int s = posix_spawn(&p, v[0], NULL, &at, a, environ), st;
		printf("QA === %s: setprocesstype %d spawn %d\n", T[i].n, e, s); fflush(stdout); if (s == 0) waitpid(p, &st, 0);
	}
	return 0;
}
