/* wasm_prof.c's tables, which kern.wasm_prof prints (port/bsd-wasm/wasm_prof_sysctl.c) */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define PROF_NAMES        256
#define PROF_BSD          600
#define PROF_MACH         160
#define PROF_SLOTS        65536         /* samples: a hash table; full: the rarest nearby makes room, what it held counts as lost */
#define PROF_PATHS        8192          /* paths: the same */

struct prof_name {
	char name[33];
	uint64_t runs, instructions, ticks, faults, other;
	uint32_t bsd[PROF_BSD], mach[PROF_MACH];
};
struct prof_sample {
	uint64_t pc, caller;
	uint32_t count;
	uint16_t name;          /* 0: free; else 1 + index */
};
struct prof_path {
	uint32_t count;
	uint16_t name, nr;      /* name 0: free; else 1 + index */
	char path[120];
};
extern bool xnu_wasm_prof;
extern void xnu_wasm_prof_reset(void);
extern const void *xnu_wasm_prof_table(unsigned which);
