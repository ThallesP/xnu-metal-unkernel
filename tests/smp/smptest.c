/* The kernel lock, idle, shootdowns and page moves of port/smp under several Workers (smp.test.mjs). */
#include "xnu_smp.h"
#define EXPORT __attribute__((used, visibility("default")))
#define load(p)     __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define store(p, v) __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)

static smp_u32
rnd(smp_u32 *s)
{
	*s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5;
	return *s;
}

/* ---- the lock: plain counters and the "one CPU" words ---- */
smp_u64 current_thread_word, daif_word;
smp_u64 plain_counter, plain_array[64], lock_errors;

EXPORT void
setup_ctx(void)
{
	xnu_smp_ctx_add(&current_thread_word);
	xnu_smp_ctx_add(&daif_word);
}

/* mix: now and then yields, idles and user windows between increments, like a kernel */
EXPORT void
lock_hammer(smp_u32 n, smp_u32 seed, smp_u32 mix)
{
	smp_u32 me = xnu_smp_self(), s = seed * 2654435761u + 1;

	xnu_smp_lock();
	current_thread_word = 1000 + me;
	daif_word = 2000 + me;
	for (smp_u32 i = 0; i < n; i++) {
		smp_u64 v = plain_counter;
		for (smp_u32 j = 0; j < (rnd(&s) & 15); j++) {
			plain_array[j]++;
		}
		plain_counter = v + 1;
		if (current_thread_word != 1000 + me || daif_word != 2000 + me) {
			lock_errors++;
			current_thread_word = 1000 + me;
			daif_word = 2000 + me;
		}
		switch (mix ? rnd(&s) % 8 : 7) {
		case 0:
			xnu_smp_spin_yield();
			break;
		case 1:
			xnu_smp_raise(rnd(&s) % xnu_smp_area.ncpus, XNU_SMP_IPI);
			break;
		case 2:
			(void)xnu_smp_take(XNU_SMP_FOR_KERNEL);
			(void)xnu_smp_idle(20000);
			(void)xnu_smp_take(XNU_SMP_FOR_KERNEL);
			break;
		default:
			(void)xnu_smp_take(XNU_SMP_FOR_KERNEL);
			if (xnu_smp_user_enter() == 0) {
				if (xnu_smp_user_exit() == 0 && xnu_smp_user_reenter() == 0) {
					(void)xnu_smp_user_exit();
				}
				xnu_smp_lock();
			}
		}
	}
	xnu_smp_unlock();
}

/* ---- page moves ------------------------------------------------------------- */
/*
 * PAGES user pages, each at one of two homes; a page-table word per page: home | 1, or 0. "User" CPUs add 1 to words of
 * pages through a cached translation, as kwemu does, and poll the pending word. The "kernel" moves pages between homes
 * under the lock, as wasm_pmap.c's kernel_enter() and kernel_unmap_page() do. If the order is right no addition is lost.
 *   order 0: break before make: table word 0, shootdown, copy, new word (the plan's)
 *   order 1: copy, new word, shootdown (wasm_pmap.c's order today: right with one CPU only)
 *   order 2: as 0 without the shootdown's wait for other CPUs (no shootdown at all)
 */
#define PAGES 16
#define PBYTES 16384
static unsigned char homes[2][PAGES][PBYTES] __attribute__((aligned(65536)));
smp_u64 ptab[PAGES];
smp_u32 moves_done, users_running, stop_moves;
smp_u64 faults, lost_ok;

#define TLB_CPUS XNU_SMP_MAX_CPUS
static smp_u64 tlb[TLB_CPUS][PAGES];    /* each only used by its CPU */
static smp_u64 flushes[TLB_CPUS];

EXPORT void
tlb_flush_range(smp_u64 start, smp_u64 end)
{
	for (smp_u64 p = start / PBYTES; p < PAGES && p * PBYTES < end; p++) {
		tlb[xnu_smp_self()][p] = 0;
	}
	flushes[xnu_smp_self()]++;
}

