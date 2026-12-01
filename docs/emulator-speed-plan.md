# Emulator speed: a design study

Written 2026-11-30 from source, existing logs and two small synthetic benchmarks. No builds, no boots, nothing changed.
Goal asked: about 100x on the desktop, by systematic fixes. Paths below are in `work/unkernel` unless they start with
`host/`, `port/`, `work/perf/` or `docs/`. "upstream" is unkernel's `.agents/kwemu.md` and `.agents/a64/*.md`
(i7-10700K, Linux guests); its "Rejected designs" tables were checked first, and most obvious ideas are in them.

Each number is marked **[M]** measured here or in a named log, **[U]** measured upstream on other hardware and guests,
**[I]** inferred by me from those, **[R]** remembered about V8 and not checked.

## Answer in short

- 100x is not reachable through the emulator. Today is about 108 M guest user instructions per second, all in **[M]**; 100x
  is 10.8 G/s on one thread, which is this M5's native speed (4.3 GHz, 2.5 instructions per cycle) with a free kernel.
- Amdahl: user code (interpreter + JIT) is 71.5 % of the one profile. Infinitely fast user code gives **3.5x**.
- What I would defend as a target: **2x** from emulator work on one CPU, about 4x with a 2x faster kernel, more only with
  full SMP. Every step below has an experiment first, because two of the natural ideas are already refuted.
- What can give one or two orders of magnitude on *waiting*: resume from a snapshot (a Node run resumes a booted machine in
  about 1 s; a cold Chrome desktop takes about 31 min **[M]** agent-log) and less competing work (guest load average 65-92).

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
- 32K blocks and a 7 MiB op arena in 9 MiB of CPU state; the arena's nursery is reset every 2-5 M instructions' worth of decodes
  (496 resets in an 86 s boot). 10.2 M block decodes in 8.9 G instructions **[M]**.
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
  28 % to a not yet compiled block. Compiled code needs about 8 % more host time per trip round `kw_run` and `enter`.
- 1024 slots: not the limit (0 evictions). Freed modules: 2829 of 3238 in one boot, 1549 for growth. A module is recompiled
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
interpreted instruction cost what a compiled one does today (1.7x by smp-plan's split); with **C**'s better code 2-2.6x. Medium-high risk, 6-10 weeks.
 1. Emit position-independent, content-addressed code: unit = guest function (or a run of blocks of one 16 KiB page), no block
    indices or op numbers; validity checked once per unit at entry against a page epoch, not per hop.
 2. Batch units into modules of about 0.5-2 MB; enter through table slots; V8 compiles lazily, only what is entered.
 3. Persist the *wasm bytes* (not V8's code): key = SHA-256 of the 16 KiB page (the code directory's own page hash, which XNU already
    computes when it faults a signed page in) + translator version + feature bits. The shared cache is identical in all processes.
    Where: OPFS next to the disk, generated on the user's machine, never served (Apple's code).
 4. Training profile: the hot units recorded in one boot, loaded at the next; or produced at disk-build time with
    the same emitter run natively (`kwemu-a64-classify` proves the decoder builds natively).
 - Why not all of it: the arm64e cache is 5.8 GB on this Mac (text files .01, .05, .09: 3.72 GB, 930 M instructions at most).
   At 90 bytes each: 84 GB; at 25: 23 GB. Rosetta's x86_64 analogue on this Mac is 6.2 GB of AOT for a 5.7 GB cache **[M, ls]**, with
   mmap-able native code. A wasm module cannot be mapped, so each session pays Liftoff for what it enters. The store
   must hold the touched part only, whose size is unknown (E1).
 - Limits: V8 function 7.6 MB, module about 1 GB, 1 M functions, tables 10 M entries **[R]**; a 16 KiB page as one function (4096
   instructions x 30-90 bytes = 120-370 KB) is legal but TurboFan on large `br_table`s is slow; upstream's 32-member regions lost. Start with
   guest functions. Whether Chrome's wasm code cache (compileStreaming) survives for OPFS bytes: **unknown**, E4; if it does, the compile cost falls further.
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

