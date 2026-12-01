# More than one CPU: the plan

Written 2026-11-30; follows docs/smp-plan.md (the study of three ways) and uses its numbers. Marks: **[T]** tested here by a
small program (tests/smp; no kernel was built or booted), **[S]** read in the source, **[I]** inferred, **[H]** listed by a helper
agent from the source and only spot-checked. Line numbers: our tree at b3d9020, XNU at work/xnu 6023558.

## Choice

**Way 2, a kernel lock, in a form that needs no rebuilt kernel objects; later the lock is dissolved (way 3).** One Worker
per CPU, each with its own instance of the kernel and kwemu on one shared memory. XNU sees N CPUs. A CPU holds the kernel lock
whenever it runs kernel code and drops it for user code (`kw_run`), idle, and waits for another CPU. Three findings make it
cheaper than smp-plan.md thought:

1. **Shared memory needs no recompile.** Objects without `-matomics` are refused by `wasm-ld --shared-memory`, but plain loads and
   stores are valid on a shared memory: `tools/xnu-link/shared_memory.mjs` changes the memory's type in the finished module. The real
   xnu.wasm and kwemu.wasm (bi-d11) so rewritten pass V8's validation, primary and secondary (data dropped, memory imported) **[T]**.
   kwemu's JIT already emits shared imports when the host sets capability 8 (`jitcore.zig:90,1582-1587`) **[S]**.
2. **"One CPU" variables can belong to the lock.** `current_thread`, DAIF, PAN and the in-interrupt flag are saved when a CPU drops the
   lock and put back when it takes it. So `current_thread()` and the 980 objects stay as they are until way 3 **[T]** (the mechanism, with
   test words). Plain "atomics" are right because kernel code never runs twice at once.
3. **Asyncify fibers move between Workers** (fpcast thunks, Asyncify, memory64, function pointers, shadow stack; 2 and 3 Workers, about
   2400 switches, same results as one) **[T]**. XNU may run any thread on any CPU; unkernel's JSPI stacks cannot.

Why not way 1 (XNU sees one CPU; user code handed to Workers): threads in user code look blocked to XNU, so priorities decay
as for I/O, quanta, `thread_suspend`, signals, `thread_get_state`, accounting and preemption all need a second implementation outside the
scheduler; none of it is of use afterwards. It shares way 2's hard parts (page moves, flushes, per-CPU kwemu and JIT, host
calls). What it saves is XNU's CPU start, which is XNU's own code and, with the lock held, one caller at a time.
Why not way 3 first: every one of the sites below must be right at once, and errors show as rare corruption. Way 2 reaches the same
place in steps that can each be tested, and a way 3 kernel can always be run with the lock on, to tell a locking bug from another.

## What it can give (bounds, not promises)

The only profiles (multi-user 2026-11-29, single-user; docs/emulator-speed-plan.md) say 71-73 % of host time is user code, 23-29 %
kernel and host. No profile of today's desktop exists. With f = 0.29 under the lock:

| CPUs | one job that alternates (Amdahl) | many independent threads (the lock as a queue, exponential model **[I]**) | the same, JIT warm-up paid per CPU, worst case **[I]** |
|---|---|---|---|
| 2 | 1.55x | 1.85x | 1.5x |
| 4 | 2.1x | 2.95x | 2.2x |
| 8 | 2.6x | 3.4x (1/f) | not computed |

- The third column: 95-98 % of interpreted instructions are in blocks still counting to the threshold. If each CPU counts alone,
  the interpreted share (28 %) doubles at 2 CPUs and can near 100 % at 4: at 11 and 3.7 ns an instruction, user code costs 1.36x and 1.9x.
- It helps **throughput of a loaded guest** (load 65-92 in first boots). A click that runs through app, WindowServer and back in turn
  is the first column at best, and gets nothing when nothing else competes.
- Every emulator speed-up lowers the bound: with user code 2x faster f is 0.45 and 4 CPUs give at most 2.2x. Then way 3 matters.
- Costs: each system call and fault adds two lock hand-overs (about ten seq_cst operations; a contended one blocks and wakes:
  8.3 and 9.4 us a hop for a lock hand-over plus idle wake-up, load 5-6, two runs **[T]**); 9 MiB of kwemu state and some 100 MiB of V8 per CPU (unkernel).

## What assumes one CPU

Under the lock means: right in way 2 as it is; must change for way 3. "Now" means: wrong as soon as a second CPU runs user code.

