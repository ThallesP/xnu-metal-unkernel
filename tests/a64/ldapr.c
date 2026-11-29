// LDAPR (FEAT_LRCPC) of every size, on every tier
static unsigned long long v64 = 0x1122334455667788ull;
int main(void) {
  unsigned long long x; unsigned w, h, b;
  __asm__ volatile("ldapr %0, [%1]" : "=r"(x) : "r"(&v64));
  __asm__ volatile("ldapr %w0, [%1]" : "=r"(w) : "r"(&v64));
  __asm__ volatile("ldaprh %w0, [%1]" : "=r"(h) : "r"(&v64));
  __asm__ volatile("ldaprb %w0, [%1]" : "=r"(b) : "r"(&v64));
  return (x == 0x1122334455667788ull && w == 0x55667788 && h == 0x7788 && b == 0x88) ? 0 : 1;
}
