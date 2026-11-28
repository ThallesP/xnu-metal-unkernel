/* Stand-in for iBoot's private header (not in the open-source tree).
 * XNU uses the same value for simulators (pexpert/arm64/boot.h). */
#ifndef XNU_WASM_IBOOT_BOOT_ARGS_ABI_H
#define XNU_WASM_IBOOT_BOOT_ARGS_ABI_H
#define IBOOT_MAX_ENV_VAR_DATA_SIZE 1024
#endif
