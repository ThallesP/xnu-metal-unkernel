# Emulator speed: a design study

Written 2026-11-30 from source, existing logs and three small synthetic benchmarks. No builds, no boots, nothing changed.
Revised the same evening: sections 8-11 (compile once, interpreter, snapshot, ranking) and the perf fork's launch numbers; some first-version figures corrected.
Goal asked: about 100x on the desktop, by systematic fixes. Paths below are in `work/unkernel` unless they start with
`host/`, `port/`, `work/perf/` or `docs/`. "upstream" is unkernel's `.agents/kwemu.md` and `.agents/a64/*.md`
(i7-10700K, Linux guests); its "Rejected designs" tables were checked first, and most obvious ideas are in them.

Each number is marked **[M]** measured here or in a named log, **[U]** measured upstream on other hardware and guests,
**[I]** inferred by me from those, **[R]** remembered about V8 and not checked.

## Answer in short

- **100x is faster than the Mac itself.** On a launch the guest is 18-25x slower than this Mac (perf fork, `work/perf/p1/tab.txt`: exec 18x,
  Cocoa launch 25x, dlopen AppKit 24x; single-user, bi-d11, 2^18 **[M]**). 100x on that would be 4x faster than native. In multi-user, 108 M user
  instructions/s **[M]**; 100x of it is 10.8 G/s, native speed (4.3 GHz, 2.5 per cycle) with a free kernel. Native parity on launches is the ceiling: 25x.
- Amdahl on the one multi-user profile: user code is 71.5 %, so free user code gives **3.5x**. One-CPU emulator work alone: expect 1.3-1.6x,
  bound about 2x; about 3-4x with a much better kernel too.
- **Compile once is possible, in a specific form.** Translating to wasm once works (hash-keyed store). The machine code does not come with
  it, but **Chrome's own code cache can keep it**: in a page test, functions that had reached TurboFan reloaded in a new browser process with
  first calls of 22-32 ms instead of 191-217 ms for 1200 functions; functions that had not been warmed got nothing (section 8).
- **Caching what the JIT compiles today is worth about 1.05x**, not more: only 12-15 % of interpreted instructions are warm-up of blocks that
  later compile. The other 85 % are blocks that never reach the threshold (section 8). So compile-once must cover *cold* code.
- **Interpreter:** tail-call threading is 1.3-2.5x *slower* than the present loop, here and upstream. No cheap faster interpreter was found (section 9).
- **What has order-of-magnitude evidence:** a first boot done once (fresh disk about 31 min to a Dock in Chrome, used disk 2:30 **[M]**, different kernels and
  load) and resuming a settled machine (Node ~1 s; not built for a desktop) (section 10).

## 1. What an instruction costs today

**Age of the numbers.** The multi-user profile (`work/perf/prof-base`, 1500 s, 2026-11-29) predates the kwemu stack fix
(eaf2fe9), the -O1 pass after Asyncify, patches 0007-0010, and ran at load 10-90. agent-log says none of those multi-user
numbers supports a speed claim. A single-user profile (`prof-proc`) and a desktop-boot fragment have the same shape
(below), but no profile of the current desktop exists. **This is the first thing missing.**

| share of host time | prof-base (multi-user) | prof-proc (single-user churn) |
|---|---|---|
| kwemu (interpreter, decode, dispatch) | 49.2 % | 47.6 % |
| JIT blocks | 22.3 % | 22.1 % |
| kernel wasm (with fpcast thunks, 0.9-1.4 %) | 24.5 % | 23.0 % |
| host JS and crossings | about 4 % | about 7 % |

(Earlier text said kernel 21 % and kwemu 49 %: my classification puts a few thunks and fiber entry points in the kernel row.
The 5 ms sampler, `--cpu-prof`.)

Inside kwemu, % of all host time, prof-base **[M]**:

| part | % | what it is |
|---|---|---|
| `runOps` | 17.5 | decoded ops of cold blocks (`src/a64/opexec.zig:666`) |
| `kw_run` | 13.4 | per-block loop: lookup, budget, `ready`, interrupt poll (`src/a64/tier.zig:272`) |
| `decode` / `validate` / `lookupSlow` | 5.4 / 3.7 / 2.1 | build a block, re-check it after a flush (`tier.zig:50,64`, `src/emu/kwemu.zig:881`) |
| `enter`, `noteHot` | 1.4, 0.4 | entering compiled code, region growth |
| `decode.exec`, pauth, generic | about 2 | ops with no fast form |
| `translate` (page walks) | 0.6 | not a bottleneck |

### How the interpreter works
- Decoded tier: 16-byte ops, dispatch is one `while (true) switch`, one `br_table` (`opexec.zig:666-704`). Registers are
  memory slots; NZCV is stored eagerly. Superblocks of up to 64 instructions inside one 4 KiB page, conditional branches are
  side exits (`tier.zig:34-120`).
