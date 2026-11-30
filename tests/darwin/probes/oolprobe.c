/* oolprobe: IOKit's out-of-line arguments as the kernel reads them (vm_map_copyout into kernel_map, then parsed there).
 * One matching dictionary, padded; above 4 KiB it goes out of line, above 32 KiB as an entry list (no kernel buffer).
 * build: cc -arch arm64e -w -o oolprobe oolprobe.c -framework IOKit -framework CoreFoundation */
#include <stdio.h>
#include <stdlib.h>
#include <IOKit/IOKitLib.h>
int main(void)
{
	static const int kib[] = { 0, 2, 8, 20, 40, 64, 200, 1000 };
	for (int rep = 0; rep < 2; rep++) for (int k = 0; k < 8; k++) {
		CFMutableDictionaryRef m = IOServiceMatching("IOResources");
		if (kib[k]) {
			unsigned char *b = malloc(kib[k] << 10); for (int i = 0; i < kib[k] << 10; i++) b[i] = 'a' + i % 26;
			CFDataRef d = CFDataCreate(NULL, b, kib[k] << 10); CFDictionarySetValue(m, CFSTR("xnu-wasm pad"), d);
		}
		io_iterator_t it = 0; kern_return_t kr = IOServiceGetMatchingServices(0, m, &it); int n = 0; io_object_t o;
		if (!kr) while ((o = IOIteratorNext(it))) { n++; IOObjectRelease(o); }
		printf("ool %4d KiB: kr 0x%x services %d\n", kib[k], kr, n);
	}
	return 0;
}
