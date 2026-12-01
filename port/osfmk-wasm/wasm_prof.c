/*
 * Boot-arg wasm_prof=1: where user time goes, per program name (processes of one name together). Off: one test per
 * kw_run(). Counts from boot or the last reset: user instructions and time, page faults, calls by BSD syscall and
 * Mach trap number, and a sample of pc and the caller every WASM_PROF_EVERY user instructions of the whole machine.
 * kern.wasm_prof reads them, writing anything resets (both root's, port/bsd-wasm/wasm_prof_sysctl.c); one record a line:
 *
 *   P name runs instructions user_us faults
 *   B name number count        (BSD syscalls: x16 > 0; 0 is indirect)
 *   M name number count        (Mach traps, the number positive)
 *   O name number count        (the others: the machdep calls, 0x80000000 up)
 *   S name pc caller count     (shared-cache addresses with the slide taken off; pc to 64 bytes)
 *   F name number count path   (the calls that take a path: which, how often; a full table drops the rarest: lost)
 *
 * tests/darwin/probes/prof-report.py names the addresses on a Mac with the same shared cache. User time and instructions
 * only: what the kernel does for a call is not in here (ps has system time).
 */
#include <kern/thread.h>
#include <kern/kalloc.h>
#include <kern/startup.h>
#include <kern/task.h>
#include <vm/pmap.h>
#include <vm/vm_map_xnu.h>
#include <pexpert/pexpert.h>
#include <string.h>
#include "wasm_prof.h"

#define WASM_PROF_EVERY   50000
#define PROF_PIDS         100000

bool xnu_wasm_prof;
static struct prof_path *prof_paths;
static uint32_t prof_paths_lost;
static struct prof_name *prof_names;
static struct prof_sample *prof_samples;
static uint16_t *prof_of_pid;
static uint32_t prof_n, prof_lost;
static int64_t prof_left;

extern int proc_selfpid(void);
extern void proc_selfname(char *buf, int size);
extern void *xnu_wasm_user_ptr(pmap_t pmap, vm_map_offset_t va, bool write);
extern uint64_t xnu_wasm_prof_budget(uint64_t budget);
extern void xnu_wasm_prof_run(thread_t th, uint32_t is_budget, uint32_t is_syscall, uint32_t is_fault, uint64_t pc, const uint64_t *x,
    uint64_t instructions, uint64_t ticks);

static void
prof_init(void)
{
	uint32_t on = 0;
	if (!PE_parse_boot_argn("wasm_prof", &on, sizeof(on)) || !on) {
		return;
	}
	prof_names = kalloc_data(PROF_NAMES * sizeof(*prof_names), Z_WAITOK | Z_ZERO);
	prof_samples = kalloc_data(PROF_SLOTS * sizeof(*prof_samples), Z_WAITOK | Z_ZERO);
	prof_paths = kalloc_data(PROF_PATHS * sizeof(*prof_paths), Z_WAITOK | Z_ZERO);
	prof_of_pid = kalloc_data(PROF_PIDS * sizeof(*prof_of_pid), Z_WAITOK | Z_ZERO);
	if (prof_names == NULL || prof_samples == NULL || prof_paths == NULL || prof_of_pid == NULL) {
		return;
	}
	prof_left = WASM_PROF_EVERY;
	xnu_wasm_prof = true;
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, prof_init);

void
xnu_wasm_prof_reset(void)
{
	if (xnu_wasm_prof) {
		memset(prof_names, 0, PROF_NAMES * sizeof(*prof_names));
		memset(prof_samples, 0, PROF_SLOTS * sizeof(*prof_samples));
		memset(prof_of_pid, 0, PROF_PIDS * sizeof(*prof_of_pid));
		memset(prof_paths, 0, PROF_PATHS * sizeof(*prof_paths));
		prof_n = prof_lost = prof_paths_lost = 0;
	}
}

/* 1 + index of the current process's name, 0: no room */
static unsigned
prof_name_index(void)
{
	char name[33] = "";
	int pid = proc_selfpid();
	proc_selfname(name, sizeof(name));
	for (char *q = name; *q; q++) {
		if (*q == ' ' || *q == '\n') {
			*q = '_';
		}
	}
	unsigned i = pid > 0 && pid < PROF_PIDS ? prof_of_pid[pid] : 0;
	if (i && strncmp(prof_names[i - 1].name, name, sizeof(name)) == 0) {
		return i;
	}
	for (i = 0; i < prof_n && strncmp(prof_names[i].name, name, sizeof(name)) != 0; i++) {
	}
	if (i == prof_n) {
		if (prof_n == PROF_NAMES) {
			return 0;
		}
		strlcpy(prof_names[prof_n++].name, name, sizeof(prof_names[0].name));
	}
	if (pid > 0 && pid < PROF_PIDS) {
		prof_of_pid[pid] = (uint16_t)(i + 1);
	}
	return i + 1;
}

/* the calls with a path, and which argument it is: open, access, stat64, lstat64, getattrlist, readlink, statfs64, openat, faccessat, fstatat64,
 * getattrlistat, open_nocancel, openat_nocancel, getxattr, listxattr, execve, posix_spawn */
