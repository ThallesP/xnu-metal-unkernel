// CPU benchmark guest for the emulated user mode (kwemu under XNU-in-wasm).
// Three kernels, each preceded by a marker line, so a timestamped console
// (run.mjs with XNU_TS=1) gives per-kernel wall time:
//   int   xorshift64 over N iterations (ALU + loop branch)
//   mem   fill and sum a 1 MiB buffer, 16 passes (loads/stores)
//   call  naive fib(27) (calls, returns, stack traffic)
// Build: tools/macho/build-guest.sh tests/darwin/bench_static.c
#define STATIC 1
#include "mac-built/sys.h"

static unsigned char buf[1 << 20];

__attribute__((noinline)) static u64 fib(u64 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static int run(const char *arg) {
  (void)arg;
  puts1("bench: int\n");
  u64 x = 88172645463325252ull, acc = 0;
  for (long i = 0; i < 20000000; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; acc += x; }
  puthex("int ", acc);
  puts1("bench: mem\n");
  u64 s = 0;
  for (int pass = 0; pass < 16; pass++) {
    for (long i = 0; i < (long)sizeof buf; i += 8) *(volatile u64 *)(buf + i) = (u64)i * (pass + 1);
    for (long i = 0; i < (long)sizeof buf; i += 8) s += *(volatile u64 *)(buf + i);
  }
  puthex("mem ", s);
  puts1("bench: call\n");
  puthex("call ", fib(27));
  puts1("bench: done\n");
  return 0;
}
