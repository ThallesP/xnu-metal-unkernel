/*
 * Interim pthread kext. The real kernel half of libpthread
 * (apple-oss-distributions/libpthread kern/, APSL) builds against the
 * exported Kernel.framework headers, not XNU's tree; until it is built in,
 * this registers the parts XNU calls for every process (bsd_init, fork,
 * exit) so single-threaded programs run. The thread, workqueue and psynch
 * entries stay NULL: a program that reaches them traps with a backtrace.
 */
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/pthread_shims.h>
#include <sys/systm.h>

static void
wasm_pthread_init(void)
{
	printf("pthread: interim kernel support (no threads, workqueues or psynch)\n");
}

static void
wasm_pth_proc_hashinit(proc_t p __unused)
{
}

static void
wasm_pth_proc_hashdelete(proc_t p __unused)
{
}

static const struct pthread_functions_s wasm_pthread_functions = {
	.version = 1,
	.pthread_init = wasm_pthread_init,
	.pth_proc_hashinit = wasm_pth_proc_hashinit,
	.pth_proc_hashdelete = wasm_pth_proc_hashdelete,
};

static pthread_callbacks_t wasm_pthread_callbacks;

/* wasm_init.c, before machine_startup(): what the kext's start routine does */
void
xnu_wasm_pthread_register(void)
{
	pthread_kext_register(&wasm_pthread_functions, &wasm_pthread_callbacks);
}
