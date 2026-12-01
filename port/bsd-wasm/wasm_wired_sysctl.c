/*
 * kern.wasm_wired: what this port keeps wired that zprint's tags do not tell apart, one line of name=value (KiB where the
 * name ends in _kib). GPU arenas and IOSurfaces are wired for their life; a thread's fiber holds its saved wasm stack;
 * page tables are the emulator's (wasm_pmap.c), their pages never returned to the VM; domap is memory mapped in the
 * kernel through IOMemoryDescriptor (patches/xnu/0109).
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sysctl.h>

extern void xnu_wasm_gpu_counts(uint64_t out[5]);       /* XNUWasmGPU.cpp */
extern void xnu_wasm_surface_counts(uint64_t out[3]);   /* XNUWasmIOSurface.cpp */
extern void xnu_wasm_pmap_counts(uint64_t out[6]);      /* wasm_pmap.c */
extern uint32_t xnu_wasm_fibers, xnu_wasm_fibers_peak;  /* wasm_cswitch.c */
extern const uint32_t xnu_wasm_fiber_bytes;

static int
wasm_wired_sysctl SYSCTL_HANDLER_ARGS
{
#pragma unused(oidp, arg1, arg2)
	uint64_t g[5], s[3], m[6];
	char b[768];
	xnu_wasm_gpu_counts(g);
	xnu_wasm_surface_counts(s);
	xnu_wasm_pmap_counts(m);
	int n = snprintf(b, sizeof(b),
	    "arenas=%llu arenas_kib=%llu arenas_peak_kib=%llu segments=%llu segments_kib=%llu surfaces=%llu surfaces_kib=%llu surfaces_peak_kib=%llu "
	    "fibers=%u fibers_peak=%u fibers_kib=%llu pagetables_kib=%llu pagetables_free_kib=%llu pv=%llu "
	    "kernel_map_kib=%llu domap_kib=%llu domap_peak_kib=%llu",
	    g[0], g[1] >> 10, g[2] >> 10, g[3], g[4] >> 10, s[0], s[1] >> 10, s[2] >> 10,
	    xnu_wasm_fibers, xnu_wasm_fibers_peak, (uint64_t)xnu_wasm_fibers * xnu_wasm_fiber_bytes >> 10,
	    m[0] * PAGE_SIZE >> 10, m[1] * 4, m[2], m[3] * PAGE_SIZE >> 10, m[4] * PAGE_SIZE >> 10, m[5] * PAGE_SIZE >> 10);
	return SYSCTL_OUT(req, b, MIN((size_t)n + 1, sizeof(b)));
}
SYSCTL_PROC(_kern, OID_AUTO, wasm_wired, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED, NULL, 0, wasm_wired_sysctl, "A", "");
