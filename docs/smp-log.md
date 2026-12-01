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

## Next steps (exact)
1. Fence before page-table entries become valid (wasm_pmap.c user_write_ptes, pv_retarget; a function in port/smp/xnu_smp.c, since the port has no atomics).
2. Rebuild with tools/smp/build.sh OUT, KWEMU_O=0022's object (work/kwemu-smp/kwemu-jit-0022-atomics-mib16.o copied to a name ending in -jit.o); smp-cli.img must be made again
   (cp -c work/macos-cli.img, boot bi-d19 with the injecting input, see the 09:41 entry: smprace in /usr/local/bin).
3. The perl test (tools/smp/t.sh, in-pl2.txt) with A again after the fence: if A becomes good, the kernel was at fault; else B and C.
4. The 4-CPU desktop again (tools/smp/desk.sh, q2.sh "4"), with no kernel preemption and the fence: do the lazily-named-class crashes stay? If so: checksum shared-cache data pages
   (read in the guest through mmap against the file) when one appears.
5. Series B (order 4 1 2 0), then macos cases, smprace and fuzz on the final kwemu; bi-d19's own list; 1-CPU slowdown split (0022 at 16 and 32 MiB, with and without atomics); Chrome.
