/*
 * Does a thread saved by Asyncify on one instance go on in another instance, in another Worker? (fiber.test.mjs)
 * The kernel's scheme: the wasm stack is saved into linear memory by an unwind, the C (shadow) stack stays where it is,
 * and the host rewinds it (host/kernel.mjs fiber_switch, enter). Here one function recurses, keeps values in locals, on
 * the shadow stack and behind function pointers, and switches away at every level; a different Worker continues it.
 */
typedef unsigned int u32;
typedef unsigned long long u64;
#define EXPORT __attribute__((used, visibility("default")))
__attribute__((import_module("host"), import_name("fiber_switch"))) void fiber_switch(void *fiber);

struct fiber { u64 cur, end, sp, done; u64 result; u32 seed, depth; unsigned char save[32768]; };
#define FIBERS 8
EXPORT struct fiber fibers[FIBERS];
static unsigned char stacks[FIBERS][65536] __attribute__((aligned(16)));

static u32 mix(u32 x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
typedef u32 (*op)(u32, u32);
static u32 op_add(u32 a, u32 b) { return a + b; }
static u32 op_xor(u32 a, u32 b) { return a ^ (b << 3); }
static op ops[2] = { op_add, op_xor };

__attribute__((noinline)) static u32
work(struct fiber *f, u32 depth, u32 x, double d)
{
	u32 local[8];                                   /* on the shadow stack */
	u32 *volatile p = local;
	for (int i = 0; i < 8; i++) {
		p[i] = x = mix(x + (u32)i);
	}
	fiber_switch(f);
	u32 sum = 0;
	for (int i = 0; i < 8; i++) {
		sum = ops[x >> i & 1](sum, p[i]);
	}
	d = d * 1.5 + (double)(sum & 255);
	if (depth > 0) {
		sum = ops[sum & 1](sum, work(f, depth - 1, sum, d));
	}
	fiber_switch(f);
	for (int i = 0; i < 8; i++) {
		sum = ops[p[i] & 1](sum, p[i]);
	}
	return sum ^ (u32)(long long)(d * 8.0);
}

EXPORT void
fiber_init(u32 i, u32 seed, u32 depth)
{
	struct fiber *f = &fibers[i];
	f->cur = (u64)(unsigned long)f->save;
	f->end = f->cur + sizeof(f->save);
	f->sp = (u64)(unsigned long)stacks[i] + sizeof(stacks[i]);
	f->done = 0;
	f->seed = seed;
	f->depth = depth;
}

EXPORT void
fiber_entry(struct fiber *f)
{
	u32 r = 0;
	for (u32 k = 0; k < 40; k++) {
		r = mix(r ^ work(f, f->depth, f->seed + k + 1, 1.0));
	}
	f->result = r;
	f->done = 1;
}