**D. Interpreter tuning.** Tail calls and threading: negative (section 2 and upstream). Superinstructions: upstream no gain on x86; not tried
on an M5. Bound: if `runOps` and `kw_run` were 25 % faster, 8 %. Expect 1.0-1.05x. Low effort per idea, low yield; last.

**E. Kernel and host** (24.5 % + 4 %). 2x faster: 1.16x. Not emulator work: Asyncify to JSPI (its -O1 pass alone measured CPU -19 % on
churn), fpcast thunks (0.9-1.4 %), SHA-256 page hashing (0.4-2.4 %, a WebCrypto or SIMD form), `fiber_restart`. Without it, A-D cannot pass 3.5x.

**F. SMP** (docs/smp-plan.md). 4 CPUs, user code only: 2.1x on today's split; but *after* B and C user code is a smaller share, so only about 1.3-1.4x
(user 20.5 of 49: 1/(0.58+0.42/4) = 1.46). Full SMP: 4x ideal.

Not an option of this list but larger: **resume from a snapshot** (Node: ~1 s; in the page: TODO, not built) and removing competing
work (busy cursor up to ~38 % of one CPU, crash loops, 30+ background launches per half hour; a scheduler-priority check).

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

**A credible goal: 2x on one CPU in a few months, about 4x with a much better kernel too.** 100x would need the rest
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

1. **E1. What is executed (about a day; stats kwemu, one desktop boot + one app launch, which is the missing profile).** No codegen change.
   (a) `kern.wasm_prof` samples (pc per 200,000-instruction budget; the other fork's kernel half is not committed yet) folded by 16 KiB page and program: coverage curve, distinct pages.
   (b) In the stats build, for the 1/64 of blocks whose hash of (shared-cache pc or pgd+pc) is 0: count executions over the whole boot and re-decodes; dump distinct blocks, executions per block,
   *interpreted* instructions per execution bucket (64, 200, 2k, 20k, 2^18). (c) modules: hash of the emitted bytes with block index and op number masked: distinct against compiled.
   (d) `--cpu-prof` of the same boot for the split of section 1 on the current kernel. Run twice at stated load.
   **Decision rule, fixed now:** if >= 60 % of interpreted instructions are in blocks executed >= 2,000 times, go to B; if < 30 %, B is worth at most 1.1x: drop it, do A, E, SMP.
   If distinct guest instructions touched are > 20 M (at 90 bytes: 1.8 GB), the store is trained on one app set only.
2. **E2. What compiled code costs per shape (3 days, no XNU).** On recorded blocks (from E1's addresses) emit by hand: today's shape, function unit with page epoch,
   grouped TLB checks. In Chrome 159: bytes per guest instruction, Liftoff ns/instruction, TurboFan ns/instruction and its compile time, time to tier up.
   Answers: B's break-even, and why 2^15 did not help.
3. **E3. ASID/epoch revalidation prototype (A)** on a private kwemu tree: counters before/after, ABBA on `work/perf/*-in.txt`, plus a desktop login.
4. **E4. Does V8's wasm code cache keep OPFS modules?** Page alone: compileStreaming of a 20 MB synthetic module from a Cache API or OPFS Response, reload twice; compare first-call times.
5. **E5. Snapshot resume in the page** (outside this plan; decides how much of the wait remains).

**First: E1.** It decides the whole ranking, costs no codegen change, and it also produces the profile the plan should have started from.
If E1 says "cold code dominates" the honest conclusion is that a fast emulator is a 1.5x thing and the rest is SMP, kernel and snapshots.

## 7. What reading could not settle
- Any split of time on today's desktop; the share of boot and app-launch instructions that are run once.
- How many distinct instructions a boot touches, hence the size of a store.
- Liftoff against TurboFan code speed for blocks like ours, and how long V8 stays in Liftoff for a unit entered 100-1000 times.
- Whether freed modules are collected in a long Chrome session (no nudges in our host) and what memory they hold.
- Whether a Chrome wasm function with tens of thousands of wasm ops and a 100-way `br_table` compiles in reasonable time.
- Everything here is from one architecture (Apple M5); slower machines shift the break-even to fewer executions.
