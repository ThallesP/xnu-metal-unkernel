# More than one CPU: a design study

Written 2026-11-30 from source and existing logs. **Nothing here was built, booted or measured for it.**
Numbers quoted from elsewhere say where. Sizes in weeks are my judgement for one person, not derived.
Sections: the question, the three ways, what the code says, what halfway gets wrong, the alternatives,
what reading could not settle, the first experiment.

## The question

Multi-user boots are CPU-bound: guest load 65-92 and 0 s of real-time sleep in four runs (agent-log,
"Multi-user load"). The one host profile in the log (1500 s, machine load 10-90) splits host time:

| where | share | can a second CPU take it? |
|---|---|---|
| kwemu interpreter and decode | 49 % | yes, it is user code |
| JIT blocks | 22 % | yes, it is user code |
| kernel wasm | 21 % | only if the kernel runs on two CPUs |
| host JS | 4 % | partly |
| not in the log's list | 4 % | unknown |

So 71 % is user code. If only user code goes parallel (ways 1 and 2 below), with perfect scaling and no
new costs, the bound is 1 / (0.29 + 0.71 / N):

| CPUs | user code only | everything (ideal) |
|---|---|---|
| 2 | 1.55x | 2x |
| 4 | 2.14x | 4x |
| no limit | 3.4x | - |

These are bounds from one profile on a shared machine, not predictions. They also assume enough runnable
threads (a load of 65-92 suggests so; it does not show how much they wait for each other or for the kernel).

unkernel's Linux guest, with kwemu's SMP build, reports 1.99x on 2 and 3.93x on 4 CPUs for a pure-CPU job,
and 1.94x / 3.81x for parallel gzip, bzip2 and awk (`.agents/kwemu.md`, riscv64 guest, 16-core host,
2026-11-16). That is user-parallel work on an idle host, not macOS.

## Three ways

**Way 1: user code in Workers, kernel on one thread.** XNU keeps one CPU. When a thread is to run user code,
the kernel hands its register state to a Worker that has its own `kw_cpu`, and blocks that kernel thread (a
fiber switch) as if it waited for an event. The Worker runs `kw_run` and posts the event; the kernel
takes it, marks the thread runnable, and goes on. XNU never sees two CPUs.

**Way 2: one kernel instance per CPU, one big kernel lock.** XNU sees N CPUs. Each Worker has an instance
of kernel and kwemu on one shared memory. A CPU holds the kernel lock whenever it runs kernel code and
drops it while it runs user code or is idle.

**Way 3: full SMP.** As way 2 with no big lock: XNU's own locks and atomics do the work, as on arm64.

## What the code says

### Kernel module build
- Built without `-matomics` and with plain memory (`tools/xnu-triage/tri3.py`, `tools/xnu-node/boot-iter.sh`).
  Every atomic is a plain operation; `port/include/wasm_compat.h` defines barriers as compiler fences,
  `ldrex`/`strex` as a plain load and a store that always succeeds, `sev` as nothing. `wasm_misc.c` has
  non-atomic `__atomic_load/store/compare_exchange` and 16-byte add/sub, each "one CPU".
- Way 3 needs every object (about 980 tree and 290 port files) rebuilt with atomics and a shared memory,
  which must declare a maximum. Way 2 needs shared memory but, under one lock, no atomics except for the
  lock, the IPI words and what user code touches. Way 1 the same, less.
- unkernel's `KW_ATOMICS=1` / `--shared-memory` build and the `__wasm_init_memory_flag` dance for
  secondary instances (`.agents/kernel/smp.md`, "Model") are the working pattern. Its 16-byte exclusive
  needed a lock shared by all CPUs (`src/a64/excl.zig`).

### CPU identity
- `current_thread()` is one global in memory, `__xnu_wasm_current_thread` (`osfmk/arm/cpu_data.h`,
  `wasm_cpu.c`). It must be per instance: a wasm global, as unkernel does for `current`.
- `getCpuDatap()` is `current_thread()->machine.CpuDatap` and the per-CPU base is in the thread's
  `pcpu_data_base_and_cpu_number`, moved at the context switch (`pcb.c:351-359`). XNU's `percpu.h` has no
  `__XNU_WASM__` change. So most per-CPU data follows from the thread being right. Good news for ways 2 and 3.
- Not per CPU today: `xnu_wasm_daif` and the PAN word (`port/raw/wasm_sysreg.c`), `wasm_in_interrupt`,
  `wasm_kw_cpu_store` / `wasm_kw_regs` / `wasm_kw_pgd` / `wasm_kw_ready` (`wasm_user.c`), the trace statics there.