EXPORT void
tlb_flush_all(void)
{
	tlb_flush_range(0, PAGES * PBYTES);
}

EXPORT void
moves_setup(void)
{
	for (int p = 0; p < PAGES; p++) {
		ptab[p] = (smp_u64)(unsigned long)homes[0][p] | 1;
	}
}

static void
move_page(int p, int order)
{
	smp_u64 *from = (smp_u64 *)(unsigned long)(ptab[p] & ~1ULL);
	smp_u64 *to = (smp_u64 *)(unsigned long)((unsigned char *)from == homes[0][p] ? homes[1][p] : homes[0][p]);

	if (order != 1) {
		ptab[p] = 0;
		if (order == 0) {
			xnu_smp_shootdown(7, (smp_u64)p * PBYTES, (smp_u64)(p + 1) * PBYTES);
		}
	}
	for (int i = 0; i < PBYTES / 8; i++) {
		to[i] = from[i];
	}
	ptab[p] = (smp_u64)(unsigned long)to | 1;
	if (order == 1) {
		xnu_smp_shootdown(7, (smp_u64)p * PBYTES, (smp_u64)(p + 1) * PBYTES);
	}
	tlb[xnu_smp_self()][p] = 0;
}

/* a kernel CPU: moves pages until told to stop; also takes the lock for nothing, as system calls do */
EXPORT smp_u32
mover(smp_u32 n, smp_u32 seed, smp_u32 order)
{
	smp_u32 s = seed * 2654435761u + 1, done = 0;
	while (done < n && !load(&stop_moves)) {
		xnu_smp_lock();
		move_page(rnd(&s) % PAGES, (int)order);
		done++;
		xnu_smp_unlock();
		for (volatile int i = 0; i < 300; i++) {
		}
	}
	__atomic_fetch_add(&moves_done, done, __ATOMIC_SEQ_CST);
	return done;
}

/* a user CPU: n additions; "instructions" between polls as kwemu's blocks; returns page faults taken */
EXPORT smp_u32
user(smp_u32 n, smp_u32 seed)
{
	smp_u32 me = xnu_smp_self(), s = seed * 2654435761u + 1, nfault = 0;
	smp_u32 *irq = &xnu_smp_area.cpu[me].irq;
	smp_u32 locked = 1;

	xnu_smp_lock();
	xnu_smp_set_root(7);
	while (n > 0) {
		if (locked) {
			(void)xnu_smp_take(XNU_SMP_FOR_KERNEL);
			if (xnu_smp_user_enter() != 0) {
				continue;
			}
		} else if (xnu_smp_user_reenter() != 0) {
			xnu_smp_lock();
			locked = 1;
			continue;
		}
		/* kw_run */
		int fault = 0;
		while (n > 0 && !load(irq)) {
			for (int k = 0; k < 64 && n > 0; k++) {
				smp_u32 r = rnd(&s);
				int p = (int)(r % PAGES);
				smp_u64 h = tlb[me][p];
				if (h == 0) {
					h = load(&ptab[p]);
					if (!(h & 1)) {
						fault = 1;
						break;
					}
					h &= ~1ULL;
					tlb[me][p] = h;
				}
				/* each CPU has words of its own: only a move can lose an addition (no data race in the guest) */
				((smp_u64 *)(unsigned long)h)[(r >> 8) % (PBYTES / 8 / TLB_CPUS) * TLB_CPUS + me]++;
				n--;
			}
			if (fault) {
				break;
			}
		}
		smp_u32 k = xnu_smp_user_exit();
		locked = 0;
		if (k || fault) {
			xnu_smp_lock();
			locked = 1;
			if (fault) {
				nfault++;       /* the page table is whole again: the mover had the lock */
			}
			(void)xnu_smp_take(XNU_SMP_FOR_KERNEL);
		}
	}
	if (locked) {
		xnu_smp_unlock();
	}
	return nfault;
}

