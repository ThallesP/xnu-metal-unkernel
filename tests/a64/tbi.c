// TBI: data accesses through pointers with a tag in the top byte (as Darwin's EL0 runs)
#include <stdint.h>
static uint64_t cell[4] = {1, 2, 3, 4};
static inline void *tag(void *p, uint8_t t) { return (void *)(((uintptr_t)p & 0x00ffffffffffffffull) | ((uintptr_t)t << 56)); }
int main(void) {
  volatile uint64_t *a = tag(cell, 0x80), *b = tag(cell + 1, 0x5a);
  uint64_t x = *a;            // tagged load
  *b = 42;                    // tagged store
  volatile uint32_t *c = tag((uint32_t *)(cell + 2) + 1, 0xff);
  *c = 7;
  __atomic_fetch_add((uint64_t *)tag(cell + 3, 0x11), 10, __ATOMIC_SEQ_CST);   // tagged atomic
  return (x == 1 && cell[1] == 42 && ((uint32_t *)(cell + 2))[1] == 7 && cell[3] == 14) ? 0 : 1;
}
