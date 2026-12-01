// One 24 MHz counter for every CPU. performance.now() counts from each Worker's own start, so the base is
// performance.timeOrigin + now(); the sources may differ by the timer's granularity, and XNU panics on time that
// goes backwards between CPUs ("Non-monotonic time"), so a shared word keeps the largest value seen.
// shared: BigInt64Array(1) on a SharedArrayBuffer; base: CPU 0's clockBase(), sent to the others.
export const clockBase = () => performance.timeOrigin + performance.now();
export function makeClock({ shared, base, skew = () => 0n }) {
  return () => {
    const now = BigInt(Math.floor((performance.timeOrigin + performance.now() - base) * 24000)) + skew();
    for (;;) {
      const last = Atomics.load(shared, 0);
      if (now <= last) return last;
      if (Atomics.compareExchange(shared, 0, last, now) === last) return now;
    }
  };
}
