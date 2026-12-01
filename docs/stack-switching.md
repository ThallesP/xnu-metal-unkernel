# Stack switching instead of Asyncify? (study, 2026-12-01)

Read-only study plus small measurements. No kernel build, no guest boot, at most two jobs, shared machine (load 4-6).
Kernel: `work/bi-d17` (`xnu-noasync.wasm`, `xnu.wasm` = fpcast-emu + Asyncify + `-O1`, `xnu32.wasm`). One extra module made by
`wasm-opt` from the existing `xnu-noasync.wasm` (about 3 s): **`xnu-fp-O1.wasm`** = the same steps minus `--asyncify`
(`--fpcast-emu --pass-arg=max-func-params@16 -O1 -g`). Against it, the cost of Asyncify is measured with nothing else changed.
Tests and scripts: `tests/stack-switching/` (README there). Marks: **measured**, **derived** (arithmetic on measured), **guess**.

## Answer in six lines

1. JSPI is shipped and works with memory64 in Chromium 159, Firefox 159, WebKit 26.6 (the Playwright builds here), Node 24 and 26; not in Node 22. It
   gives one native wasm stack per kernel thread, a switch costs 60-80 ns and does not grow with depth. Core stack switching (typed continuations) is
   **behind a flag** (`--js-flags=--wasm-wasmfx` in Chromium 159, `--experimental-wasm-wasmfx` in Node 26) and absent in Firefox and WebKit; its
   symmetric `switch` works in Chromium 159 (13 ns) and aborts in Node 26 ("unimplemented code").
2. Asyncify's instrumentation is 59 % of the instructions and 57 % of the code bytes of `xnu.wasm`; 83 % of its functions carry it.
3. What that costs at run time is **0 % in leaf loops, +15..+43 % in call-heavy functions** (microbenchmarks, Node 24 and 26). The kernel is 4-9 %
   of the desktop's guest-thread CPU, so removing Asyncify entirely gains **about 0.4-3 % of the desktop's CPU** (derived, upper bound 4 %);
   kernel-heavy single-user mixes (fork/exec/shell) gain more, my estimate 8-15 %. The switches themselves are not the cost (about 0.2-0.4 % CPU).
4. Switching breaks **snapshots** (an engine stack cannot be saved) and **fiber migration between Workers** (smp-plan-2 way 3). That alone decides it.
5. Cheaper cuts by call graph are small: the may-block set is 78 % of all functions and 94 % of code bytes because mutexes, allocation and
   preemption points can all sleep. A removelist of the four fatal-path functions gives -4 % of instrumented bytes.
6. Not now. If wanted later, the smallest experiment is a host-only JSPI fiber loop on `xnu-fp-O1.wasm` (no kernel build), one churn A/B.

## 1. What the engines have

### Versions found (all run here)