- The host has one register file (`host/sysregs.mjs`): MPIDR, the timer compare value, the IRQ line, `skew`.
- `osfmk/arm/cpu_common.c` and `osfmk/arm64/cpu.c`, `locks_arm.c`, `arm_timer.c`, `rtclock.c` are reused
  as they are (`port/reuse.txt`). Secondary start is stubbed: `XNUWasmPMGR` panics "one CPU; asked to
  start CPU"; `wasm_dt.c` builds one CPU.

### Interrupts, IPIs, timers, time
- Interrupts are taken only where the kernel unmasks, waits (WFI) or raises one itself (`wasm_intr.c`).
  `sendIPI` ignores its `cpu_id` and raises on the current CPU (`XNUWasmPlatform.cpp`).
- User code does not poll: `irq_pending` is NULL and `kw_run` runs up to `USER_BUDGET` (200000 instructions),
  `wasm_user.c`. An IPI or shootdown would wait that long. Way 1, 2 and 3 all need each CPU's pending word
  given to kwemu. kwemu supports this: compiled code polls the `irqp` it is called with.
- The timer is per CPU in XNU, one in the host. `WFE`/`WFI` with nothing pending **jumps the virtual clock to
  the timer** (`sysregs.idle`), also when the kernel spins on a lock through `wfe`. With another CPU running
  that is wrong: the clock may only jump when every CPU is idle, and a spin must not be an idle.
- `performance.now()` has a different origin in each Worker, so `now24MHz` needs a shared base, and XNU
  needs the counter monotonic across CPUs.
- Waiting: `Atomics.wait` (or `memory.atomic.wait32`) on the CPU's pending word, in Workers only. unkernel's
  lock waits spin 20 us, then block, with the holder kicking; its ticket locks are taken out of turn because
  a host that deschedules a CPU's thread stalls every waiter behind it (`.agents/kernel/smp.md`, "Waiting for
  another CPU"). XNU's ticket locks (`hw_lck_ticket_*`) are FIFO too, so I expect the same. Not solved here.

### Fibers and the host loop
- A kernel thread is an Asyncify fiber. The saved frames are in linear memory; Asyncify's state is a pair of
  module globals, so per instance, and the fiber records `sp`. Nothing saved refers to a host object
  (`host/kernel.mjs`, `fiber_switch`, `enter`). So a fiber saved on one instance should be resumable on
  another of the same module. **This is an advantage over unkernel's JSPI design**, where a task moves
  only where its stack can be dropped. Reading only; the one thing to prove in a small test.
- `fiber_map` (`wasm_cswitch.c`) is an unlocked open-addressed table, so it needs a lock. The fiber's state says
  suspended before the host has finished unwinding it; another CPU must not enter it until then. XNU makes the old thread runnable in `thread_dispatch()`, which
  runs on the new thread, after the unwind here, so the order may already hold; I did not check the other ways
  a thread becomes runnable.
- `fiberLoop` is one loop with one `fiberPending`. Per Worker: one loop each, a shared flag per fiber.
- Snapshots capture one fiber and one CPU's registers (`capture`). SMP needs a rendezvous.

### Page homes: the largest single problem
- The kernel has no MMU. A page mapped in the kernel **moves**: `kernel_enter()` copies 16 KiB from the page's
  home to the kernel VA and repoints every user PTE; `kernel_unmap_page()` copies it back
  (`wasm_pmap.c`). The order today is memmove, then `home`, then the PTEs, then the flush.
- With another CPU running, a store it makes through a stale translation after the memmove and before the
  flush is lost. The order must become: invalidate the PTEs, shoot down every CPU that may hold
  them **and wait for the answer**, then copy, then enter the new PTEs (break-before-make), and fault in-between
  accesses. Reads of the old home by `copyin` (`uaccess()` returns a pointer that is used after no lock), by
  `bcopy_phys`, `phystokv` and by the host (disk, GPU, network: they use the address directly) race the same way.
- The pmap lock is one simple lock, and `pv_add`/`pv_remove` drop it around `zalloc`/`zfree`. Today nothing can run
  in between except by blocking; on two CPUs the pv list can change under the caller.
