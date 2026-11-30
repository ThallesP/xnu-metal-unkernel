/*
 * GPU arenas (XNUWasmGPU): open clients until one fails or N, map each one's arena, print its size,
 * write and read its first and last page; close them all, twice. The service shrinks an arena that does
 * not fit (64 MiB down to 8) instead of failing. Needs a host GPU (else "no service").
 *   arenaprobe N
 *   cc -O1 -arch arm64 -o arenaprobe arenaprobe.c -framework IOKit -framework CoreFoundation
 */
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
	int max = argc > 1 ? atoi(argv[1]) : 8, bad = 0;
	if (max > 64) max = 64;
	for (int round = 0; round < 2; round++) {
		io_connect_t c[64]; int n = 0; uint64_t total = 0;
		io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("XNUWasmGPU"));
		if (!s) { printf("AR no service\n"); return 2; }
		printf("AR round %d:", round);
		for (; n < max; n++) {
			if (IOServiceOpen(s, mach_task_self(), 0, &c[n]) != KERN_SUCCESS) break;
			mach_vm_address_t a = 0; mach_vm_size_t z = 0;
			uint64_t out[3] = { 0 }; uint32_t cnt = 3;
			kern_return_t k1 = IOConnectMapMemory64(c[n], 0, mach_task_self(), &a, &z, kIOMapAnywhere);
			kern_return_t k2 = IOConnectCallScalarMethod(c[n], 0, NULL, 0, out, &cnt);
			if (k1 || k2 || out[1] != z) { bad++; printf(" [map 0x%x info 0x%x %llu != %llu]", k1, k2, out[1], (unsigned long long)z); }
			else {
				volatile uint64_t *p = (uint64_t *)(uintptr_t)a, *q = (uint64_t *)(uintptr_t)(a + z - 8);
				*q = 0x4152ull + (uint64_t)n; if (*q != 0x4152ull + (uint64_t)n || *(uint32_t *)p != 0x4757324du) { bad++; printf(" [memory]"); }
			}
			total += z; printf(" %llu", (unsigned long long)(z >> 20));
		}
		IOObjectRelease(s);
		printf(" | %d arenas, %llu MiB\n", n, (unsigned long long)(total >> 20)); fflush(stdout);
		for (int i = 0; i < n; i++) IOServiceClose(c[i]);
	}
	printf(bad ? "AR BAD %d\n" : "AR ok\n", bad);
	return bad != 0;
}
