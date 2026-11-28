/*
 * xnu-wasm machine layer: fatal traps.
 *
 * On arm64 ml_fatal_trap_with_value*() leaves its values in x8/x16/x17 and
 * executes brk; sleh.c decodes them into a panic string. wasm has no
 * registers to inspect afterwards, so machine/trap.h calls here instead.
 */
#include <kern/debug.h>
#include <kern/assert.h>
#include <kern/trap_telemetry.h>
#include <machine/trap.h>
#include <stdarg.h>

extern void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern void panic_assert_format(char *buf, size_t len, struct mach_assert_hdr *hdr, long a, long b);

__attribute__((import_module("xnu_host"), import_name("trap")))
extern void xnu_host_trap(unsigned int code, int fatal);

static int wasm_in_fatal_trap;

void
__xnu_wasm_fatal_trap(unsigned int code, long a, long b, long c)
{
	static char buf[512];

	if (code == XNU_HARD_TRAP_ASSERT_FAILURE) {
		panic_assert_format(buf, sizeof(buf), (struct mach_assert_hdr *)a, b, c);
	} else {
		snprintf(buf, sizeof(buf), "fatal trap 0x%x (0x%lx, 0x%lx, 0x%lx)", code, a, b, c);
	}
	xnu_wasm_log("xnu-wasm: %s\n", buf);
	if (!wasm_in_fatal_trap++) {
		panic("%s", buf);
	}
	xnu_host_trap(code, 1);
	__builtin_unreachable();
}

/*
 * locore.s's version without a PPL has nothing to do. Here it also puts the
 * panic message on the host console right away: the panic path runs a lot of
 * machinery (paniclog, debugger) that may not be up yet.
 */
extern int vsnprintf(char *, size_t, const char *, va_list) __printflike(3, 0);

/* the host prints the wasm call stack (function names from the name section) */
__attribute__((import_module("xnu_host"), import_name("backtrace")))
extern void xnu_host_backtrace(void);

void
ml_panic_trap_to_debugger(const char *panic_format_str, va_list *panic_args,
    __unused unsigned int reason, __unused void *ctx, __unused uint64_t panic_options_mask,
    unsigned long panic_caller, __unused const char *panic_initiator)
{
	static char msg[1024];

	if (panic_format_str) {
		va_list ap;
		va_copy(ap, *panic_args);
		vsnprintf(msg, sizeof(msg), panic_format_str, ap);
		va_end(ap);
		xnu_wasm_log("xnu-wasm: panic(caller 0x%lx): %s\n", panic_caller, msg);
		xnu_host_backtrace();
	}
}

/* pexpert's hook for a platform panic handler: none */
void
PE_panic_hook(__unused const char *str)
{
}
