/*
 * xnu-wasm, several CPUs: the exclusive monitor of wasm_compat_smp.h and the 16-byte atomics (port/osfmk-wasm/wasm_misc.c
 * has them for one CPU). Built without XNU's headers, with -matomics.
 */
typedef unsigned long long u64;
typedef unsigned int u32;

__asm__(".globaltype xnu_smp_mon_addr, i64\n.globl xnu_smp_mon_addr\nxnu_smp_mon_addr:\n"
    ".globaltype xnu_smp_mon_value, i64\n.globl xnu_smp_mon_value\nxnu_smp_mon_value:\n");

void
__xnu_smp_monitor_set(unsigned long addr, u64 value)
{
	__asm__ volatile ("local.get %0\n\tglobal.set xnu_smp_mon_addr\n\tlocal.get %1\n\tglobal.set xnu_smp_mon_value" : : "r"((u64)addr), "r"(value));
}

/* one try per load: a store ends the sequence, whatever comes of it */
u64
__xnu_smp_monitor_value(unsigned long addr, int *valid)
{
	u64 a, v;
	__asm__ volatile ("global.get xnu_smp_mon_addr\n\tlocal.set %0\n\tglobal.get xnu_smp_mon_value\n\tlocal.set %1" : "=r"(a), "=r"(v));
	*valid = a == (u64)addr;
	__xnu_smp_monitor_set(0, 0);
	return v;
}

void
__xnu_smp_monitor_clear(void)
{
	__xnu_smp_monitor_set(0, 0);
}

/*
 * 16-byte atomics: one lock for all of them (as unkernel's kernel and kwemu's pair_lock). Nothing else may access such a
 * word with 8-byte operations meanwhile; loads of it must come here too (__atomic_load with size 16).
 */
static u32 lock16;

static void
take16(void)
{
	while (__atomic_exchange_n(&lock16, 1, __ATOMIC_ACQUIRE)) {
	}
}

static void
drop16(void)
{
	__atomic_store_n(&lock16, 0, __ATOMIC_RELEASE);
}

unsigned __int128 xnu_smp_fetch_add_16(volatile void *p, unsigned __int128 v, int order);
unsigned __int128
xnu_smp_fetch_add_16(volatile void *p, unsigned __int128 v, int order)
{
	volatile u64 *w = p;
	(void)order;
	take16();
	u64 lo = w[0], hi = w[1], nlo = lo + (u64)v;
	w[0] = nlo;
	w[1] = hi + (u64)(v >> 64) + (nlo < lo);
	drop16();
	return ((unsigned __int128)hi << 64) | lo;
}

int xnu_smp_compare_exchange_16(volatile void *p, void *expected, void *desired);
int
xnu_smp_compare_exchange_16(volatile void *p, void *expected, void *desired)
{
	volatile u64 *w = p;
	u64 *e = expected, *d = desired;
	take16();
	u64 lo = w[0], hi = w[1];
	int ok = lo == e[0] && hi == e[1];
	if (ok) {
		w[0] = d[0];
		w[1] = d[1];
	} else {
		e[0] = lo;
		e[1] = hi;
	}
	drop16();
	return ok;
}

void xnu_smp_load_16(const volatile void *p, void *ret);
void
xnu_smp_load_16(const volatile void *p, void *ret)
{
	const volatile u64 *w = p;
	u64 *r = ret;
	take16();
	r[0] = w[0];
	r[1] = w[1];
	drop16();
}
