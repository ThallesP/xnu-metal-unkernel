/*
 * libkern's version.c (config/version.c.template), from the machine profile
 * (port/include/xnu_wasm_profile.h) instead of newvers.pl: the kernel says
 * it is macOS 26.6's (kern.osrelease 25.6.0, kern.version), whichever XNU
 * tree it was built from, and names no build machine or user.
 * tools/xnu-link/select_objs.py leaves newvers' version.c out.
 */
#include <libkern/version.h>
#include "../include/xnu_wasm_profile.h"

// for what(1):
const char __kernelVersionString[] __attribute__((used)) = "@(#)VERSION: " XNU_WASM_KERNEL_VERSION;
const char version[] = XNU_WASM_KERNEL_VERSION;
const int  version_major = XNU_WASM_VERSION_MAJOR;
const int  version_minor = XNU_WASM_VERSION_MINOR;
const int  version_revision = XNU_WASM_VERSION_REV;
const int  version_stage = VERSION_STAGE_RELEASE;
const int  version_prerelease_level = 0;
const char version_variant[] = "";
const char osbuild_config[] = XNU_WASM_OSBUILD_CONFIG;
const char osbuilder[] = XNU_WASM_OSBUILDER;
const char osrelease[] = XNU_WASM_OSRELEASE;
const char ostype[] = XNU_WASM_OSTYPE;
char osversion[OSVERSIZE];

__private_extern__ const char compiler_version[] = __VERSION__;
