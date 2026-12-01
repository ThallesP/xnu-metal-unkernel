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
