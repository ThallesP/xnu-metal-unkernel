// FEAT_PAuth EL0 test for kwemu (spike). Built for armv8.3-a; every
// non-hint form arm64e code uses, plus pac-ret on every function.
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define PAC1(op, p, m) ({ uint64_t _v = (p); __asm__ volatile(op " %0, %1" : "+r"(_v) : "r"((uint64_t)(m))); _v; })
#define PAC0(op, p) ({ uint64_t _v = (p); __asm__ volatile(op " %0" : "+r"(_v)); _v; })

static uint64_t pacga(uint64_t a, uint64_t b) { uint64_t r; __asm__("pacga %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }

__attribute__((noinline)) static int target(int x) { return x * 3 + 1; }
__attribute__((noinline)) static int recurse(int n) { return n <= 0 ? 0 : n + recurse(n - 1); }

static uint64_t blraa(uint64_t fn, uint64_t mod, uint64_t arg) {
	register uint64_t x0 __asm__("x0") = arg;
	__asm__ volatile("blraa %1, %2" : "+r"(x0) : "r"(fn), "r"(mod) : "x1","x2","x3","x4","x5","x6","x7","x8","x9","x10","x11","x12","x13","x14","x15","x16","x17","x30","memory","cc");
	return x0;
}
static uint64_t blrabz(uint64_t fn, uint64_t arg) {
	register uint64_t x0 __asm__("x0") = arg;
	__asm__ volatile("blrabz %1" : "+r"(x0) : "r"(fn) : "x1","x2","x3","x4","x5","x6","x7","x8","x9","x10","x11","x12","x13","x14","x15","x16","x17","x30","memory","cc");
	return x0;
}

int main(int argc, char **argv) {
	volatile uint64_t data[4] = { 11, 22, 33, 44 };
	uint64_t p = (uint64_t)&data[0];
	uint64_t mod = 0x1234;

	// sign/auth round trips, every key
	const char *names[] = { "ia", "ib", "da", "db" };
	uint64_t s[4];
	s[0] = PAC1("pacia", p, mod); s[1] = PAC1("pacib", p, mod);
	s[2] = PAC1("pacda", p, mod); s[3] = PAC1("pacdb", p, mod);
	for (int i = 0; i < 4; i++) {
		CHECK(s[i] != p, "pac%s left pointer unsigned", names[i]);
		CHECK((s[i] & 0x0000ffffffffffffull) == (p & 0x0000ffffffffffffull), "pac%s changed address bits", names[i]);
		for (int j = 0; j < i; j++) CHECK(s[i] != s[j], "keys %s and %s give the same PAC", names[i], names[j]);
	}
	CHECK(PAC1("autia", s[0], mod) == p, "autia");
	CHECK(PAC1("autib", s[1], mod) == p, "autib");
	CHECK(PAC1("autda", s[2], mod) == p, "autda");
	CHECK(PAC1("autdb", s[3], mod) == p, "autdb");
	// wrong modifier / wrong key: poisoned (error code in bits 62:61)
	uint64_t bad = PAC1("autia", s[0], mod + 1);
	CHECK(bad != p && ((bad >> 61) & 3) == 1, "autia wrong modifier gave %llx", (unsigned long long)bad);
	bad = PAC1("autib", s[0], mod);
	CHECK(((bad >> 61) & 3) == 2, "autib on an IA-signed pointer gave %llx", (unsigned long long)bad);
	// zero-modifier forms and strips
	uint64_t z = PAC0("paciza", p);
	CHECK(PAC0("autiza", z) == p, "autiza");
	CHECK(z == PAC1("pacia", p, 0), "paciza != pacia with 0");
	CHECK(PAC0("xpaci", z) == p, "xpaci");
	CHECK(PAC0("xpacd", PAC0("pacdzb", p)) == p, "xpacd");
	// pacga: top 32 bits only, depends on both inputs
	uint64_t g = pacga(p, mod);
	CHECK((g & 0xffffffff) == 0 && g != 0 && g != pacga(p, mod + 1), "pacga");
	// 1716 hints
	{
		register uint64_t x17 __asm__("x17") = p;
		register uint64_t x16 __asm__("x16") = mod;
		__asm__ volatile("pacia1716" : "+r"(x17) : "r"(x16));
		CHECK(x17 == s[0], "pacia1716 != pacia");
		__asm__ volatile("autia1716" : "+r"(x17) : "r"(x16));
		CHECK(x17 == p, "autia1716");
	}
	// LDRAA / LDRAB with offset and pre-index writeback
	{
		uint64_t sd = PAC0("pacdza", p), v, base = sd;
		__asm__ volatile("ldraa %0, [%1, #16]" : "=r"(v) : "r"(sd) : "memory");
		CHECK(v == 33, "ldraa offset 16 read %llu", (unsigned long long)v);
		__asm__ volatile("ldraa %0, [%1, #8]!" : "=r"(v), "+r"(base) : : "memory");
		CHECK(v == 22 && base == p + 8, "ldraa writeback v=%llu base ok=%d", (unsigned long long)v, base == p + 8);
		uint64_t sdb = PAC0("pacdzb", p);
		__asm__ volatile("ldrab %0, [%1, #24]" : "=r"(v) : "r"(sdb) : "memory");
		CHECK(v == 44, "ldrab");
	}
	// authenticated calls
	uint64_t fn = (uint64_t)&target;
	CHECK(blraa(PAC1("pacia", fn, 0x77), 0x77, 5) == 16, "blraa");
	CHECK(blrabz(PAC0("pacizb", fn), 6) == 19, "blrabz");
	// pac-ret (RETAB with -mbranch-protection=pac-ret+b-key on v8.3), deep, so the JIT sees it hot
	long sum = 0;
	for (int i = 0; i < 20000; i++) sum += recurse(50) + blraa(PAC1("pacia", fn, i), i, i);
	CHECK(sum == 20000L * 1275 + 3L * (19999L * 20000 / 2) + 20000, "hot loop sum %ld", sum);

	if (argc > 1) { // deliberately forged call: must fault, never reach target
		printf("forging a call...\n");
		fflush(stdout);
		blraa(PAC1("pacia", fn, 1), 2, 0);
		printf("FAIL: forged call returned\n");
		return 1;
	}
	printf(fails ? "pactest: %d FAILED\n" : "pactest: all passed\n", fails);
	return fails != 0;
}
