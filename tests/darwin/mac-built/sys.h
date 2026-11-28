// Raw Darwin arm64 traps: x16 = number (negative for Mach traps), svc #0x80.
// Built -DSTATIC for the no-libc guest, or without it for the dynamic host twin.
typedef unsigned long u64;

static inline long sys6(long n, long a, long b, long c, long d, long e, long f) {
  register long x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
  register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
  register long x16 __asm__("x16") = n;
  __asm__ volatile("svc #0x80" : "+r"(x0), "+r"(x1) : "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x16) : "memory", "cc");
  return x0;
}
#define sys3(n, a, b, c) sys6(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)

static long len(const char *s) { long n = 0; while (s[n]) n++; return n; }
static void puts1(const char *s) { sys3(4, 1, s, len(s)); }
static void puthex(const char *label, u64 v) {
  char b[19] = "0x";
  for (int i = 0; i < 16; i++) b[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 15];
  b[18] = 0;
  puts1(label); puts1(b); puts1("\n");
}

static int run(const char *arg);

#ifdef STATIC
__attribute__((noreturn)) void _start(void) { sys3(1, run(0), 0, 0); __builtin_unreachable(); }
#else
int main(int argc, char **argv) { return run(argc > 1 ? argv[1] : 0); }
#endif
