# Boot-time variance (work/rerun step1, step3, step4; 26 runs)

## Main cause: where launchd starts the console shell in its spawn order

The time to the console prompt is set by how many other services launchd spawns before the console shell
(org.xnu-wasm.console, RunAtLoad, perl then bash). I counted `Allowing set_exception_ports ... on [xpcproxy]`
lines (one per spawned service) before the first `xnu-wasm# ` in each output.txt.

| run | prompt | spawns before prompt |
|---|---|---|
| step4 warmup-c60 | 30.1 s | 0 |
| step4 r3-h15 | 30.6 s | 0 |
| step1 r4-c1 | 50.6 s | 0 |
| step1 r5-c4 | 62.7 s | 0 |
| step4 r7-h15 | 71.2 s | 64 |
| step4 r1-c60 | 87.2 s | 82 |
| step4 r4-rm | 102.8 s | 77 |
| step3 r5-A | 102.3 s | 71 |

- Correlation of prompt time with spawns-before-prompt is r = 0.84 over all 26 runs. With the line index of the prompt in the log it is also 0.84. With total spawns per run (about 265-310 everywhere) it is 0.26, so the work is the same and only the shell's position moves.
- The position is a continuum from 0 to about 82, saturating near 72-82. Fast runs start the shell before any service. Slow runs let about 80 services run first. The log before about 6.4 s is identical in every run ("Early boot complete" at 6.4 to 6.6 s, same boot-task times).
- Slow runs also have about 2 extra analyticsd crash reports before the prompt (analyticsd crash-loops in all runs).
- The Dock time follows: Dock vs prompt r = 0.73, Dock vs spawns-before-prompt r = 0.69. The Dock is also slowed by the load the same ordering puts on the guest, but the Dock needs about 70 to 100 s more than the prompt in every run.
- Pids shift between runs (coreaudiod is pid 155 in slow r4-rm and 160 in fast warmup-c60), so the spawn order is not the same boot to boot.
- Guest entropy comes from crypto.getRandomValues on every boot (port/osfmk-wasm/wasm_prng.c, host/kernel.mjs; XNU_SEED exists only in the node host). This is the likely source of the order change (launchd job ordering, ASLR, pointer hashing), but I could not confirm it from the logs.

## Not the cause

- **Disk counters (ds).** The counters are cumulative over the whole run, so they track run length. They do not separate fast from slow boots: in step1 the correlations with prompt are readMs 0.09, overlayBlocks 0.14 and reads 0.33. In step3 and step4 the correlations are high (0.7 to 0.99) only because the runs differ in length. jitCompiles vs prompt over all runs is -0.10. readMs stays at 52 to 59 s in both warmup-c60 (fast) and r4-rm (slow), so disk time does not explain a 70 s gap. overlayBlocks is about 2x higher in the slow runs (97971 vs 48618), which fits more guest work, not a cause.
- **Fixed timeouts.** The launchd-stamped gaps are the same in fast and slow runs: cupsd missing-executable at 16.8 vs 18.3 s, cameracaptured bootout at 45.4 vs 43.8 s. InterfaceNamer is already capped to 1 s and 5 s by web/multiuser-prep.sh. I found no constant-length (30 or 60 s) stall.
- **SMP counters.** The [smpstat] lines are alike for both: from 60 s on, idle is 0 %, lock 8 to 17 %, kernel 83 to 94 % on every CPU, in both warmup-c60 and r4-rm. "held" is 0 %. Switches per 30 s are about 20k to 41k in both. No host-side counter shows contention that separates fast from slow. The guest CPUs are saturated for the whole boot in every run.
- **Log message mix.** Per-type line counts differ only in the extra services spawned before the prompt. There is no panic, no new retry line and no "waiting for" line that appears only in slow runs.

## Could not determine

- Which services run ahead of the console shell. The log shows only "[xpcproxy]", not job names.
- Whether the order is randomized (hash order, entropy) or comes from a launch-time race. The 1-CPU and 2-CPU runs are all fast (0 or 2 spawns), but n is small.
- The guest shell that did not answer for over 2 minutes after the Dock. That run is not in the saved data.

## Fixes and experiments, ranked

1. **Make the shell start first.** Raise the job's priority and its position: set "ProcessType" to Interactive and "Nice" on org.xnu-wasm.console, and run it as an early boot task or inside the launchd boot phase (as the other boot tasks, which always run first). Test: 10 boots, count spawns-before-prompt (target 0 in all).
2. **Test the entropy hypothesis.** Add a seeded entropy option to the browser host (as XNU_SEED in the node host) and boot 5 times with one seed and 5 with another. If the spawn count is fixed per seed, entropy decides the order. Then pick a seed that gives 0.
3. **Cut the services that run ahead.** Log job names (launchd debug, or `launchctl print system` after boot) for the 80 early spawns in a slow run. Disable the heavy, useless ones (analyticsd, which crashes 3 times; coreaudiod; airportd; softwareupdated; mdmclient; apsd) in the prep script. This also cuts the Dock time, since the CPUs are saturated from 60 s.
