# The wasm machine layer: what it has to provide

Source: the trial link of every machine-independent XNU object for wasm64
(`scripts/xnu-triage-all.sh`, report in
`tools/xnu-triage/results/2026-11-28-link-report.md`): **953 objects, 738
undefined symbols.** 597 of them are what the arm64 machine layer defines
today; that list, grouped by the arm64 file that defines each symbol, is the
work plan below. Line counts are the arm64 originals, for scale.

The layer lives in a new `osfmk/wasm` (+ `pexpert/wasm`, `bsd/dev/wasm`),
compiled with `-D__XNU_WASM__`. XNU still sees `__arm64__` for types and
headers (see `port/include/wasm_compat.h`), so most arm64 *headers* keep
working; it is the arm64 *.c/.s* files that get replaced.

## Model

- One CPU. `cpu_number()` is 0; IPIs, xcalls and cluster code are no-ops.
- Kernel memory is the wasm linear memory, mapped 1:1 (`phystokv` is
  identity plus an offset); no kernel page tables, no TLB.
- User address spaces are kwemu page tables (Sv48-layout, see
  `include/kw_emu.h` in unkernel); the wasm pmap writes them for user maps
  only. kwemu runs the user threads (separate wasm module, JS-mediated ABI).
- A kernel thread is a wasm stack switched with JSPI (as unkernel does) or,
  as a fallback, Asyncify. `machine_switch_context` = suspend/resume.
- Time: a 24 MHz `mach_absolute_time` from `performance.now()` (Apple's user
  space assumes 24 MHz; xnulinux does the same scaling).
- Traps from user mode arrive as kwemu events (SVC, FAULT, ...), not
  exception vectors: `sleh.c` becomes a dispatcher over `kw_run` results.

## Work list, by arm64 file (597 symbols)

| Area | arm64 source(s) today | Symbols | wasm design |
| --- | --- | --- | --- |
| Physical map | `osfmk/arm/pmap/pmap.c`, `pmap_data.c`, `pmap_ppl_interface.c` | ~117 | Kernel pmap: identity. User pmaps: kwemu Sv48 tables in linear memory; `pmap_enter`/`remove`/`protect` edit PTEs, then `kw_flush_tlb_range` via the host. Start from `tests/unit/mocks/mock_pmap.c`. |
| Machine routines | `osfmk/arm64/machine_routines.c`, `osfmk/arm/machine_routines_common.c` | ~102 | Interrupt enable/disable = a flag checked at host-call boundaries; perfcontrol hooks no-ops; `ml_get_*` constants. |
| Threads, context, state | `osfmk/arm64/pcb.c`, `status.c`, `machine_task.c` | ~46 | `machine_thread_create` allocates a JSPI stack; thread state <-> `struct kw_regs` (+ PAC keys, TPIDRRO); `call_continuation` resets the stack. |
| CPU data, IPIs, preemption | `osfmk/arm/cpu_common.c`, `osfmk/arm64/cpu.c`, `preemption_disable.c`, `counter.c` | ~42 | One static `cpu_data`; `__xnu_wasm_current_thread` is the thread pointer (already wired in patches/xnu/0003). |
| Physical access, bit ops | `osfmk/arm64/loose_ends.c`, `bzero.s`, `caches*.{c,s}` | ~34 | `bcopy_phys` etc. as memcpy on linear memory; caches no-ops; `ffs/fls` from builtins. |
| copyin/copyout | `osfmk/arm64/copyio.c`, `bsd/dev/arm/stubs.c` | ~14 | Walk the current user pmap's kwemu tables; fault -> `vm_fault` -> retry; EFAULT on failure. |
| VM bootstrap | `osfmk/arm64/arm_vm_init.c`, `osfmk/arm/arm_init.c` | ~32 | `gPhysBase/gVirtBase`, `mem_size`, segment bounds from the linker; boot entry = an exported `xnu_wasm_start(boot_args*)`. |
| Clocks and timers | `osfmk/arm/rtclock.c`, `arm_timer.c` | ~21 | 24 MHz timebase; one deadline timer = a host `setTimeout`-style hook. |
| Commpage | `osfmk/arm/commpage/commpage.c` | 13 | A page in each user map, filled like arm64's (dyld and libSystem read it). |
| Locks | `osfmk/arm/locks_arm.c` | 17 | Spinlocks as preemption-disable + flag (1 CPU). |
| Platform expert | `pexpert/arm/*.c` | ~27 | Console/kprintf to the host; boot-args from the host; no device tree beyond what IOKit needs. |
| Traps, signals | `osfmk/arm64/sleh.c`, `bsd/dev/arm/unix_signal.c` | ~6 | `thread_exception_return` resumes kwemu; `sendsig`/`sigreturn` build Darwin arm64 signal frames in user memory. |
| Debugger, DTrace, kdp | `osfmk/kdp/ml/arm/*`, `bsd/dev/arm64/{dtrace_isa,fasttrap_isa,fbt_arm}.c`, `model_dep.c` | ~57 | Stubs first (no kernel debugger, no DTrace); panic -> host. |
| Misc | `bsd/dev/arm64/conf.c`, `cons.c`, `cpuid.c`, `arm64_hypercall.c`, `cpu_memcmp_mask.s`, `pal_routines.c` | ~30 | Device switch tables, console, CPU id constants, memcmp masks in C. |

## The other 141 undefined symbols

- **Not in the open-source tree (104):** corecrypto, libfirehose's buffer
  code (`__firehose_buffer_*`), compiler-rt 128-bit helpers (`__multi3`,
  `__ashlti3`, `__lshrti3`, ...: link compiler-rt builtins for wasm),
  `PE_state`, a few Apple-internal globals. xnulinux carries its own
  corecrypto (`xnu-patches/corecrypto`); the same can be reused.
- **Machine-independent files not linked (31):** the handful that still fail
  (kperf, uipc_mbuf_mcache, two MIG sources, kdp_core object) and tests.
- **C++ (6).**

## Signature mismatches (5)

`ipc_kmsg_alloc_uext_reply`, `throttle_lowpri_io`, `vnode_put`,
`vector_upl_set_iostate`, `proc_selfcsflags`: declared differently in
different files. arm64 tolerates it; a wasm call with the wrong signature
traps. Fix the declarations (small XNU patch).

## Prior art to borrow from

- `tests/unit/mocks/` in XNU: Apple's own hosted mocks for CPU, pmap,
  threads (fibers), memory and `fake_kinit.c` (the user-space unit-test
  build of XNU, `RC_ProjectName=xnu_libraries`).
- xnulinux `xnu-patches/0001-linux64-machine-layer.patch`: the same seams,
  for running hosted under Linux on arm64.
- unkernel's `arch/wasm` (Linux on wasm): JSPI context switches, the kwemu
  event loop, paravirtual devices.
