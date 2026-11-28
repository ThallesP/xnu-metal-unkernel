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

### 3. XNU -> wasm compile triage: first pass DONE
Static counts (xnu-12377):
- Machine-dependent ARM code ~120k lines (osfmk/arm64 66k, osfmk/arm 41k,
  bsd/dev/arm{,64} 8k, pexpert/arm 3.6k...) vs ~1.54M lines machine-independent.
- MI leakage: 1,272 arch `#if` lines in 240 files; 177 inline-asm sites; 494
  ptrauth intrinsic uses (compile away without the ptrauth feature); 58 `#error`
  unsupported-arch sites.
- `ARM64_BOARD_CONFIG_VMAPPLE` (generic virtual Mac board) exists: base the
  wasm board on it.
Differential compile (`tools/xnu-triage/tri2.py`, 89 MI .c files sampled from
osfmk/{kern,vm,ipc}, bsd/{kern,vfs,vm,net,netinet}, security, libkern):
clang -fsyntax-only for arm64-apple-macos vs wasm64 with `-D__arm64__` (so
types follow LP64 arm64 and only real ISA dependencies break). Generated
headers (MIG, config options) are stubbed empty in `$XNU_STUBS`, so the arm64
baseline itself has errors; only wasm-only errors count.
- 108 unique wasm-only error sites in total:
  - 39 `__builtin_arm_*` (dsb/isb/wfe/rsr64/ldrex/strex/clrex): shim header.
  - 27 inline asm with arm registers/constraints (x8 in ipc_object.h,
    machine/trap.h, `rz` in vm_far.h): replace with C under `__wasm__`.
  - 42 "other", mostly parse fallout of the above or stub artifacts.
- Hot spots: vm_dyld_pager.c 32, kern_stackshot.c 22, arm64/tlb.h 8,
  vm_resident.c 8, ipc_object.c 6. Most MI files have 0-3.
- `-fblocks` is required (XNU uses blocks in MI headers).
- Results: `tools/xnu-triage/results-2026-11-28.json` ([file, arm64_errs, wasm_errs]).
Conclusion: the MI kernel is close to portable; the work is a new
`osfmk/wasm` (+ `bsd/dev/wasm`, `pexpert/wasm`) arch, not changes all over.

### 4. wasm memory64 headroom: NOT DONE
Node 22 here lacks the JS API (`address: "i64"`). Browsers: Chrome's
memory64 limit is 16 GiB (unverified here). Test in Node >= 24 / Chrome.

## Next steps (in order)

1. Run kwemu's JIT tests with the PAuth patch (Node >= 24).
2. Deeper triage: replace empty MIG stubs with real MIG output (xnulinux
   builds XNU on Linux via the macOS-DroidVM toolchain, scripts/vm-xnu-build.sh)
   so the arm64 baseline is clean; then the wasm-only list is exact.
3. Start `osfmk/wasm` skeleton from `osfmk/arm64` + VMAPPLE: machine_routines,
   thread state = kw_regs (+ PAC keys, tpidrro), context switch via JSPI,
   pmap for user space writing kwemu Sv48 tables, kernel pmap = flat wasm
   memory, timers (24 MHz counter as xnulinux does), one CPU.
4. User-mode loop: kw_run -> SYSCALL: x16 < 0 Mach trap, x16 > 0 BSD
   syscall (Darwin arm64 ABI: `svc #0x80`, number in x16); FAULT -> vm_fault;
   commpage mapping.
5. Darwin drivers as kexts over JS host devices (block/OPFS, framebuffer,
   input, net), modelled on xnulinux's kexts and unkernel's kw* drivers.
6. First milestone: XNU in Node boots to launchd and runs one arm64e binary.
   Real macOS binaries are needed: the owner can provide a Mac.

## Environment notes

- Cloud sandbox: GitHub + PyPI + npm reachable; ziglang.org, apt and most
  other hosts are blocked. No qemu-aarch64.
- airspace boxes (2 vCPU, 4 GB, billed, wiped after 10 idle min) are worse
  than the sandbox for builds; don't use them for this.

## Log

- 2026-11-28 (Claude, cloud session): spikes 1-3 above; repo created.
