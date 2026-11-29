/* csops on itself: status flags, entitlements blobs, cdhash (SecTask's sources).
 * cc -arch arm64e -o work/bin/csprobe tests/darwin/probes/csprobe.c */
#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
extern int csops(pid_t, unsigned int, void *, size_t);
int main(void) {
	uint32_t flags = 0;
	int r = csops(getpid(), 0, &flags, sizeof(flags));
	printf("status rc %d errno %d flags 0x%x\n", r, r ? errno : 0, flags);
	unsigned ops[] = { 5, 7, 16, 17 };
	const char *names[] = { "cdhash", "entitlements", "der-entitlements", "validation-category" };
	for (int i = 0; i < 4; i++) {
		uint8_t buf[8];
		memset(buf, 0xaa, sizeof(buf));   /* untouched on "success" = the caller reads garbage */
		r = csops(getpid(), ops[i], buf, sizeof(buf));
		printf("%s rc %d errno %d (%s) buf %02x%02x%02x%02x %02x%02x%02x%02x\n", names[i], r, r ? errno : 0, r ? strerror(errno) : "ok",
		    buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);
	}
	return 0;
}
