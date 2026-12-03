# How close to native can kwemu get, and what is the gap made of

Study of 2026-12-03 (ceiling agent). Experiment only: nothing in patches/kwemu, nothing deployed.
Code: clone work/ceiling/kw, branch `ceiling` (off `aot` f6b6c54 plus the aotp worktree's uncommitted edits), committed as d5e45dd;
the same as a patch in tools/kwemu-aot/ceiling-study.patch. Scripts and raw numbers: tools/kwemu-aot/ceiling/ (ceil.mjs, rc.mjs,
rch.mjs = Chrome runner, mix.mjs, anat.mjs, sweep.sh, mix.out, sweep.out); Chrome output tools/kwemu-aot/ab/ceiling-chrome-2026-12-03*.out.
Traces: work/aot/t1 (q9, 201 M insns), work/aot/t2 (ws = WindowServer 241 M, l3 = AppKit app 927 M).

## Answer

Warm AOT in Chrome 158 is 0.9-1.7 ns per guest instruction (l3 1.15, q9 1.63, ws 1.70 on today's code, load 8-9), a real Apple core 0.04:
25-40x. The gap is not made of one thing, and the causes one would blame first are cheap in Chrome:

* Removing the memory translation altogether (identity map, no TLB at all) gains 3 % in Chrome, and 0 or negative once the cheap fixes
  below are in. A correct direct-mapped window (region test in front of the TLB) is 10-22 % slower. mem32 (V8 guard pages instead of
  explicit bounds checks) gains 0-3 % (+4 % slower on q9). Grouping the accesses of a block gains 0.
* What does pay: callee validation/guard (4-11 % when removed, 5-14 % with the built epoch fix), lazy flags (0.6-4 %). All exact-safe
  knobs together: 10 % (q9), 16 % (ws), 23 % (l3, with mem32).
* The rest, 75-85 % of the time, is the shape of the translated code itself: ~16 wasm ops per guest instruction, ~25-30 arm64
  instructions at IPC 3.7-4.3 (Chrome); the memory-translation share of those ops is large (40 %) but is hidden by the out-of-order core.
* Realistic ceiling of this design: about 0.7-1.2 ns warm (18-30x native). 5-10x native (0.2-0.4 ns = 1-2 cycles = 4-8 host
  instructions per guest instruction including memory) is not reachable with wasm: a guest ALU instruction alone is 2-3 wasm ops = 6-9 arm64 instructions.

## 1. Anatomy

Method. (a) Dynamic mix: the reference interpreter over the exact traces (kw_debug_mix; mix.out). (b) Dynamic event counts of the AOT
code: counters emitted into the module (`F.count` = 1<<20), identical on every pass. (c) Ops per event from the emitter
(jit/aot.zig lookupVa, groupAccess, guard, lookup, afterCall) and statically from the emitted module (anat.mjs). (d) Host instructions per
guest instruction from rusage (instructions retired). Caveat: the op counts are exact for the emitted module; the split of host
instructions by cause is derived (Node 24's V8 13.6 emits ~2x the arm64 instructions of Chrome 158's for the same module: 53 vs ~25-30 per guest
instruction warm on q9), so shares are shares of ops, and every verdict below is a Chrome replay.

Dynamic mix of guest instructions (% of instructions):

| | q9 | ws | l3 |
|---|---|---|---|
| loads | 18.5 | 17.9 | 20.1 |
| stores | 6.5 | 8.4 | 7.5 |
| indirect branches (BR/BLR/RET) | 3.2 | 3.6 | 2.5 |
| calls (BL/BLR) = returns | 1.7 | 2.2 | 1.3 |
| B.cond / CBZ / TBZ | 12.6 | 11.9 | 13.1 |
| flag setters (ADDS SUBS ANDS CMP TST ADCS ...) | 12.0 | 11.1 | 11.7 |
| flag readers (CSEL family, ADC, CCMP) | 2.0 | 1.4 | 1.3 |
| SIMD/FP | 0.2 | 1.3 | 0.8 |
| other ALU | 41 | 40 | 40 |

Memory accesses per instruction 0.34-0.36 (loads 0.23-0.24, stores 0.11-0.16). By address: stack 0x16../0x17.. 58 % (q9), 65 % (ws), 54 % (l3);
shared cache 0x18../0x1e../0x1f.. 20-25 %; heap and executable the rest.

Dynamic events per guest instruction in AOT code (counters; q9 / ws / l3):

| event | q9 | ws | l3 |
|---|---|---|---|
| memory accesses | 0.249 | 0.260 | 0.276 |
| software-TLB lookups (one per group head) | 0.183 | 0.183 | 0.192 |
| CPU-struct register stores / loads | 0.364 / 0.353 | 0.360 / 0.316 | 0.292 / 0.268 |
| blocks (one budget decrement each) | 0.251 | 0.238 | 0.223 |
| function entries | 0.037 | 0.044 | 0.026 |
| calls / returns / tail calls | .0156 / .0167 / .006 | .018 / .021 / .007 | .012 / .013 / .004 |
| callee guards | 0.020 | 0.024 | 0.014 |
| indirect-branch table lookups | 0.014 | 0.015 | 0.010 |
| NZCV packs (flags read by the interpreter) | 0.007 | 0.007 | 0.005 |
| helper calls per 1000 insns: fills / finds / validates | 4.6 / 1.1 / 2.8 | 3.5 / 0.9 / 2.8 | 6.5 / 1.2 / 3.0 |

Average group: 1.36 accesses (0.249 accesses, 0.183 lookups); blocks are 4 instructions long.

Wasm ops per guest instruction, dynamic (events x ops per event; ALU/branch/flag lines from the mix x emitted ops), q9; total ~16:

| cost | ops/insn | share | what |
|---|---|---|---|
| memory translation: TLB index, tag compare, add (21 ops hit path, +11 group head, 8 per member) | 6.4 | 40 % | lookupVa, groupAccess |
| the access itself, address wrap, data local | 0.75 | 5 % | |
| CPU-struct register traffic (3 ops each) | 2.15 | 13 % | storeRegs at calls/exits, loadRegs at entries/after calls |
| block budget (`jl -= n`, 4 ops) | 1.0 | 6 % | |
| calls, returns, entry check, guard (15), indirect lookup (32) | 1.9 | 12 % | |
| guest ALU work | 1.8 | 11 % | |
| conditional branches (flag test + br_if) | 1.4 | 9 % | |
| flag setters (lazy store of operands) | 0.7 | 4 % | |
| helper calls (fills, finds, validates, hand-backs) | host instr, ~8 % | | validates were ~6 % (Node), now the epoch path |

Static module (q9, 152 k guest insns, 10.25 MB): 65 bytes and 28.8 wasm ops per guest instruction (local.get 9.6, i64.const 4.1, local.set 2.8, i64.store 2.2;
most stores are cold exit paths, which is why static is 1.8x dynamic); 159 locals per function (40 of them v128), 4.7 KB per function.

Host: Chrome warm IPC 3.7 (q9, ws) and 4.3 (l3): the core is not stalled, there are just ~25-30 instructions per guest instruction.

## 2. Bounds by experiment

Chrome 158 headed, tools/kwemu-aot/ceiling/rch.mjs under the timing lock (3 holds, load 8-9 from other agents), warm = 3rd pass of
the same instance, ns per guest instruction. "exact" = the replay equals the trace slice by slice; "lax" = same guest instructions executed
(every slice cut at its recorded length), results not compared (needed where the variant is not exact: lazy flags, no guard).

| variant (warm ns/insn) | q9 | ws | l3 |
|---|---|---|---|
| base (flags 20, memory64) exact | 1.63 | 1.70 | 1.15 |
| group off (flags 4) exact | 1.63 | 1.61 | |
| lazy NZCV at exits (flags 16) lax | 1.62 (-0.6 %) | 1.63 (-4 %) | 1.10 (-4 %) |
| no callee guard (flags 22) lax | 1.56 (-4 %) | 1.62 (-5 %) | 1.02 (-11 %) |
| validation epoch (built) exact | 1.53 (-6 %) | 1.61 (-5 %) | 0.99 (-14 %) |
| mem32 (lowered harness) exact | 1.69 (+4 %) | 1.70 (0) | 1.12 (-3 %) |
| mem32 + epoch exact | 1.59 (-2 %) | 1.59 (-6 %) | 0.98 (-15 %) |
| epoch + lazy flags + no guard, lax | 1.47 (-10 %) | 1.42 (-16 %) | |
| + mem32 (all four), lax | 1.51 | 1.51 | 0.89 (-23 %) |
| direct window 512 MiB over the stack, lax | 1.80 (+10 %) | 1.87 (+10 %) | 1.40 (+22 %) |
| (q9 clean prefix, 3900 of 7609 slices) base | 2.44 | | |
| prefix: lazy flags | 2.32 (-5 %) | | |
| prefix: flat identity map, no TLB (4 GiB window), lax | 2.37 (-3 %) | | |
| prefix: flat + lazy flags | 2.32 (-5 %) | | |
| prefix: epoch + lazy flags + no guard | 2.10 (-14 %) | | |
| prefix: same + flat | 2.20 (-10 %) | | |
| interpreter / block JIT for reference | 4.36 / 2.88 | 2.76 | 2.99 |

Per cause, upper bound on the gain in Chrome:

* Memory translation (bounds + TLB lookup + add): free = 3-5 % (flat, prefix of q9), and 0 or negative next to the exact-safe fixes (flat's host
  instructions are 16 % fewer, but IPC falls 3.6 -> 3.3: its 4 GiB window costs host data-TLB and cache misses that the compact software TLB does not).
  A correct direct map cannot be free of a presence test (demand paging), and its region compare costs more than the lookup it saves: +10 to
  +22 % (stack window). Direct mapping is dead as the big fix; the per-region host base idea gains at most 3-5 % even with an oracle.
* Bounds check (mem32 vs memory64): -3 to +4 %: nothing, in Chrome. Not worth the 4 GiB kernel limit for Chrome.
* Flags: lazy NZCV 0.6-4 % (+ fusing setter and branch: another 1-2 %, estimated from 12 % setters x 2 ops).
* Validation and guards: 4-11 % removed outright, 5-14 % with the epoch change (exact). This is the largest single measured cause.
* Registers: 13 % of ops, not testable by ablation (control flow depends on them). Calls/returns hold ~35 % of that traffic.
  Params/results for x0-x7/sp/lr/fp would remove the call part: estimate 3-5 %.
* Calls: inline caches for BR/BLR save 0.3 ops/insn (2 %); the return path is already direct (wasm call/return, one compare against the return address).
* Budget (6 % of ops): removable only by counting per loop and call; must stay exact for replays, timers, CNTVCT.
* Grouping: 0.

## 3. Prototype

Built (exact: every replay equals the trace slice by slice, JIT and AOT):

1. **Validation epoch** (aot.zig `validate`, kwemu.zig `code_epoch`): a function validated once is revalidated, when its entry's generation is stale
   because of an address-space switch or any flush, by comparing the host pages its code lives in (one execHost per page) and one global
   `code_epoch` instead of every instruction word. `code_epoch` moves on: a store into marked code, flushRange over pages with exec fills,
   flushAll other than kw_set_pgd, IC IVAU, retireAll, cache reset: everything that can change code contents or the VA-to-frame mapping except an
   address-space switch. 91 % of validations take the fast path (q9). Chrome warm: q9 1.63 -> 1.53, ws 1.70 -> 1.61, l3 1.15 -> 0.99.
   Caveat before shipping: a kernel that frees an exec page and reuses the same frame for different code at the same VA is seen only if it flushes that range;
   flushRange's `exec_seen` filter skips ranges without exec fills since the last flushAll, so wasm_pmap must call kw_flush_all-or-bump (`code_epoch`) on
   pmap_remove of an executable mapping (a few lines). SMP: `code_epoch` is a plain global shared by the CPUs (monotonic, conservative).
2. **Direct window** (`F.dm`, harness kwh_rdm): contiguous placement of a VA window by the harness, `sub, ltu` before the TLB. Slower (above). Kept in the patch as the negative result.
3. **Flat placement** (`F.flat`, kwh_rflat): the memory ceiling above. Exact only up to the first aliased page (q9 slice 3939, ws slice 104), so measured on clean prefixes.
4. **Counters** (`F.count`) and the interpreter mix (kw_debug_mix): the anatomy.

How guest pages sit in host memory (relevant to any direct map): the XNU wasm pmap maps a VA to whatever frame `vm_page_grab` returned; frames of one region are scattered.
A region is contiguous only if the VM layer allocates it so. A stack could be (allocate its whole object from one contiguous run, prefault, presence = `va >= high-water`),
the shared cache cannot (file-backed, lazily read, 1.5-4 GB, shared by all processes). And per the numbers above it would not pay.

## 4. Ceiling and build order

Warm ns per guest instruction in Chrome, today and after each step (estimates from measured bounds; each step's gain is on top of the previous ones, 20-30 %
of the measured one is lost to overlap):

| step | q9 | ws | l3 | cost | risk |
|---|---|---|---|---|---|
| today | 1.63 | 1.70 | 1.15 | | |
| 1. validation epoch + pmap hook (built) | 1.53 | 1.61 | 0.99 | done, + 10 lines in wasm_pmap.c | low |
| 2. drop the callee guard for calls inside one module (guard once at module entry per generation; the epoch makes it cheap) | 1.47 | 1.50 | 0.92 | 1-2 days | medium |
| 3. lazy NZCV + setter/branch fusion | 1.40 | 1.42 | 0.88 | 2 days | medium (exactness at exits) |
| 4. registers as params/results between AOT functions (x0-x7, sp, lr, fp, nzcv) | 1.30 | 1.32 | 0.82 | 3-4 days | medium |
| 5. budget per loop/call instead of per block, inline caches on BR/BLR | 1.20 | 1.22 | 0.76 | 3 days | medium (counting exactness) |
| 6. translation-unit shape: superblocks over the 4-instruction blocks, fewer locals (159 per function, 40 v128), cheaper TLB hit sequence (tag = page base, one sub+ltu) | 1.0 | 1.0 | 0.65 | 1-2 weeks | high |

Realistic floor 0.65-1.0 ns (16-25x native, warm). Not worth building: direct map (any form), mem32 for Chrome, grouping beyond today.
Why 5-10x native is out of reach: native retires 5-6 guest instructions per cycle (0.04 ns); in wasm a guest ALU instruction is 2-3 ops = 6-9 arm64 instructions,
so even with zero overhead a guest instruction costs ~1.5-2 cycles (0.4-0.5 ns) and every load adds at least a translation. Cold start (module build/validate, Liftoff code: WindowServer
loses to the JIT cold) is a separate gap and does not move the warm numbers.