- One block = one trip round `run`: lookup of a 2-way table keyed by virtual pc, two generation compares, `ready`, then ops.
  Interpreted blocks average **7.7-8.0 instructions** (single-user stats runs, `runs/t18-st-*.log`, **[M]**), so dispatch is
  paid every 8 instructions.
- 32K blocks and a 7 MiB op arena in 9 MiB of CPU state; the arena's nursery is discarded about every 18 M
  instructions (496 resets in an 86 s boot). 10.2 M block decodes in 8.9 G instructions **[M]**.
- Coherence: `kw_set_pgd` (every process switch) flushes all TLBs and retires every exec generation
  (`kwemu.zig:309,967`, `port/osfmk-wasm/wasm_user.c` `xnu_wasm_user_set_root`). Blocks are then *re-validated*, by
  comparing all raw words (`tier.zig:50`), though the shared cache is the same pages at the same addresses.
- Memory: software TLB, 1024 entries for reads and for writes, one compare on the last byte's page (`kwemu.zig:43`, about 22
  wasm ops in compiled code `jitcore.zig:1131`). TBI: tagged pointers miss and take `loadSlow` (0.4 %).
- PAC is off in effect: `KW_ISA_PAUTH_NOP`, auth instructions become pointer strips or no-ops (`ops.pauthNop`); TPIDRRO is
  inlined since patch 0008. Atomics are plain loads and stores on one CPU. None is a visible line in the profile.

### How the JIT works, and why a "block" is 9 KB
- The unit is a **region** of up to 16 blocks (`jitcore.zig:105`), not a block: `proc` compiled 585 modules holding 4580
  members, 7.8 each **[M]**. 214 MB / 24,483 = 9 KB per module = about 1.15 KB per member, about 90 bytes of wasm per guest
  instruction **[I]** (13 instructions per decoded block, range 60-150).
- Where the bytes go: a memory access is about 70 bytes (`.agents/a64/jit.md`): TLB check, hit path and its hand-back
  exit; NZCV materialisation was 31 % of module bytes upstream **[U]**; each member's checked entry is about 35 wasm ops
  (`jitcore.zig:1810`); each module loads every register any member touches and stores every one written
  (`src/a64/jit/emit.zig:363`).
- Own module per region because the code refers to block-table positions and tenured op numbers (`checkedEntry`,
  `emitMember`: block index and `b.op` are constants in the code). So identical code gives different bytes; upstream's
  "caching by content: only 4 % repeat" measured *that* encoding, not the repetition of the code. A position-independent
  encoding has to come before any cache.
- Host: `new Module` + `new Instance` + first call, synchronously (`host/kernel.mjs:268-296`), 0.35 ms per module
  (8.5 s / 24,483). V8 compiles with Liftoff at the first call; TurboFan runs on helper threads. Each extra module costs V8 about
  40 M host instructions, helpers included (agent-log, 2^15 test), about 2 ms CPU at 19 G/s **[I]**.
- Threshold: 2^18 retired instructions per block (patch 0009): about 20,000 runs of a 13-instruction block. Lowering it to
  2^15: CPU +57..+64 %, wall not better (proc 13.1-16.7 s against 11.5-13.7 **[M]** abba-base-t15).
- Compiled code is left often: **22-30 guest instructions per entry** and 9-12 per region hop (`proc`/`mix`/`cpu` stats,
  **[M]**). Exits in `proc`: side 36 %, indirect 37 %, direct 19 %, stop 7 %. After an exit, 65 % go to another compiled region,
  28 % to a not yet compiled block. Trips round `kw_run` and `enter` on behalf of compiled code are about 7 % of host time **[I]**.
- 1024 slots: not the limit at 2^17 (0 evictions); unknown at lower thresholds (section 8). Freed modules: 2829 of 3238 in one boot, 1549 for growth. A module is recompiled
  when a block of its page gets hot.

### Cost per guest instruction **[I]** from prof-proc and the stats runs (3.3 G instructions, 30 % interpreted)
Interpreted, with its dispatch, decode and lookups: about **11 ns** (48 cycles). Compiled, with entries and `kw_run` trips:
about **3.7 ns** (16 cycles). Ratio 3. `runOps` alone is 6.3 ns. Prior estimates of the ratio (6, smp-plan) put all JIT dispatch on the interpreter side.
Whole-machine: 118 host instructions and 26 cycles per guest user instruction in `proc` and `mix`, 57 and 10 in the CPU-bound loop;
host IPC is 4.4. In multi-user: 8.9 G user instructions in 82.9 s CPU (one boot at load 11, 28 % interpreted **[M]**).
Upstream on hot loops: 1.2-2 G/s compiled, 250-300 M/s decoded; 7-Zip 780 MIPS where native is 5800 and qemu-aarch64 1943 **[U]**.
So better hot code has 2.5x (QEMU class) to 7x (native) of headroom on the JIT part only.

