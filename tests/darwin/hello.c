// A static Darwin arm64e program: Darwin syscall ABI (svc #0x80, number in
// x16, errors in the carry flag), a Mach trap, and pointer authentication the
// way arm64e code uses it (pac-ret with the B key, BLRAA on signed pointers).
typedef unsigned long u64;

struct sys_ret { long v; int err; };

static struct sys_ret sys3(long n, long a, long b, long c) {
	register long x16 __asm__("x16") = n;
	register long x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
	long carry;
	__asm__ volatile("svc #0x80\n\tcset %1, cs" : "+r"(x0), "=r"(carry) : "r"(x1), "r"(x2), "r"(x16) : "memory", "cc");
	return (struct sys_ret){ x0, (int)carry };
}

static u64 len(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static void puts_(const char *s) { sys3(4, 1, (long)s, (long)len(s)); }

__attribute__((noinline)) static long triple(long x) { return 3 * x; }

static long call_signed(long (*fn)(long), long arg) {
	u64 p = (u64)fn, mod = 0xd0d0;
	__asm__ volatile("pacia %0, %1" : "+r"(p) : "r"(mod));
	register long x0 __asm__("x0") = arg;
	__asm__ volatile("blraa %1, %2" : "+r"(x0) : "r"(p), "r"(mod)
	    : "x1","x2","x3","x4","x5","x6","x7","x8","x9","x10","x11","x12","x13","x14","x15","x16","x17","x30","memory","cc");
	return x0;
}

__attribute__((noinline)) static long fib(long n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

void start(void) {
	int fails = 0;
	puts_("hello from a static Darwin arm64e Mach-O\n");
	struct sys_ret r = sys3(20, 0, 0, 0);            // getpid
	if (r.err || r.v <= 0) { puts_("FAIL getpid\n"); fails++; }
	r = sys3(9999, 0, 0, 0);                          // unknown: ENOSYS (78) with carry set
	if (!r.err || r.v != 78) { puts_("FAIL ENOSYS convention\n"); fails++; }
	r = sys3(-28, 0, 0, 0);                           // task_self_trap
	if (r.v == 0) { puts_("FAIL task_self_trap\n"); fails++; }
	if (call_signed(triple, 14) != 42) { puts_("FAIL blraa\n"); fails++; }
	if (fib(20) != 6765) { puts_("FAIL fib (pac-ret)\n"); fails++; }
	puts_(fails ? "darwin hello: FAILED\n" : "darwin hello: all passed\n");
	sys3(1, fails, 0, 0);                             // exit
	for (;;) ;
}
