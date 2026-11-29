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

static int
wasm_sandbox_syscall(struct proc *p __unused, int call __unused, user_addr_t arg __unused)
{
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

static void
wasm_sandbox_register(void)
{
	int error = mac_policy_register(&wasm_sandbox_conf, &wasm_sandbox_handle, NULL);
	printf("xnu-wasm: interim Sandbox policy registered (%d)\n", error);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_sandbox_register);
