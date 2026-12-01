/*
 * A machine that was saved and is resumed (host/kernel.mjs restore): the host
 * calls xnu_wasm_resumed() once, at the first point where the kernel could
 * take an interrupt (xnu_host.intr_pending or wfe), with interrupts masked, as
 * an interrupt handler would run. It only queues a thread call, which does
 * what IOPMrootDomain does on the way out of a sleep:
 *
 *   clock_wakeup_calendar(): the calendar is set from the platform's clock,
 *   mach_continuous_time moves on by the same amount (mach_absolute_time goes
 *   on from where it was), and calendar and continuous timers are rearmed.
 *
 * User space's random generators follow from it: libcorecrypto's reseeds from
 * getentropy when 5 s of CLOCK_MONOTONIC, which counts sleep, have passed
 * (host/snapshot.mjs RESEED_MS); the kernel's own draws from the host and
 * keeps no state (wasm_prng.c).
 */
#include <kern/clock.h>
#include <kern/startup.h>
#include <kern/thread_call.h>

static thread_call_data_t xnu_wasm_resume_call;

static void
xnu_wasm_resume_work(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	clock_sec_t s0, s1;
	clock_usec_t u0, u1;

	clock_get_calendar_microtime(&s0, &u0);
	clock_wakeup_calendar();
	clock_get_calendar_microtime(&s1, &u1);
	printf("xnu-wasm: resumed: the calendar moved by %ld s\n", (long)(s1 - s0));
}

static void
xnu_wasm_resume_setup(void)
{
	thread_call_setup(&xnu_wasm_resume_call, xnu_wasm_resume_work, NULL);
}
STARTUP(THREAD_CALL, STARTUP_RANK_MIDDLE, xnu_wasm_resume_setup);

void
xnu_wasm_resumed(void)
{
	thread_call_enter(&xnu_wasm_resume_call);
}
