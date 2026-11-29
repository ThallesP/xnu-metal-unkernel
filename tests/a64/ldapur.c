// LDAPUR/STLUR and LDAPURS (FEAT_LRCPC2), every size, negative and positive offsets
#include <stdint.h>
static uint8_t buf[64] __attribute__((aligned(16)));
int main(void) {
  for (int i = 0; i < 64; i++) buf[i] = (uint8_t)(0x80 + i);
  uint8_t *p = buf + 32;
  uint64_t x, w, h, b; int64_t sb, sh, sw; uint32_t sb32, sh32;
  __asm__ volatile("ldapur %0, [%1, #8]" : "=r"(x) : "r"(p));
  __asm__ volatile("ldapur %w0, [%1, #-4]" : "=r"(w) : "r"(p));
  __asm__ volatile("ldapurh %w0, [%1, #2]" : "=r"(h) : "r"(p));
  __asm__ volatile("ldapurb %w0, [%1, #-1]" : "=r"(b) : "r"(p));
  __asm__ volatile("ldapursb %0, [%1, #0]" : "=r"(sb) : "r"(p));
  __asm__ volatile("ldapursh %0, [%1, #4]" : "=r"(sh) : "r"(p));
  __asm__ volatile("ldapursw %0, [%1, #-8]" : "=r"(sw) : "r"(p));
  __asm__ volatile("ldapursb %w0, [%1, #1]" : "=r"(sb32) : "r"(p));
  __asm__ volatile("ldapursh %w0, [%1, #6]" : "=r"(sh32) : "r"(p));
  uint64_t v = 0x1122334455667788ull;
  __asm__ volatile("stlur %0, [%1, #16]" :: "r"(v), "r"(p) : "memory");
  __asm__ volatile("stlurb %w0, [%1, #-16]" :: "r"(0xab), "r"(p) : "memory");
  int bad = 0;
  bad += x != *(uint64_t *)(p + 8);
  bad += w != *(uint32_t *)(p - 4);
  bad += h != *(uint16_t *)(p + 2);
  bad += b != p[-1];
  bad += sb != (int8_t)p[0];
  bad += sh != *(int16_t *)(p + 4);
  bad += sw != *(int32_t *)(p - 8);
  bad += sb32 != (uint32_t)(int32_t)(int8_t)p[1];
  bad += sh32 != (uint32_t)(int32_t) * (int16_t *)(p + 6);
  bad += *(uint64_t *)(p + 16) != v;
  bad += p[-16] != 0xab;
  return bad;
}