| where | what | when |
|---|---|---|
| **Build** `tools/xnu-triage/tri3.py` (T), `boot-iter.sh` | no `-matomics`: LLVM lowers every `__atomic_*`, `__c11_atomic_*` | lock; way 3: `wasm_compat_smp.h` |
| `port/include/wasm_compat.h:71-96` | dmb/dsb/isb compiler fences, sev, yield nothing, ldrex/strex plain, always succeed | lock / way 3 |
| `port/osfmk-wasm/wasm_misc.c:31-83` | libatomic load, store, cmpxchg, 16-byte add/sub plain | lock / way 3 (`port/smp/xnu_excl.c`) |
| `libkern/os/atomic_private_arch.h:131`, `osfmk/arm64/tlb.h:39` | dependency as acquire fence; TLBI to the host | lock / way 3 |
| **CPU identity** `osfmk/arm/cpu_data.h:54-104`, `wasm_cpu.c:10`, `wasm_init.c:77` | `current_thread` one word | lock word; way 3: wasm global |
| `port/raw/wasm_sysreg.c:30,32` (+ 84, 87) | DAIF, PAN one word | lock words |
| `wasm_intr.c:30` | `wasm_in_interrupt` | lock word |
| `wasm_init.c:87-88,211-225` | one interrupt and exception stack; boot CPU only | per CPU (bookkeeping only: no code runs on them) |
| `osfmk/arm64/pcb.c:344-360`, `cpu_common.c:889` | per-CPU base and `CpuDatap` follow the thread | right as they are |
| **User mode** `wasm_user.c:113-117` | kwemu state, registers, page-table root, ready flag: one | now: `[MAX_CPUS]` |
| `wasm_user.c:111` | kwemu's data and stack area: one stack | now: a stack per CPU (`import-nodata` exports `__stack_pointer`) |
| `wasm_user.c:190,177,398` | no interrupt word, so an IPI waits for 200000 instructions | now: `irq_pending` = the CPU's word |
| `wasm_user.c:206-229` | TLB flush only here | now: `xnu_smp_shootdown` |
| `wasm_user.c:322` | `abort_esr` looks at the page table after the fact: a spurious fault looks like a permission fault | now: an access the table now allows returns to user |
| `wasm_user.c:125-127,133` | trace state | lock |
| **pmap** `wasm_pmap.c:590-612,637-690,511` | page moves: copy, home, entries, flush | now: break before make |
| `wasm_pmap.c:501,843,879,920,1082` | entries rewritten and write-protected in place, flushed later | now: the flush waits for the others; page freed after that |
| `wasm_pmap.c:733-757,720` | a destroyed pmap's root may still be loaded elsewhere; a new one at the same address would look the same (`root != wasm_kw_pgd`) | now: the range flush covers lazy CPUs (root recorded per CPU) |
| `wasm_pmap.c:762,771` | root of "the" CPU | now: per CPU |
| `wasm_pmap.c:125,390,426-445,527-560` | one lock dropped around `pt_alloc`, `zalloc`, `zfree`; pt free list without a lock | lock; way 3: review |
| `wasm_pmap.c:323,989,1045-1075` | `phystokv`, `uaccess` pointers, page copies: home used after no lock | lock (pages move only under it); way 3: pin |
| `wasm_pmap.c:618,1245` | `wasm_alias_fails_thread`, counters | lock / way 3 |
| `wasm_copyio.c:34,55-60,77-84,139-178` | as above; PAN save and restore; `wait_if_equals` never waits | lock; way 3 |
| `wasm_copyio.c` `_copyin_atomic64` from `pcb.c:545` (`machine_thread_on_core_allow_invalid`) | a kernel address walked in the user's page table: mutex spinning is off today | way 3 |
| `wasm_misc.c:121-145` | 4 copy windows for all | lock / way 3 |
| `wasm_cswitch.c:65,108,120-210` | fiber table and counts without a lock | lock / way 3 |
| `wasm_crypto.c:343`, `wasm_trap.c:20-56`, `wasm_net.c:63,66`, `wasm_disk.c:111-123,199`, `wasm_unimpl.c:78-94`, `wasm_sandbox.c:571` **[H]** | lazy tables, static buffers, counters | lock / way 3 |
| `XNUWasmDisplay.cpp:398-706` (about 25 sites), other IOKit stand-ins not finished (the helper stopped) **[H]** | counters, callbacks and the scanout without a lock | lock / way 3 |
| **IPI, start** `XNUWasmPlatform.cpp:56-58,73,141-178,290-307` | CPU start panics; IPIs go to self; one pending word; 3 sources for one CPU | S1 |
| `wasm_dt.c:283-295`, `host/sysregs.mjs:22` | one CPU node, MPIDR | S1 |
| `cpu_common.c:433-463` | waits for a target to take a cross-call with no WFE: would hold the lock | S1: `cpu_pause()` there |
| spin waits without WFE: `lock_rw_old.c` (9 sites, if built), `locks.c:741,926`, `prng_random.c:102`, `serial_console.c:423`; `cpu_pause()` is nothing (`osfmk/arm/machine_cpu.h:63`) | as above | S1: `cpu_pause()` yields the lock |
| all other spin waits (locks, smr.c:976,1024,1131, mpsc_queue.c:41, restartable.c:449, ledger.c:1793, recount.c:242) go through `hw_wait_*`/`hw_spin_wait_until` **[H]**, so WFE (`OS_ATOMIC_HAS_LLSC` 1) | the WFE hook yields the lock | right with the hook |
| lock and cross-call time-outs | a host that deschedules a Worker, or a lock holder that yielded, looks slow | boot-args, S1 |
| **Time** `host/kernel.mjs:94`, `host/sysregs.mjs:49-52,123-135` | `performance.now()` differs per Worker; one deadline; WFE/WFI jump the clock | S1: `host/smp/clock.mjs`; jump only if all idle |
| `sched_prim.c:3022` | panics on time going backwards | clock keeps a shared maximum **[T]** |
| **Host** `host/kernel.mjs:87` `fiberPending`, 88, 93, 106, 261, 290, 411, 460-520 | one fiber loop, sysregs, JIT tables, seed, capture | one `createKernel` per Worker, snapshot by rendezvous |
| `web/worker.mjs:66,93-119,201-264,326-371`, `host/gpu.mjs:210,235` **[H]** | disk handle, frame, rings, GPU, network belong to one Worker; GPU read-backs need its event loop | calls go to CPU 0 (`host/smp/rpc.mjs`); it drops the lock while it yields |
| `host/kernel.mjs:77-83,145,216,310,339` | TextDecoder, getRandomValues on guest memory (browsers refuse shared) | branch `smp`: copies |
| `web/worker.mjs:93-94` | OPFS sync access with a shared view: allowed by the standard as I remember it; not tried | S0, in Chrome |
| `wasm_pmap.c:147`, `wasm_init.c` (T) | `memory.grow`: all grown at boot (`wasm_pmap_bootstrap`), so before other CPUs exist; an 8 GiB shared memory64 is made and grown in Node 24 **[T]** | fine |
| **kwemu** `-Dkwemu-atomics` (build.zig:51) | without it LDXR/STXR, LSE, DMB, LDAR/STLR are plain; with it real | S2 |
| `ldst.zig:36-59` | our LDAPUR/STLUR use plain accesses also with atomics: on an ARM host no acquire/release | S2 (patches/kwemu owner) |
| `jitcore.zig:1784,1823` | modules hold block and op numbers: not the same bytes on two CPUs, so V8 cannot share them; counts are per CPU | S3 |
| `jitcore.zig:1559` | shared import by host capability, atomics by build: both or neither | S2 |
| **Kernel and user share memory** `IODataQueue.cpp:179-250`, `IOSharedDataQueue.cpp:229-385`, `commpage.c:1001-1072`, `channel_ring.c:456-744`, libdispatch `firehose_buffer.c` (built in; logd maps it), `vm_reclaim.c` (copyio) | plain stores without order, plain RMW against user atomics on another CPU | S2: these files with `-matomics` (they link with the rest: no `--shared-memory` at link) |
| ulock, psynch, kevent words | read under the lock, user stores before its system call: ordered by the lock | fine |

