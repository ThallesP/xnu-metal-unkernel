/*
 * xnu-wasm machine layer: context switching (osfmk/arm64/cswitch.s's part).
 *
 * wasm cannot switch stacks itself, so every kernel thread runs as a
 * "fiber" managed by the host:
 *
 *  - Switch_context(old, NULL, new) suspends the current wasm stack into
 *    old's fiber (Asyncify unwind; JSPI where the engine has it) and resumes
 *    new: either rewinding the stack new left in an earlier Switch_context,
 *    or starting new fresh.
 *  - A fresh start enters xnu_wasm_fiber_entry() on the thread's own kernel
 *    stack (the C shadow stack lives in XNU's kernel stack) and calls what
 *    the thread would resume with on arm64: thread_continue(old) after a
 *    switch, or a continuation (Call_continuation, machine_load_context).
 *  - A switch or call with a continuation abandons the current stack: the
 *    host throws through it (xnu_host.fiber_restart) instead of saving it.
 *
 * The host loop is tools/xnu-node/run.mjs (fiberLoop); docs/machine-layer.md
 * "Threads".
 */
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <kern/processor.h>
#include <kern/misc_protos.h>
#include <kern/kalloc.h>
#include <machine/machine_routines.h>
#include <arm/cpu_data_internal.h>
#include <arm/thread.h>
#if XNU_WASM_SMP
#include "../smp/xnu_smp.h"
#endif

extern void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern void machine_set_current_thread(thread_t thread);

/* Asyncify's data header: [cur, end) of the save area, which follows it. */
struct wasm_fiber {
	uint64_t        as_cur;         /* asyncify: next free byte in the save area */
	uint64_t        as_end;         /* asyncify: end of the save area */
	uint64_t        sp;             /* __stack_pointer to resume / start with */
	uint32_t        state;          /* FIBER_* */
	uint32_t        mode;           /* what a fresh start runs */
	thread_t        thread;
	thread_t        prev;           /* thread that switched to this one */
	thread_continue_t cont;
	void           *param;
	wait_result_t   wresult;
	boolean_t       enable_interrupts;
	/* save area follows */
};

#define FIBER_FRESH       0     /* no saved wasm stack: start at `mode` */
#define FIBER_SUSPENDED   1     /* stack saved by Switch_context, rewind it */
#define FIBER_RUNNING     2

#define MODE_THREAD_CONTINUE   0
#define MODE_CONTINUATION      1
#define MODE_USER              2       /* return to user mode (wasm_user.c) */

/*
 * A fiber is one 64 KiB allocation, header included: 4 pages, which a 64 KiB
 * guard-object slot holds exactly (a slot is a power of two: one byte more
 * takes a 128 KiB slot, twice the kernel VA per thread; vm_map_store.c). It is
 * wired. The deepest stack a switch saved in a desktop boot was 18,084 bytes
 * (96,748 saves; Asyncify traps when the area is too small).
 */
#define FIBER_BYTES      (64 * 1024)
uint32_t xnu_wasm_fibers, xnu_wasm_fibers_peak;         /* kern.wasm_wired */
const uint32_t xnu_wasm_fiber_bytes = FIBER_BYTES;
#define FIBER_SAVE_AREA  (FIBER_BYTES - sizeof(struct wasm_fiber))

__attribute__((import_module("xnu_host"), import_name("fiber_switch")))
extern void xnu_host_fiber_switch(struct wasm_fiber *from, struct wasm_fiber *to);
__attribute__((import_module("xnu_host"), import_name("fiber_restart")))
extern void xnu_host_fiber_restart(struct wasm_fiber *to) __dead2;
__attribute__((import_module("xnu_host"), import_name("fn_sig")))
extern int xnu_host_fn_sig(uintptr_t fn);

