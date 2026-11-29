/* mach_absolute_time cost: N calls (cc -arch arm64e -O2 -o work/bin/matprobe tests/darwin/probes/matprobe.c) */
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
	long n = argc > 1 ? atol(argv[1]) : 1000000;
	uint64_t s = 0;
	for (long i = 0; i < n; i++) s += mach_absolute_time();
	printf("%ld calls, sum %llu\n", n, (unsigned long long)s);
	return 0;
}