## The protocols (written: port/smp)

- **Kernel lock** (`xnu_smp_lock`): a word and, for the blocked, their own pending words (so a blocked CPU 0 still answers host calls). A release
  kicks one waiter; after 4 takings in a row a CPU lets others have it (without that, a CPU moving pages in a loop took the lock about 100
  times per turn of the others and the test took 13 s instead of 0.16 s **[T]**). It is not first come, first served, as unkernel found necessary.
- **Where it drops**: `kw_run`, WFI, WFE and `cpu_pause()`, host event-loop yields. Later (S4): preemptible points when someone waits, long host calls.
  Safe at any call where XNU may be preempted: XNU's data is protected by its own locks there, and a plain "atomic" has no call inside.
- **Pending word** per CPU: kwemu's `irq_pending`. IPI, deferred IPI and device bits go to the kernel; FLUSH, KICK and RPC are
  answered without the lock.
- **Shootdown** (under the lock): clear entries, fence, bump each target's request, wait while it is in user code and has not answered; a CPU
  outside user code is not waited for, and flushes everything before it goes back. kwemu's `jit_busy`/`flush_all` window is honoured.
- **Page move**: entries 0, shootdown, copy, home, new entries. A user CPU that faults in between waits for the lock and retries.
  Test: CPUs add through cached translations while another moves the pages: 0 lost in the plan's order; 117,601-144,751 of 6 M lost in today's
  order, 2.8-2.9 M with no shootdown **[T]**. (Only moves and protections wait; a kernel mapping of a page without user mappings needs nothing.)
