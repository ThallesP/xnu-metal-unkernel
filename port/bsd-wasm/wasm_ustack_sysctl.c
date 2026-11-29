/*
 * sysctl kern.wasm_ustack=PID: every thread's user stack of PID on the
 * console (port/osfmk-wasm/wasm_ustack.c). Root only (CTLFLAG_ANYBODY unset).
 */
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/systm.h>

extern void xnu_wasm_ustack_dump(task_t task, int pid);

static int
wasm_ustack_sysctl SYSCTL_HANDLER_ARGS
{
#pragma unused(oidp, arg1, arg2)
	int pid = 0, changed = 0;
	int error = sysctl_io_number(req, 0, sizeof(int), &pid, &changed);
	if (error || !changed) {
		return error;
	}
	proc_t p = proc_find(pid);
	if (p == PROC_NULL) {
		return ESRCH;
	}
	task_t t = proc_task(p);
	if (t != TASK_NULL) {
		xnu_wasm_ustack_dump(t, pid);
	}
	proc_rele(p);
	return 0;
}

SYSCTL_PROC(_kern, OID_AUTO, wasm_ustack, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0,
    wasm_ustack_sysctl, "I", "print a process's user stacks on the console");
