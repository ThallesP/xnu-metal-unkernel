/*
 * "Loud lies": the places where this kernel answers a request it does not
 * really serve (a MIG routine it lacks, a sysctl name it does not know, a
 * syscall or Mach trap without an implementation, an IOKit selector a
 * stand-in does not handle, an AMFI call it does not know). Each logs once
 * per (what, process name):
 *
 *   xnu-wasm: unimpl: sysctl vm.compressor.mode by pid 63 (memoryanalyticsd)
 *
 * so a daemon that hangs or misbehaves points at its cause in the console.
 * What every process does (libsystem's sandbox check at start, a sysctl
 * dyld reads) prints for the first UNIMPL_PER_WHAT processes, then once
 * more with "(and other processes)". Cheap after the first time: one hash
 * and a probe in a fixed table; once the table is three-quarters full, new
 * pairs are counted but no longer printed (one line says so).
 *
 * Boot-arg wasm_unimpl: 0 quiet, 1 once per `what` (first process only),
 * 2 (default) once per (what, process name).
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/proc.h>
#include <stdarg.h>
#include <kern/locks.h>
#include <kern/simple_lock.h>
#include <pexpert/pexpert.h>

#define UNIMPL_SLOTS 4096
#define UNIMPL_PER_WHAT 3
static uint64_t unimpl_seen[UNIMPL_SLOTS];
static unsigned unimpl_used, unimpl_dropped;
static int unimpl_mode = -1;
static int unimpl_full_said;
static SIMPLE_LOCK_DECLARE(unimpl_lock, 0);

static uint64_t
fnv(uint64_t h, const char *s)
{
	for (; *s; s++) {
		h = (h ^ (uint8_t)*s) * 0x100000001b3ULL;
	}
	return h;
}

/* true the first time (key) is seen */
static bool
unimpl_first(uint64_t key)
{
	bool first = false;
	key |= 1;   /* 0 = empty slot */
	simple_lock(&unimpl_lock, LCK_GRP_NULL);
	for (unsigned i = (unsigned)(key % UNIMPL_SLOTS), n = 0; n < UNIMPL_SLOTS; i = (i + 1) % UNIMPL_SLOTS, n++) {
		if (unimpl_seen[i] == key) {
			break;
		}
		if (unimpl_seen[i] == 0) {
			if (unimpl_used >= UNIMPL_SLOTS * 3 / 4) {
				unimpl_dropped++;
				break;
			}
			unimpl_seen[i] = key;
			unimpl_used++;
			first = true;
			break;
		}
	}
	simple_unlock(&unimpl_lock);
	return first;
}

/* what: a printf format for the request (its first word is its kind) */
__printflike(1, 2) void
xnu_wasm_unimpl(const char *fmt, ...)
{
	char what[128], name[MAXCOMLEN + 1] = "";
	va_list ap;

	if (unimpl_mode < 0) {
		unimpl_mode = 2;
		PE_parse_boot_argn("wasm_unimpl", &unimpl_mode, sizeof(unimpl_mode));
	}
	if (unimpl_mode == 0) {
		return;
	}
	va_start(ap, fmt);
	vsnprintf(what, sizeof(what), fmt, ap);
	va_end(ap);
	int pid = proc_selfpid();
	proc_selfname(name, sizeof(name));
	uint64_t wkey = fnv(0xcbf29ce484222325ULL, what);
	uint64_t key = unimpl_mode >= 2 ? fnv(wkey * 31, name) : wkey;
	if (!unimpl_first(key)) {
		if (unimpl_dropped && !unimpl_full_said) {
			unimpl_full_said = 1;
			printf("xnu-wasm: unimpl: table full (%u entries): further ones are not printed\n", unimpl_used);
		}
		return;
	}
	if (unimpl_mode >= 2) {
		/* the n-th process for this `what`: keys what+1..what+n mark the count */
		unsigned n = 1;
		while (n <= UNIMPL_PER_WHAT && !unimpl_first(wkey + 2 * n)) {
			n++;
		}
		if (n > UNIMPL_PER_WHAT) {
			return;   /* reported for enough processes already */
		}
		if (n == UNIMPL_PER_WHAT) {
			printf("xnu-wasm: unimpl: %s by pid %d (%s) (and other processes)\n", what, pid, name);
			return;
		}
	}
	printf("xnu-wasm: unimpl: %s by pid %d (%s)\n", what, pid, name);
}