static void
prof_path(unsigned name, long long nr, const uint64_t *x)
{
	int arg;
	switch (nr) {
	case 5: case 33: case 338: case 340: case 220: case 58: case 345: case 398: case 234: case 240: case 59:
		arg = 0;
		break;
	case 463: case 464: case 466: case 470: case 476: case 244:
		arg = 1;
		break;
	default:
		return;
	}
	/* no copyinstr: it may fault and block, and another thread's kw_run() would
	 * then replace wasm_kw_regs before this one's are saved. A page that is not
	 * there ends the path with "..." */
	char path[120];
	memset(path, 0, sizeof(path));
	const char *page = NULL;
	for (unsigned i = 0; i < sizeof(path) - 1; i++) {
		uint64_t va = x[arg] + i;
		if (page == NULL || (va & 4095) == 0) {
			page = xnu_wasm_user_ptr(current_thread()->map->pmap, va, false);
			if (page == NULL) {
				strlcpy(path + (i > sizeof(path) - 4 ? sizeof(path) - 4 : i), "...", 4);
				break;
			}
		}
		path[i] = *page++;
		if (path[i] == '\0') {
			break;
		}
	}
	uint64_t h = name * 31 + (uint64_t)nr;
	for (char *q = path; *q; q++) {
		if (*q == '\n' || *q < ' ') {
			*q = '?';
		}
		h = (h ^ (uint8_t)*q) * 0x100000001b3ULL;
	}
	struct prof_path *least = NULL;
	for (unsigned probe = 0; probe < 32; probe++) {
		struct prof_path *p = &prof_paths[((h >> 24 ^ h) + probe) & (PROF_PATHS - 1)];
		if (p->name == 0) {
			p->name = (uint16_t)name;
			p->nr = (uint16_t)nr;
			memcpy(p->path, path, sizeof(path));
		}
		if (p->name == name && p->nr == (uint16_t)nr && strcmp(p->path, path) == 0) {
			p->count++;
			return;
		}
		if (least == NULL || p->count < least->count) {
			least = p;
		}
	}
	prof_paths_lost += least->count;
	least->count = 1;
	least->name = (uint16_t)name;
	least->nr = (uint16_t)nr;
	memcpy(least->path, path, sizeof(path));
}

uint64_t
xnu_wasm_prof_budget(uint64_t budget)
{
	return prof_left > 0 && (uint64_t)prof_left < budget ? (uint64_t)prof_left : budget;
}

void
xnu_wasm_prof_run(thread_t th, uint32_t is_budget, uint32_t is_syscall, uint32_t is_fault, uint64_t pc, const uint64_t *x,
    uint64_t instructions, uint64_t ticks)
{
	const uint64_t fp = x[29], lr = x[30];
	const long long x16 = (long long)x[16];
	unsigned i = prof_name_index();
	prof_left -= (int64_t)instructions;
	if (i) {
		struct prof_name *n = &prof_names[i - 1];
		n->runs++;
		n->instructions += instructions;
		n->ticks += ticks;
		n->faults += is_fault;
		if (is_syscall) {
			if (x16 >= 0 && x16 < PROF_BSD) {
				n->bsd[x16]++;
				prof_path(i, x16, x);
			} else if (x16 < 0 && x16 > -PROF_MACH) {
				n->mach[-x16]++;
			} else {
				n->other++;
			}
		}
	}
	if (!is_budget || prof_left > 0) {
		return;
	}
	prof_left = WASM_PROF_EVERY;
	if (i == 0) {
		return;
	}
	const uint64_t strip = (1ULL << 39) - 1;        /* pointer authentication bits */
	uint64_t caller = lr & strip;
	if (fp && !(fp & 7)) {          /* the caller's frame: the return address next to the saved fp */
		uint64_t *f = xnu_wasm_user_ptr(th->map->pmap, fp + 8, false);
		if (f) {
			caller = *f & strip;
		}
	}
	uint64_t slide = (uint64_t)get_threadtask(th)->task_shared_region_slide;
	uint64_t where[2] = { pc, caller };
	for (int k = 0; k < 2; k++) {
		if (slide != (uint64_t)(uint32_t)-1 && where[k] >= 0x180000000ULL + slide && where[k] < 0x300000000ULL) {
			where[k] -= slide;
		}
	}
	where[0] &= ~63ULL;     /* fewer slots: a function, not an instruction */
	uint64_t h = (where[0] * 0x9e3779b97f4a7c15ULL) ^ (where[1] * 0xc2b2ae3d27d4eb4fULL) ^ i;
	struct prof_sample *least = NULL;
	for (unsigned probe = 0; probe < 64; probe++) {
		struct prof_sample *s = &prof_samples[(h >> 20 ^ h) + probe & (PROF_SLOTS - 1)];
		if (s->name == 0) {
			s->name = (uint16_t)i;
			s->pc = where[0];
			s->caller = where[1];
		}
		if (s->name == i && s->pc == where[0] && s->caller == where[1]) {
			s->count++;
			return;
		}
		if (least == NULL || s->count < least->count) {
			least = s;
		}
	}
	prof_lost += least->count;
	*least = (struct prof_sample){ .pc = where[0], .caller = where[1], .count = 1, .name = (uint16_t)i };
}

/* for the sysctl: 0 names, 1 samples, 2 how many names, 3 samples lost, 4 paths, 5 paths lost */
const void *
xnu_wasm_prof_table(unsigned which)
{
	switch (which) {
	case 0: return prof_names;
	case 1: return prof_samples;
	case 2: return &prof_n;
	case 3: return &prof_lost;
	case 4: return prof_paths;
	default: return &prof_paths_lost;
	}
}