- **Idle and virtual time**: idle CPUs block in `memory.atomic.wait32`; the last one may jump the clock to the earliest deadline.
- **Fibers**: XNU makes the old thread runnable in `thread_dispatch()` on the new thread (`sched_prim.c:3326`; a thread that is woken
  before that keeps TH_RUN and is put on a queue there) **[S]**, after the host has finished the unwind. With the lock there is also nobody to run it.

## Stages and gates

Agent-hours are estimates for one agent, machine time included; past estimates in this project were often low. Each stage is off unless
asked for (a build flag and `?cpus=N`), and the one-CPU build must be the same code at each: objects that differ from before only in
`__LINE__` constants (compile both with `-D__LINE__=7` and `cmp`; wasm_pmap.c needs unique lines: its differing bytes are counted instead).

| stage | content | gate | hours |
|---|---|---|---|
| **M** measure | one desktop boot with counters (below) | numbers; stop rule | 4-6 |
| **S0** shared memory | rewritten kernel and kwemu, host copies (branch `smp`), one CPU | boots as now in Node and Chrome (memory64 and w32): guest suites, disk, GPU, snapshot; host CPU on the fixed single-user mix within noise (ABBA, 5 pairs), JIT on; OPFS on shared views | 8-14 |
| **S0b** (parallel, for S5) | all objects with `wasm_compat_smp.h` + `-matomics`, memory not shared | boots; no trap on an unaligned atomic; cost measured | 8-12 |
| **S1** second CPU | DT, PMGR start, per-CPU IPI words, timers, clock, lock hooks, `cpu_pause`, RPC; CPU 1 runs idle and kernel threads only (`thread_bind` test, no user code) | boots to a shell with cpus=2, 1000 IPIs and cross-calls each way, 2 h idle + load without a lock time-out; hopping kernel threads (checksum job) under random binding | 30-50 |
| **S2** user code on CPU 1 | `kw_cpu` per CPU, shootdowns, page-move order, kwemu atomics, `-matomics` for the shared-memory files | guest races and litmus below, all suites under the fuzz (20 seeds) at cpus=2, 8 h soak; a CPU-bound pair near the model | 40-70 |
| **S3** N CPUs | 4 CPUs, scheduler, JIT hotness shared (one count per block, compiled on all) | multi-user suite at 1, 2, 4 CPUs; speed on the loaded boot | 20-40 |
| **S4** desktop | GPU, display, input with CPU 0 yields; lock dropped at preemptible points and in disk calls | desktop on Chrome, 10 boots, apps; frame rate not lower than 1 CPU when nothing competes | 25-50 |
| **S5** way 3 | lock removed by subsystem: pmap first, then port files, atomics build | S2's tests without the lock; months, decided on S3's lock counters | 150-300 |

S1 to S4 about 115-210 hours, S0 and M 12-20. Order of value: M decides; S0 is cheap and everything needs it.

### Tests that prove correctness
- **S0**: the suites above unchanged. An A/B of the same kernel only; `cmp` for the one-CPU build.
- **Protocol tests** (`tests/smp`, seconds): lock, yields, idle, RPC, clock, page moves with two controls that must fail, fibers across
  Workers. Any change of port/smp runs them at 2, 4, 8 CPUs and many seeds. So far only 3 CPUs, seed 1 (10 of 10 pass, 1.2 s): the sweep of
  2, 4 and 8 CPUs by 5 seeds was refused by the permission check while others measure, and has not been run.
