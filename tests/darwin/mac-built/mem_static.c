#include "sys.h"

static int run(const char *arg) {
  (void)arg;
  const long size = 64 * 1024;
  // mmap(0, 64K, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0)
  volatile unsigned char *p = (void *)sys6(197, 0, size, 3, 0x1002, -1, 0);
  puts1(p && (long)p > 4096 ? "ok mmap\n" : "FAIL mmap\n");
  for (long i = 0; i < size; i += 4096) p[i] = (unsigned char)(i >> 12);
  int same = 1;
  for (long i = 0; i < size; i += 4096) same &= p[i] == (unsigned char)(i >> 12);
  puts1(same ? "ok readback\n" : "FAIL readback\n");
  puts1(sys3(73, p, size, 0) == 0 ? "ok munmap\n" : "FAIL munmap\n");
  puts1(sys3(20, 0, 0, 0) > 0 ? "ok getpid\n" : "FAIL getpid\n");
  return 0;
}
