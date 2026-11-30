/* reasons for xnu_wasm_halt() (port/osfmk-wasm/wasm_halt.c, host/kernel.mjs) */
#ifndef XNU_WASM_HALT_H
#define XNU_WASM_HALT_H
#define XNU_WASM_HALT_POWEROFF 0   /* kPEHaltCPU, kPEUPSDelayHaltCPU */
#define XNU_WASM_HALT_RESTART  1   /* kPERestartCPU */
#define XNU_WASM_HALT_SLEEP    2   /* the CPU would have slept */
#ifdef __cplusplus
extern "C"
#endif
void xnu_wasm_halt(unsigned int reason) __attribute__((noreturn));
#endif