| engine | V8 / build | JSPI (`Suspending`, `promising`) | memory64 + JSPI | core stack switching (wasmfx) |
|---|---|---|---|---|
| Node 22.23 | 12.4 | **no** (flag exists, old API, `typeof WebAssembly.Suspending` is undefined) | - | no |
| Node 24.22 | 13.6 | yes, default | yes | flag `--experimental-wasm-wasmfx` accepted, but this encoding is rejected ("Invalid opcode 0xe2"): older encoding, not usable |
| Node 26.12 | 14.6 | yes, default | yes | `--experimental-wasm-wasmfx`: `cont.new`, `resume`, `suspend` run; `switch` validates, **aborts when executed** |
| Chromium 159.0.8154.6 (Playwright 1255) | - | yes, default | yes | **`--js-flags=--wasm-wasmfx`**: all of the above incl. `switch`. Without it: "core stack switching not enabled". `--enable-experimental-webassembly-*` flags change nothing |
| Chrome 158 (owner's) | - | not run | - | not run |
| Firefox 159 (Playwright 1572) | - | yes | yes | no (`WebAssembly.validate` false) |
| WebKit 26.6 (Playwright 2388) | - | yes | yes | no |

**measured** (`other.mjs`, `chrome.mjs`, `fxrs.mjs`). "memory64 + JSPI" = a memory64 module with an i64-argument `Suspending` import and a
`promising` export, run to completion. I did not look for an origin trial for wasmfx; none is needed for the flag. Whether it ships by default
is not known to me: do not plan on it.

### JSPI as a basis for kernel fibers

How it fits our C side: `Switch_context` calls `xnu_host.fiber_switch(from, to)` and expects the call to return when the thread is scheduled
again. That is exactly a `Suspending` import. Each kernel thread would be one `WebAssembly.promising(xnu_wasm_fiber_entry)` call on its own stack;
the host's handler for `fiber_switch` records `to` as next, returns a promise that resolves when `from` is picked again, and settles `to`'s
promise (or starts it). A switch is therefore *through JS*: suspend (JS handler, promise) and a microtask to resume. It cannot be done
wasm-to-wasm with JSPI alone.

- **Switch cost**, 2 fibers ping-ponging, net of the cost of the recursion itself (a no-switch baseline run of the same function): **measured**
  (`node.mjs`, 20,000 iterations, best of two; Chromium via `chrome.mjs`)

  | wasm frames between the entry and the switch | 0 | 16 | 64 | 256 |
  |---|---|---|---|---|
  | JSPI ns per switch, Node 24 | 76 | 62 | 64 | 69 |
  | JSPI, Chromium 159 | 61 | 48 | 37 | 47 |
  | Asyncify (unwind, host loop, rewind), Node 24 | 89 | 233 | 760 | 2640 |
  | Asyncify, Chromium 159 | 116 | 220 | 704 | 2554 |

  JSPI is flat in depth; Asyncify costs about 10-12 ns per frame (it copies every frame's locals out and in). Node 26 equals Node 24 within 5 %.
  Our deepest saved stack was 18,084 bytes (agent-log, [fibers]); typical blocked threads are well below, so about 0.3-1 us per Asyncify
  switch against about 0.1 us for JSPI **(guess for the depth)**. A desktop-ish run switches 2,200-3,500 times a second (`[stat]` lines of
  work/perf, one run, 134,596-207,624 per 60 s): **0.1-0.4 % of the CPU with Asyncify, 0.03 % with JSPI (derived)**. Switch cost is not the reason to move.
- **Count and memory**: 100,000 suspended JSPI stacks at once worked (Node 24 and 26, Chromium 159): about 12.6 KB RSS each and about 4 us to
  create. The 2,000-2,800 thread limit is 40x below. Default virtual stack 984 KB (`--wasm-stack-switching-stack-size`; a `--wasm-growable-stacks` flag
  exists). A simple recursion reached 20,000 frames and failed (`RangeError`) at 50,000: that is the 984 KB, not a count. The kernel's C stack is the
  shadow stack in linear memory, so the native stack holds only return addresses and spilled locals. Side gain: the 64 KiB wired fiber
  allocation per thread (`FIBER_BYTES`, used at most 18 KB) would no longer need a save area (the allocation stays for the guard-slot reason).
- **Traps and exceptions**: a trap after a resume rejects that fiber's promise only; a sibling fiber keeps running (**measured**). A JS exception
  thrown by the handler (or a rejected promise) arrives in wasm as an exception at the import call, and unwinds the fiber's stack. The kernel has no wasm
  EH, so it just ends the fiber. `fiber_restart` (abandon the stack) must become "reject the pending promise with `FiberRestart`".
  **Do not abandon a suspended stack**: 20,000 never-settled JSPI calls left +320 MB per round after `gc()` (Node 26.12, 4 rounds, not reclaimed);
  the same for 100,000 dropped continuations (+1.6 GB per round, wasmfx). Every thread must be run to its end.
- **JS frames**: a JS frame between the `promising` entry and the `Suspending` import makes the suspension fail. Kernel -> kwemu -> kernel stays wasm to
  wasm if the host does not wrap `kw_run` in JS; today's stats and trap wrappers would have to be off on this path.
- **Starting a fresh fiber inside the handler nests**: calling the `promising` entry from the `fiber_switch` handler runs the new stack inline, its first
  switch calls the handler again, and so on: 2,000 chained fresh starts overflowed the main stack. Start fibers from a microtask (`queueMicrotask`);
  2,000 fibers then ran fine (**measured**, `nest2.mjs`).
- **`__stack_pointer`**: it is one module global. The handler must set it from the resumed fiber's record after its `await`, just before it returns to wasm
  (today `enter()` sets it before the rewind).
- **Workers**: JSPI works in Workers. A suspended stack belongs to its instance and isolate: it cannot be sent anywhere (a continuation cannot even be returned to JS:
  Node 26 aborts with "Unexpected instance type" when an export returns one). So a thread that blocked on Worker A resumes on Worker A.

### Core stack switching (typed continuations)

- Works as the spec says: `cont.new`, `resume (on $tag ...)`, `suspend`; the scheduler can live in wasm; no JS in the switch.
  `switch` is the symmetric transfer a kernel wants (one stack switch instead of suspend + resume).
- **measured**, same two-fibers test, net of recursion: resume+suspend pair **16-36 ns** (Node 26: 29, 35, 35, 36; Chromium: 16, 24, 13, 34 for depths 0, 16, 64, 256);
  `switch` in Chromium 159 **3-24 ns** (6, 3, 7, 24). 300,000 live continuations: about 11-17 KB RSS each, 3.1 us to create.
- Not shippable: flag only; Firefox and WebKit have no support; Node 24 cannot run the current encoding; Node 26's `switch` aborts.
  Continuation values cannot reach JS or another Worker. Same rule for abandoned continuations as above (not reclaimed).
- Not tested: memory64 together with wasmfx (no reason to differ), traps/exceptions through `resume` (spec: they propagate to the resumer).

### Snapshots (the part that decides)

Our snapshot = linear memory + the next fiber + host state. It works because every blocked kernel thread is *data in linear memory* (Asyncify save area,
`struct wasm_fiber`), and `capture()` insists on `asyncify_get_state() === 0`. With JSPI or wasmfx the blocked threads are engine objects:
**no API reads, copies or recreates a suspended stack**. A resumed machine would need every thread to be at a point where its stack can be
rebuilt from memory: that is only true of threads blocked with a continuation or not yet started, and a boot has 576+ threads, 96,748 saves of
which most are plain `thread_block`. So a JSPI/wasmfx kernel has **no snapshots**; a snapshot taken from an Asyncify kernel only resumes on an
Asyncify kernel. The product (one committed snapshot, instant start) needs the Asyncify kernel; a second build would be extra, not instead.

### SMP

smp-plan-2 way 3 relies on a fiber saved in shared memory by one Worker being rewound by another (tested with 2-3 Workers, 2,400 switches). Engine stacks
cannot move. The only fit would be thread-to-CPU binding after the first run (XNU `thread_bind` for every thread), which changes the scheduler's behaviour
and load balancing: not a port detail. Safari/Firefox/Node versions: see the table; the Asyncify kernel runs everywhere, including Node 22.

## 2. What Asyncify costs now, measured

### Instrumentation in the built module (`work/bi-d17`, `-O1` after asyncify)

| | `xnu-fp-O1.wasm` (no Asyncify) | `xnu.wasm` (Asyncify) | factor |
|---|---|---|---|
| file | 16,187,976 | 29,691,808 | 1.83 |
| code section | 10,365,784 | 23,853,463 | 2.30 |
| instructions (`wasm-opt --metrics`) | 4,603,742 | 11,214,159 | 2.44 |
| locals (`[vars]`) | 86,252 | 164,927 | 1.91 |
| brotli -q9 / gzip -9 / zstd -19 | 4.55 / 5.16 / 4.27 MB | 6.57 / 8.16 / 6.11 MB | 1.44 / 1.58 / 1.43 |
| Liftoff compile, eager (Node 24 `--no-wasm-lazy-compilation --liftoff-only`) | 100 ms, RSS +113 MB | 187 ms, RSS +235 MB | 1.9 / 2.1 |
| TurboFan compile, eager (`--no-liftoff`) | 2.7 s, RSS +240 MB | 7.9 s, RSS +674 MB | 2.9 / 2.8 |

**Instrumentation is 6.61 M of 11.21 M instructions (59 %) and 13.49 MB of 23.85 MB code (57 %).** Before `-O1` the Asyncify output was 51.7 MB.
Added per category (async minus fp): GlobalGet +1.06 M (10 k -> 1.07 M), If +446 k, LocalGet +953 k, LocalSet +682 k, Const +695 k, Binary +660 k, Unary +493 k,
Block +435 k, Load +431 k, Store +312 k, Break +202 k, Drop +151 k, Return +27 k. (Calls themselves are unchanged: 191,865 -> 191,951; `call_indirect` 18,696.)

**Sites.** One import is asyncified (`xnu_host.fiber_switch`, called by `Switch_context` only). The pass instruments every function that can reach it:
- per instrumented function: a rewind prologue (`if (state == 2)` reloads the saved locals and the call index), every stretch of normal code guarded by
  `if (state == 0)`, and after each call that may unwind a check `state == 1` with a block that stores the live locals and returns. The state is one global
  (`global$8372`), referenced 702,897 times, about 23 per instrumented function;
- **30,409 of 36,819 functions (82.6 %) carry it** (36,819 = 30,875 original + 5,944 added by fpcast-emu, thunks and helpers, plus 5 Asyncify exports; a thunk is instrumented with its target),
  and they hold 23.34 MB of the 23.85 MB (97.9 %) of body bytes. 6,410 functions do not (510,998 bytes, mostly tiny leaves);
- 191,951 direct call sites and 18,697 `call_indirect` sites are potential unwind points.

### Run-time cost without a boot: kernel functions called from a harness

`tests/stack-switching/kernel-bench.mjs`: instantiate the real kernel modules with stub imports, never run `xnu_wasm_start`, call exported pure functions on a
scratch region of linear memory. 40 warm-ups, best of 60 timed calls, ABAB twice, load 4-6, same results (checksums equal) in all three modules.
Time in ms; **measured**.

| call | Node | no asyncify, no fpcast | fpcast + `-O1` | Asyncify + `-O1` | Asyncify vs fpcast |
|---|---|---|---|---|---|
| `snprintf` x 1000 (calls `__doprnt`, indirect putc) | 24 | 0.127 | 0.185 | 0.265 | **+43 %** |
| | 26 | 0.092 | 0.098 | 0.137 | **+40 %** |
| `qsort` 4096 u32 (indirect compare) | 24 | 0.291 | 0.300 | 0.344 | **+15 %** |
| | 26 | 0.216 | 0.217 | 0.291 | **+34 %** |
| `ccdigest` sha256, 1 MiB (instrumented wrapper, leaf compress) | 24 | 2.40 | 2.41 | 2.40 | 0 |
| `crc32` 1 MiB (not instrumented) | 24 | 2.13 | 2.13 | 2.13 | 0 |
| `lz4raw_encode_buffer` 256 KiB (instrumented, loop inside) | 24 | 0.057 | 0.063 | 0.060 | 0 (noise) |

Reading: instrumentation costs where calls are dense (a third of the time of `snprintf`); the long loops of copy, hash, compress and zeroing do not pay. The
fpcast step is engine-dependent (+46 % on `snprintf` in Node 24, +6 % in Node 26): not part of this study, but it is as big as Asyncify in Node 24.
I cannot call the real hot kernel paths (vm_fault, mach_msg, pmap) without a boot; those are call-dense, so the first two rows are the better guide.

### CPU share in the desktop profile (derived)

docs/perf-profile.md: kernel wasm is **4-9 %** of the guest thread in every phase (d3: 8.6, 6.5, 5.4 %), flat: no function above 0.5 %. User code and kwemu are
80-89 %. If instrumentation is 10-30 % of the time of kernel wasm (the span of the rows above, weighted toward the leaf-heavy ones) the desktop pays
**0.4-2.7 % of the CPU** for it, and 3.9 % at the extreme (9 % x 43 %). Adding the 0.1-0.4 % of switch cost: **removing Asyncify entirely gains 0.5-3 % of a desktop run.**
For single-user kernel-heavy mixes the perf fork measured `-O1` after Asyncify alone at CPU -19 % (churn), -29 % (shell mix): the kernel is a large share there.
If instrumentation is a third of what is left, the remaining gain is **8-15 % (guess)**. Neither number was measured by running a JSPI kernel.

Code-size effect: download +2.0 MB brotli (+44 %); first-use compile of each function about 2x (Liftoff) and 2.9x for the hot ones that tier up; native code and
icache footprint 2-2.8x for what runs. Since a boot touches a fraction of the kernel (the profile's top function is below 0.5 %), the working set effect is the
instrumented code of the *hot* functions, which I could not size without a boot (**unknown**; the `kern.wasm_prof` sampling would give the hot-function list).

## 3. Cheaper ways to cut Asyncify

Method: `wasm-objdump -d xnu-noasync.wasm` -> awk -> edges (`F idx`, `C idx callee`, `I idx type`), the call graph of the 30,875 functions
before fpcast; blockers = callers (transitive) of `xnu_host_fiber_switch`; indirect calls follow Asyncify's rule (any `call_indirect` may unwind). Script `callgraph.py`.

| set | functions | share of 30,875 | code bytes (noasync) |
|---|---|---|---|
| callers* of `fiber_switch` by **direct** calls (what `asyncify-ignore-indirect` keeps; unsafe) | 21,773 | 70.5 % | 11.36 MB (95.8 % of the default set) |
| default Asyncify: + every function containing `call_indirect` (5,395) and their callers | **23,982** | 77.7 % | 11.86 MB (94.4 % of all code) |
| indirect refined by the callee's signature (call_indirect of type T reaches only table functions of type T) | 23,972 | 77.6 % | - |
| default minus `panic`, `assfail`, `__xnu_wasm_fatal_trap`, `OSMetaClass::reservedCalled` as removelist | 21,459 | 69.5 % | 11.37 MB (-4.1 %) |
| the same + ignore-indirect | 18,632 | 60.3 % | 10.70 MB (-9.8 %) |

(The built module has 30,409 instrumented functions: these 23,982 plus the fpcast thunks of table functions that can block.)

- Only one direct caller of the import exists (`Switch_context`), and 21,773 functions reach it: `lck_mtx_lock`, `zalloc`/`kalloc` with waiting, `thread_block`, and the
  preemption points (`_enable_preemption` -> `kernel_preempt_check` -> `ast_taken_kernel` -> `thread_block_reason`; `printf` and `_os_log_internal` reach
  it that way) all can sleep. Removing `ast_taken_kernel` and `thread_preempted_in_kernel` as well changes nothing (21,457): the other routes remain.
- **Refinement by type does nothing**: 185 of 201 `call_indirect` signatures have a blocking table function, 7,573 of 9,586 address-taken functions can block.
- **Fatal paths**: `panic` reaches `thread_block_reason` only through `panic_trap_to_debugger > kdbg_dump_trace_to_file > ... > thread_set_eager_preempt`, a trace dump
  that a halting machine never needs to switch for **(to verify in the port before use)**. Removing `panic`, `assfail`, `__xnu_wasm_fatal_trap`,
  `OSMetaClass::reservedCalled` drops 2,523 functions, 4.1 % of the instrumented bytes: `--pass-arg=asyncify-removelist@panic,assfail,...`; relink with
  `tools/xnu-link/opt-kernel.sh` (about a minute, not run). Those functions are cold, so the run-time gain is about zero; it is a size cut.
- `asyncify-ignore-indirect` is not safe here: thread continuations, VNOP/IOKit/MIG dispatch and `thread_call` all block through function pointers. A wrong list
  corrupts silently unless built with `asyncify-asserts`; asserts are a test-build tool (they add code), and a coverage-derived `asyncify-onlylist` (instrument only what a boot
  saw on stacks) would pass the tests that exercised it and trap on the first rare path elsewhere. **Useful as an experiment to get the best case** (how much faster is a
  kernel instrumented only where stacks were seen): needs one boot recording the functions on the stack at each switch; I did not do it.
- Lever not tried: Asyncify's cost sits in the hot call-dense functions (locks, zone allocator, VM, IPC). Making the *fast paths* uninstrumented (a lock that is free
  never sleeps) would need source changes (split slow paths out and call them through an asyncified wrapper), a per-function kernel-port job; the call graph says which hubs
  to start with, but I found no hub whose removal drops more than 1.8 k functions, apart from the fatal ones above.
- `-O2` after Asyncify was measured no better (agent-log, perf fork).

## 4. Judgement

**Best case (Amdahl).** Kernel wasm 4-9 % of CPU (desktop), instrumentation 10-30 % of it, switch cost 0.1-0.4 %: the whole of Asyncify is **0.5-3 % of a desktop run** (4 % at the
extreme). That is 1.005-1.03x. docs/emulator-speed-plan.md section E counts "Kernel and host" at 24.5 % + 4 % and a 2x on all of it as 1.16x; Asyncify is a fraction of the kernel part of that, so
"Asyncify to JSPI" there is worth a few percent, not a step. Kernel-heavy single-user
work (login storm, fork/exec, shell scripts) is where it shows, 8-15 % **(guess)**. Memory: the 64 KiB per thread allocation could shrink; 576-2,800 threads = 36-180 MB of wired guest memory
(only if the guard-slot layout is changed too). Download -2 MB brotli.

**What breaks.**
1. Snapshots: none from a switched kernel (section 1). They are the product's fast start.
2. SMP: fibers pinned to the Worker that started them (smp-plan-2 way 3 is gone).
3. Fiber abandonment must become unwinding (leaks otherwise); `fiber_restart`, thread termination and `thread_terminate_self` paths need to end the stack, not drop it.
4. JS frames are forbidden between entry and switch point; fresh fibers start from a microtask; `__stack_pointer` restore; the stats/trap wrappers around `kw_run` must not be JS.
5. Browsers: JSPI is in Chromium 159, Firefox 159, WebKit 26.6 and Node 24/26, **not Node 22** (tests/CI that still run it keep Asyncify). Core stack switching: flag only in V8, missing elsewhere.
6. memory64: fine with JSPI (tested incl. i64 imports/exports); wasmfx plus memory64 untested.
7. Two kernels to maintain (Asyncify for snapshots and Node 22, JSPI for speed) unless one is dropped.

**Smallest experiment (about a day, no kernel build).** The C side needs no change: `xnu-fp-O1.wasm` exists (3 s from `xnu-noasync.wasm`, made above in the scratchpad; `opt-kernel.sh` without `--asyncify` makes it for
any build). Add `fiberLoopJspi` to `host/kernel.mjs`, chosen when the kernel has no `asyncify_start_unwind` export (kernel.mjs:598 already tests for it): `fiber_switch` as a `Suspending` handler
(`await` the target's turn, set `__stack_pointer`), `xnu_wasm_fiber_entry` as `promising`, fresh fibers started from `queueMicrotask`, `fiber_restart` by rejecting, snapshots refused. Then: tests/guests 5/5, and
the perf fork's ABBA on the churn and shell mixes (4 runs a side) plus one desktop CPU profile. Decide on the numbers: go on only if single-user churn gains >= 10 % and the desktop >= 2 %.

**Now or later.** Later, and probably never as the replacement: the desktop gain is under 3 %, and the loss (snapshots, SMP) is larger than the gain. Do instead, cheaply: (1) the removelist for the fatal
paths when the next kernel is linked anyway (-4 % bytes, no run-time effect); (2) keep `-O1`; (3) run the host-only JSPI A/B above only if a kernel-heavy workload becomes the target (CI wall time,
login storm), as an opt-in build. Revisit if wasmfx `switch` ships by default (13 ns, no JS, and it may come with a way to serialize or at least inspect continuations; today it has neither) or if
snapshots stop being needed.

## Not measured

Real kernel hot-path cost without a boot; instrumented share of the hot working set; JSPI in an actual kernel boot (fiber start, thread exit, kwemu re-entry, GPU/net async paths); Chrome 158; whether a wasmfx
origin trial exists; wasmfx with memory64; the exact per-frame saved size of kernel stacks (so the Asyncify switch cost at kernel depth is a guess); the leak behaviour of abandoned stacks on other V8 versions.
