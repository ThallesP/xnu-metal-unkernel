/* kern.wasm_flush: what the pmap asks the emulator's TLB to forget, by where it comes from: name calls unchanged loaded pages (unchanged: no valid
 * translation changed; loaded: the pmap is the one running, only then is it passed on); writing resets. */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sysctl.h>

extern uint64_t xnu_wasm_fl_calls[], xnu_wasm_fl_unchanged[], xnu_wasm_fl_loaded[], xnu_wasm_fl_pages[];

static int
wasm_flush_sysctl SYSCTL_HANDLER_ARGS
{
#pragma unused(oidp, arg1, arg2)
	static const char *const name[] = { "enter", "enter-x", "remove", "protect", "page-remove", "page-protect", "refmod", "retarget", "nest", "unnest" };
	char line[160];
	int error = 0;
	for (unsigned i = 0; i < 10 && !error; i++) {
		int n = snprintf(line, sizeof(line), "%s %llu %llu %llu %llu\n", name[i], xnu_wasm_fl_calls[i], xnu_wasm_fl_unchanged[i], xnu_wasm_fl_loaded[i], xnu_wasm_fl_pages[i]);
		error = SYSCTL_OUT(req, line, n);
	}
	if (!error) {
		error = SYSCTL_OUT(req, "", 1);
	}
	if (!error && req->newptr) {
		for (unsigned i = 0; i < 10; i++) {
			xnu_wasm_fl_calls[i] = xnu_wasm_fl_unchanged[i] = xnu_wasm_fl_loaded[i] = xnu_wasm_fl_pages[i] = 0;
		}
	}
	return error;
}
SYSCTL_PROC(_kern, OID_AUTO, wasm_flush, CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0, wasm_flush_sysctl, "A", "");
