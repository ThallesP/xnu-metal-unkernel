/*
 * A process that lives across a machine snapshot (tests/snapshot/boot.test.mjs).
 *   snapprobe FIFO [HOST PORT]   for each line written to FIFO, print one line "snapprobe: LINE k=v ...":
 *   abs, cont    mach_absolute_time / mach_continuous_time, in ms;   wall: gettimeofday, ms
 *   r16, r4      arc4random_buf(16), arc4random() (libcorecrypto's per-process generator)
 *   ticks        a 250 ms EVFILT_TIMER's expirations;   rel: a 30 s one-shot's;   at: a one-shot's at wall time start + 60 s
 *   back         how often a clock went back (a thread reads them in turn)
 *   map          a MAP_SHARED file's words that are not what was stored there before;   mem: of a 32 MiB private buffer
 *   tcp          the connection to HOST PORT: "open", or how its read ended ("eof", "reset", "error")
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static _Atomic int back, ticks, rel, at;
static _Atomic int tcp_err = -2;   /* -2 none, -1 open, 0 eof, else errno */
static uint64_t ms(uint64_t t) { return t * 125 / 3 / 1000000; }   /* 24 MHz */
static uint64_t wall(void) { struct timeval v; gettimeofday(&v, NULL); return v.tv_sec * 1000ull + v.tv_usec / 1000; }

static void *clocks(void *a)
{
	uint64_t pa = 0, pc = 0, pw = 0;
	for (;; usleep(20000)) {
		uint64_t x = mach_absolute_time(), c = mach_continuous_time(), w = wall();
		if (x < pa || c < pc || w < pw) back++;
		pa = x; pc = c; pw = w;
	}
	return a;
}
static void *timers(void *a)
{
	int kq = kqueue();
	struct kevent64_s e[3], ev;
	EV_SET64(&e[0], 1, EVFILT_TIMER, EV_ADD, 0, 250, 0, 0, 0);
	EV_SET64(&e[1], 2, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_SECONDS, 30, 0, 0, 0);
	EV_SET64(&e[2], 3, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_SECONDS | NOTE_ABSOLUTE, (int64_t)(time(NULL) + 60), 0, 0, 0);
	kevent64(kq, e, 3, NULL, 0, 0, NULL);
	while (kevent64(kq, NULL, 0, &ev, 1, 0, NULL) == 1) {
		if (ev.ident == 1) ticks += (int)ev.data;
		if (ev.ident == 2) rel++;
		if (ev.ident == 3) at++;
	}
	return a;
}
static void *conn(void *a)
{
	char **v = a, b[64];
	struct sockaddr_in s = { .sin_family = AF_INET, .sin_port = htons(atoi(v[1])) };
	inet_aton(v[0], &s.sin_addr);
	int f = socket(AF_INET, SOCK_STREAM, 0);
	if (connect(f, (void *)&s, sizeof s)) { tcp_err = errno; return NULL; }
	tcp_err = -1;
	ssize_t n;
	while ((n = read(f, b, sizeof b)) > 0) {}
	tcp_err = n ? errno : 0;
	return NULL;
}

int main(int c, char **v)
{
	enum { MAP = 4 << 20, MEM = 32 << 20 };
	pthread_t t;
	char line[256];
	int mf = open("/tmp/snapprobe.map", O_RDWR | O_CREAT | O_TRUNC, 0600);
	ftruncate(mf, MAP);
	uint32_t *m = mmap(NULL, MAP, PROT_READ | PROT_WRITE, MAP_SHARED, mf, 0), *p = malloc(MEM);
	for (uint32_t i = 0; i < MAP / 4; i++) m[i] = i * 2654435761u;
	for (uint32_t i = 0; i < MEM / 4; i++) p[i] = i * 2246822519u;
	pthread_create(&t, NULL, clocks, NULL);
	pthread_create(&t, NULL, timers, NULL);
	if (c > 3) pthread_create(&t, NULL, conn, v + 2);
	FILE *f = fopen(v[1], "r+");
	while (f && fgets(line, sizeof line, f)) {
		uint8_t r[16];
		uint32_t r4 = arc4random(), bad = 0, mbad = 0;
		arc4random_buf(r, sizeof r);
		for (uint32_t i = 0; i < MAP / 4; i++) bad += m[i] != i * 2654435761u;
		for (uint32_t i = 0; i < MEM / 4; i++) mbad += p[i] != i * 2246822519u;
		line[strcspn(line, "\n")] = 0;
		printf("snapprobe: %s abs=%llu cont=%llu wall=%llu r4=%08x r16=", line, ms(mach_absolute_time()), ms(mach_continuous_time()), wall(), r4);
		for (int i = 0; i < 16; i++) printf("%02x", r[i]);
		printf(" ticks=%d rel=%d at=%d back=%d map=%u mem=%u tcp=%s\n", ticks, rel, at, back, bad, mbad,
		    tcp_err == -2 ? "none" : tcp_err == -1 ? "open" : tcp_err == 0 ? "eof" : tcp_err == ECONNRESET ? "reset" : "error");
		fflush(stdout);
	}
}