- **Randomized scheduling**: `XNU_SMP_FUZZ=seed`: random spins before the lock, random lock drops at allowed points, random binding of
  threads at wake-up, forced KICKs and IPIs, USER_BUDGET of 1-2000 instructions. All guest suites run under 20 seeds.
- **Race detection** (the ThreadSanitizer idea where there is no tsan): a build in which lock-guarded words are checked: (a) ownership
  asserts in port/smp (done: unlock and shootdown by a non-holder fail); (b) for S5, shadow words for port data (pmap, fiber map, pv
  lists, statics in the table above) with the last CPU and whether it held the named lock, reported on conflict; (c) XNU's own `LCK_*_ASSERT`,
  `LOCK_GRP` checks (they need a config switch that is not built today; not checked).
- **Lock order**: record (held, taken) pairs of `lck_grp` in a debug hook of `lck_mtx`/`spin`/`rw`; a cycle fails (way 3).
- **Guest races** (tests/guests): N threads, each on one CPU: fork/exec/exit storm, mmap/munmap/mprotect/COW against reads and
  writes, vm_remap and IOKit maps (page moves), signals and `thread_suspend`, pthread mutex/cond/rwlock, ulock, mach_msg ping-pong,
  kqueue, socketpairs; LSE/LL-SC counters; litmus tests (SB, MP, LB, IRIW) with DMB and LDAR/STLR; sums checked.
- **Soak**: 8 h at 4 CPUs with the fuzz on, comparing each suite's output with the 1-CPU run.

## Written and compiled (nothing runs in the kernel)

- `port/smp/xnu_smp.{c,h}`, `xnu_excl.c`: lock, context words, IPIs, idle, user windows, shootdown, exclusive monitor. Compiled
  with `-matomics`, linked and run in Workers; `port/include/wasm_compat_smp.h` (real atomics). 14 of 14 XNU files that use atomics most
  (locks, smr, zalloc, sched_prim, ledger, ipc_kmsg, ...) compile with it, 678 atomic instructions in them.
- `tools/xnu-link/shared_memory.mjs`, `build-smp.sh`; `host/smp/` (Worker pool, host-call RPC, clock, layout), imported by nothing.
- Branch `smp` (work/smp-tree): `host/kernel.mjs` copies shared views and sets capability 8, `boot-iter.sh` XNU_SHARED_MIB. **Not run.**
- LLVM 18 notes: C variables in wasm globals (`address_space(1)`) are miscompiled on wasm64 (some uses become memory accesses,
  wasm-ld rejects the object): the per-CPU globals are in assembly.

## First measurement (2 h of a quiet machine)

1. **One desktop boot on the current kernel with counters**, host side: time in `kw_run` by event kind and by process; time between; the number
   of runnable threads sampled every 10 ms (kernel exports exist for the pset run counts: not checked); calls of `kernel_enter`,
   `kernel_unmap_page` with `pv` not empty; `pmap_protect` ranges. Control without the hook.
   Rule set now: user time under half, or fewer than 2 runnable threads in over half of the samples while the user waits: stop, do the
   emulator first. Page moves with user mappings over 10,000/s: the move needs a redesign (pin, or lazy copy) before S2.
2. **S0 A/B**, the same kernel on a plain and a shared memory, JIT on and off: the cost of shared memory64 in V8 is unknown and
   decides S0's gate.

## Not proven, and open risks

- Shared memory64 speed in V8 (bounds checks differ); the w32 kernel on a shared memory: only its module was rewritten.
- A kernel and kwemu on shared memory have not run at all. XNU's CPU start under our `sleh`/WFI: not run.
- Per-CPU JIT warm-up (kwemu's threshold is per CPU): the worst case above takes most of the 2-CPU gain.
- The lock: f = 0.29 is from one profile; lock waits are not modelled for long holders (page-out, decompression, disk I/O at 16 KiB per call).
- Host weak memory order on user/kernel shared memory (the table's last rows): every lock-free protocol between guest kernel and user
  must be found; a missed one fails rarely. The list is from a search, not a proof.
- Guest code written for real ARM with missing barriers now runs on real ARM order: that is correct, but it is new to this machine.
- Time-outs (spin locks, cross-call ack) when a Worker is descheduled by the host; phones have few fast cores.
- Snapshots need all CPUs idle (rendezvous) and no RPC in flight; not designed beyond that.
- GUI latency may get worse: CPU 0 owns the GPU and the event loop and also runs kernel code; S4 may need a device Worker.
