/* Apple strings (security_config=...), csops status, then a malloc stress:
 * reproduces launchd's hardened-heap trap in seconds.
 * cc -arch arm64e -o work/bin/heapprobe tests/darwin/probes/heapprobe.c
 * codesign -f -s - --entitlements tests/darwin/probes/hardened-heap.plist work/bin/heapprobe */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
extern int csops(pid_t, unsigned int, void *, size_t);
static void *worker(void *arg) {
	unsigned seed = (unsigned)(uintptr_t)arg;
	void *slots[512] = { 0 };
	for (int i = 0; i < 200000; i++) {
		int k = rand_r(&seed) % 512;
		free(slots[k]);
		size_t n = (rand_r(&seed) % 7 == 0) ? (size_t)(rand_r(&seed) % 70000) : (size_t)(rand_r(&seed) % 512);
		slots[k] = malloc(n + 1);
		memset(slots[k], 0x5a, n + 1);
	}
	for (int k = 0; k < 512; k++) free(slots[k]);
	return NULL;
}
int main(int argc, char **argv, char **envp, char **apple) {
	for (char **a = apple; *a; a++) if (!strncmp(*a, "security_config", 15) || !strncmp(*a, "HardenedRuntime", 15) || !strncmp(*a, "executable_cdhash", 17)) printf("apple: %s\n", *a);
	uint32_t flags = 0;
	csops(getpid(), 0, &flags, sizeof(flags));
	printf("csops status 0x%x\n", flags);
	fflush(stdout);
	pthread_t t[4];
	for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, worker, (void *)(uintptr_t)(i + 1));
	for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
	printf("heap stress done\n");
	return 0;
}
