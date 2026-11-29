/*
 * The pthread kext, built in. libpthread's kernel half
 * (apple-oss-distributions/libpthread kern/, pinned in scripts/setup.sh,
 * patches/libpthread) is compiled into the kernel as tri3.py's "pthread"
 * component; this does what the kext loader would: call its start routine,
 * which registers its functions with XNU (bsd/pthread/pthread_shims.c).
 */
#include <sys/param.h>
#include <mach/kmod.h>

extern kern_return_t pthread_start(kmod_info_t *ki, void *d);

/* wasm_init.c, before machine_startup() */
void
xnu_wasm_pthread_register(void)
{
	pthread_start(NULL, NULL);
}
