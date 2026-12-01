/*
 * GPU arena segments (XNUWasmGPU selectors 3 grow and 4 release, info version 3): grow until refused, map each, check that
 * it reads as zero, write and read it, release and reuse a type, bad arguments, and 200 grow+map+unmap+release rounds. A run
 * that exits with segments live ("leave") shows in kern.wasm_wired that the process's end gives them back.
 * Needs a host GPU (else "no service").   segprobe [leave]
 *   cc -O1 -arch arm64 -o segprobe segprobe.c -framework IOKit -framework CoreFoundation
 */
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static io_connect_t c;
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("SP BAD line %d: %s\n", __LINE__, #x); } } while (0)
static kern_return_t grow(uint64_t bytes, uint64_t out[3]) { uint32_t n = 3; return IOConnectCallScalarMethod(c, 3, &bytes, 1, out, &n); }
static kern_return_t drop(uint64_t t) { return IOConnectCallScalarMethod(c, 4, &t, 1, NULL, NULL); }
int main(int argc, char **argv) {
	io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("XNUWasmGPU"));
	if (!s) { printf("SP no service\n"); return 2; }
	if (IOServiceOpen(s, mach_task_self(), 0, &c) != KERN_SUCCESS) { printf("SP cannot open\n"); return 2; }
	uint64_t info[3]; uint32_t n = 3;
	IOConnectCallScalarMethod(c, 0, NULL, 0, info, &n);
	printf("SP info version %llu, arena %llu MiB\n", info[2], info[1] >> 20);
	CHECK(info[2] == 3);
	uint64_t total = 0, types[64]; int k = 0; uint64_t o[3];
	for (; k < 40; k++) {
		kern_return_t r = grow(17694720, o);
		if (r != KERN_SUCCESS) { printf("SP grow %d refused 0x%x after %llu KiB\n", k, r, total >> 10); CHECK(r == kIOReturnNoMemory); break; }
		mach_vm_address_t a = 0; mach_vm_size_t z = 0;
		CHECK(o[0] >= 1 && o[0] <= 32 && o[2] >= 17694720 && o[1] != 0);
		CHECK(IOConnectMapMemory64(c, (uint32_t)o[0], mach_task_self(), &a, &z, kIOMapAnywhere) == KERN_SUCCESS);
		CHECK(z == o[2]);
		volatile uint64_t *p = (uint64_t *)(uintptr_t)a; size_t w = z / 8; uint64_t sum = 0;
		for (size_t i = 0; i < w; i += 512) sum |= p[i];
		CHECK(sum == 0);
		p[0] = 0x5e6 + k; p[w - 1] = 0x7e6 + k; CHECK(p[0] == 0x5e6u + k && p[w - 1] == 0x7e6u + k);
		types[k] = o[0]; total += z;
	}
	printf("SP %d segments, %llu KiB, types", k, total >> 10); for (int i = 0; i < k; i++) printf(" %llu", types[i]); printf("\n");
	CHECK(k >= 1);
	CHECK(drop(0) == kIOReturnBadArgument); CHECK(drop(99) == kIOReturnBadArgument); CHECK(grow(0, o) == kIOReturnNoMemory);
	CHECK(grow(1ull << 40, o) == kIOReturnNoMemory);
	if (k >= 1) {
		uint64_t t = types[k - 1];
		CHECK(drop(t) == KERN_SUCCESS); CHECK(drop(t) == kIOReturnBadArgument);
		CHECK(grow(4096, o) == KERN_SUCCESS && o[0] == t); CHECK(drop(o[0]) == KERN_SUCCESS);
	}
	/* a submit outside the arena and the segments is refused */
	uint64_t sub[3] = { info[0] + info[1] + (1ull << 30), 64, 1 };
	CHECK(IOConnectCallScalarMethod(c, 1, sub, 3, NULL, NULL) == kIOReturnBadArgument);
	for (int i = 0; i < 200; i++) {
		if (grow(1 << 20, o) != KERN_SUCCESS) { CHECK(0); break; }
		mach_vm_address_t a = 0; mach_vm_size_t z = 0;
		CHECK(IOConnectMapMemory64(c, (uint32_t)o[0], mach_task_self(), &a, &z, kIOMapAnywhere) == KERN_SUCCESS);
		*(volatile char *)(uintptr_t)a = 1;
		CHECK(IOConnectUnmapMemory64(c, (uint32_t)o[0], mach_task_self(), a) == KERN_SUCCESS);
		CHECK(drop(o[0]) == KERN_SUCCESS);
	}
	if (argc > 1 && strcmp(argv[1], "leave") == 0) { printf(bad ? "SP BAD %d\n" : "SP ok, leaving %d segments\n", bad ? bad : k - 1); return bad != 0; }
	for (int i = 0; i + 1 < k; i++) CHECK(drop(types[i]) == KERN_SUCCESS);
	IOServiceClose(c); IOObjectRelease(s);
	printf(bad ? "SP BAD %d\n" : "SP ok\n", bad);
	return bad != 0;
}