## 2. New measurements (synthetic, load 6-7, M5; Node 22.23 = V8 12.4, and headless Chromium 159)
Not the emulator: modules shaped like kwemu's (TLB-checked loads and ALU, memory32); the scripts are in the session scratchpad
(`batch.mjs`, `disp.mjs`), not in the repo.

**Compile, µs per function (Module + Instance + first call):**

| wasm size | Chromium: 1 module each | Chromium: batch of 200 | Node: each | Node: batch of 300 |
|---|---|---|---|---|
| 1.4 KiB | 53-58 | 23-26 | 115 | 23-31 |
| 8.2 KiB | 190 | 142 | 320 | 158-187 |
| 23 KiB | 490-533 | 413-420 | 713-777 | 459-524 |

- Cost is proportional to bytes: Liftoff 50-55 MiB/s. `new Module` of a batch is almost free (5 µs per 8 KiB: V8 compiles
  lazily), so a large module costs at load only what it *enters*. Batching saves 25 % at 9 KB and 2.2x at 1.4 KB.
- Our 0.35 ms per 9 KB module is in line with Node's 0.32 ms.
- So the number that matters is **wasm bytes per guest instruction**. At 90 bytes and 17 µs/KiB: 1.5 µs per instruction, about 200
  executions to pay back against 7.5 ns saved (interpreted minus compiled); at 30 bytes, 0.5 µs and about 70. The threshold today is
  20,000 executions. But 2^15 (8x lower) did *not* help in wall time, so this arithmetic misses something (Liftoff
  code is slower than TurboFan's; regrowth; i-cache). Experiment E2 is for that.

**Dispatch, ns per op** (32 op kinds, random op streams, registers in memory):

| stream | Node loop + br_table | Node tail calls | Chromium loop | Chromium tail calls |
|---|---|---|---|---|
| 64 ops, repeated | 2.0 | 4.9 | 1.6 | 3.7 |
| 1k ops | 2.1 | 4.9 | 2.4 | 5.0 |
| 16k ops, random | 8.4 | 12.0 | 8.8 | 13.7 |
| 500k ops, random | 12.2 (7.3 without Liftoff) | 16.4 (10.1) | 6.6 | 10.0 |

`return_call_indirect` is 1.3-2.5x *slower* than the loop, in every case. That repeats upstream's result (2x slower; also
`continue :sw` threading 1.7x slower, op-pair fusion no gain, chaining blocks in `runOps` 2-4 % slower). With unpredictable streams the
misprediction is the cost, not the dispatch code; upstream measured it as at most 23 % of `runOps`.

## 3. Options, ranked (general gain / risk / effort)

Upper bounds are of the whole machine, from the prof-base shares, with everything else unchanged. "Expect" is my judgement.

**A. Stop redoing the same work** (decode, validate, lookups: 11.2 %). Bound **1.12x**, expect 1.05-1.08. Low risk, 1-2 weeks.
Key decoded ops and generations by *physical page and its write epoch*, so a process switch does not revalidate; ASID-tagged TLBs
(generation kept per pgd) instead of `flushAll`; larger arena (`work/perf/uk3-larger-caches.diff` compiles, never run). Sceptical:
upstream tried larger arenas, rings, exec TLBs, ASLR off: all within noise; but its benches switch between few processes, ours
between 60+, all sharing one cache. Number missing: validations per process switch (counters `lookups_slow`,
`revalidated` at a desktop idle and at app launch).

