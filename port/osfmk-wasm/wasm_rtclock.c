/*
 * xnu-wasm machine layer: the real-time clock.
 *
 * Timebase: 24 MHz, like Apple Silicon (Apple's user space assumes it), read
 * from the host (xnu_host.abstime). Arithmetic follows osfmk/arm/rtclock.c.
 */
#include <kern/clock.h>
#include <mach/mach_time.h>
#include <machine/machine_routines.h>

#define WASM_TIMEBASE_HZ        24000000ULL
#define rtclock_sec_divisor     WASM_TIMEBASE_HZ
#define rtclock_usec_divisor    (WASM_TIMEBASE_HZ / USEC_PER_SEC)

__attribute__((import_module("xnu_host"), import_name("abstime")))
extern uint64_t xnu_host_abstime(void);

uint64_t
mach_absolute_time(void)
{
	return xnu_host_abstime();
}

uint64_t
mach_approximate_time(void)
{
	return xnu_host_abstime();
}

/* ml_get_timebase() is arm64/machine_routines.c's: CNTVCT_EL0 from the host
 * sysreg model, the same 24 MHz counter as xnu_host.abstime */

void
clock_timebase_info(mach_timebase_info_t info)
{
	/* 1e9 / 24e6 = 125 / 3 */
	info->numer = 125;
	info->denom = 3;
}

void
absolutetime_to_microtime(uint64_t abstime, clock_sec_t *secs, clock_usec_t *microsecs)
{
	uint64_t t64;

	*secs = t64 = abstime / rtclock_sec_divisor;
	abstime -= (t64 * rtclock_sec_divisor);
	*microsecs = (uint32_t)(abstime / rtclock_usec_divisor);
}

void
absolutetime_to_nanoseconds(uint64_t abstime, uint64_t *result)
{
	uint64_t t64;

	*result = (t64 = abstime / rtclock_sec_divisor) * NSEC_PER_SEC;
	abstime -= (t64 * rtclock_sec_divisor);
	*result += (abstime * NSEC_PER_SEC) / rtclock_sec_divisor;
}

void
nanoseconds_to_absolutetime(uint64_t nanosecs, uint64_t *result)
{
	uint64_t t64;

	*result = (t64 = nanosecs / NSEC_PER_SEC) * rtclock_sec_divisor;
	nanosecs -= (t64 * NSEC_PER_SEC);
	*result += (nanosecs * rtclock_sec_divisor) / NSEC_PER_SEC;
}

void
nanotime_to_absolutetime(clock_sec_t secs, clock_nsec_t nanosecs, uint64_t *result)
{
	*result = ((uint64_t)secs * rtclock_sec_divisor) +
	    ((uint64_t)nanosecs * rtclock_sec_divisor) / NSEC_PER_SEC;
}

void
clock_interval_to_absolutetime_interval(uint32_t interval, uint32_t scale_factor, uint64_t *result)
{
	nanoseconds_to_absolutetime((uint64_t)interval * scale_factor, result);
}

void
clock_get_system_microtime(clock_sec_t *secs, clock_usec_t *microsecs)
{
	absolutetime_to_microtime(mach_absolute_time(), secs, microsecs);
}

void
clock_get_system_nanotime(clock_sec_t *secs, clock_nsec_t *nanosecs)
{
	uint64_t abstime = mach_absolute_time();
	uint64_t t64;

	*secs = (t64 = abstime / rtclock_sec_divisor);
	abstime -= (t64 * rtclock_sec_divisor);
	*nanosecs = (clock_nsec_t)((abstime * NSEC_PER_SEC) / rtclock_sec_divisor);
}

void
machine_delay_until(uint64_t interval __unused, uint64_t deadline)
{
	while (mach_absolute_time() < deadline) {
		__builtin_arm_wfe();
	}
}
