/*
 * xnu-wasm machine layer: static_if.
 * patches/xnu/0003 turns static_if() into a load of the key, so no code is
 * ever patched: there are no __static_if entries and nothing to flush.
 */
#include <kern/startup.h>
#include <kern/debug.h>
#include <machine/static_if.h>

void
ml_static_if_flush_icache(void)
{
}

void
ml_static_if_entry_patch(static_if_entry_t ent, int branch)
{
	panic("static_if entry %p patched (branch %d): wasm has no code patching", ent, branch);
}
