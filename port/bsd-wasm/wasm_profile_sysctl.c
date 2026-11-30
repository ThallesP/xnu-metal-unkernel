/*
 * The sysctls a VirtualMac2,1 guest has that come from closed kexts or from
 * kernel options this build leaves out (port/include/xnu_wasm_profile.h):
 * daemons probe them at start (tools/xnu-facts found them missing).
 *
 *   kern.hv_support             Hypervisor.framework: 0 (HYPERVISOR is off)
 *   security.mac.amfi.*         AppleMobileFileIntegrity's policy knobs: a
 *                               developer-mode VM's, as the interim AMFI
 *                               policy (wasm_amfi.c) behaves
 *   security.mac.sandbox.*      Sandbox.kext: its extension-token sentinel
 *   security.mac.qtn.*          Quarantine.kext
 *
 * Read-only constants: nothing here changes behaviour, the stand-ins do.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sysctl.h>
#include "../include/xnu_wasm_profile.h"

SYSCTL_INT(_kern, OID_AUTO, hv_support, CTLFLAG_KERN | CTLFLAG_RD | CTLFLAG_LOCKED,
    NULL, XNU_WASM_HV_SUPPORT, "");

SYSCTL_DECL(_security_mac);

/* AMFI: what a stock Mac reports, with developer mode on (the interim policy grants it) */
SYSCTL_NODE(_security_mac, OID_AUTO, amfi, CTLFLAG_RW | CTLFLAG_LOCKED, 0, "AMFI");
#define AMFI_INT(name, v) SYSCTL_INT(_security_mac_amfi, OID_AUTO, name, CTLFLAG_RD | CTLFLAG_LOCKED, NULL, v, "")
AMFI_INT(force_policy, 0);
AMFI_INT(developer_mode_status, 1);
AMFI_INT(developer_mode_resolved, 1);
AMFI_INT(launch_constraints_enforced, 1);
AMFI_INT(launch_constraints_3rd_party_allowed, 1);
AMFI_INT(launch_env_logging, 0);
AMFI_INT(verbose_logging, 0);
AMFI_INT(allow_only_platform_code, 0);
AMFI_INT(platform_policy, 1);
AMFI_INT(exec_requires_trustcache, 0);
AMFI_INT(unsigned_code_policy, 1);
AMFI_INT(forced_cs_kill, 0);
AMFI_INT(recovery_on_as, 0);
AMFI_INT(qa_root_certs_allowed, 0);

/* Sandbox: the sentinel libsandbox puts in extension tokens */
SYSCTL_NODE(_security_mac, OID_AUTO, sandbox, CTLFLAG_RW | CTLFLAG_LOCKED, 0, "Sandbox");
static char wasm_sandbox_sentinel[] = ".sb-5841574d";
SYSCTL_STRING(_security_mac_sandbox, OID_AUTO, sentinel, CTLFLAG_RD | CTLFLAG_LOCKED,
    wasm_sandbox_sentinel, 0, "");
SYSCTL_INT(_security_mac_sandbox, OID_AUTO, audio_active, CTLFLAG_RD | CTLFLAG_LOCKED, NULL, 0, "");

/* Quarantine */
SYSCTL_NODE(_security_mac, OID_AUTO, qtn, CTLFLAG_RW | CTLFLAG_LOCKED, 0, "Quarantine");
SYSCTL_INT(_security_mac_qtn, OID_AUTO, sandbox_enforce, CTLFLAG_RD | CTLFLAG_LOCKED, NULL, 1, "");
SYSCTL_INT(_security_mac_qtn, OID_AUTO, user_approved_exec, CTLFLAG_RD | CTLFLAG_LOCKED, NULL, 1, "");
