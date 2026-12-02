# Several CPUs: what each run showed (branch smp)

Machine: M5 (10 cores), Node 24.22. Build: scratch build.sh = boot-iter.sh with XNU_SMP=1 XNU_SHARED_MIB=8192 XNU_ATOMICS_FILES XNU_EXTRA_REBUILD=port/smp-rebuild.txt
XNU_EXTRA_CFLAGS="-DXNU_WASM_SMP=1 -DKW_CPU_MIB=16", XNU_SRC=work/xnu-smp (6023558 + patches/xnu-smp/0001), kwemu with -Dkwemu-atomics -Dkwemu-mib=16.
Run: XNU_CPUS=N node tools/xnu-node/run.mjs BUILD/shared/xnu.wasm (XNU_SMP_FUZZ=seed, XNU_SMP_FAULT=1..3).

2026-12-01
- 09:35 first boot on 1 CPU; 09:38 on 2 CPUs (wfe_timeout_init needs an event stream we do not have: dropped); 09:50 on 4. No kernel bug found by these.
- Found and fixed: a dead CPU left the others blocked (XNU_SMP_STOP); with a network or GPU the host called the kernel while Asyncify was rewinding (the fiber is
  entered after the event loop's turn); arm64_div.mjs did not know atomics; the kwemu object's name must end in -jit.o (else boot-iter lowers its table).
- Waiters blocked too early: spinning about 10 us first took smprace's sb from 2.8 to 0.14 s on 2 CPUs.
- Full TLB flushes on entry: ranges in a ring (16): 12 full of about 1000 answers.
- smprace (9 cases) on 1/2/4 CPUs, fuzz seeds 0-4: all ok (kwemu 0022 and 0023). macos shell-basics, tools, net-basics, net-download, net-apps on 2 CPUs: pass (0022).
- net-multi-user: bi-d19 164 s, SMP kernel 1 CPU 172 s, 2 CPUs 172 s (all pass; the script sleeps). Crash lines: bi-d19 loginwindow 8, cfprefsd 8, cryptexd 4, amfid 1;
  SMP 1 CPU 10, 8, 5, 1; SMP 2 CPUs 10, 10, 11, 1 (0022). cryptexd's count differs: not explained (restart loops run faster with a second CPU is a guess).
- Faults put in: 1 (no shootdown) found by smprace mem and tests/smp; 2 (not waited for) and 3 (no flush on entry) only by tests/smp.
- 11:00 kwemu 0023 (c1c88617): perl's dyld aborts (fat header misread) in 4 of 5 boots of 4 CPUs; same kernel with 0022: 0 in 8. With the emulator agent. The k3 timings
  of 10:47-10:54 were with 0023: 4p at 2 and 4 CPUs had such crashes (1-5 a run) and are discarded.
- Discarded too: everything timed 10:03-10:16 (other agents' load, battery at 7 %).
- 11:10-11:14 interleaved, 5 rounds, load 1.7-2.6, kernel k3 + kwemu 0022 (k4), 0 crashes in 15 SMP boots; medians (min-max), s:
  | | one shell script of 18 short programs | 4 of them in parallel | one awk | 4 awks in parallel |
  |---|---|---|---|---|
  | bi-d19 (1 CPU) | 0.92 | 3.66 (3.62-3.69) | 1.35 | 5.58 (5.44-6.11) |
  | SMP kernel, 1 CPU | 0.99 | 3.94 (3.90-4.07) | 1.57 | 6.48 (6.27-6.75) |
  | 2 CPUs | 1.06 | 2.38 (2.36-2.40) | 1.60 | 3.19 (3.06-3.46) |
  | 4 CPUs | 1.10 | 1.78 (1.72-1.78) | 1.54 | 1.72 (1.68-4.76) |
- 11:15-11:21 desktop in Node on 2 CPUs (isa-warm18 clone, 4 GiB, GPU, kwemu 0022): Dock 99 s after start, 0 crash lines, process CPU 199 %.
- 11:24-12:16 desktop in Node, series A, ONE run per kind (a first look; kernel k6 + 0022, isa-warm18 clone, 4 GiB, GPU; host load at start 4.3, 1.5, 2.0, 4.3). Seconds from the console
  prompt to Dock and Finder; then load (1 min) 120 and 300 s after; WindowServer CPU; "visible" = in lsappinfo's visible list (not a window seen):
  | | Dock | load +120 | load +300 | WS CPU +300 | TextEdit visible | Safari visible | WS CPU end | crash lines |
  |---|---|---|---|---|---|---|---|---|
  | bi-d19 | 70 | 302 | 246 | 0:12 | 97 | 197 | 4:16 | 0 |
  | SMP 1 CPU | 83 | 311 | 271 | 0:31 | 135 | 256 | 4:26 | 0 |
  | SMP 2 CPUs | 53 | 305 | 212 | 0:18 | 28 | 44 | 1:30 | 0 |
  | SMP 4 CPUs | 151 | 334 | 199 | 0:47 | 21 | 38 | 2:14 | 58 |
  4 CPUs' crash lines: AccessibilityUIServer 30 and com.apple.dock.extra 5 (abort, "Lazily named class 0x298cde490 wasn't named by lazy name handler", always that class),
  ControlCenter 19 (abort, no reason), heard 4-5 (trap). NOT explained: the same class every time looks like a wrong page that stays (shared cache data), not a race; 0022 tears pairs.
  CPU shares ([smpstat], 20 s): 2 CPUs user 63-92 lock 1-4 idle 0 kernel 6-34; 4 CPUs user 71-86 lock 5-15 idle 0 kernel 6-22; 1 CPU user 85-94 kernel 6-15.
- Series B (12:16) was stopped in its first run: no result.
- 12:20 no kernel preemption (k7, kwemu 0023): 2 of 4 boots still bad, so kernel preemption is not the cause of 0023's failure. Kernel preemption is now OFF by default in the SMP build
  (boot-arg wasm_smp_preempt=1): XNU holds phystokv() addresses over preemption points and pages move (a suspicion for the 4-CPU desktop, not shown).
- 12:30 bisect of 0023: A (simd128 flag only, no pair change) 4 of 6 boots bad (45-47 perl crashes each). B and C not run. The flag (LLVM vectorising kwemu) is enough to fail; only with
  several CPUs. Suspects for the emulator agent: vectorised accesses to shared state, stack alignment of CPU 1.. (my kwemu stack top is page aligned), or a kernel bug that timing exposes.
- Also open, by reading: kernel stores page contents and then the page-table entry with plain stores and no barrier; another CPU's kwemu may see the entry before the data on ARM. A
  fence (atomic.fence) before entries are written in pmap_enter and pv_retarget is missing. This fits wrong data read once, not a page that stays wrong.

- 2026-12-01 21:00-22:40 (next agent; kernel k8 = 9117eec + the page-table fence, d6b3199). Perl test = tools/smp/in-pl2.txt (16 perl -MPOSIX in parallel, then 24
  mixed), 4 CPUs, macos-cli.img read-only, one boot ~8 s. Each number below is boots with dyld aborts / boots.
  - Fence first (sv_make, port/smp xnu_smp_pte_fence): 0023 variant A still bad in 6 of 8, full 0023 (c1c88617) in 4 of 6; 0022 0 of 6. The fence did not make A good.
  - A with the JIT off: 6 of 6 bad (so the interpreter); A on 1 CPU 0 of 3 (also with budget fuzz, 0 of 5); A on 2 CPUs 2 of 3.
  - V8 tiers: A with --no-liftoff 0 of 8; full 0023 with --no-liftoff 0 of 8 (JIT on and off); A Liftoff only 2 of 3 on 4 CPUs, 0 of 3 on 1 CPU;
    0022 Liftoff only 0 of 4.
  - Ruled out on the way: per-CPU caches (TLB flush and decode-cache reset at every kw_run entry: still bad), the data-less kwemu instance
    (CPUs 1.. with the full module: still bad), the file's pages (read and mmap'ed in fresh processes in parallel: always right),
    V registers across interrupts and moves between CPUs (probe: right).
  - Found: dyld builds mach_o::Architecture with LDR D, REV32.8B, STR D. A probe of vector REV16/32/64 gave the lowest byte 0 on some CPUs.
    kwemu's REV (simd_arith.rev, built with simd128) gathers lanes from a stack copy with v128.load8_splat + load8_lane; V8 13.6's Liftoff
    (Node 24.22, arm64) computes a load*_splat address as mem_start + uxtw(index): the low 32 bits only. CPUs 1..'s kwemu stacks come from
    kmem_alloc: in failing boots at 0x148da0000 / 0x1e81c8000 (above 4 GiB), in good ones at 0x5afec000 / 0x68354000. Minimal repro in
    plain wasm (load8_splat at 0x100777710: Liftoff wrong, TurboFan right; Node 26 / V8 14.6 right). All other v128, scalar, atomic and
    bulk-memory accesses tested above 4 GiB were right. 0022's JIT emits load*_splat for LD1R, so it was exposed too for guest pages above 4 GiB.
  - Fix: patches/kwemu/0023 (main 6b5016d): REV as constant shuffles, LD1R as a scalar load + splat, no load*_splat in the module, 16-byte
    CASP/STXP in one access under the lock; test/smp starts CPUs in a kernel's layout (stacks, kw_cpu and guest RAM above 4 GiB, CPU 0 first)
    with --tier liftoff; its simd_rev FAILS on c1c88617 and on 0022, passes on 0023. Object work/kwemu-smp/kwemu-jit-0023b-atomics-mib16.o.
  - Gate: 0023 (kernel k8X) 20 boots 0 aborts, 0022 20 boots 0 aborts (interleaved); 0023 Liftoff only 4 boots, JIT off and Liftoff only 3: 0.
    Limits: the perl test does not show tearing (0022 tears pairs in test/smp, never in these boots); 20 boots bound a rate, they do not prove 0.

- 22:11-22:21 desktop in Node on 4 CPUs with 0023 (k8X), correctness run, not timed (load 4.3 at start, the snapshot agent's boots ran too; GPU shader cache
  empty at start): Dock 133 s, TextEdit visible 8 s, Safari 32 s after opening; crash lines 3, all analyticsd signal 11 (same pc); none of the
  0022 run's 58 (AccessibilityUIServer / ControlCenter / dock.extra / heard). One run each way: whether 0023 removed them is likely, not shown.
- 22:22-22:26 interleaved CLI timings (timing.sh on macos-cli.img read-only, 5 rounds, under work/.timing-lock, host load 3.7-4.4 from the other
  agent's work), kernel k8X + 0023, medians in s (bi-d19 / SMP kernel 1 / 2 / 4 CPUs): one shell of 18 programs 0.924 / 1.011 / 1.104 / 1.142;
  4 of them in parallel 3.705 / 4.062 / 2.514 / 1.781; one awk 1.365 / 1.511 / 1.503 / 1.555; 4 awks 5.848 / 6.418 / 3.187 / 1.732.
  One thread alone on the SMP kernel (1 CPU) is 9 % (shell) and 11 % (awk) slower than bi-d19; the same as with 0022 at 11:10 (8-20 %), so 0023
  costs nothing visible here. Spread between rounds 1-8 %.

- 2026-12-01 22:26 - 12-02 01:04 desktop timings, kernel k8X (d6b3199) + kwemu 0023, Node 24.22, isa-warm18 clone, 4 GiB, GPU, -disable_aslr, each boot under
  work/.timing-lock (the snapshot agent ran its own boots between mine; host load at start 1.5-4.4). Seconds: Dock+Finder after the console prompt /
  TextEdit in lsappinfo's visible list after `open` / Safari the same ("visible" is not a window seen). Apps opened 5 min after the Dock.
  | CPUs | start, load (1 min) | Dock | TextEdit | Safari | crash lines |
  |---|---|---|---|---|---|
  | 1 | 22:26, 3.8 | 124 | 124 | 296 | 3 analyticsd |
  | 1 | 23:16, 3.6 | 102 | 165 | not seen (the 1000 s run ended first) | 3 analyticsd |
  | 1 | 00:31, 2.9 | 92 | 30 | 217 | 3 analyticsd |
  | 2 | 22:43, 2.8 | 75 | 25 | 46 | 3 analyticsd |
  | 2 | 23:06, 4.3 | 82 | 23 | 47 | 3 analyticsd |
  | 2 | 23:33, 3.2 | 77 | 45 | 49 | 3 analyticsd |
  | 4 | 22:53, 4.0 | 114 | 7 | 29 | 3 analyticsd |
  | 4 | 23:01, 4.4 | 108 | - | - | ended at 285 s: rpc "two callers" (below) |
  | 4 | 00:13, 2.0 | 109 | 5 | 23 | 3 analyticsd |
  | 4 | 00:44, 2.7 | - | - | - | ended at 25 s: rpc "two callers"; 1 Installer Progress signal 11 |
  | 4 | 00:53, 1.5 | 195 | 12 | 54 | 3 analyticsd |
  Medians of the complete runs (3 each): 1 CPU 102 / 124 / 296 (one Safari missing: at least 296); 2 CPUs 77 / 25 / 47; 4 CPUs 114 / 7 / 29.
  Limits: 3 runs, spread large (1 CPU TextEdit 30-165 s, 4 CPUs Dock 108-195 s); other agents' boots ran between (and maybe during their
  correctness runs) mine. Reading: with 4 CPUs apps open 3-4x faster than with 2 and 10-20x faster than with 1, and the system settles within
  5 min (load at Dock+300 s 25-43 on 4 CPUs, 180-240 on 1-2), but the Dock comes later on 4 than on 2 (114 against 77; kernel lock share
  5-15 % on 4 CPUs).
  Crashes: the 0022 4-CPU run's 58 lines (AccessibilityUIServer lazily named class, ControlCenter, dock.extra, heard) did not come back in 5 complete
  4-CPU boots on 0023 (plus 1 untimed). analyticsd signal 11 (CFDictionaryGetValue on a NULL-ish dictionary right after "IOKit lookup
  IOProviderClass=CoreAnalyticsHub (nothing matches)") happens in every boot on every kernel: bi-d19 3, SMP kernel + 0022 1 CPU 2, in 200 s boots
  (00:46-00:53): not SMP, not kwemu; series A's runs (12-01, 0 lines) were a day earlier (a daily job is a guess).
  NEW BUG, open: 2 of 6 4-CPU desktop boots ended with "rpc: two callers (a host call without the kernel lock)" (host/smp/rpc.mjs) on CPU 2:
  once from serial_keyboard_poll -> uart_getc -> wasm_serial_receive_ready (285 s), once from hfs_vnop_strategy -> buf_strategy -> spec_strategy ->
  wd_strategy (25 s). Either two CPUs ran kernel code at once or the RPC state was left non-idle. Read, not proven: Rpc.call writes ctl[1..2] and
  the arguments BEFORE its compare-exchange, so a second caller overwrites an in-flight call's arguments before it fails; serve() has no
  "being served" state. Never seen in the 1/2-CPU runs (7) nor in the 40 single-user perl boots.

- 2026-12-02 01:05-03:55 (same agent; kernel d6b3199 + 0023 unless said; host ad hoc as committed).
  RPC "two callers": tests/smp/rpc.test.mjs (Workers calling with and without a stand-in lock; serve() re-entered: the old rpc.mjs made a call
  twice and left the slot DONE, so the next caller failed exactly so). New rpc.mjs (7992fd0): claim before writing arguments, SERVING, a report
  of the call in flight, every call checked against the kernel lock's holder. After it: 15 4-CPU desktop boots (6 of ~700 s, 9 of ~330 s) and 3 on 2 CPUs (rb series, profile and
  lock boots), none ended so and no call came without the lock. Before: 2 of 6. Not shown: which of the two holes (or what else) it was;
  a single-user stress of disk and console calls on 4 CPUs never failed with the old code either (25 boots).
  Why the Dock is later on 4 CPUs than on 2 (measured, not fixed):
  | to ~330 s, 1 boot each | 2 CPUs | 4 CPUs |
  |---|---|---|
  | Dock (this boot) | 102 s | > 310 s (not seen); other boots 108-226 |
  | kernel lock held (sum) | 96 s (29 % of the time) | 163 s (49 %) |
  | waiting for it (sum of CPUs) | 35 s | 187 s |
  | gap from a release to a waiting CPU's take | 3.3 s (avg ~10 us) | 15 s (avg 9.6 us) |
  | rpc waits, all under the lock | 12.4 s (160k calls; making them 11.2 s) | 17.8 s (250k; making 14.5 s); 464 calls over 1 ms, longest 346 ms |
  V8 CPU profiles (2 ms samples, 330 s): per CPU, xnu_smp_lock self 4-5 % on 2 CPUs, 12-16 % on 4; summed kernel self (without the lock
  and idle) ~13 % of one CPU on 2, ~27 % on 4; interpreter (runOps) 22-25 % and decode 5.5-6.3 % per CPU on both (decoded and compiled code
  is per CPU: 4 CPUs decode the same code 4 times). Reading: the one kernel lock is busy half the time with 4 CPUs and every kernel entry
  queues behind it (blocking waits average 130 us on 4 CPUs, 80 us on 2); handoffs themselves are cheap. Spinning 10x longer before
  blocking (XNU_SMP_LOCK_SPINS=40000): waits 156-169 s against 183-185, Dock 134/107/181 s against 165/144/134 (3 each, interleaved,
  loads 4.8-8.8): within the noise, not adopted. The structural fix is less kernel time under one lock (finer locks, or the rpc and disk
  reads not under it), and code shared between CPUs.
  Chrome 158 (local preview, ?cpus=N, a598066): its V8 runs the load*_splat repro right. 2 CPUs: console prompt ~5.3 min after load, Dock and
  Finder running 412 s after the prompt (Node: 75-82 s), but the screen stayed on the boot logo (GPU frames stopped at 168): no window seen,
  so no app-open times. A first try had no shader translator (work/m2w not under work/smp-tree: WindowServer aborted "Metal failed to
  specialize fragment function", twice). 1 CPU, same build: userspace panic "Failed to open /Search" (opendirectoryd) at ~10 min, before the
  prompt. 4 CPUs not tried. Both are open; the display freeze is the first to look at (CPU 0 must turn its event loop for the canvas and GPU
  completions; with several CPUs it blocks in lock and idle waits).

- 2026-12-02 04:00-04:50 Chrome 158, local preview, kernel d6b3199 + 0023, 2 CPUs, isa-warm18 over HTTP ranges (writes in memory), 4 GiB, one
  boot each way (lock held; another agent's Node run at 100 % of a core the whole time):
  - Old host (GPU on CPU 0's Worker), XNU_LOOP_WATCH=1: CPU 0's event loop had 6 gaps over 1 s (longest 4.6 s) in the first 3 min, none
    after; ~70 turns a second; the guest never polled a GPU read-back (surface_cpu op 2: 0). So "CPU 0 blocked, completions never run" is
    NOT what stopped the display. Prompt ~220 s after load, Dock+Finder 260 s after the prompt; frames stopped at ~190, screen grey to 700 s.
  - New host (dc9395b: the GPU in its own Worker, every CPU calls it directly): prompt 240 s, Dock+Finder 422 s after it, 4388 frames by
    ~11 min (busy cursor animating), menu bar, disk icon and later the clock seen at ~13-14 min after load. Then presents stall for minutes
    while the guest crawls: /bin/date took 25-56 s, ps never answered in 80 s (twice), `open -a TextEdit` returned after < 256 s but no
    window was seen by 417 s. GPU stats: 193 WebGPU pipelines compiled, 663 s summed, longest 8.0 s; 40 batches waited for one (5.2 s).
  - Not measured: app-open times (no window seen), 1 and 4 CPUs in Chrome, second launches. What makes the guest this slow in Chrome
    (5x Node to the Dock) is not known; candidates: disk reads (synchronous XHR on CPU 0, via the rpc for the others), pipeline compiles.

- 2026-12-02 09:20-10:20 Chrome 158, where the slowness enters (lock held, other agent's Node at 100 % of a core, load 4-10). Same image
  (isa-warm18 over HTTP ranges, pristine each boot: writes kept in memory only), 4 GiB, ?gpu=1, multiuser. One boot each:
  | page / kernel | console prompt after load | Dock+Finder after the prompt | /bin/date after Dock+180 s |
  |---|---|---|---|
  | this tree's page, bi-d19 (no SMP), 1 CPU | 229 s | 446 s | 18.5 s, then 7.5 s |
  | this tree's page, SMP kernel, 2 CPUs (earlier today, two boots) | 220-240 s | 260 s, 422 s | 25-56 s (one try) |
  | try17 site as served to the owner (bi-d17), 1 CPU | 177 s | not reached by 711 s | - |
  The owner's "Dock ~2 min" control (12-01) does not reproduce here even with its own site and kernel: so the gap is not SMP and not this
  tree's host. Differences left: that boot read a picked file whose changes persisted (OPFS overlay: the later boots were warm, the agent-log
  counts 5 of them), these read a pristine image over synchronous XHR (bi-d19 boot: 105,000 requests, 1.6 GB, 124 s of XHR in 720 s, avg 1.2 ms;
  overlay 19,000 blocks written in the first 30 s), and the host's load. Not separated. The display stalls on bi-d19 too (frames stopped at
  758, Apple logo at 950 s): not an SMP problem either.

- 2026-12-02 05:15-16:35 Chrome 158 as the owner boots: real Chrome (Playwright channel chrome, headed), work/isa-warm18.img picked with
  setInputFiles (lazy disk, OPFS overlay), 4 GiB, ?gpu=1 multiuser, timing lock held per run (one run per hold after 09:50), times from the
  pick. Harness tests/browser/chrome-desk.mjs (5ba5b75, 38de030), TextEdit window found in screenshots every 5 s by desk-window.py and checked
  by eye. Kernel d6b3199 + kwemu 0023; page and host: smp at 4cdf99b (no read cache) unless said.
  | config | Dock+Finder after the pick (s), cold overlay / warm | load |
  |---|---|---|
  | bi-d19, 1 CPU | 146 / 138.5 (a third boot: 149) | 4-7 |
  | SMP kernel, 1 CPU | 165 / 125 (app runs: 115) | 2-3 |
  | SMP kernel, 2 CPUs | 121 / 136 (app runs: 128) | 3 |
  | SMP kernel, 4 CPUs | 151 (app run) | 3 |
  So the owner's ~2 min reproduces on every kernel once the image is picked (the 446 s of 09:20 was the HTTP-range disk); cold vs warm
  overlay hardly matters. Prompt 37-84 s; /bin/date after settling 4-12 s everywhere.
  TextEdit window after `open -a` (first launch after boot / second, after a kill), one run each unless said:
  | config | first | second |
  |---|---|---|
  | bi-d19, 1 CPU | 235 s | 235 s |
  | SMP, 1 CPU | > 300 s (up by ~345); another boot: none by 480 s | 215 s |
  | SMP, 2 CPUs | 125 s | 45 s (load 10) |
  | SMP, 4 CPUs, no read cache | 100 s | 20 s (load 10) |
  | SMP, 4 CPUs, read cache warm (dev host, XNU_SMP_HOLD kernel), 4 runs | 20-35 s | 10-20 s |
  Invalid and not counted: round 1's second launches (osascript's quit left TextEdit open) and round 2's first launches on reused profiles
  (macOS reopened TextEdit at login); the harness now ends TextEdit with pkill, flags a reopened one and clears saved state at shutdown.
  The last row differs from the one above in three ways at once (main's OPFS read cache ported, a profile already warm, the HOLD build):
  not separated.
  Disk calls outside the kernel lock (a7426fb; XNU_SMP_HOST_UNLOCKED, default disk_read,disk_write; RpcSet: a slot per CPU), 4 CPUs,
  warm read cache, alternated before/after/after/before on one profile:
  | run | lock held (mean of 30 s samples; first 5 min / after) | Dock | TextEdit first / second |
  |---|---|---|---|
  | before 1 | 39 % (50 / 35) | 177 s | 35 / 20 s |
  | after 1 | 30 % (43 / 24) | 228 s | 20 / 10 s |
  | after 2 | 29 % (43 / 22) | 142 s | 30 / 10 s |
  | before 2 | 28 % (46 / 19) | 127 s | 30 / 10 s |
  No effect measured: the disk-call waits are 13-19 s per ~15 min run summed over CPUs, a small part of ~4 min of lock holding. Kept on
  (correct in 5 pairs of 4-CPU write/verify boots and these 4 runs; no panic, no two-caller error). GPU channel waits are 1-5 s per run.
  Where the held time goes is not measured yet (next: a Chrome profile of the CPU Workers during the TextEdit launch).

## Next steps (exact)
1. Profile where the kernel lock is held in Chrome on 4 CPUs (Chrome's profiler on the CPU Workers, kernel functions by self time while
   holding), during boot and during an app launch; then finer locks there, measured as lock-held share and TextEdit times in Chrome.
2. Separate the read cache, a warm profile and the HOLD build in the 4-CPU app times (one change at a time).
3. The 9-11 % one-thread cost (Chrome, 1 CPU: SMP kernel vs bi-d19). Shared compiled code: the kwemu AOT/compile-cache agent's.

## Snapshots with several CPUs: what it would take (2026-12-02, read from the code; nothing built)
Today: host/kernel.mjs capture() refuses with 'several CPUs'; web/worker.mjs answers { type: 'snapshot' } with an error and `?resume=1` with
`?cpus=N` prints "not resumed" and boots normally. What would have to be added, in order:
1. A stop-the-world point. A save is taken by CPU 0 at a fiber switch (kernel stack all in linear memory via Asyncify). With N CPUs every CPU must be
   at such a point at once: raise an IPI (a new IRQ.SNAPSHOT next to IRQ.STOP in host/smp/smp.mjs), each CPU Worker unwinds its fiber at its next
   switch or idle (idle CPUs already wait in Atomics.wait, so they only need to acknowledge), CPU 0 waits for all acknowledgements, with the
   kernel lock held by the saver so no CPU restarts. kwemu must not be mid-block on any CPU (user windows end at the IPI; kwemu's state is in linear memory).
2. Per-CPU state that is not in linear memory, to be put in the file: each CPU instance's Asyncify globals (state, data pointer), __stack_pointer values,
   each kwemu instance's JIT modules (jitModules is per Worker: capture() keeps CPU 0's only; the others' compiled modules would have to be
   gathered by message and reinstalled into the same table slots, or dropped with kw_host_reset(cpu) for each CPU and recompiled), sysregs per CPU
   (host/sysregs.mjs save()/load() is one object: needs one per CPU: timers, MPIDR-dependent registers, pending IRQ lines), the entry fiber each CPU
   was about to run (`to` is one value today: an array), the xnu_smp area (in linear memory: kept) and the RPC/lock words (reset to idle on resume).
3. The GPU is in its own Worker with several CPUs (web/gpu-worker.mjs): its save()/load() (host/gpustate.mjs) would be called by message instead of
   in-process; the memory it reads back is shared, so the drained-GPU rule (captureGpu) carries over.
4. Resume: start N-1 CPU Workers first (startOthers, waiting at waitForStart), restore memory and per-CPU state into each instance, then start every CPU at
   its saved fiber; xnu_wasm_resumed work (clock, reseed) runs on CPU 0 only. A snapshot must be refused for another CPU count: add ncpus and the
   smp build hash to the stamp (web/snapshot.mjs machineStamp).
5. Size and time: memory is the same SharedArrayBuffer (8 GiB wasm memory, runs of non-zero pages), so the save and resume costs do not grow with CPUs
   (807 MiB file, 46 s save, 7.7 s resume on 1 CPU); the stop-the-world rendezvous adds milliseconds. The page's `snapshot=1` mode forces fiber yields
   (XNU_YIELD=1), which on several CPUs only CPU 0 uses today (`!smp.cpu` in fiberLoopAsync): the other CPUs would need yield points too (an Asyncify
   unwind at every switch costs; they now run kernel code to completion between lock handoffs).
Risk: item 2's per-CPU kwemu and sysreg state is the unknown part (a missed register makes a resumed CPU behave wrongly only under load); the
single-CPU snapshot tests (tests/snapshot/boot.test.mjs: save/resume, kills, clocks, fsck) would need an N-CPU variant first. Estimate: a few days.