/*
 * XNU casts functions of other shapes to thread_continue_t
 * ((thread_continue_t)kernel_bootstrap_thread is void (void), thread_call
 * groups pass one pointer, ...). arm64 does not mind; a wasm call_indirect
 * with the wrong type traps. Every continuation starts here, so ask the host
 * for the real signature (tools/xnu-node/wasmsig.mjs SIG_CODES) and call it
 * with the arguments it takes.
 */
static void
xnu_wasm_call_cont(thread_continue_t cont, void *param, wait_result_t wresult)
{
	switch (xnu_host_fn_sig((uintptr_t)cont)) {
	case 1: ((void (*)(void))(void *)cont)(); break;
	case 2: ((void (*)(void *))(void *)cont)(param); break;
	case 3: case 99: cont(param, wresult); break;   /* 99: an --fpcast-emu thunk */
	case 4: ((int (*)(void))(void *)cont)(); break;
	case 5: ((int (*)(void *))(void *)cont)(param); break;
	case 6: ((int (*)(void *, wait_result_t))(void *)cont)(param, wresult); break;
	case 7: ((void (*)(int))(void *)cont)((int)wresult); break;
	case 8: ((void (*)(void *, void *))(void *)cont)(param, (void *)(uintptr_t)wresult); break;
	default:
		panic("xnu-wasm: continuation %p has a signature the port does not know", cont);
	}
}

/* ---- thread <-> fiber ------------------------------------------------------ */

/* open-addressed map: the thread structure has no spare field for it */
#define FIBER_MAP_SIZE 8192
static struct {
	thread_t thread;
	struct wasm_fiber *fiber;
} fiber_map[FIBER_MAP_SIZE];

static unsigned
fiber_hash(thread_t t)
{
	return (unsigned)(((uintptr_t)t >> 4) * 2654435761u) & (FIBER_MAP_SIZE - 1);
}

static struct wasm_fiber *
fiber_of(thread_t t)
{
	for (unsigned i = fiber_hash(t), n = 0; n < FIBER_MAP_SIZE; i = (i + 1) & (FIBER_MAP_SIZE - 1), n++) {
		if (fiber_map[i].thread == t) {
			return fiber_map[i].fiber;
		}
		if (fiber_map[i].thread == NULL) {
			break;
		}
	}
	panic("xnu-wasm: thread %p has no fiber", t);
}

/*
 * The same for other callbacks registered through casts: IOKit interrupt
 * handlers (target, refCon, nub, source; AppleARMSMP's IPI handler is a
 * void (void)) and thread calls (param0, param1).
 */
void
xnu_wasm_call_handler4(void *fn, void *a, void *b, void *c, int d)
{
	switch (xnu_host_fn_sig((uintptr_t)fn)) {
	case 1: ((void (*)(void))fn)(); break;
	case 2: ((void (*)(void *))fn)(a); break;
	case 8: ((void (*)(void *, void *))fn)(a, b); break;
	case 5: ((int (*)(void *))fn)(a); break;
	case 4: ((int (*)(void))fn)(); break;
	case 9: case 99: ((void (*)(void *, void *, void *, int))fn)(a, b, c, d); break;
	case 10: ((int (*)(void *, void *, void *, int))fn)(a, b, c, d); break;
	case 11: ((int (*)(void *, void *))fn)(a, b); break;
	case 12: ((void (*)(void *, void *, void *))fn)(a, b, c); break;
	default:
		panic("xnu-wasm: handler %p has a signature the port does not know", fn);
	}
}

#if XNU_WASM_SMP
/*
 * A snapshot of several CPUs (host/smp/smp.mjs): every CPU stops at a point where its whole state is in linear memory. A CPU gets
 * there by suspending its current thread into its own fiber and "switching" to it: the host's fiber loop of this CPU sees the
 * switch, parks (it drops the kernel lock meanwhile, and saves what the host holds for this CPU), and goes on with the same
 * fiber when the snapshot is taken. Called with the kernel lock held, at the top of the user-mode loop (wasm_user.c) and of an
 * idle wait (Idle_context); a CPU at any other point reaches a real switch soon.
 */
