# Quick bench: a 1-minute proxy for guest speed

`tools/bench/quick.sh` boots the 4-CPU SMP kernel in Node and runs a fixed workload of the image's own macOS binaries on all
4 CPUs. One run takes **about 65 s** (1.3 s boot, 64 s workload). It is a proxy: judge changes with it, keep the 20-minute
Chrome boot (Dock, TextEdit launch) for finalists.

## Use

```bash
# A/B of two builds: one discarded warm-up, then A B, B A, A B (n = 3 each): about 8 minutes
tools/bench/quick.sh --ab BUILD_A/shared BUILD_B/shared -n 3 > ab.json 2> ab.err
# one run, one JSON line (about 65 s)
tools/bench/quick.sh --kernel BUILD/shared --label mine
```

- `DIR` is a kernel's `shared/` directory: it holds `xnu.wasm xnu-cpu.wasm kwemu.wasm kwemu-cpu.wasm` (a build's `shared/`, e.g.
  `work/site-smp/shared`; `DIR/shared` is found too). Change a kernel, kwemu or both: the two dirs may differ in either.
- `quick.sh` takes the machine lock itself (main checkout's `tools/bench/lock.sh run quick-bench`, which also waits for
  `quiet.sh`), so do not wrap it. `QUICK_SECS` (default 2400) is the lock's timeout for the call; `QUICK_NOLOCK=1` if you hold the lock.
- Other options: `--cpus N` (default 4), `--cpus-a N --cpus-b N` (an A/B of CPU counts on one build), `--no-warmup`, `--img FILE`
  (default `work/macos-cli.img`, opened read-only), `--timeout S` per run (default 300; a 1 CPU run needs ~170, give 900),
  `--workload FILE`. `QUICK_LOG=PREFIX` saves each run's console.
- Output: one JSON line per run (`{"run": ...}`), then one `{"ab": {A, B, B_over_A}}` line. Each arm has `median`, `spread_pct`
  (max - min over median, in %) and the `runs` for `workload_host_s` (sum of the phase times on the host clock), `workload_guest_s` (the
  guest's own `time`), `host_cpu_user_s` (the Node process's CPU, all Workers), `boot_s`, and each phase's `host_s` / `guest_s`.
  `B_over_A` is the ratio of medians; above 1 means B is slower. Progress lines go to stderr.
- kwemu counters (`kwemu`: instructions, interpreted share, blocks decoded, page walks, hand-backs) and the `[smp]` lock counters appear when
  the build has `-Dkwemu-stats=true` (for example `work/profile/site-stats/shared`, from `work/profile/build-stats.sh`). A normal build prints
  "no stats" and the field is absent.

## What it runs

Single-user boot (`-s`, `XNU_CPUS=4`, 1 GiB, read-only `macos-cli.img`; the first `QB:READY` is 1.3 s after process start, so no snapshot
is needed: a snapshot is only valid for one kernel + kwemu + host/, and it would save 1 s). The workload is `tools/bench/quick-workload.sh`,
sent line by line to the shell with `run.mjs --input`. Each phase runs 4 background workers and `wait`s; times come from bash's `time`
(guest) and from when the `QB:BEGIN` / `QB:END` lines reach the host (host). They agree to 0.1 %, because the guest clock follows real time.

| phase | what the 4 workers do | stresses | s (4 CPUs) |
|---|---|---|---|
| launch | 26 x (plutil, sw_vers, defaults read, id, uname, expr) | fork/exec, dyld, many short processes | 18 |
| memcpy | perl 2000 x copy+edit of a 2 MiB string, `seq 600000 \| sort -n`, `dd 1500 MiB \| cat` | libc memcpy/memmove, copyin/copyout | 8.5 |
| syscalls | 14 x (find Frameworks, `ls -laR /usr/lib`, `ps ax`, `find ... -exec ls`) | stat/open/getdirentries/sysctl: the kernel lock | 18 |
| compute | awk 2.1 M loop, `seq \| bzip2`, perl 2.1 M loop | long-running user code: the JIT | 20 |

Not used: `launchctl` (in single-user it makes launchd assert and the kernel panics), the C probes in `tests/darwin/probes` (the image is
read-only and Apple's tools are not on the host; a probe would have to be built and put on the disk), multi-user (about 3 minutes to a
shell, and daemons add noise). The workload sizes are `seq`/loop counts in the file; keep them if you compare numbers across days.

## Measured (2026-12-04, Mac under the timing lock, host load 2-3 from other jobs, kernel `work/site-smp`)

Noise, the same build in both arms, n = 3 each, warm-up first, order AB BA AB (`workload_host_s`):

| | A | B | B/A |
|---|---|---|---|
| median | 64.00 s | 64.15 s | 1.002 |
| spread (max-min)/median | 2.8 % | 2.2 % | |
| runs | 64.48 64.00 62.69 | 64.45 64.15 63.03 | |

Per phase the medians agree to 2 % (launch 18.14 / 18.23, memcpy 8.57 / 8.41, syscalls 17.68 / 17.91, compute 19.60 / 19.44);
the single-phase spreads are larger (launch 0.8-1.2 %, syscalls 1.4-2.1 %, memcpy 3.6-4.3 %, compute 4-8.7 %), so trust the total
and the launch/syscalls phases first. An earlier pair without warm-up and with the order always A then B: spread 3.6 / 3.8 %, B 1.3 %
slower on every pair: the first run is faster than later ones by 3 %, and a drift of ~1 % favours the first of a pair. The warm-up and the
alternating order were added for that. Runs so far: 62.7-66.1 s. `host_cpu_user_s` is noisier (3-6 % spread): use it as a second opinion only.

Known difference, 1 CPU vs 4 CPUs of the same kernel (A = 4, B = 1; n = 3; `--cpus-b 1 --timeout 900`):

| | 4 CPUs | 1 CPU | 1 CPU / 4 CPUs |
|---|---|---|---|
| workload | 64.45 s (spread 0.9 %) | 159.97 s (spread 2.0 %) | **2.48** |
| launch | 18.2 | 30.1 | 1.66 |
| memcpy | 8.5 | 21.4 | 2.51 |
| syscalls | 17.8 | 35.1 | 1.98 |
| compute | 20.0 | 71.6 | 3.58 |

The direction and order of magnitude are right: compute (4 independent CPU-bound workers) is close to the 4x a perfect scaling would
give; launch and syscalls scale much worse, as they should, since they meet the kernel lock (`xnu_smp_lock`) and the single-threaded
parts (fork, the disk, the console). So the proxy sees SMP gains, and sees them most in the lock-bound phases.
Not done: a kwemu build with a smaller block table (needs a kwemu rebuild and relink; the recipe is `work/profile/build-stats.sh`).

## Smallest effect to trust

With n = 3 and a 2-3 % spread, a change of about 3 % in the total is the least to believe; the smallest change that moved a phase beyond its
own spread was well above that (1 CPU: 66 %-258 %). For a JIT or memcpy idea expected to give 1-2 %, use n = 5 or look at the phase it targets
(compute for the JIT, memcpy for native memcpy, syscalls and launch for lock work) and the `kwemu` counters on a stats build.
Run only through the lock; nothing else may use the machine meanwhile, or the numbers are noise.
