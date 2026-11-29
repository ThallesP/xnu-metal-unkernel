/*
 * xnu-wasm: the per-kext glue for kexts built into the kernel.
 *
 * Every kext links libkern/kmod/c_start.c, whose OSKextGetCurrent*() read the
 * kext's own kmod_info (generated at kext build time). A kext built into this
 * kernel (tri3.py's "kext" component: HFS) has no kmod_info of its own: it is
 * part of the kernel, so it answers with the kernel's identity, as code in the
 * kernel proper does (OSKext's kernel kext, load tag 0).
 */
#include <mach/mach_types.h>
#include <libkern/OSKextLib.h>

OSKextLoadTag
OSKextGetCurrentLoadTag(void)
{
	return 0;       /* the kernel's load tag (kOSKextKernelIdentifier) */
}

const char *
OSKextGetCurrentIdentifier(void)
{
	return kOSKextKernelIdentifier;
}

const char *
OSKextGetCurrentVersionString(void)
{
	extern const char osrelease[];
	return osrelease;
}
