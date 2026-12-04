/*
 * User and system time, by every account the kernel keeps, of a pure user loop and of a system-call loop: getrusage (self and children),
 * thread_info, task_info, proc_pid_rusage, and its coalition (shared with
 * others on a Mac: only its growth says anything). A Mac's answer (26.6): user loop 99.9 % user; kernel-heavy loops mostly system.
 *   timeprobe [SECONDS]      cc -O1 -arch arm64 -o timeprobe timeprobe.c
 */
#include <fcntl.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static double now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }
static double tv(struct timeval t) { return t.tv_sec + t.tv_usec / 1e6; }
struct acct { double u, s; };
static struct acct ru(int who) { struct rusage r; getrusage(who, &r); return (struct acct){ tv(r.ru_utime), tv(r.ru_stime) }; }
static struct acct th(void) { struct thread_basic_info b; mach_msg_type_number_t n = THREAD_BASIC_INFO_COUNT; thread_act_t t = mach_thread_self(); thread_info(t, THREAD_BASIC_INFO, (thread_info_t)&b, &n); mach_port_deallocate(mach_task_self(), t);
	return (struct acct){ b.user_time.seconds + b.user_time.microseconds / 1e6, b.system_time.seconds + b.system_time.microseconds / 1e6 }; }
static struct acct tk(void) { struct task_basic_info_64 b; mach_msg_type_number_t n = TASK_BASIC_INFO_64_COUNT; task_info(mach_task_self(), TASK_BASIC_INFO_64, (task_info_t)&b, &n);
	struct task_thread_times_info tt; n = TASK_THREAD_TIMES_INFO_COUNT; task_info(mach_task_self(), TASK_THREAD_TIMES_INFO, (task_info_t)&tt, &n);
	return (struct acct){ b.user_time.seconds + b.user_time.microseconds / 1e6 + tt.user_time.seconds + tt.user_time.microseconds / 1e6, b.system_time.seconds + b.system_time.microseconds / 1e6 + tt.system_time.seconds + tt.system_time.microseconds / 1e6 }; }
static struct acct pr(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); mach_timebase_info_data_t tb; mach_timebase_info(&tb); double k = 1e-9 * tb.numer / tb.denom; return (struct acct){ r.ri_user_time * k, r.ri_system_time * k }; }
static double coalition(void) {
	struct proc_pidcoalitioninfo { uint64_t id[2]; uint64_t r[3]; } ci; if (proc_pidinfo(getpid(), 20, 0, &ci, sizeof ci) <= 0) return -1;
	uint64_t buf[128]; memset(buf, 0, sizeof buf); size_t sz = sizeof buf;   /* coalition_info(COALITION_INFO_RESOURCE_USAGE, ...): tasks_started, tasks_exited, time_nonempty, cpu_time */
	if (syscall(459 + 0, 1, (void *)&ci.id[0], buf, &sz) != 0) return -1;
	mach_timebase_info_data_t tb; mach_timebase_info(&tb); return buf[3] * 1e-9 * tb.numer / tb.denom;
}
static volatile uint64_t sink;
static void user_loop(double s) { double e = now() + s; while (now() < e) { for (int i = 0; i < 200000; i++) sink = sink * 31 + i; } }
static void read_loop(double s) { static char b[1 << 20]; int fd = open("/dev/zero", O_RDONLY); double e = now() + s; while (now() < e) read(fd, b, sizeof b); close(fd); }
static void mmap_loop(double s) { double e = now() + s; while (now() < e) { for (int i = 0; i < 50; i++) { char *m = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0); for (size_t k = 0; k < (1 << 20); k += 16384) m[k] = 1; munmap(m, 1 << 20); } } }
static void sys_loop(double s) { double e = now() + s; while (now() < e) { for (int i = 0; i < 2000; i++) syscall(SYS_getppid); } }
static void show(const char *w, struct acct a, struct acct b, double wall) { double u = b.u - a.u, s = b.s - a.s; printf("TP   %-22s user %6.3f sys %6.3f  user share %5.1f %%  (wall %.3f, total/wall %.2f)\n", w, u, s, u + s > 0 ? 100 * u / (u + s) : -1, wall, (u + s) / wall); }
static void measure(const char *name, void (*f)(double), double secs) {
	struct acct r0 = ru(RUSAGE_SELF), t0 = th(), k0 = tk(), p0 = pr(); double c0 = coalition(), w0 = now();
	f(secs);
	double wall = now() - w0; struct acct r1 = ru(RUSAGE_SELF), t1 = th(), k1 = tk(), p1 = pr(); double c1 = coalition();
	printf("TP %s\n", name); show("getrusage self", r0, r1, wall); show("thread_info", t0, t1, wall); show("task_info", k0, k1, wall); show("proc_pid_rusage", p0, p1, wall);
	if (c0 >= 0 && c1 >= 0) printf("TP   coalition cpu time %.3f (process total %.3f)\n", c1 - c0, (p1.u + p1.s) - (p0.u + p0.s));
}
int main(int c, char **v) {
	double secs = c > 1 ? atof(v[1]) : 2;
	measure("pure user loop", user_loop, secs);
	measure("getppid loop", sys_loop, secs);
	measure("read 1 MiB of /dev/zero", read_loop, secs);
	measure("mmap, touch, munmap 1 MiB", mmap_loop, secs);
	struct acct a = ru(RUSAGE_CHILDREN); double w0 = now();
	pid_t p = fork(); if (p == 0) { user_loop(secs); _exit(0); } int st; waitpid(p, &st, 0);
	show("children (user loop)", a, ru(RUSAGE_CHILDREN), now() - w0);
	return 0;
}
