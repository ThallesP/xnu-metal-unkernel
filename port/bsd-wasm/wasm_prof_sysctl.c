/* kern.wasm_prof: port/osfmk-wasm/wasm_prof.c's counters as text (root), one record a line; writing resets them */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sysctl.h>
#include <sys/kauth.h>
#include "../osfmk-wasm/wasm_prof.h"

static int
wasm_prof_sysctl SYSCTL_HANDLER_ARGS
{
#pragma unused(oidp, arg1, arg2)
	if (!kauth_cred_issuser(kauth_cred_get())) {
		return EPERM;
	}
	if (!xnu_wasm_prof) {
		return ENOTSUP;
	}
	if (req->newptr != USER_ADDR_NULL) {
		xnu_wasm_prof_reset();
		return 0;
	}
	const struct prof_name *n = xnu_wasm_prof_table(0);
	const struct prof_sample *s = xnu_wasm_prof_table(1);
	uint32_t count = *(const uint32_t *)xnu_wasm_prof_table(2);
	const struct prof_path *p = xnu_wasm_prof_table(4);
	char line[256];
	int error = 0, l;
	for (uint32_t i = 0; i < count && !error; i++) {
		l = snprintf(line, sizeof(line), "P %s %llu %llu %llu %llu\n", n[i].name, n[i].runs, n[i].instructions, n[i].ticks / 24, n[i].faults);
		error = SYSCTL_OUT(req, line, l);
		for (int k = 0; k < PROF_BSD && !error; k++) {
			if (n[i].bsd[k]) {
				l = snprintf(line, sizeof(line), "B %s %d %u\n", n[i].name, k, n[i].bsd[k]);
				error = SYSCTL_OUT(req, line, l);
			}
		}
		for (int k = 0; k < PROF_MACH && !error; k++) {
			if (n[i].mach[k]) {
				l = snprintf(line, sizeof(line), "M %s %d %u\n", n[i].name, k, n[i].mach[k]);
				error = SYSCTL_OUT(req, line, l);
			}
		}
		if (n[i].other && !error) {
			l = snprintf(line, sizeof(line), "O %s 0 %llu\n", n[i].name, n[i].other);
			error = SYSCTL_OUT(req, line, l);
		}
	}
	for (uint32_t i = 0; i < PROF_SLOTS && !error; i++) {
		if (s[i].name) {
			l = snprintf(line, sizeof(line), "S %s 0x%llx 0x%llx %u\n", n[s[i].name - 1].name, s[i].pc, s[i].caller, s[i].count);
			error = SYSCTL_OUT(req, line, l);
		}
	}
	for (uint32_t i = 0; i < PROF_PATHS && !error; i++) {
		if (p[i].name) {
			l = snprintf(line, sizeof(line), "F %s %u %u %s\n", n[p[i].name - 1].name, p[i].nr, p[i].count, p[i].path);
			error = SYSCTL_OUT(req, line, l);
		}
	}
	if (!error) {
		l = snprintf(line, sizeof(line), "L lost %u samples, %u paths\n", *(const uint32_t *)xnu_wasm_prof_table(3), *(const uint32_t *)xnu_wasm_prof_table(5));
		error = SYSCTL_OUT(req, line, l + 1);
	}
	if (!error && req->oldptr == USER_ADDR_NULL) {
		static const char pad[4096];
		for (int k = 0; k < 64 && !error; k++) {        /* it grows between the two calls */
			error = SYSCTL_OUT(req, pad, sizeof(pad));
		}
	}
	return error;
}
SYSCTL_PROC(_kern, OID_AUTO, wasm_prof, CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0, wasm_prof_sysctl, "A", "");