void
xnu_wasm_snap_park(void)
{
	struct wasm_fiber *f = fiber_of(current_thread());

	f->state = FIBER_SUSPENDED;
	f->as_cur = (uint64_t)(uintptr_t)(f + 1);
	f->as_end = f->as_cur + FIBER_SAVE_AREA;
	xnu_host_fiber_switch(f, f);
	f->state = FIBER_RUNNING;
}
#endif

/*
 * machine_idle(): arm64 saves the idle thread's registers, runs cpu_idle()
 * on the interrupt stack and comes back through Idle_load_context(). Here
 * cpu_idle() runs on the idle thread's stack and returns (osfmk/arm64/cpu.c).
 */
thread_t
Idle_context(void)
{
	extern void cpu_idle(void);
#if XNU_WASM_SMP
	if (__improbable(xnu_smp_area.snap_req != 0)) {
		xnu_wasm_snap_park();
	}
#endif
	cpu_idle();
	return current_thread();
}

/* one pointer argument; the result if the function has one, else 0 */
int
xnu_wasm_call1_int(void *fn, void *a)
{
	switch (xnu_host_fn_sig((uintptr_t)fn)) {
	case 2: ((void (*)(void *))fn)(a); return 0;
	case 5: case 99: return ((int (*)(void *))fn)(a);
	default:
		panic("xnu-wasm: function %p has a signature the port does not know", fn);
	}
}

/* thread.c: thread_create_internal(); false: no kernel VA (or memory) left for it */
bool
xnu_wasm_fiber_create(thread_t t)
{
	/* > KHEAP_MAX_SIZE, so this is a kmem allocation (Z_NOFAIL is refused there) */
	struct wasm_fiber *f = kalloc_data(FIBER_BYTES, Z_WAITOK | Z_ZERO);
	if (f == NULL) {
		return false;
	}
	f->thread = t;
	f->state = FIBER_FRESH;
	if (++xnu_wasm_fibers > xnu_wasm_fibers_peak) {
		xnu_wasm_fibers_peak = xnu_wasm_fibers;
	}
	for (unsigned i = fiber_hash(t);; i = (i + 1) & (FIBER_MAP_SIZE - 1)) {
		if (fiber_map[i].thread == NULL || fiber_map[i].thread == (thread_t)-1) {
			fiber_map[i].thread = t;
			fiber_map[i].fiber = f;
			return true;
		}
	}
}

/* pcb.c: machine_thread_destroy() */
void
xnu_wasm_fiber_destroy(thread_t t)
{
	for (unsigned i = fiber_hash(t), n = 0; n < FIBER_MAP_SIZE; i = (i + 1) & (FIBER_MAP_SIZE - 1), n++) {
		if (fiber_map[i].thread == t) {
			kfree_data(fiber_map[i].fiber, FIBER_BYTES);
			xnu_wasm_fibers--;
			fiber_map[i].thread = (thread_t)-1;     /* tombstone */
			fiber_map[i].fiber = NULL;
			return;
		}
		if (fiber_map[i].thread == NULL) {
			return;
		}
	}
}

/* the C shadow stack of a fresh start: the top of the thread's kernel stack */
static uint64_t
fiber_stack_top(thread_t t)
{
	if (t->machine.kstackptr == NULL) {
		panic("xnu-wasm: thread %p has no kernel stack", t);
	}
	return ((uint64_t)(uintptr_t)t->machine.kstackptr) & ~15ULL;
}

static void
fiber_prepare_fresh(struct wasm_fiber *f, uint32_t mode)
{
	f->state = FIBER_FRESH;
	f->mode = mode;
	f->sp = fiber_stack_top(f->thread);
}

/* ---- host entry ------------------------------------------------------------ */

