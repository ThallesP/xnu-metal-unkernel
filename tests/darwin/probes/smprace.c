/*
 * Races between CPUs, for a guest with more than one (docs/smp-plan-2.md): every case has a sum or a forbidden outcome.
 *   cc -O1 -o smprace smprace.c; ./smprace [threads] [scale] [case]     prints "ok NAME" or "FAIL NAME ..."; exit 1 on a failure
 * Passes on a Mac. With one emulated CPU it passes too, and says little.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <os/lock.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/event.h>
#include <sys/socket.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>

static int T = 4, SCALE = 1, fails;
static const char *only;
typedef void *(*fn)(void *);
static pthread_t th[64];

static void run(fn f, int n) {
	for (long i = 0; i < n; i++) pthread_create(&th[i], NULL, f, (void *)i);
	for (int i = 0; i < n; i++) pthread_join(th[i], NULL);
}
static void verdict(const char *name, int ok, const char *fmt, long a, long b) {
	if (ok) { printf("ok %s\n", name); return; }
	fails++; printf("FAIL %s: ", name); printf(fmt, a, b); printf("\n");
}
static int want(const char *n) { return !only || !strcmp(only, n); }

/* ---- counters: LSE, LL/SC, mutex, unfair lock, rwlock, semaphore by condition ---- */
static _Atomic long c_lse, c_llsc; static long c_mtx, c_unf, c_rw;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER; static os_unfair_lock unf = OS_UNFAIR_LOCK_INIT; static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static long llsc_add(_Atomic long *p) {
	long v; int f;
	__asm__ volatile("1: ldaxr %0, [%2]\n add %0, %0, #1\n stlxr %w1, %0, [%2]\n cbnz %w1, 1b" : "=&r"(v), "=&r"(f) : "r"(p) : "memory");
	return v;
}
static void *counters(void *x) {
	(void)x;
	for (int i = 0; i < 20000 * SCALE; i++) {
		atomic_fetch_add(&c_lse, 1); llsc_add(&c_llsc);
		pthread_mutex_lock(&mtx); c_mtx++; pthread_mutex_unlock(&mtx);
		os_unfair_lock_lock(&unf); c_unf++; os_unfair_lock_unlock(&unf);
		if (i % 16 == 0) { pthread_rwlock_wrlock(&rw); c_rw++; pthread_rwlock_unlock(&rw); } else { pthread_rwlock_rdlock(&rw); (void)*(volatile long *)&c_rw; pthread_rwlock_unlock(&rw); }
	}
	return NULL;
}

/* ---- litmus: MP and SB; forbidden outcomes with acquire/release and with DMB ---- */
static _Atomic long lx, ly, lturn; static long l_bad; static _Atomic long lr0, lr1, lgo0, lgo1;
static void *mp_w(void *a) { (void)a; for (long i = 1; i <= 200000L * SCALE; i++) { atomic_store_explicit(&lx, i, memory_order_relaxed); atomic_store_explicit(&ly, i, memory_order_release); } return NULL; }
static void *mp_r(void *a) { (void)a; long s = 0; while (s < 200000L * SCALE) { s = atomic_load_explicit(&ly, memory_order_acquire); if (atomic_load_explicit(&lx, memory_order_relaxed) < s) l_bad++; } return NULL; }
static void *mp(void *i) { return (long)i == 0 ? mp_w(i) : mp_r(i); }
static void *sb(void *i) {          /* x=1; DMB; r=y  against  y=1; DMB; r=x: both zero is forbidden */
	long me = (long)i;
	for (long k = 1; k <= 20000L * SCALE; k++) {
		_Atomic long *mine = me ? &ly : &lx, *other = me ? &lx : &ly;
		atomic_store_explicit(mine, k, memory_order_relaxed);
		__asm__ volatile("dmb ish" ::: "memory");
		long r = atomic_load_explicit(other, memory_order_relaxed);
		atomic_store(me ? &lr1 : &lr0, r);
		atomic_store(me ? &lgo1 : &lgo0, k);
		while (atomic_load(me ? &lgo0 : &lgo1) < k) sched_yield();
		if (me == 0) { if (atomic_load(&lr0) < k && atomic_load(&lr1) < k) l_bad++; atomic_store(&lturn, k); } else while (atomic_load(&lturn) < k) sched_yield();
	}
	return NULL;
}