**B. Compile more, earlier, from a persistent store** (interpreted bucket, about 42 % with its dispatch). Bound **1.4x** if every
interpreted instruction cost what a compiled one does today (1.7x by smp-plan's split), **expect 1.1-1.3x** (section 8 says why); with **C** 2x at most. Medium-high risk, 6-10 weeks. Design in section 8.
 1. Emit position-independent, content-addressed code: unit = guest function (or a run of blocks of one 16 KiB page), no block
    indices or op numbers; validity checked once per unit at entry against a page epoch, not per hop.
 2. Batch units into modules of about 0.5-2 MB; enter through table slots; V8 compiles lazily, only what is entered.
 3. Persist the *wasm bytes* (not V8's code): key = SHA-256 of the 16 KiB page (the code directory's own page hash, which XNU already
    computes when it faults a signed page in) + translator version + feature bits. The shared cache is identical in all processes.
    Where: OPFS next to the disk, or the disk itself, generated on the user's machine, never served (Apple's code).
 4. Training profile: the hot units recorded in one boot, loaded at the next; or produced at disk-build time by
    the same emitter run natively (`kwemu-a64-classify` shows the decoder builds natively).
 - Why not all of it: the arm64e cache is 5.8 GB on this Mac (its 3649 dylibs' executable sections, read from their headers: 2.95 GB, 738 M instructions **[M]**).
   At 90 bytes each: 66 GB; at 25: 18 GB. Rosetta's x86_64 analogue on this Mac is 6.2 GB of AOT for a 5.7 GB cache **[M, ls]**, with
   mmap-able native code. A wasm module cannot be mapped, so each session pays Liftoff for what it enters. The store
   must hold the touched part only, whose size is unknown (E1).
 - Limits: V8 function 7.6 MB, module about 1 GB, 1 M functions, tables 10 M entries **[R]**; a 16 KiB page as one function (4096
   instructions x 30-90 bytes = 120-370 KB) is legal but TurboFan on large `br_table`s is slow; upstream's 32-member regions lost. Start with
   guest functions. Chrome's wasm code cache kept warmed functions over a browser restart (section 8); for OPFS bytes and in a Worker it is unknown (E4).
   Memory32 against 64: no difference in our own runs (docs/any-host.md).
 - Indirect branches and returns: exits are 37 % indirect. A table keyed by pc, one compare-and-tail per site
   (inline cache), `RET` predicted to the instruction after the guest call when both are in the unit. `return_call_indirect` chaining gained almost
   nothing upstream because registers are written back and reloaded at each hop: the gain must come from *longer units*, not cheaper hops.
 - Self-modifying and JIT code (JavaScriptCore, `MAP_JIT`): unsigned, writable pages are not in the store. The existing exact
   tracking (code marks, `code_flag`, IC IVAU, `smc`) stays and the dynamic tier serves them.
   W^X: use a stored unit only for a page that is mapped executable and not writable and whose hash XNU has validated; a later write
   bumps the epoch and the unit falls back.
 - Trust: the store is origin-private, but a key must be recomputed from guest memory on load; a wrong key must mean "not used", never "run anyway".
 - Memory: 24k modules with no GC help in `host/kernel.mjs` (unkernel's host nudges the collector and caps at 2048 retained;
   ours has neither): V8 memory growth in a long session is unmeasured.

**C. Better compiled code** (22.3 % JIT plus 7 % of its dispatch). 2x faster: **1.17x**; 4x: 1.28x. Medium risk, 4-8 weeks, only *after* B's unit.
 - Memory: group TLB checks: one check for a run of accesses from the same base register within one page (stack frames, structs), page
   epoch instead of per-hop checks. The TLB check is half of a memory-bound loop's time **[U]**. User memory 1:1 in linear memory is
   not possible: wasm memory cannot alias pages (same page in many processes and in the kernel), and page homes move (docs/smp-plan.md).
 - Register residency across units (locals inside one unit only; nothing carries across wasm functions cheaply), lazier NZCV (3 % **[U]**),
   smaller prologues (5 % **[U]**), shared exit stubs for hand-backs.
 - Already refuted upstream: light entries, self-loops as members, chaining, per-site TLB caches, helper functions for NZCV.

**D. Interpreter tuning.** See section 9. Bound: `runOps` and `kw_run` 25 % faster is 8 %. Expect 1.0-1.05x. Last.

**E. Kernel and host** (24.5 % + 4 %). 2x faster: 1.16x. Not emulator work: Asyncify to JSPI (its -O1 pass alone measured CPU -19 % on
churn), fpcast thunks (0.9-1.4 %), SHA-256 page hashing (0.4-2.4 %, a WebCrypto or SIMD form), `fiber_restart`. Without it, A-D cannot pass 3.5x.

**F. SMP** (docs/smp-plan.md). 4 CPUs, user code only: 2.1x on today's split; but *after* B and C user code is a smaller share, so only about 1.3-1.4x
(user 20.5 of 49: 1/(0.58+0.42/4) = 1.46). Full SMP: 4x ideal.

Also assumed done elsewhere: instruction classes that are interpreted or slow today (FP, NEON, LDAPR; the fork doing patches 0011+). Their
rows in `tab.txt` (25-85x) are partly that benchmark's own loops, says its author.

Outside the emulator but larger: **sections 10** (snapshot, prepared disk) and removing competing work (busy cursor up to ~38 % of one CPU,
crash loops, 30+ background launches per half hour; a scheduler-priority check).

## 4. Amdahl (from the 2026-11-29 profile; all of it inherits that profile's doubts)

Host time, 100 units: interpreter 42 (with its dispatch) + JIT 29.5 (with its dispatch) + rest 28.5.

| step | total | speedup |
|---|---|---|
| A | 91 | 1.1x |
| B alone, compiled quality as today | 69 | 1.4x (to 1.7x by the other split) |
| B + C at 2x compiled quality | 49 | 2.0x |
| B + C at 4x (QEMU class or better; no evidence for it in wasm) | 39 | 2.6x |
| user code free | 28.5 | 3.5x |
| B + C (2x) + kernel 2x | 35 | 2.9x |
| B + C (4x) + kernel 2x | 24 | 4.1x |
| the last with ideal full SMP on 4 CPUs | 6 | 16x (ideal; smp-plan says 5-9 months, very high risk) |

**A credible goal: 1.3-1.6x on one CPU from emulator work in a few months (2x is the bound), 3-4x with a much better kernel too.** 100x would need the rest
(28.5 units) to shrink 30-fold *and* user code at native speed. No number I have supports more.

## 5. SMP and this plan
- Store and decoded ops keyed by physical page and epoch can be read-only shared memory, so N CPUs share translations
  where today each CPU decodes and compiles again (smp-plan: warm-up may take back the bound).
- Wasm instances are per thread, but a compiled *Module* can be posted to the other Workers: V8 shares native code between instances of one
  Module **[R]**; the upstream result is different (compiling the same bytes again costs the same in another thread; it did not test posting one Module).
  So compile once, instantiate per Worker.
- Epochs: cross-CPU page writes need the shootdown protocol of smp-plan. Version-checked units make it smaller: a unit
  checks one word per entry, so a write by another CPU only has to bump the epoch before the write becomes visible and wait for that check.
- Keep epoch polling a plain load (JavaScriptCore; upstream).

## 6. Experiments, smallest first

0. **E0. What a launch spends, and whether its code is kept (about half a day: existing stats kwemu, existing `micro`, single-user).** The perf fork's
   launch rows are best of 5 repetitions, so a repeated launch should run compiled; at 2^12 and 2^8 it still paid 118 ms and 662 ms more
   than at 2^18, about 280 and 1500 modules at 0.43 ms **[I]**. If each repetition recompiles, code is lost between runs (block table, tenured ring, 1024
   slots, new addresses), not only compiled too dearly. Run `cocoa_launch` 1 and 10 times at 2^18 / 2^12 / 2^8 and JIT off, with `XNU_KW_STATS=words`, and take per repetition: user instructions (icount),
   interpreted/compiled, decodes, compiles, `free_why`, `lost_drop`, revalidated; plus `--cpu-prof` split by interpreter / JIT / kernel / compile.
   **Decides:** launch = user instructions x ns or kernel/dyld/codesign (phase B of the perf fork will also say), and retention against compile cost.
1. **E1. What is executed (a stats-kwemu change; one desktop boot + one app launch).** No codegen change. The perf fork has none of these numbers.
   (a) user-pc samples folded by 16 KiB page and program. (b) For the 1/64 of blocks whose hash of (shared-cache pc, or pgd + pc) is 0: executions over the whole boot,
   re-decodes; dump distinct blocks and *interpreted* instructions by bucket (64, 200, 2k, 20k, 2^18). (c) modules by masked hash: distinct against compiled. (d) `--cpu-prof`.
   **Rule, fixed now:** blocks executed >= 2,000 times hold >= 60 % of interpreted instructions: build B; < 30 %: drop B, do A, E, SMP, snapshot.
2. **E2. Cost per shape (3 days, no XNU).** Recorded blocks, emitted by hand as today's shape / function unit with page epoch / grouped TLB checks: bytes
   per guest instruction, Liftoff and TurboFan ns per instruction, time to tier up. Explains why 2^15 did not help.
3. **E3. Epoch revalidation prototype (A)**: counters before/after, ABBA on `work/perf/*-in.txt`, plus a desktop login.
4. **E4. Code cache, done once in section 8, left:** the same in a Worker, with a response from OPFS or a service worker, with real units, at 60-200 MB, and whether calling
   each function's early exit (`cpu == 0`) in an idle pass counts as warming. This is what turns compile-once from wasm bytes to machine code.
5. **E5. Snapshot in the page** (section 10), starting with the cheap half: a prepared disk.

**First: E0 (half a day, nothing new to build); then E1.** E0 says what a launch is made of, which is the number the whole ranking lacks.

## 7. What reading could not settle
- Any split of time on today's desktop; the share of boot and app-launch instructions that are run once.
- How many distinct instructions a boot touches, hence the size of a store.
- Liftoff against TurboFan code speed for blocks like ours, and how long V8 stays in Liftoff for a unit entered 100-1000 times.
- Whether freed modules are collected in a long Chrome session (no nudges in our host) and what memory they hold.
- Whether a Chrome wasm function with tens of thousands of wasm ops and a 100-way `br_table` compiles in reasonable time.
- Everything here is from one architecture (Apple M5); slower machines shift the break-even to fewer executions.

## 8. Compile once

**Where the gain is.** From stats runs **[M]**: interpreted instructions that are warm-up of blocks that later compile = compiles x threshold:
12-13 % in the two multi-user runs, 13-15 % in `proc`/`mix`, 85 % in the CPU-bound run. The rest is blocks that never reach the threshold; of the countdown progress,
16-46 % was lost to table evictions (`Ax.lost_drop`). So a store of today's hot set saves at most about 13 % of the 42 units of section 4, 5.5 units, plus 8.5 s of compile: **1.05x**.
To win more, the cold part must be covered. Cost side (section 2): Liftoff 17 us/KiB, so about 1.5 us per guest instruction at 90 bytes, 0.5 us at 30; gain 7.5 ns per execution, plus a saved decode
(about 400 ns per block, 30 ns per instruction). Break-even: about 200 or 70 executions per instruction. Average executions per *decode* are only 19 (multi-user, 246 instructions per decode / 13) to 37 (`proc`):
that plus the saved decode is about 170 ns per instruction per decode, so it pays only if a block is decoded about 9 times (90 bytes) or 3 times (30) in a session. Unknown (E1). **With Liftoff paid per session, code decoded only once or twice loses.** With the machine code kept it wins.

**Can the machine code be kept? Measured.** Headless Chrome for Testing 159, 10 MB module, 1200 functions shaped like ours, `compileStreaming` from a localhost server with
`Cache-Control: max-age`, persistent profile, new process each run, load 4.5-7:

| run | first calls of all 1200 functions |
|---|---|
| not warmed, 1st / 2nd process | 191 / 192 ms |
| warmed by 8 s of calls (each call returns early), 1st / 2nd / 3rd | 195 / 26 / 22 ms |
| again, fresh profile (8 s), 1st / 2nd; 25 s, 1st / 2nd / 3rd | 200 / 32; 217 / 23 / 29 ms |

So a code cache exists and holds only what reached the top tier; unwarmed functions get nothing. A control that deleted `Code Cache` printed nothing and
proves nothing. Not tested: Worker, OPFS, service worker, larger modules, real units, quota and eviction, Chrome updates (which drop it). `new Module` of buffers over 8 MB is
refused on the main thread (seen); the kernel runs in a Worker.

**Design (default: prepare once, fill in lazily).**
1. *Unit*: a guest function of a page-validated image. Its wasm uses pc-relative values from one `pc` base, no block indices or op numbers.
2. *Store key*: SHA-256 of each 16 KiB page (the code directory's hash, which XNU already checks at fault-in) + translator version + capability bits (SIMD, mem32, shared).
   Invalidation is by construction: another macOS build has other hashes; a translator change has another version; a stale entry is never found.
3. *Lookup*: at the exec-TLB fill of a page whose host page is validated-signed and not writable, its units become callable; each unit entry compares one page-epoch word.
4. *Where to make it*, in the order I would build:
   - **Lazy with a persistent store (the default).** The running page writes units it found worth compiling (threshold by E1) to OPFS as one growing module per session group; next boot
     loads them by compileStreaming and warms them in idle time so that the code cache can keep them. Can be exported with the disk (an extra file beside the overlay).
   - **At make-disk**, on the user's Mac: the script may use only bash, perl, curl, shasum; clang and python are optional, Node is not there. An arm64 binary of the Zig emitter, downloaded with a
     sha256 as the GPU bundle is, or the system `jsc` shell. The *list* of units (image UUID + offset, our data, not Apple's) can be downloaded, so no training boot is needed. The binary
     must run on the user's own cache; its output is Apple-derived and stays local. Only wasm bytes come out: the machine code still comes from the browser.
   - **In the page on first use**: same as the lazy route, with a progress bar.
5. *Size* (bounds from counts, no distinct-instruction count exists): a desktop session compiled 24,483 modules x 7.5 members x 13 instructions = at most 2.4 M distinct *hot* instructions
   (recompiles included), so a hot store is at most 214 MB at today's 90 bytes, 60-70 MB at 25-30. The whole cache: 738 M instructions = 18 GB at 25 bytes (66 at 90): not a store. The cold
   set is between: unknown.
6. *Emitter speed*: unknown; kwemu's decode is about 300 host instructions per guest instruction **[U]**, so selected code is seconds and the whole cache minutes per core **[I]**.

**Semantics that must hold, and how** (all have a present answer in the JIT; the unit inherits it):
- Precise pc at faults and signals: an op that may fault has a side exit that writes back registers and pc of that op, and the interpreter re-executes it (today's hand-back). Signals,
  budget, interrupts and the exact `icount` are only seen at `kw_run` returns, so delivery points do not change.
- Page protection: `mprotect`, unmap and COW flush the exec TLB; a unit is callable only through a live fill with X. Debugger breakpoints write a COW page: new epoch, new hash, no unit.
- PAC: no-ops and strips (`KW_ISA_PAUTH_NOP`), compiled the same way. If real PAC is ever wanted the capability bit changes the key.
- Indirect branches: by pc lookup, then unit table. RET: predicted to the instruction after the call inside the unit, else lookup.
- LSE, exclusives, DC ZVA: the emitter of `jit/atomic.zig`; its SMP build is another key. Self-modifying and MAP_JIT code: not signed, not in the store; dynamic tier with `code_flag` tracking.
- W^X: only executable-and-not-writable pages with a validated hash.

**Equivalence testing.** Today: `kwemu-harness --lockstep` compares kw_run with the reference at every event (registers, icount, event; memory every 64 events and at exit); the per-kind generators (`kt.kind`,
200 programs per class); the 20,000-program block fuzz; the 262-class guest probe against real hardware. Needed for units: (1) a third engine in the same harness (units loaded for the guest ELF's pages); (2) the fuzz over
every class through the unit emitter, with page splits, side exits, faults on the 1st/2nd half of pairs, stores into own page and breakpoints; (3) a shadow mode in a stats build: for 1 in N entries run
the unit against a copy of the registers with a store journal, run the interpreter from the same start, compare, and report the pc; (4) a corpus of Apple functions: call them natively on the Mac with
recorded registers and memory against the unit. Failure mode to design for: an emitter bug in a *persistent* store returns every boot, so the store carries a version and an environment switch
(`XNU_AOT=0`) must disable it, and one page hash can be blacklisted.

## 9. A faster interpreter for the rest

**The asked design, threaded dispatch by `return_call_indirect`, loses.** Section 2: 1.3-2.5x slower than the loop in Node 22 and Chrome 159, on this Mac, hot and cold; upstream: 2x slower; `continue :sw`
replication 1.7x slower. The reason I infer: each handler call is a signature and bounds check plus a stack check, against one `br_table`; replication also makes the code seven times larger.
Also tried upstream with no gain: op-pair fusion, denser ops, inlining, chaining in `runOps`.

What is left, with cost estimates from the source and the profile (**[I]**; host cycles per guest instruction, M5):
| piece | today | what would change it |
|---|---|---|
| dispatch + handler (`runOps`) | 6.3 ns, 27 cycles; upstream 14 host instructions for the head, 25 for the simplest handlers | 3-op macro-ops for the commonest arm64e sequences (`adrp`+`add`/`ldr`, `pacibsp`+`stp`, `cmp`+`b.cond`, `ldp`+`autibsp`+`ret`): if 25 % of dispatches go, 4 % of everything |
| block trip (`kw_run`, 7.7 instructions per trip) | 14 ns, 1.9 ns per instruction | direct block link in the block's last op, checked by epoch instead of table lookup and two generation compares |
| decode + validate + lookup | 0.4 ns (churn) to 1.0 ns (multi-user, 11 % of everything) per instruction | option A |
| mispredicts | upstream: at most 23 % of `runOps` | none seen |

So the sum of all these is 1.05-1.15x, and that is the honest size of "a faster interpreter". The smallest benchmark that measures it: `disp.mjs` fed with *recorded* op streams (1 M decoded ops and block boundaries dumped from one stats boot)
and variants: loop, fused macro-ops, direct links; ns per op with a random order for "cold". Half a day after E0/E1 supply the stream. If fused + linked is not 1.3x on it, stop.

**SMP variant.** One-CPU build: atomics are plain loads and stores, no epoch poll. SMP build (`-Dkwemu-atomics`): LSE and exclusives are wasm atomics, barriers a seq_cst RMW (4.3 ns upstream), one plain epoch
load per block end, one cache per CPU. A shared, epoch-checked decoded-op store (A) is the part that helps SMP: today each CPU decodes again.

**Cold-code compilers instead of a faster interpreter.** The launch data say compile policy is not the fix (2^12: 2.4x slower launches than 2^18, 2^8: 9x; JIT off only 1.3x slower than 2^18), so any design must cost far less than
0.4 ms per unit. Section 2's numbers for a function-sized batched unit (about 26 us for 1.4 KiB in Chromium, 55-64 us for 3.4 KiB in Node) are 7-15x below that, but pay off only at 70-200 executions, and only for units that are kept (E0).

## 10. A snapshot of the settled desktop

**What exists** (`tools/xnu-node/snapshot.mjs`, `host/kernel.mjs` `capture`/`restore`): between two fiber switches it saves linear memory (non-zero 64 KiB chunks, zstd), the fiber to run next, system registers with the counter, timer deadline and
IRQ line, the entropy seed, the console tail and the JIT modules' bytes (put back in their slots); the disk is cloned with `cp -c` at the same moment. Restore demands the same xnu.wasm and kwemu.wasm. Resume about 1 s in Node for a
console machine. Not kept: network connections; the rest of the host.

**Missing for a desktop:**
| state | today | what it needs | could be wrong silently |
|---|---|---|---|
| GPU | `host/gpu.mjs` `arenas`, `objects`, `ranges`, pipelines, samplers are host Maps; textures live on the GPU | drain, then serialise every object (descriptors; read back private textures and buffers), replay on a new device, `done_seq`; or force a device-lost the guest can recover from (untried) | after a plain restore guest ids name nothing: draws refused or black windows; memory ranges unknown, so writes refused and counted (visible) |
| IOSurfaces, arenas | the bytes are in linear memory, the kernel's grants (`xnu_wasm_gpu_range`) are host-side | re-register them all on restore | a range missed: a host write refused (counted); one kept after it moved: corruption |
| clock | mach counter continues from the saved value; calendar from `Date.now()` when asked (`utc_ns`) | the kernel's calendar offset is in memory: set it on restore | guest time is the past: TLS, Kerberos, calendar jobs; a burst of expired timers |
| randomness | seed saved, deterministic unless XNU_RANDOM | reseed the kernel PRNG at restore; user-space DRBGs, malloc cookies, UUIDs and ASLR stay | two resumes of one snapshot share keys and nonces: never share a snapshot, reseed, and treat it as private |
| network | new NetStack | interface down/up event | half-open TCP until timeouts; daemons think they are online |
| disk | clone; in the page one OPFS overlay (data + index) over a base, no layers | layered overlay, frozen at the snapshot, writes to a new layer; bind snapshot to (base id, overlay length, kernel and kwemu hashes, page version) | **memory and disk of different moments: silent HFS+ corruption.** Refuse on any mismatch |
| input | HID queue in the page's ring | drop it; send key-up for held modifiers | a stuck modifier |
| screen | scanout pointer in memory | one host `fb` redraw, device re-created | a frozen picture over a live guest |
| memory | 64 KiB chunks, zstd | Chrome has no zstd (only gzip/deflate): raw or LZ4 in wasm to OPFS | 2-4 GiB read/write time unmeasured; more than the OPFS quota |
| SMP | one fiber, one CPU | a rendezvous | half a machine |

**Once per disk, on the user's machine?** Yes, but only in the page (or Node): make-disk cannot boot a guest (no Node; a headless browser would have to be installed). The first boot in the page ends with "settled"
(Dock up, load low, no launch for N s), then the snapshot goes to OPFS and, on request, into the exported disk. It binds to the exact kernel, kwemu and (through Asyncify frames) function indices: **every release of the page
invalidates it**, so it must be remade from a warm boot, not a fresh one. Not made by us: it holds the user's keys and files.
**A prepared disk is the cheap half:** the fresh-disk boot (Dock ~31 min in Chrome) became 2:30 on a used disk **[M]** (different kernels, machine load). That is a 12x with no snapshot: run the first boot once, export the disk, document it.
Bounds: prepared disk 31 -> 2.5 min (measured pair, confounded); snapshot 2.5 min -> a few seconds (Node's 1 s is a console machine; GPU replay unmeasured), so about 30x more on *boot*, and nothing for an app
opened later. Effort: prepared disk 2-4 days; layered disk and page restore 2 weeks; GPU replay 2-4 weeks, high risk; alternative: snapshot before WindowServer starts, 1-2 weeks, about a third of the benefit.

## 11. Ranked, by expected speedup per effort

| # | what | expected | bound | effort | risk |
|---|---|---|---|---|---|
| 1 | Prepared disk: first boot once, exported | boot up to 12x (one confounded pair) | - | days | low |
| 2 | E0, then E1 | decides 4-7 | - | 0.5 + 2 days | none |
| 3 | Snapshot of a settled machine in the page, without GPU (before WindowServer) then with | boot 5-30x, not apps | boot ~30x | 2-6 weeks | silent corruption if memory and disk differ |
| 4 | A: no revalidation, keep decoded code | 1.05-1.08x | 1.12x | 1-2 weeks | low |
| 5 | C2: uncompiled instruction classes (other fork, patches 0011+) | workload-dependent | - | running | low |
| 6 | Compile once: units, store, code-cache warming (B) | 1.1-1.3x if E1 and E4 say yes; 1.05x if it is only the hot set | 1.4x (2x with C) | 6-10 weeks | medium |
| 7 | Kernel and crossings (E), not emulator | 1.1-1.2x | 1.16x at 2x faster | open | medium |
| 8 | SMP | 1.5x after the above (user-only) | 4x full, ideal | months | high |
| 9 | Interpreter (D, section 9) | 1.05-1.15x | 1.15x | weeks | low |

Wider: none of 4-9 alone or together reaches 100x, nor native speed; the 25x on a launch is the ceiling of everything.
