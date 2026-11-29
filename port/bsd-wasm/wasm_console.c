/*
 * Boot-arg wasm_init_console=1: give the init process /dev/console as file
 * descriptors 0, 1 and 2 before it is exec'd, as a shell or test program run
 * as init expects (launchd opens the console itself and needs none of this).
 * Called from load_init_program() (bsd/kern/kern_exec.c, patched).
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/proc_internal.h>
#include <sys/vnode_internal.h>
#include <sys/namei.h>
#include <sys/fcntl.h>
#include <sys/kauth.h>
#include <pexpert/pexpert.h>

extern int open1(vfs_context_t ctx, struct nameidata *ndp, int uflags,
    struct vnode_attr *vap, fp_initfn_t fp_init, void *initarg, int32_t *retval, int authfd);

void
xnu_wasm_init_console(void)
{
	int enable = 0;
	if (!PE_parse_boot_argn("wasm_init_console", &enable, sizeof(enable)) || !enable) {
		return;
	}
	vfs_context_t ctx = vfs_context_current();
	for (int i = 0; i < 3; i++) {
		struct nameidata nd;
		struct vnode_attr va;
		int32_t fd = -1;
		VATTR_INIT(&va);
		NDINIT(&nd, LOOKUP, OP_OPEN, FOLLOW, UIO_SYSSPACE, CAST_USER_ADDR_T("/dev/console"), ctx);
		int error = open1(ctx, &nd, O_RDWR, &va, NULL, NULL, &fd, AUTH_OPEN_NOAUTHFD);
		if (error) {
			printf("xnu-wasm: init console: open /dev/console: %d\n", error);
			return;
		}
	}
	printf("xnu-wasm: init gets /dev/console as fds 0-2\n");
}