/* ---- memory: one thread unmaps, protects, remaps; the others write; each counts its own slots ---- */
#define PG 16384
static char *area; static _Atomic int mem_stop; static _Atomic long mem_writes;
static void *mem_writer(void *i) {
	long me = (long)i, n = 0; volatile long *p = (long *)(area + (size_t)me * PG);
	while (!atomic_load(&mem_stop)) { for (int k = 0; k < 64; k++) { p[k * 8]++; n++; } }
	long s = 0; for (int k = 0; k < 64; k++) s += p[k * 8];
	atomic_fetch_add(&mem_writes, s == n ? 0 : 1);
	return NULL;
}
static void *mem_mover(void *i) {
	(void)i;
	for (int k = 0; k < 300 * SCALE; k++) {
		/* a private copy of every page's neighbour: shared mappings of the same pages come and go, protections flip on pages nobody writes */
		mach_vm_address_t to = 0; vm_prot_t cur, max;
		kern_return_t kr = mach_vm_remap(mach_task_self(), &to, (mach_vm_size_t)(T + 2) * PG, 0, VM_FLAGS_ANYWHERE, mach_task_self(), (mach_vm_address_t)area, FALSE, &cur, &max, VM_INHERIT_SHARE);
		if (kr != KERN_SUCCESS) { mem_writes += 1000; return NULL; }
		volatile char *q = (char *)to; long sum = 0; for (int p = 0; p < T + 2; p++) sum += q[(size_t)p * PG];
		char *scratch = mmap(NULL, 8 * PG, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
		memset(scratch, k, 8 * PG); mprotect(scratch, 4 * PG, PROT_READ); if (scratch[3 * PG] != (char)k) mem_writes += 1000;
		munmap(scratch, 8 * PG);
		int fds[2]; char buf[512]; if (pipe(fds) == 0) { if (write(fds[1], (void *)(area + (size_t)(T + 1) * PG), 512) == 512 && read(fds[0], buf, 512) == 512 && memcmp(buf, area + (size_t)(T + 1) * PG, 512)) mem_writes += 1000; close(fds[0]); close(fds[1]); }
		mach_vm_deallocate(mach_task_self(), to, (mach_vm_size_t)(T + 2) * PG);
	}
	atomic_store(&mem_stop, 1);
	return NULL;
}
static void *mem(void *i) { return (long)i == T ? mem_mover(i) : mem_writer(i); }

/* ---- copy on write: fork while threads write; a child must see a page that is whole ---- */
static _Atomic int cow_stop; static long *cow;
static void *cow_writer(void *i) { long me = (long)i; volatile long *p = (long *)((char *)cow + (size_t)me * PG); for (long k = 1; !atomic_load(&cow_stop); k++) { for (int j = 0; j < 32; j++) p[j] = k; } return NULL; }
static void *cow_forker(void *i) {
	(void)i; long bad = 0;
	for (int k = 0; k < 15 * SCALE; k++) {
		pid_t pid = fork();
		if (pid == 0) {       /* the child's copy does not change under it: two reads agree, and it can write it */
			long b = 0; for (int t = 0; t < T; t++) { volatile long *p = (long *)((char *)cow + (size_t)t * PG); long a[32]; for (int j = 0; j < 32; j++) a[j] = p[j]; for (int j = 0; j < 32; j++) b += p[j] != a[j]; p[0] = -1; b += p[0] != -1; }
			_exit(b ? 1 : 0);
		}
		int st; waitpid(pid, &st, 0); bad += !WIFEXITED(st) || WEXITSTATUS(st);
	}
	atomic_store(&cow_stop, 1); l_bad += bad; return NULL;
}
static void *cowt(void *i) { return (long)i == T ? cow_forker(i) : cow_writer(i); }

/* ---- messages: socketpair and mach ports ping-pong, kqueue wake-ups, condition hand-over, signals ---- */
static int sv[2]; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER; static long turn;
static void *sock(void *i) { long me = (long)i; for (long k = 0; k < 2000L * SCALE; k++) { long v = k; if (me == 0) { if (write(sv[0], &v, 8) != 8 || read(sv[0], &v, 8) != 8 || v != k + 1) l_bad++; } else { if (read(sv[1], &v, 8) != 8 || v != k) l_bad++; v++; if (write(sv[1], &v, 8) != 8) l_bad++; } } return NULL; }
static void *hand(void *i) { long me = (long)i; for (long k = 0; k < 2000L * SCALE; k++) { pthread_mutex_lock(&mtx); while (turn % T != me) pthread_cond_wait(&cv, &mtx); turn++; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mtx); } return NULL; }
static _Atomic long sigs; static void onsig(int s) { (void)s; atomic_fetch_add(&sigs, 1); }
static _Atomic int spin_stop; static void *spinner(void *i) { (void)i; volatile long n = 0; while (!atomic_load(&spin_stop)) n++; return NULL; }
static mach_port_t port;
static void *machp(void *i) {
	struct { mach_msg_header_t h; long v; mach_msg_trailer_t t; } m; long me = (long)i;
	for (long k = 0; k < 2000L * SCALE; k++) {
		if (me == 0) { memset(&m, 0, sizeof m); m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0); m.h.msgh_size = sizeof m - sizeof m.t; m.h.msgh_remote_port = port; m.v = k; if (mach_msg(&m.h, MACH_SEND_MSG, m.h.msgh_size, 0, 0, 0, 0)) l_bad++; }
		else { if (mach_msg(&m.h, MACH_RCV_MSG, 0, sizeof m, port, 0, 0) || m.v != k) l_bad++; }
	}
	return NULL;
}

