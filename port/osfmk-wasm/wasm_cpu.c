/*
 * xnu-wasm machine layer: per-CPU state (one CPU).
 * Compiled as part of osfmk with -D__XNU_WASM__ (see docs/machine-layer.md).
 */
#include <kern/thread.h>
#include <arm/cpu_data.h>

/* The running thread (patches/xnu/0003 makes current_thread() read it); the
 * context switch (machine_switch_context) updates it. */
thread_t __xnu_wasm_current_thread;

int
cpu_number(void)
{
	return 0;
}
