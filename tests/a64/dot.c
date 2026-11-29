// SDOT/UDOT (FEAT_DotProd), vector and by element, both widths
#include <stdint.h>
typedef uint8_t u8x16 __attribute__((vector_size(16)));
typedef uint32_t u32x4 __attribute__((vector_size(16)));
int main(void) {
  u8x16 a, b; u32x4 acc = {1, 2, 3, 4}, acc2 = {10, 20, 30, 40}, acc3 = {0, 0, 0, 0}, sacc = {0, 0, 0, 0};
  for (int i = 0; i < 16; i++) { a[i] = (uint8_t)(i + 1); b[i] = (uint8_t)(200 + i); }
  __asm__("udot %0.4s, %1.16b, %2.16b" : "+w"(acc) : "w"(a), "w"(b));
  __asm__("udot %0.4s, %1.16b, %2.4b[1]" : "+w"(acc2) : "w"(a), "w"(b));
  __asm__("sdot %0.4s, %1.16b, %2.16b" : "+w"(sacc) : "w"(a), "w"(b));
  __asm__("udot %0.2s, %1.8b, %2.8b" : "+w"(acc3) : "w"(a), "w"(b));
  int bad = 0;
  for (int i = 0; i < 4; i++) {
    uint32_t e = (uint32_t)(i + 1), e2 = (uint32_t)(10 * (i + 1)); int32_t es = 0; uint32_t e3 = 0;
    for (int j = 0; j < 4; j++) {
      e += (uint32_t)a[4 * i + j] * b[4 * i + j];
      e2 += (uint32_t)a[4 * i + j] * b[4 + j];
      es += (int8_t)a[4 * i + j] * (int8_t)b[4 * i + j];
      if (i < 2) e3 += (uint32_t)a[4 * i + j] * b[4 * i + j];
    }
    bad += acc[i] != e; bad += acc2[i] != e2; bad += (int32_t)sacc[i] != es; bad += acc3[i] != e3;
  }
  return bad;
}