int main(int argc, char **argv) {
	if (argc > 1) T = atoi(argv[1]); if (argc > 2) SCALE = atoi(argv[2]); if (argc > 3) only = argv[3];
	if (T < 2 || T > 32) T = 4;
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (want("counters")) { long n = 20000L * SCALE * T; run(counters, T); verdict("counters", c_lse == n && c_llsc == n && c_mtx == n && c_unf == n && c_rw == (long)T * ((20000L * SCALE + 15) / 16), "lse %ld of %ld", c_lse, n); }
	if (want("mp")) { l_bad = 0; lx = ly = 0; run(mp, 2); verdict("mp", l_bad == 0, "%ld forbidden, %ld", l_bad, 0); }
	if (want("sb")) { l_bad = 0; lx = ly = lr0 = lr1 = lgo0 = lgo1 = lturn = 0; run(sb, 2); verdict("sb", l_bad == 0, "%ld forbidden, %ld", l_bad, 0); }
	if (want("mem")) { area = mmap(NULL, (size_t)(T + 2) * PG, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0); memset(area + (size_t)(T + 1) * PG, 7, 512); run(mem, T + 1); verdict("mem", mem_writes == 0, "%ld lost or wrong, %ld", mem_writes, 0); }
	if (want("cow")) { l_bad = 0; cow = mmap(NULL, (size_t)T * PG, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0); run(cowt, T + 1); verdict("cow", l_bad == 0, "%ld bad children, %ld", l_bad, 0); }
	if (want("sock")) { l_bad = 0; socketpair(AF_UNIX, SOCK_STREAM, 0, sv); run(sock, 2); verdict("sock", l_bad == 0, "%ld, %ld", l_bad, 0); }
	if (want("hand")) { turn = 0; run(hand, T); verdict("hand", turn == 2000L * SCALE * T, "%ld of %ld", turn, 2000L * SCALE * T); }
	if (want("mach")) { l_bad = 0; mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port); run(machp, 2); verdict("mach", l_bad == 0, "%ld, %ld", l_bad, 0); }
	if (want("signal")) {
		signal(SIGUSR1, onsig); for (long i = 0; i < T; i++) pthread_create(&th[i], NULL, spinner, (void *)i);
		long sent = 0; for (int k = 0; k < 200 * SCALE; k++) { if (pthread_kill(th[k % T], SIGUSR1) == 0) sent++; usleep(500); if (k % 20 == 0) { thread_t m = pthread_mach_thread_np(th[k % T]); thread_suspend(m); usleep(200); thread_resume(m); } }
		usleep(200000); atomic_store(&spin_stop, 1); for (int i = 0; i < T; i++) pthread_join(th[i], NULL);
		verdict("signal", sigs > 0 && sigs <= sent, "%ld of %ld", sigs, sent);
	}
	printf("smprace: %s\n", fails ? "FAILED" : "all ok");
	return fails != 0;
}
