/*
 * Kernel PRNG. On Apple builds the corecrypto kext (not open source) registers
 * its Fortuna-style kprng with register_and_init_prng(). The port registers
 * this one instead: every request goes to the host's entropy source
 * (xnu_host.random_bytes: crypto.getRandomValues() in the browser, a seeded
 * PRNG under tools/xnu-node for reproducible boots).
 */
#include <kern/cpu_number.h>
#include <prng/random.h>
#include <corecrypto/cckprng.h>

__attribute__((import_module("xnu_host"), import_name("random_bytes")))
extern void xnu_host_random_bytes(void *buf, unsigned long len);

static void
wasm_prng_init(struct cckprng_ctx *ctx __unused, size_t seed_nbytes __unused, const void *seed __unused,
    size_t nonce_nbytes __unused, const void *nonce __unused, cckprng_getentropy getentropy __unused,
    void *getentropy_arg __unused)
{
}

static void
wasm_prng_init_with_getentropy(struct cckprng_ctx *ctx __unused, unsigned max_ngens __unused,
    size_t seed_nbytes __unused, const void *seed __unused, size_t nonce_nbytes __unused,
    const void *nonce __unused, cckprng_getentropy getentropy __unused, void *getentropy_arg __unused)
{
}

static void
wasm_prng_initgen(struct cckprng_ctx *ctx __unused, unsigned gen_idx __unused)
{
}

static void
wasm_prng_reseed(struct cckprng_ctx *ctx __unused, size_t nbytes __unused, const void *seed __unused)
{
}

static void
wasm_prng_refresh(struct cckprng_ctx *ctx __unused)
{
}

static void
wasm_prng_generate(struct cckprng_ctx *ctx __unused, unsigned gen_idx __unused, size_t nbytes, void *out)
{
	xnu_host_random_bytes(out, nbytes);
}

static const struct cckprng_funcs wasm_prng_funcs = {
	.init = wasm_prng_init,
	.initgen = wasm_prng_initgen,
	.reseed = wasm_prng_reseed,
	.refresh = wasm_prng_refresh,
	.generate = wasm_prng_generate,
	.init_with_getentropy = wasm_prng_init_with_getentropy,
};

static uint64_t wasm_prng_ctx[16];      /* never looked at */

/* wasm_init.c, before machine_startup(): what corecrypto's start does */
void
xnu_wasm_prng_register(void)
{
	register_and_init_prng((struct cckprng_ctx *)(void *)wasm_prng_ctx, &wasm_prng_funcs);
}
