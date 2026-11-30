/* skychan: a user pipe nexus and its channels: what does the user see of the arena?
 * The first word of the schema region must be CSM_CURRENT_VERSION (19); libsystem's
 * os_channel_create aborts the process when it is not.  Needs root (or the entitlement).
 * build: cc -arch arm64e -w -o skychan skychan.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <dlfcn.h>
#include <uuid/uuid.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>

struct thresh { uint32_t unit, value; };
struct init { uint32_t version, mode, ring; uint16_t port; uuid_t nx; uint64_t key; uint32_t keylen, pad; struct thresh tx, rx; uint64_t guard; };
static void regions(uint64_t base, uint64_t size)
{
	unsigned unread = 0, zero = 0, data = 0;
	for (uint64_t o = 0; o < size; o += 0x4000) {
		static uint64_t pg[2048]; mach_vm_size_t got = 0;
		int kr = mach_vm_read_overwrite(mach_task_self(), base + o, 0x4000, (mach_vm_address_t)pg, &got);
		if (kr) { unread++; continue; }
		int nz = 0, first = -1, last = -1;
		for (int i = 0; i < 2048; i++) if (pg[i]) { nz++; if (first < 0) first = i; last = i; }
		if (!nz) zero++; else data++;
		if (nz && data <= 6) printf("  page +0x%06llx: %d non-zero words, +0x%x (0x%llx) .. +0x%x (0x%llx)\n", o, nz, first * 8, pg[first], last * 8, pg[last]);
	}
	printf("  pages: %u with data, %u all zero, %u not mapped\n", data, zero, unread);
}
static int chan(uuid_t nx, int port, int quiet)
{
	struct init in; unsigned char info[512]; memset(&in, 0, sizeof in); memset(info, 0, sizeof info);
	in.version = 1; in.ring = 0xffffffff; in.port = port; memcpy(in.nx, nx, 16); in.tx.unit = in.rx.unit = 0;
	int fd = syscall(SYS___channel_open, &in, sizeof in);
	if (fd < 0) { printf("port %d: channel_open errno %d\n", port, errno); return -1; }
	/* struct ch_info, 384 bytes: map size at 280, base at 288, schema offset at 296 (params aligned to 64) */
	if (syscall(SYS___channel_get_info, fd, info, 384)) { printf("port %d: get_info errno %d\n", port, errno); return fd; }
	uint64_t *t = (uint64_t *)(info + 280);
	printf("port %d: map size 0x%llx base page-aligned %d schema +0x%llx\n", port, t[0], !(t[1] & 0x3fff), t[2]);
	if (t[1] == 0 || t[0] > 0x40000000 || t[2] > t[0]) return fd;
	if (!quiet) regions(t[1], t[0]);
	uint32_t *s = (uint32_t *)(t[1] + t[2]);
	printf("port %d: csm_ver %u (want 19) flags 0x%x name '%.28s' rings tx %u rx %u\n", port, s[0], s[1], (char *)(s + 2), s[70], s[71]);
	return fd;
}
struct slot { uint16_t flags, len; uint32_t idx; uint64_t ext, buf, mdata; uint32_t pad[8]; };
static void *(*chcreate)(uuid_t, int);
/* client (port 0) -> server (port 1): every byte checked; the kernel copies between the two channels' buffers */
static void transfer(uuid_t nx, unsigned rounds)
{
	uint32_t (*ring_id)(void *, int) = dlsym(RTLD_DEFAULT, "os_channel_ring_id");
	void *(*txr)(void *, uint32_t) = dlsym(RTLD_DEFAULT, "os_channel_tx_ring"), *(*rxr)(void *, uint32_t) = dlsym(RTLD_DEFAULT, "os_channel_rx_ring");
	void *(*next)(void *, void *, struct slot *) = dlsym(RTLD_DEFAULT, "os_channel_get_next_slot");
	int (*adv)(void *, void *) = dlsym(RTLD_DEFAULT, "os_channel_advance_slot"), (*sync)(void *, int) = dlsym(RTLD_DEFAULT, "os_channel_sync");
	void (*setp)(void *, void *, struct slot *) = dlsym(RTLD_DEFAULT, "os_channel_set_slot_properties");
	void *c = chcreate(nx, 0), *d = chcreate(nx, 1);
	if (!c || !d) { printf("transfer: create %d %d errno %d\n", !!c, !!d, errno); return; }
	void *t = txr(c, ring_id(c, 0)), *r = rxr(d, ring_id(d, 2));
	unsigned long sent = 0, got = 0, bytes = 0, bad = 0, seq = 0, rseq = 0;
	for (unsigned k = 0; k < rounds; k++) {
		struct slot p; void *q = NULL, *last = NULL;
		while ((q = next(t, last, &p)) != NULL) {
			uint32_t *w = (uint32_t *)p.buf; unsigned n = p.len / 4;
			if (p.len == 0) break;
			for (unsigned i = 0; i < n; i++) w[i] = (uint32_t)(seq * 0x01000193u) ^ i;
			p.len = n * 4; setp(t, q, &p); seq++; sent++; last = q;
		}
		if (last) { adv(t, last); }
		sync(c, 0);
		for (int tries = 0; tries < 50 && rseq < seq; tries++) {
			sync(d, 1); last = NULL;
			while ((q = next(r, last, &p)) != NULL) {
				uint32_t *w = (uint32_t *)p.buf; unsigned n = p.len / 4;
				for (unsigned i = 0; i < n; i++) if (w[i] != ((uint32_t)(rseq * 0x01000193u) ^ i)) { bad++; break; }
				bytes += p.len; rseq++; got++; last = q;
			}
			if (last) adv(r, last); else usleep(1000);
		}
		sync(d, 1); sync(c, 0);
	}
	printf("transfer: sent %lu received %lu slots, %lu KiB, bad %lu\n", sent, got, bytes >> 10, bad);
}
int main(void)
{
	setbuf(stdout, NULL);
	void *(*create)(void) = dlsym(RTLD_DEFAULT, "os_nexus_controller_create"), *(*attr)(void) = dlsym(RTLD_DEFAULT, "os_nexus_attr_create");
	int (*set)(void *, int, uint64_t) = dlsym(RTLD_DEFAULT, "os_nexus_attr_set");
	int (*reg)(void *, const char *, int, void *, uuid_t *) = dlsym(RTLD_DEFAULT, "os_nexus_controller_register_provider");
	int (*inst)(void *, uuid_t, uuid_t *) = dlsym(RTLD_DEFAULT, "os_nexus_controller_alloc_provider_instance");
	chcreate = dlsym(RTLD_DEFAULT, "os_channel_create");
	void *c = create(); if (!c) { printf("skychan: controller errno %d\n", errno); return 1; }
	static const int bufs[] = { 0, 2048, 16384 };
	for (int k = 0; k < 3; k++) {
		void *a = attr(); set(a, 6 /* ANONYMOUS */, 1); set(a, 17 /* USER_CHANNEL */, 1);
		if (bufs[k]) { set(a, 4, bufs[k]); set(a, 2, 128 << k); set(a, 3, 128 << k); }
		char name[64]; memset(name, 0, sizeof name); snprintf(name, sizeof name, "skychan.%d", k);
		uuid_t prov, nx; int e = reg(c, name, 0 /* USER_PIPE */, a, &prov);
		if (e) { printf("register %d: %d errno %d\n", k, e, errno); continue; }
		e = inst(c, prov, &nx); if (e) { printf("instance %d: %d errno %d\n", k, e, errno); continue; }
		printf("[nexus %d, buffer %d]\n", k, bufs[k]);
		int f0 = chan(nx, 0, 0), f1 = chan(nx, 1, 1);
		(void)f0; (void)f1;   /* guarded: closed at exit */
		uuid_t nx2; e = inst(c, prov, &nx2); if (e) { printf("instance 2: %d errno %d\n", e, errno); continue; }
		pid_t p = fork(); if (!p) { transfer(nx2, 40); _exit(0); }
		int st = 0; waitpid(p, &st, 0); printf("transfer child: status 0x%x\n", st);
	}
	printf("skychan: done\n"); return 0;
}
