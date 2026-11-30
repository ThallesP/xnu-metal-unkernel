/*
 * Interim Sandbox. Sandbox.kext (closed) is the MAC policy named "Sandbox"
 * that libsystem_sandbox talks to through __mac_syscall("Sandbox", ...):
 * sandbox_init, container setup, sandbox_check... Without a policy of that
 * name every such call fails (ENOENT: "Policy not found") and daemons that
 * sandbox themselves at start abort (applekeystored). This registers a
 * policy with that name and no checks: every call succeeds, nothing is
 * confined (the developer-VM policy, like the AMFI stand-in).
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <kern/startup.h>
#include <security/mac_policy.h>

extern int wasm_mac_trace;   /* boot-arg wasm_mac_trace=1 (wasm_amfi.c) */
extern void proc_selfname(char *buf, int size);
extern void xnu_wasm_unimpl(const char *fmt, ...) __printflike(1, 2);   /* wasm_unimpl.c */

static int
wasm_sandbox_syscall(struct proc *p __unused, int call, user_addr_t arg __unused)
{
	if (wasm_mac_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: %s: __mac_syscall(Sandbox, %d)\n", name, call);
	}
	xnu_wasm_unimpl("__mac_syscall(Sandbox, %d) (0, nothing done)", call);
	return 0;
}

static struct mac_policy_ops wasm_sandbox_ops = {
	.mpo_policy_syscall = wasm_sandbox_syscall,
};

static struct mac_policy_conf wasm_sandbox_conf = {
	.mpc_name = "Sandbox",
	.mpc_fullname = "xnu-wasm interim Sandbox (allows everything)",
	.mpc_labelnames = NULL,
	.mpc_labelname_count = 0,
	.mpc_ops = &wasm_sandbox_ops,
	.mpc_loadtime_flags = 0,
	.mpc_field_off = NULL,
	.mpc_runtime_flags = 0,
};

static mac_policy_handle_t wasm_sandbox_handle;

/*
 * Interim Quarantine: Quarantine.kext (closed) is the MAC policy "Quarantine"
 * behind libquarantine (qtn_proc_apply_to_self, qtn_file_*). cfprefsd marks
 * itself at start and exits with the error when there is no such policy
 * (exit 254), and everything that reads preferences then waits on it.
 * Every call succeeds and nothing is recorded.
 */
static int
wasm_quarantine_syscall(struct proc *p __unused, int call, user_addr_t arg __unused)
{
	if (wasm_mac_trace) {
		char name[32];
		proc_selfname(name, sizeof(name));
		printf("xnu-wasm: %s: __mac_syscall(Quarantine, %d)\n", name, call);
	}
	xnu_wasm_unimpl("__mac_syscall(Quarantine, %d) (0, nothing done)", call);
	return 0;
}

static struct mac_policy_ops wasm_quarantine_ops = {
	.mpo_policy_syscall = wasm_quarantine_syscall,
};

static struct mac_policy_conf wasm_quarantine_conf = {
	.mpc_name = "Quarantine",
	.mpc_fullname = "xnu-wasm interim Quarantine (records nothing)",
	.mpc_ops = &wasm_quarantine_ops,
};

static mac_policy_handle_t wasm_quarantine_handle;

static void
wasm_sandbox_register(void)
{
	int error = mac_policy_register(&wasm_sandbox_conf, &wasm_sandbox_handle, NULL);
	printf("xnu-wasm: interim Sandbox policy registered (%d)\n", error);
	error = mac_policy_register(&wasm_quarantine_conf, &wasm_quarantine_handle, NULL);
	printf("xnu-wasm: interim Quarantine policy registered (%d)\n", error);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_sandbox_register);