- Every kernel mapping of a user-visible page thus costs a shootdown with a wait. How often that happens in a
  multi-user boot was not counted (a counter on `kernel_enter`, `kernel_unmap_page` and the lists' lengths would say).

### User TLB and kwemu
- kwemu supports several CPUs: one `struct kw_cpu` per CPU, used only by its own thread, on one shared memory,
  built with `-Dkwemu-atomics` (`include/kw_emu.h`, `src/cpu/core.zig` `smp`). Exclusives are compare-and-swaps,
  LSE atomics are wasm atomics, DMB and DSB full barriers. An ABA change goes unnoticed, as in QEMU.
- TLB flushes are the kernel's job: `kw_flush_tlb_range` on each CPU that uses the address space, with a wait.
  Our pmap flushes one CPU (`xnu_wasm_user_tlb_flush`, and `xnu_wasm_user_tlb_flush_current` for the shared
  region). XNU's pmap keeps no "which CPUs use this pmap" mask here; it would have to.
- kwemu's `jit_busy` / `flush_all` protocol lets a flush skip a CPU that is compiling. Our C must follow it;
  the fields exist in `wasm_user.c`'s copy of the struct and are not used.
- **The JIT is per CPU and per instance**: own block cache, own table, own emit buffer, compiled again in each
  thread; V8 compiles the same bytes again too. A thread moved to another CPU finds it cold. With 25-30 % of
  user instructions interpreted today, 95-98 % of them in blocks still counting to the threshold, **N CPUs
  warm up N times** unless threads stay put. This can take back a good part of the bounds above and I have
  no number for it.
- Our kwemu patches (PAuth, counter, instructions) are on an upstream checkout whose SMP build we have not run.
  Building `-Dkwemu-atomics` with them is untried.

### Memory and the rest of the port
- A shared memory's growth by one instance is seen by others, but each JS side must re-take its views. The kernel
  grows memory itself (`wasm_memory_cover`).
- File-static mutable state without any lock in the same file: 15 of the 22 port files that have some, by a
  grep that misses multi-line declarations (`fiber_map` is one it missed). Among them `wasm_amfi.c`,
  `wasm_sandbox.c`, `wasm_trustcache.c`, `wasm_disk.c`, `wasm_net.c`, `wasm_crypto.c`, `wasm_user.c`.
  Each needs a look: many are written once at boot. HFS and the rest of XNU's code are written for
  many CPUs; our edits to them, and the IOKit stand-ins, were not reviewed for it.
- Page-table words are read and written without atomics (`sv_walk`, `user_write_ptes`), and
  `_copyout_atomic*` are plain. On two CPUs a user futex word or a `ulock` compare needs a real atomic.

### Host side
- One Worker per CPU, sharing one `WebAssembly.Memory`; a module instance, function table and kwemu table each.
  Device calls (disk, network, GPU, console, HID) must come from one Worker: the OPFS handle, the GPU device
  and the network stack belong to it. Another CPU's call is a message and an `Atomics.wait` for the reply, or is
  deferred to an interrupt on CPU 0, as unkernel does for every driver.
- The page already needs cross-origin isolation and shared buffers for its input rings (`docs/any-host.md`).
- JS details that break on shared memory, by the specs as I remember them and to be checked: `TextDecoder.decode`
  and `crypto.getRandomValues` refuse views on shared buffers in browsers (`cstr`, `console_write`,
  `random_bytes` use them); synchronous OPFS reads into a shared buffer. Each has a copy as the fallback.
- `XNU_KW_STATS`, `fn_sig` (reads the table's function names), the random seed are per instance.

### Limits of engines
- Memory: unkernel saw a CPU thread cost about 100 MiB (244 to 365 MiB for 1 to 2 CPUs in its run). Our guest has
  2 GiB or more besides; on small devices more CPUs are not for free.
- Shared memory64 with the sizes we declare (8 GiB maximum, 4 GiB layout): **not checked** in Node or Chrome. The
  w32 build (Safari, phones) would need the lowering to work on a shared memory; unkernel's SMP numbers are for lowered kernels.
- `Atomics.wait` blocks in Workers, not on a page's main thread; Node allows it on the main thread.

## What halfway gets wrong

A partly SMP kernel is worse than none, because it fails rarely:
- Atomics compiled plain with two instances running: lost lock words, lost refcounts. Looks like heap corruption.
- Page moves without break-before-make: single lost writes, in user memory, under load. Nothing crashes at the time.
- Shared memory but a kernel with one `current_thread`: a CPU runs as another's thread.
- The virtual clock jumping on a spin: time passes, timeouts fire, daemons restart.
- TLB flush on one CPU only: use of freed pages. A snapshot taken with a CPU in user code: a machine that resumes
  with half its state.
- Ways 1 and 2 avoid the first item (kernel code never runs on two CPUs at once; way 2 still needs its own lock to be
  a real atomic), and way 1 the third. Neither avoids the page moves: **user code runs while the kernel moves
  pages.** That must be right in every way, and so must the flushes to every CPU.

## Comparison (my estimates)

| | size | risk | bound (2 / 4 CPUs) | what it needs first |
|---|---|---|---|---|
| Way 1, user code in Workers | 5-8 weeks | medium-high: thread state seen while off-CPU (signals, suspend, exec, `thread_get_state`, accounting), page moves, per-CPU JIT warm-up | 1.55x / 2.14x | page-move protocol, a kick word in kwemu |
| Way 2, big kernel lock | 8-14 weeks | high: CPU bring-up, IPIs, per-CPU state, waits that must drop the lock, page moves | the same | all of way 1's host work, plus XNU CPU start |
| Way 3, full SMP | 5-9 months | very high: all the above plus 980 objects with atomics, every lock-free path of ours reviewed | 2x / 4x ideal | way 2 |
| Less interpretation (JIT warm-up) | 2-4 weeks | low | at most 1.7x alone, one CPU: see below | nothing new |
| Crash loops off | done in part (make-disk, `fbd893c`) | low | unknown, not measured | a count |
| More idle-time elimination | 1-2 weeks | low | 0 in multi-user today (no idle time found) | - |

Why the fourth row: the profile's 49 % interpreter time executes about 27 % of user instructions and the 22 %
JIT time about 73 %, which is about 6 times the cost per instruction. If every user instruction cost what a compiled one does,
user time would fall from 71 to about 30 and the total to about 59 of 100, or 1.7x. It is an upper bound that
no warm-up allows, it mixes the profile of one run with the shares of four others, and "decode and validate" is
inside the 49. That is more than the 1.55x bound of two CPUs running user code only, without the SMP risks,
and it would help ways 1-3 afterwards too. The earlier JIT-threshold try (16384 against 131072) was inconclusive: one run, timing
noise of 2x. So this comparison says to look there first, not that it wins.

Not a speed item: crash loops and idle time are small or unknown in the logs I have; the four looping daemons
(apsd, cloudd, mobileactivationd, cryptexd) crashed 16-17 times each in about 16 minutes of one GUI boot's log, each a process start,
but no per-daemon CPU figure exists (two of them are off by default since `fbd893c`).

## What reading could not settle

- How much of the runnable load is parallel: threads waiting for each other, for the kernel, or for one lock.
- The real user/kernel/host split on a quiet machine, and how it changes by phase (boot, login, idle).
- How many page moves with user mappings a boot makes, and what a shootdown would cost.
- Whether an Asyncify fiber really resumes on another instance.
- Whether shared memory64 at our size works in Node 24 and Chrome, and its speed against plain memory.
- What per-CPU JIT warm-up costs for macOS. (kwemu's block table is keyed by virtual pc, per CPU; unkernel tried
  caching modules by content and found 4 % repeat.)
- What XNU does when a thread runs user code off-CPU (way 1): I did not trace every caller of thread state.
- Whether the scheduler config we build has the parts XNU uses with more than one CPU.

## The first experiment (proposed, not started)

**Count, in one multi-user boot, what share of host time is user code, kernel code and host, and how many threads are
runnable at each moment.** It decides whether any SMP is worth starting, and it costs about a day with no kernel change:
- a host hook (like the private `fiber-stats.mjs`) around `kw_run`: the time of each call, its event kind and process,
  from the host's clock; the time between calls is kernel and host; the number of runnable threads by reading
  the scheduler's run counts the kernel exports (if it exports a usable one: not checked);
- a private host copy, K2-style; same image and kernel as a control run without the hook, for the hook's cost;
- run twice on a quiet machine, with the load stated; report shares, their spread, and the runnable count's
  distribution.

Decision rule, to be fixed before running: if user time is under about half, way 1 and 2 are not worth it; if over
two thirds **and** two or more threads are runnable most of the time (say 80 % of samples), build the second
experiment; otherwise the interpreter work comes first.

Second, only if the first says yes: **two Workers running two kwemu instances on one shared memory64**, each its own
`kw_cpu`, over a synthetic user loop (no XNU at all), with the atomics build; reports speed against one
Worker and whether our engine versions allow it. About a week. Third: the page-move protocol, alone, in a
single-CPU kernel with the new order and a stress test that moves pages while user code writes them: it can be
right and slower on one CPU, and everything else needs it.
