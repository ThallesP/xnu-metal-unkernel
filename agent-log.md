# agent-log: xnu-wasm

For future agents (Claude Code or otherwise). Read this first. Append a dated
section at the end when you work on the project; don't rewrite history.

## Goal

Run XNU (Apple's open-source kernel) compiled to WebAssembly in a browser tab,
with macOS/Darwin arm64e user space executed by an emulated AArch64 CPU.
Model: unkernel (github.com/pithings/unkernel), which does this for Linux:
the kernel is native wasm, only user mode is emulated (kwemu: interpreter +
JIT to wasm, software MMU walking the kernel's own page tables, syscalls
return to the kernel as plain calls, JSPI for context switches, 1 CPU).

## Decisions (made with the owner, Lucas, 2026-11-28)

- Standalone project `xnu-wasm`, not an unkernel plugin. The upstream is not
  expected to take changes: carry them as `patches/kwemu/*.patch` on a pinned
  unkernel commit (see scripts/setup.sh), like xnulinux's `xnu-patches/`.
- **Two separate wasm modules**: XNU (APSL-2.0) in one, kwemu (GPL-2.0-or-later)
  in another, talking only through the narrow kw_emu.h ABI over JS imports.
  Do not statically link kwemu into the XNU module: APSL and GPL are
  generally considered incompatible. (Same trick as xnulinux: GPL fki.ko beside
  APSL xnu.ko.)
- Hosting: the site serves only open code (XNU, kwemu, ours). Users bring
  their own macOS disk: they pick a file locally, it goes into OPFS, it never
  goes to the server. A local `npx xnu-wasm prepare` tool (run on the user's
  own Mac) should turn their install into a bootable image; doing IPSW ->
  APFS -> merged-cryptex conversion in the browser is a later project (IPSWs
  are AEA-encrypted with keys from Apple's servers). A fully hostable demo
  can use only open-source Darwin user space (cf. xnulinux
  scripts/puredarwin-root.sh). The GUI demo will be shown by video. Keep
  "macOS" and Apple marks out of the branding.

## Pinned upstreams (scripts/setup.sh)

- pithings/unkernel `c4a2fb0f` (2026-11-28). kwemu = `src/a64`, `src/emu`,
  `src/cpu`, ABI `include/kw_emu.h`. Needs zig 0.16 (`pip install ziglang==0.16.0`
  works when ziglang.org is blocked). Build with `-Doptimize=ReleaseFast`: the
  upstream harness reads undefined memory under Debug/ReleaseSafe.
- apple-oss-distributions/xnu `xnu-12377.1.9` (`f6217f89`).
- AFK-surf/xnulinux `b180a6a4`: XNU as a Linux kernel module; its kexts,
  xnu-patches (AMFI/SIP stopgaps, 24 MHz counter), disk tooling and docs are
  the best reference for running stock macOS user space on a non-Apple ARM
  CPU and on a non-Apple kernel environment.

## Done

### 1. kwemu is reusable for XNU: PASS
- kwemu is AArch64 (README's riscv64 mention is stale), with a tiny C ABI:
  `kw_cpu_init`, `kw_run(cpu, regs) -> event` (BUDGET, SYSCALL, FAULT, ILLEGAL,
  BREAKPOINT, MISALIGNED, INTERRUPT), `kw_set_pgd`, TLB flushes, `kw_set_isa`.
  `struct kw_regs` = x0-30, sp, pc, nzcv, fpcr, fpsr, tpidr_el0, v0-31.
- Page tables are kwemu's own Sv48-layout format (not ARM descriptors): the
  XNU pmap for user space must write that format. kwemu never sets A/D; it
  faults and the kernel sets them.
- `src/emu/harness.zig` is a mini "kernel" over the C ABI (loads static ELF,
  demand paging, ~40 Linux syscalls): the template for XNU's user-mode glue.

### 2. FEAT_PAuth for arm64e: DONE (patches/kwemu/0001-pauth-tpidrro.patch)
- New `src/a64/pauth.zig`: PACIA/IB/DA/DB, AUTxx, Z forms, XPACI/D, PACGA,
  hint forms (PACIASP, AUTIBSP, 1716, XPACLRI...), BRAA/BRAB, BLRAA/BLRAB,
  BRA*Z, BLRA*Z, RETAA/RETAB, LDRAA/LDRAB (offset + writeback).
- PAC = SipHash-2-4(key128; ptr, modifier), field bits 63:56+54:48 (VA 48,
  TBI off). Failed AUT -> error code in bits 62:61 (no FEAT_FPAC), so use
  faults (kwemu faults on va >> 48 != 0).
- Keys in `state.Priv.pac_keys` (IA, IB, DA, DB, GA); new exports
  `kw_set_pac_keys(cpu, u64[10])`, `kw_set_tpidrro(cpu, v)`; new feature bit
  `KW_ISA_PAUTH` (1<<8), on by default. MRS TPIDRRO_EL0 now returns the value
  (Darwin's thread pointer; was hard-wired 0).
- Wiring: `decode.exec` tries pauth first; `ops.decode` turns every PAuth word
  into a `generic` op (branch forms end the block); `opexec.execGeneric`
  handles `.jump` (pc into x[zr], `.done`); `jitGeneric` returns 1 for PAuth
  branches so the interpreter runs them.
- Tests: `tests/a64/pactest.c` passes on the decoded tier, `--ref`, and
  `--lockstep`; a forged BLRAA faults; all upstream A64 guests still pass.
- NOT tested: the wasm64 JIT tier (`node test/a64-test.mjs zig-out`): the
  sandbox's Node 22 can't compile the module (needs table64/memory64, Node
  >= 24), and installing another Node was blocked. Do this first if you can.
- Perf: call-heavy code with pac-ret ~2.1x slower (fnbench: 449 -> 209 MIPS)
  because each PAC op is a `generic` op with SipHash. Fix: dedicated op kinds
  in ops.zig/opexec.zig + JIT emit, cheaper MAC (or per-block PAC cache).

### 3. XNU -> wasm compile triage: DONE (v3, full kernel)
Building XNU's inputs on Linux (no Apple toolchain):
- `tools/migcom/build.sh`: Apple's MIG compiler (bootstrap_cmds) builds on
  Linux with bison + flex (flex built from its GitHub release if missing).
- `tools/xnu-gen/gen_mig.py`: all kernel MIG headers (user side
  -DKERNEL_USER, server side -DKERNEL_SERVER -mach_msg2): 98 ok; the 14
  "failures" are *_types.defs (no subsystem, expected).
- `tools/xnu-gen/gen_config.py`: Python stand-in for doconf + config (csh,
  unifdef, flex): config DEVELOPMENT, SOC vmapple, MacOSX -> 155 attributes,
  183 options, 18 pseudo-devices; writes option headers (config's
  first-dependency rule: `<OPT> 0|1`, or `N<DEV> count` for pseudo-devices),
  `defines.txt`, and per-component source lists (876 C files in
  osfmk/bsd/libkern/pexpert/security/san).
- BSD syscall tables: `bsd/kern/makesyscalls.sh` runs as-is on Linux.
- Apple-internal headers (CoreEntitlements, TrustCache, img4...): PureDarwin's
  EXTERNAL_HEADERS (pinned, sparse clone); iBoot: `port/include/apple-internal`.
- Apple clang builtins (`__builtin_xnu_type_signature/summary`,
  `__builtin_xnu_types_compatible`): `port/include/apple_clang_compat.h`.
- Compiler: LLVM 21 (`zig clang`; clang 18 lacks `__builtin_clzg`).
- All of it: `scripts/xnu-prepare.sh`.
Differential compile (`tools/xnu-triage/tri3.py`): every C file the config
selects, `-fsyntax-only`, arm64-apple-macos14 vs wasm64 with -D__arm64__ (so
only real ISA dependencies differ), real per-component/per-object flags.
Results (`tools/xnu-triage/results/2026-11-28-full.json`):
- 876 files; **832 compile clean for arm64** (the 44 others are generation gaps,
  not wasm issues: ipc_entry_bits_t from a MIG variant, libkern/version.h from
  newvers, NBPFILTER/bpfilter header, a few MIG user-side prototypes).
- **829 of those 832 compile clean for wasm64.** The 3 left are arm64 MD
  files (arm64_hypercall.c, sme.c) and an arm-only test. **Every arm64-clean
  machine-independent file (755) compiles for wasm64.**
- What it took (all small): `port/include/wasm_compat.h` (ACLE builtins:
  barriers -> fences, ldrex/strex -> plain atomics on 1 CPU, rsr/wsr/wfe ->
  host calls; Darwin target predefines TARGET_OS_*, __nonnull...), and
  `patches/xnu/` (0001: trap value pinning, brk traps -> host call, DTrace SDT
  probes -> no-ops, speculation guards in C; 0002: skywalk NEON copies ->
  generic C). `-fblocks` is required.
- Static counts for scale: ARM MD code ~120k lines vs ~1.54M MI.
- Later the same afternoon (v4, after fixing generation gaps: two MIG
  flavours, per-component option headers, version.h, <san/...> remaps,
  libdispatch's firehose header): **868/876 compile for arm64, 864 of those
  for wasm64.** The 8 arm64 failures are holes in Apple's source drop
  (kern_stackshot's kdp_esync_find_owner, kperf's struct kpcdata, kdp_core's
  SPTMArgs, ...), not setup problems.
- **Real wasm64 objects** (`--obj --extra-flags=-O1`): codegen-only problems
  were static_if (asm goto + patch sections), current_thread (mrs TPIDR_EL1),
  OSMemoryBarrier/dmb, os_atomic dependency asm, flowhash ror, and
  __builtin_return_address (none on non-Emscripten wasm). Fixed in
  patches/xnu/0003 + wasm_compat.h; **every machine-independent file now
  produces a wasm64 object** (plus 47 of 49 generated MIG/syscall sources).
- **C++ (IOKit, libkern):** DriverKit headers come from Apple's closed `iig`
  tool; macOS-DroidVM publishes iig output for this exact tree, which
  xnu-prepare.sh fetches. tri3.py has a C++ mode. After fixing config's
  header rule (mkmakefile.c: a *selected* option as a file's first
  dependency gets no header; an unselected one gets `N<OPT> 0`), **980/985
  C+C++ files compile for arm64, and every arm64-clean MI file compiles for
  wasm64.** patches/xnu/0004 covers IOPlatformExpert (TLB) and OSBacktrace.
- **End-to-end check:** `W=/tmp/e2e scripts/setup.sh && scripts/xnu-triage-all.sh`
  from an empty directory reproduces everything (kwemu + tests, XNU inputs,
  syntax, objects, link) in ~25 min on 2 cores.
- **Final link of the day: 953 objects, 738 undefined, 5 signature
  mismatches.** 597 undefined are the arm64 machine layer, grouped per arm64
  file in `results/2026-11-28-link-report.md`; the plan for replacing them is
  `docs/machine-layer.md`. 104 are not in the open-source tree (corecrypto,
  libfirehose buffer code, compiler-rt __multi3 & co), 31 are MI files not
  linked yet, 6 C++.
- Earlier trial link (before C++): 826 objects
  link with 838 undefined symbols and 4 signature mismatches
  (results/2026-11-28-link-*.{json,txt}). Of the undefined: ~517 are what
  osfmk/arm64, osfmk/arm and pexpert/arm provide today (the machine layer to
  write), ~135 IOKit/libkern C++ (not compiled yet), ~112 not in the
  open-source tree (corecrypto, libfirehose's buffer code, compiler-rt
  128-bit helpers like __multi3, PE_state...), the rest kdp/stackshot pieces
  from the 8 failing files. The 4 mismatches are XNU prototype bugs that
  arm64 tolerates and wasm traps on (vnode_put, throttle_lowpri_io,
  vector_upl_set_iostate, proc_selfcsflags): fix the declarations.
Findings worth knowing:
- XNU ships an official "kernel as a user-space library" build
  (`tests/unit`, `RC_ProjectName=xnu_libraries`, `__BUILDING_XNU_LIBRARY__`)
  with mocks for CPU, pmap, threads (fibers), memory, `fake_kinit.c`. That is
  a ready-made seam list and probably the best skeleton for the wasm
  machine layer.
- xnulinux's `xnu-patches/0001-linux64-machine-layer.patch` (12k lines)
  shows which arm64 MD pieces a hosted XNU must replace: pmap, cswitch,
  locore, machine_routines, copyio, rtclock, commpage, cpu.

### 4. Darwin Mach-O on kwemu: DONE (patches/kwemu/0002-harness-darwin-macho.patch)
- The harness loads static Mach-O executables (LC_SEGMENT_64,
  LC_UNIXTHREAD; refuses LC_MAIN/LC_LOAD_DYLINKER: dyld's job), builds
  Darwin's exec stack (argc, argv, envp, apple[]), and services Darwin
  syscalls: number in x16 via `svc #0x80`, errors in NZCV.C with errno in x0,
  Mach traps for negative x16 (task_self etc. return fake port names).
- `tools/macho/mkstatic.py` + `static.ld`: builds a static arm64e Mach-O
  (cpusubtype ARM64E|PTRAUTH_ABI) from a freestanding ELF, no Apple linker.
  llvm-objdump accepts it as a valid arm64e MH_EXECUTE.
- `tests/darwin/hello.c` (write, getpid, ENOSYS carry convention,
  task_self_trap, BLRAA on a signed pointer, pac-ret B key) passes on the
  decoded tier, --ref and --lockstep.

### 5. wasm memory64 headroom: NOT DONE
Node 22 here lacks the JS API (`address: "i64"`). Browsers: Chrome's
memory64 limit is 16 GiB (unverified here). Test in Node >= 24 / Chrome.

### 6. The machine layer and boot in Node: IN PROGRESS (2026-11-28 evening)
How to run it (after scripts/setup.sh + scripts/xnu-prepare.sh):
- Objects: `. tools/env.sh; python3 tools/xnu-triage/tri3.py --jobs 2
  --only-wasm --obj --extra-flags=-O1 OUT <sources>` with **system clang 18**
  (`XNU_CC=clang`, set by tools/env.sh). LLVM 19+ emits a 64-bit function
  table for wasm64 and Node 22 can't load it (newer Node was not installable
  here); `tools/xnu-link/table32.py` rewrites the linked module's table
  section anyway. The source list used is the MI objects list from the
  triage (`/tmp/objsrc2.txt` in the session: every MI C/C++ file + generated
  MIG/syscall sources); ~5 min on 2 cores. Copy an earlier OUT/stubs (header
  stubs/forwards) into a new OUT first; tri3 re-points forwards at XNU_SRC.
- Then `bash tools/xnu-node/boot-iter.sh CFG OBJDIR OUT` (~3 s): compiles
  `port/osfmk-wasm/*.c` + `port/reuse.txt`, links with generated trap stubs
  (tools/xnu-link/stub_link.sh: one complete wasm64 module), runs
  `tools/xnu-node/run.mjs --boot`, which calls `xnu_wasm_start()` and prints
  the first unimplemented stub, panic (with wasm backtrace) or trap.
- **Reuse first**: `port/reuse.txt` compiles ~32 Apple arm/arm64/pexpert C
  files as-is (cpu.c, machine_routines*.c, sleh.c, status.c, copyio.c,
  bsd_arm64.c, pe_*.c, hwtrace.c, lowmem_vectors.c ...). Their hardware
  accesses are modelled by the host: system registers
  (tools/xnu-node/sysregs.mjs), TLB ops (`xnu_host.tlbi`), console,
  entropy. patches/xnu 0006-0008 make them build (MRS/MSR -> host, tlb.h,
  serial console, fatal traps), tools/xnu-port/asm_sysreg.py rewrites simple
  mrs/msr asm.
- `port/osfmk-wasm/`: wasm_init.c (= arm_init, step for step), wasm_dt.c
  (generated device tree: /chosen with dram-base/size, random-seed, asmb;
  /cpus/cpu0), wasm_vm_init.c (= arm_vm_init: globals only), wasm_pmap.c
  (see docs/machine-layer.md "Memory": phys == linear address, kernel pmap
  without MMU where a page *moves* to the kernel VA it is mapped at and back,
  user pmaps in kwemu's Sv48 format, pv lists, commpages), wasm_trap.c
  (asserts/panics print with a wasm backtrace), wasm_rtclock.c,
  wasm_builtins.c (__multi3 & co), wasm_string.c, wasm_static_if.c.
- Kernel addresses are low on wasm (patches/xnu: VM_MIN_KERNEL_ADDRESS 16K,
  VM_MAX 4G; smr_hash/zalloc top-bit assumptions off).
- Boot progress: arm_init complete (device tree, topology, bootstrap
  thread, TUNABLES/TIMEOUTS/LOCKS, timer_call_init, cpu_init,
  processor_bootstrap, VM globals + pmap bootstrap, serial, **XNU's own
  kprintf prints**, console, PE_init_platform, idle/timebase, early_random)
  -> machine_startup -> kernel_bootstrap -> vm_mem_bootstrap:
  vm_page_bootstrap, zone_bootstrap, vm_object_bootstrap ran; vm_map_init
  hit a miscompile that turned out to be a missing XNU flag (below).
- Lessons: XNU needs `-ftrivial-auto-var-init=zero` (CFLAGS_GEN):
  zone_create_ext reads an out-parameter only written under KASAN; LLVM
  deletes the stores of the uninitialized value (now in tri3). A wasm
  indirect call traps on any type mismatch: STARTUP entries now record the
  callee's shape (patches/xnu 0006); `printf` was declared `void` in
  pexpert/protos.h. `csr_bootstrap` assumes iBoot always provides
  /chosen/asmb (uninitialized DTEntry otherwise).

## Next steps (in order)

0. (current) Continue boot-iter: vm_map_init -> kmem_init ->
   STARTUP_SUB_KMEM/ZALLOC -> the rest of kernel_bootstrap (sched_init,
   ipc, ...) -> first thread (`load_context`: needs the context-switch
   design, JSPI, `pcb.c` replacement). Keep reusing arm64 C where it builds.
1. Fix the 5 signature mismatches (XNU patch); provide compiler-rt builtins
   (__multi3, __ashlti3, __lshrti3...), corecrypto (reuse xnulinux's
   xnu-patches/corecrypto) and libfirehose buffer stand-ins.
2. Start `osfmk/wasm` per docs/machine-layer.md: the cheap, mechanical
   pieces first (loose_ends, caches, cpuid, counters, locks, rtclock, PE
   console), re-running tools/xnu-link/link.sh after each to watch the
   undefined count fall.
3. The hard parts of the machine layer, driven by results/2026-11-28-link-report.md
   (the ~517 arm64-layer symbols), starting from `tests/unit/mocks` (fibers ->
   JSPI stack switching) and the VMAPPLE board: machine_routines, thread
   state = kw_regs (+ PAC keys, tpidrro), pmap writing kwemu Sv48 tables for
   user space (kernel = flat wasm memory), rtclock (24 MHz like xnulinux),
   one CPU, __xnu_wasm_current_thread / __xnu_wasm_trap / __xnu_wasm_rsr64
   host hooks (port/include/wasm_compat.h).
4. Wire XNU's trap path to the kwemu harness model: kw_run -> SYSCALL
   (x16 < 0 Mach trap, > 0 BSD), FAULT -> vm_fault, commpage.
5. Darwin drivers as kexts over JS host devices (block/OPFS, framebuffer,
   input, net), like xnulinux's kexts and unkernel's kw* drivers.
6. Milestone: XNU in Node boots to launchd and runs one arm64e binary.
   Real macOS binaries (dyld shared cache, launchd) come from the owner's Mac.
7. kwemu JIT tier test with PAuth (Node >= 24) and PAC fast path.

## Environment notes

- Cloud sandbox: GitHub + PyPI + npm reachable; ziglang.org, apt and most
  other hosts are blocked. No qemu-aarch64.
- airspace boxes (2 vCPU, 4 GB, billed, wiped after 10 idle min) are worse
  than the sandbox for builds; don't use them for this.

## Log

- 2026-11-28 (Claude, cloud session): spikes 1-3; repo created.
- 2026-11-28 afternoon (same session): XNU-on-Linux generators, full-kernel
  triage, wasm patches 0001-0004, real wasm64 objects for all MI C and C++,
  trial link (953 objects, 738 undefined), Darwin Mach-O loader,
  docs/machine-layer.md, end-to-end pipeline verified from scratch.
