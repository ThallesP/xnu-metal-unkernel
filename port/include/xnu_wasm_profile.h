/*
 * The guest's machine identity, in one place. Every fact the kernel reports
 * about the machine and its OS comes from here (port/osfmk-wasm/wasm_dt.c:
 * the device tree, hence IOPlatformExpertDevice, hw.model/product/target/
 * targettype, IOPlatformUUID, the boot UUIDs, hw.ephemeral_storage,
 * kern.hv_vmm_present; port/bsd-wasm/wasm_version.c: kern.osrelease/version;
 * port/bsd-wasm/wasm_profile_sysctl.c: the sysctls a kext would add).
 *
 * The machine is Apple's virtual machine, VirtualMac2,1: what a
 * Virtualization.framework macOS guest is (IPSW device class vma2macosap,
 * ApChipID 0xFE00, ApBoardID 0x20, the AppleVirtualPlatform kext matches
 * "AppleVirtualPlatformARM"). macOS's user space handles that machine
 * without SEP, Touch ID, batteries or Thunderbolt. Never this host's
 * identifiers: the guest runs in a browser on any device, so its serial
 * number and UUIDs are fixed synthetic values.
 *
 * The OS is the one macOS version the guest runs: the user space of the
 * disk images make-disk.sh builds (macOS 26.6, Darwin 25.6.0, build 25G83).
 * hw.optional.* is not here: it follows what kwemu executes (host/sysregs.mjs
 * ID registers -> the commpage).
 */
#ifndef XNU_WASM_PROFILE_H
#define XNU_WASM_PROFILE_H

/* ---- OS: Darwin 25.6.0 (macOS 26.6, 25G83) ---- */
#define XNU_WASM_OSTYPE         "Darwin"
#define XNU_WASM_OSRELEASE      "25.6.0"
#define XNU_WASM_VERSION_MAJOR  25
#define XNU_WASM_VERSION_MINOR  6
#define XNU_WASM_VERSION_REV    0
/* kern.version: macOS 26.6's kernel for this machine (kernel.release.vmapple) */
#define XNU_WASM_KERNEL_VERSION "Darwin Kernel Version 25.6.0: Fri Jul 31 19:16:20 PDT 2026; root:xnu-12377.161.14~5/RELEASE_ARM64_VMAPPLE"
#define XNU_WASM_OSBUILDER      "root"
#define XNU_WASM_OSBUILD_CONFIG "release"

/* ---- machine: VirtualMac2,1 ---- */
/* the device tree root's compatible list: hw.target = its first entry */
#define XNU_WASM_COMPATIBLE     "VMA2MACOSAP\0VirtualMac2,1\0AppleVirtualPlatformARM"
#define XNU_WASM_PE_MATCH       "AppleVirtualPlatformARM"   /* the platform expert's IONameMatch */
#define XNU_WASM_MODEL          "VirtualMac2,1"             /* hw.model, hw.product */
#define XNU_WASM_TARGET_TYPE    "VMA2MACOS"                 /* hw.targettype */
#define XNU_WASM_MANUFACTURER   "Apple Inc."
#define XNU_WASM_PRODUCT_NAME   "Apple Virtual Machine 1"   /* /product (System Information's model name) */
#define XNU_WASM_CHIP_ID        0xfe00
#define XNU_WASM_BOARD_ID       0x20
/* synthetic, fixed: the ECID behind IOPlatformUUID (SHA-1 of ECID + chip id) */
#define XNU_WASM_ECID           0x7861776d2d756e78ULL       /* "xnu-mwax" */
#define XNU_WASM_SERIAL         "ZXNUWASM01"                /* IOPlatformSerialNumber */
/* the boot volume group (kern.bootuuid, kern.apfsprebootuuid): synthetic */
#define XNU_WASM_BOOT_UUID      "5841574D-0000-4000-8000-584E55574153"
/* kern.bootobjectspath = /<boot uuid>/boot/<manifest hash>: a synthetic SHA-384 */
#define XNU_WASM_BOOT_MANIFEST_HASH \
	"584E5557415300000000000000000000000000000000000000000000000000000000000000000000000000000000584E"
#define XNU_WASM_VMM_PRESENT    1   /* kern.hv_vmm_present: a VZ guest knows it is one */
#define XNU_WASM_HV_SUPPORT     0   /* kern.hv_support: no nested Hypervisor.framework (yet) */
#define XNU_WASM_EPHEMERAL      0   /* hw.ephemeral_storage */
#define XNU_WASM_OSENVIRONMENT_LEN 32 /* /chosen osenvironment (iBoot): this many zero bytes in a normal boot */
#define XNU_WASM_SLEEP_DISABLED 1   /* /defaults sleep-disabled: system sleep is not supported on a virtual Mac
                                     * (cpu.c ml_arm_sleep: "Until sleep is supported on APPLEVIRTUALPLATFORM") */

#endif /* XNU_WASM_PROFILE_H */
