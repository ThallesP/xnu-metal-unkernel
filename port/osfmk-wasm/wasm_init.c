/*
 * xnu-wasm machine layer: boot entry, console and interrupt state.
 *
 * xnu_wasm_start() plays arm_init()'s part (osfmk/arm/arm_init.c) for a
 * single wasm CPU: bootstrap thread, early startup, kprintf. It grows step by
 * step with the rest of the machine layer (docs/machine-layer.md).
 */
#include <kern/thread.h>
#include <kern/startup.h>
#include <kern/misc_protos.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <stdarg.h>

extern int vsnprintf(char *, size_t, const char *, va_list) __printflike(3, 0);

__attribute__((import_module("xnu_host"), import_name("console_write")))
extern void xnu_host_console_write(const char *buf, unsigned long len);

extern thread_t __xnu_wasm_current_thread;

/* ---- current thread -------------------------------------------------- */

void
machine_set_current_thread(thread_t thread)
{
	__xnu_wasm_current_thread = thread;
}

/* ---- interrupts: a flag; the host delivers "interrupts" only between calls */

static boolean_t wasm_interrupts_enabled;

boolean_t
ml_get_interrupts_enabled(void)
{
	return wasm_interrupts_enabled;
}

boolean_t
ml_set_interrupts_enabled(boolean_t enable)
{
	boolean_t prev = wasm_interrupts_enabled;
	wasm_interrupts_enabled = enable;
	return prev;
}

boolean_t
ml_set_interrupts_enabled_with_debug(boolean_t enable, boolean_t debug __unused)
{
	return ml_set_interrupts_enabled(enable);
}

/* ---- console ------------------------------------------------------------ */

static void
wasm_kputc(char c)
{
	xnu_host_console_write(&c, 1);
}

void (*PE_kputc)(char c) = wasm_kputc;

void
kprintf(const char *fmt, ...)
{
	char buf[512];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n > 0) {
		xnu_host_console_write(buf, n < (int)sizeof(buf) ? (unsigned long)n : sizeof(buf) - 1);
	}
}

/* ---- platform expert ------------------------------------------------------ */

/* boot-args: the host may overwrite this before xnu_wasm_start() */
__attribute__((used, visibility("default")))
char xnu_wasm_boot_args[1024] = "-v";

char *
PE_boot_args(void)
{
	return xnu_wasm_boot_args;
}

/* ---- boot ---------------------------------------------------------------- */

__attribute__((used, visibility("default")))
int
xnu_wasm_start(void)
{
	thread_t thread;

	kprintf("xnu-wasm: arm_init stand-in\n");
	thread = thread_bootstrap();
	machine_set_current_thread(thread);
	kprintf("xnu-wasm: bootstrap thread %p\n", thread);

	kernel_startup_bootstrap();
	kprintf("xnu-wasm: kernel_startup_bootstrap done\n");
	return 0;
}