__attribute__((used, visibility("default"), noinline))
void
xnu_wasm_fiber_entry(struct wasm_fiber *f)
{
	f->state = FIBER_RUNNING;
	switch (f->mode) {
	case MODE_THREAD_CONTINUE:
		thread_continue(f->prev);
	case MODE_USER: {
		extern void xnu_wasm_user_loop(void) __dead2;
		xnu_wasm_user_loop();
	}
	case MODE_CONTINUATION:
		if (f->enable_interrupts) {
			ml_set_interrupts_enabled(TRUE);
		}
		xnu_wasm_call_cont(f->cont, f->param, f->wresult);
		/* as arm64's Call_continuation: a thread whose function returns ends */
		thread_terminate(current_thread());
		panic("xnu-wasm: thread %p survived thread_terminate", f->thread);
	default:
		panic("xnu-wasm: fiber %p: bad mode %u", f, f->mode);
	}
}

/* fiber the host hands control to when nothing else runs (see run.mjs) */
__attribute__((used, visibility("default")))
uint64_t
xnu_wasm_fiber_of(thread_t t)
{
	return (uint64_t)(uintptr_t)fiber_of(t);
}

/* ---- cswitch.s ---------------------------------------------------------------- */

thread_t
Switch_context(thread_t old, thread_continue_t continuation, thread_t new)
{
	struct wasm_fiber *of = fiber_of(old);
	struct wasm_fiber *nf = fiber_of(new);

	nf->prev = old;
	if (nf->state != FIBER_SUSPENDED) {
		fiber_prepare_fresh(nf, MODE_THREAD_CONTINUE);
	}
	machine_set_current_thread(new);

	if (continuation != NULL) {
		/* old resumes at its continuation: its stack is not kept */
		of->state = FIBER_FRESH;
		xnu_host_fiber_restart(nf);
	}

	of->state = FIBER_SUSPENDED;
	of->as_cur = (uint64_t)(uintptr_t)(of + 1);          /* asyncify save area */
	of->as_end = of->as_cur + FIBER_SAVE_AREA;
	xnu_host_fiber_switch(of, nf);
	/* back on old: whoever switched to us set prev and the current thread */
	of->state = FIBER_RUNNING;
	return of->prev;
}

void
Call_continuation(thread_continue_t continuation, void *parameter, wait_result_t wresult,
    boolean_t enable_interrupts)
{
	thread_t self = current_thread();
	struct wasm_fiber *f = fiber_of(self);

	f->cont = continuation;
	f->param = parameter;
	f->wresult = wresult;
	f->enable_interrupts = enable_interrupts;
	fiber_prepare_fresh(f, MODE_CONTINUATION);
	xnu_host_fiber_restart(f);
}

/* the first thread: arm64 loads its state and "returns" into thread_continue(NULL) */
void
machine_load_context(thread_t thread)
{
	struct wasm_fiber *f = fiber_of(thread);

	machine_set_current_thread(thread);
	f->prev = NULL;
	fiber_prepare_fresh(f, MODE_THREAD_CONTINUE);
	xnu_wasm_log("xnu-wasm: load_context(%p): first thread, leaving the boot stack\n", thread);
	xnu_host_fiber_restart(f);
}

thread_t
Shutdown_context(void (*doshutdown)(processor_t), processor_t processor)
{
	/* arm64 switches to the interrupt stack first; one stack is as good as another here */
	doshutdown(processor);
	return current_thread();
}

/*
 * thread_exception_return(), thread_bootstrap_return(): arm64 resets SP to
 * the top of the kernel stack and erets to EL0. Here: start this thread's
 * fiber over on a fresh stack, in the user-mode loop.
 */
__dead2 void
xnu_wasm_fiber_user_restart(void)
{
	struct wasm_fiber *f = fiber_of(current_thread());
	fiber_prepare_fresh(f, MODE_USER);
	xnu_host_fiber_restart(f);
}
