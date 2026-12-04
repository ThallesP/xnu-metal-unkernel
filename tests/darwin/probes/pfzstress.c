/*
 * The preemption-free zone of the commpage: OSAtomicFifoEnqueue/Dequeue (which some libplatforms run there) from several threads while
 * SIGALRM every 1 ms and a yield storm interrupt them. Every element must come out exactly once.   pfzstress [SECONDS [THREADS]]
 */
#include <libkern/OSAtomic.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
struct el { struct el *next; _Atomic int owner; int id; };
static OSFifoQueueHead q; static struct el *els; static int n = 4000; static _Atomic long deq, dup_, sigs; static volatile int stop;
static void on_alarm(int s) { (void)s; atomic_fetch_add(&sigs, 1); }
static void *work(void *a) {
	unsigned s = (unsigned)(uintptr_t)a + 1;
	while (!stop) {
		struct el *e = OSAtomicFifoDequeue(&q, offsetof(struct el, next)); if (!e) { sched_yield(); continue; }
		int o = 0; if (!atomic_compare_exchange_strong(&e->owner, &o, 1)) atomic_fetch_add(&dup_, 1);
		atomic_fetch_add(&deq, 1); s = s * 1103515245 + 12345; if ((s >> 16 & 7) == 0) for (volatile int k = 0; k < 200; k++) { }
		atomic_store(&e->owner, 0); OSAtomicFifoEnqueue(&q, e, offsetof(struct el, next));
	}
	return NULL;
}
int main(int c, char **v) {
	double secs = c > 1 ? atof(v[1]) : 10; int th = c > 2 ? atoi(v[2]) : 6;
	els = calloc((size_t)n, sizeof *els); for (int i = 0; i < n; i++) { els[i].id = i; OSAtomicFifoEnqueue(&q, &els[i], offsetof(struct el, next)); }
	signal(SIGALRM, on_alarm); struct itimerval it = { { 0, 1000 }, { 0, 1000 } }; setitimer(ITIMER_REAL, &it, NULL);
	pthread_t t[64]; for (int i = 0; i < th; i++) pthread_create(&t[i], NULL, work, (void *)(uintptr_t)(i * 7919));
	struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); do { usleep(50000); clock_gettime(CLOCK_MONOTONIC, &b); } while ((b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9 < secs);
	stop = 1; for (int i = 0; i < th; i++) pthread_join(t[i], NULL);
	struct itimerval off = { 0 }; setitimer(ITIMER_REAL, &off, NULL); int out = 0; while (OSAtomicFifoDequeue(&q, offsetof(struct el, next))) out++;
	printf("PZ dequeues %ld, double owners %ld, signals %ld, elements at the end %d of %d: %s\n", (long)deq, (long)dup_, (long)sigs, out, n, dup_ == 0 && out == n ? "ok" : "BAD"); return !(dup_ == 0 && out == n);
}
