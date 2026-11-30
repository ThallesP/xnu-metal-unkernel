/* work_interval_create with the flags SkyLight/CA use: which fail here?
 * cc -arch arm64e -o work/bin/wiprobe tests/darwin/probes/wiprobe.c */
#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
typedef struct work_interval *work_interval_t;
extern int work_interval_create(work_interval_t *, uint32_t flags);
extern int work_interval_instance_alloc(work_interval_t) __attribute__((weak_import));
int main(void) {
	uint32_t f[] = { 0, 0x1, 0x3, 0x7, 0x20000001, 0x20000003, 0x20000007, 0x70000003, 0x70000007, 0x40000003, 0x20000083, 0x7000008b };
	for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++) {
		work_interval_t w = 0;
		errno = 0;
		int r = work_interval_create(&w, f[i]);
		printf("flags 0x%08x -> rc %d errno %d (%s) handle %p\n", f[i], r, errno, strerror(errno), (void *)w);
	}
	return 0;
}