EXPORT smp_u64
sum_all(void)
{
	smp_u64 t = 0;
	for (int p = 0; p < PAGES; p++) {
		smp_u64 *h = (smp_u64 *)(unsigned long)(ptab[p] & ~1ULL);
		for (int i = 0; i < PBYTES / 8; i++) {
			t += h[i];
		}
	}
	return t;
}

EXPORT smp_u64
flush_count(smp_u32 c)
{
	return flushes[c];
}

/* ---- idle: a token passed round the CPUs by IPIs ---- */
smp_u64 token;

EXPORT smp_u64
ring(smp_u32 rounds)
{
	smp_u32 me = xnu_smp_self(), n = xnu_smp_area.ncpus;
	xnu_smp_lock();
	while (token < (smp_u64)rounds * n) {
		if (token % n == me) {
			token++;
			xnu_smp_raise((me + 1) % n, XNU_SMP_IPI);
		}
		(void)xnu_smp_take(XNU_SMP_IPI);
		if (token < (smp_u64)rounds * n && token % n != me) {
			(void)xnu_smp_idle(-1);
		}
	}
	for (smp_u32 c = 0; c < n; c++) {
		if (c != me) {
			xnu_smp_raise(c, XNU_SMP_IPI);  /* let the others see the end */
		}
	}
	xnu_smp_unlock();
	return token;
}

/* a holder of the lock waits for another CPU to change memory under the lock (a spinlock's owner that yielded) */
smp_u32 flag_a, flag_b;
EXPORT smp_u32
pingpong(smp_u32 n, smp_u32 who)
{
	smp_u32 *mine = who ? &flag_b : &flag_a, *other = who ? &flag_a : &flag_b;
	xnu_smp_lock();
	for (smp_u32 i = 1; i <= n; i++) {
		*(volatile smp_u32 *)mine = i;
		while (*(volatile smp_u32 *)other < i) {
			xnu_smp_spin_yield();
		}
	}
	xnu_smp_unlock();
	return n;
}

/* the RPC from a lock holder: the host import does it (smp.test.mjs) */
__attribute__((import_module("test"), import_name("device_call"))) smp_u32 device_call(smp_u32 x);
EXPORT smp_u32
rpc_hammer(smp_u32 n, smp_u32 seed)
{
	smp_u32 bad = 0;
	for (smp_u32 i = 0; i < n; i++) {
		xnu_smp_lock();
		bad += device_call(seed + i) != seed + i + 1;
		xnu_smp_unlock();
	}
	return bad;
}

/* the clock: all idle only when everyone is */
EXPORT smp_u32
idle_until(smp_u64 deadline)
{
	smp_u32 me = xnu_smp_self(), woke = 0;
	xnu_smp_lock();
	store(&xnu_smp_area.cpu[me].deadline, deadline);
	for (;;) {
		smp_u64 now = load(&xnu_smp_area.skew);
		if (now >= deadline) {
			break;
		}
		if (xnu_smp_all_idle(now)) {
			xnu_smp_clock_jump(xnu_smp_min_deadline() - now);
			continue;
		}
		(void)xnu_smp_idle(-1);
		(void)xnu_smp_take(XNU_SMP_FOR_KERNEL);
		if (load(&xnu_smp_area.cpu[me].deadline) == 0) {
			store(&xnu_smp_area.cpu[me].deadline, deadline);
		}
		woke++;
	}
	store(&xnu_smp_area.cpu[me].deadline, ~0ULL);
	store(&xnu_smp_area.cpu[me].online, 0);
	/* the others' view: this CPU is gone; who sleeps last must look again */
	for (smp_u32 c = 0; c < xnu_smp_area.ncpus; c++) {
		if (c != me) {
			xnu_smp_raise(c, XNU_SMP_IPI);
		}
	}
	xnu_smp_unlock();
	return woke;
}
