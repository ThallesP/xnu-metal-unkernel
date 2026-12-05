# Starting on the Mac

You are picking up xnu-wasm on the owner's Mac (Lucas's MacBook Pro, Apple M5,
10 cores, 16 GB, macOS 26.6.2). A cloud session did everything so far on
Linux; this file is its handoff. Read it, then `agent-log.md` in full (it is
the project's memory: decisions, how to run, lessons, next steps, log), then
work. Update `agent-log.md` as you go (status, a Log entry per milestone) so the
next agent can continue from it.

## Ground rules (the owner's)
- Repo: https://github.com/lucasgelfond/xnu-metal-unkernel, branch `main`. Commit and
  push to `main` freely, with the attribution lines your environment asks for.
  The owner wants short summaries and updates, not approval requests: decide,
  do, report. Ask only before something irreversible that could go either way.
- Never commit Apple binaries, SDK files, or disk images (the test guests in
  tests/darwin/mac-built are our own code, built on this Mac; those are fine).
  Upstreams are fetched at pinned revisions and patched (patches/), not
  vendored into the repo.
- Use as much existing, well-tested code as possible; keep what we maintain
  small. Especially graphics: vendor, do not write a Metal implementation.
- Licenses: the kernel module is APSL (XNU); GPL pieces (kwemu, metal2vulkan)
  stay separate modules. AGPL (BrowserPorts' WebMetal/AirWgsl) only with the
  owner's yes.
- Users bring their own macOS: no Apple files on our site, ever.

## Definition of done: it runs in the browser
The product is macOS programs running in a browser tab. Node is only the
fast dev loop. A milestone counts only when an automated browser test shows
it: headless Chrome via Playwright on this Mac at least (Safari and Firefox
when they support what we need: memory64, WebGPU, OPFS), and later Windows
(the owner wants it; a GitHub Actions windows-latest runner with Playwright's
Chrome is the cheap way). Report what the browser test showed, with the
transcript.

## What exists (details in agent-log.md, section 6)
- XNU compiled to wasm64 boots in Node, runs Apple-linked static arm64e
  Mach-O programs as init on kwemu (unkernel's AArch64 emulator, a second wasm
  module). tests/guests/run.py: hello/trap/mem static guests + an HFS+ root
  boot, 4/4 pass, ~3 s each.
- HFS is built into the kernel; the host disk is wd0 (`run.mjs --disk FILE`,
  GPT images handled). An empty HFS+ volume mounts as root.
- patches/xnu 0001-0015 apply cleanly onto XNU f6217f8 (`git am`).
- experiments/metal2webgpu: AIR -> SPIR-V (metal2vulkan) -> WGSL (naga)
  coverage over metal2vulkan's 1414 fixtures: 787 translate to WebGPU-shaped
  SPIR-V, 0 pass naga yet (failure causes listed in its README).

## This Mac
- The Mac prep (earlier local session, docs/mac-prep/REPORT.md) installed:
  llvm@18 (Homebrew; Apple's clang has no wasm backend, tools/env.sh picks
  llvm@18), binaryen 133, node@24 (keg-only, /opt/homebrew/opt/node@24/bin),
  zig 0.16 (pip, python3.12), gh (logged in).
- ~/xnu-wasm-prep/: xnuroot.sparseimage (12 GB sparse, 5.4 GB used,
  case-sensitive HFS+: arm64e shared cache, dyld, launchd, a few /bin tools,
  /test with the guests' sources), and the prep's notes.
- Clones of the repo at ~/Projects/xnu-wasm and src/xnu-wasm under the prep
  dir: use one, `git pull` first.

## Tasks, in order
1. **Set up**: `scripts/setup.sh`, then `scripts/xnu-prepare.sh`. They were
   made portable but never ran on macOS: fix what fails, commit the fixes.
2. **Full XNU object build with `-DXNU_PLATFORM_MacOSX`** (add it to
   tri3.py's `defines`; it changes MACH_VM_MAX_ADDRESS to macOS's 47 bits and
   ~20 other files), using all 10 cores (~1 h on 2 cores in the cloud). Then
   `tools/xnu-node/boot-iter.sh` and `python3 tests/guests/run.py`: 4/4 must
   still pass. Record the build time.
3. **The browser host and browser tests** (before going further; see
   "Definition of done"). Today only tools/xnu-node/run.mjs (Node) exists.
   - Split run.mjs into a platform-neutral host (the xnu_host imports:
     fibers/Asyncify, sysregs/timer/IRQ, console, ramdisk, disk, kwemu
     instantiation over the kernel's memory) used by both the Node CLI and a
     browser Worker. Keep one implementation.
   - web/: a static page plus a Worker that runs the kernel. The console goes
     to an xterm.js (or a <pre>); a file input and drag-and-drop take a
     test guest (ramdisk) or a disk image (into OPFS, read through
     FileSystemSyncAccessHandle, synchronous in a Worker, which matches the
     kernel's synchronous disk calls). Serve it with COOP/COEP headers in case
     shared memory is needed later.
   - tests/browser/: Playwright (npm) runs headless Chrome against the page
     and runs the same cases as tests/guests/run.py (hello/trap/mem static,
     HFS+ root), comparing transcripts; then the real macOS disk (task 4)
     once it boots in Node. Asyncify works in browsers; JSPI is the later
     upgrade (agent-log "Next steps" 7).
   - Check boot time and memory in the browser, and record them.
4. **Real root disk**: `hdiutil convert ~/xnu-wasm-prep/xnuroot.sparseimage
   -format UDRW -o /tmp/xnuroot.dmg`, boot with `--disk` and a static guest as
   /sbin/launchd (or `init=` via boot-args). Get file_static reading
   /test/hello.c. Then try `scripts/make-disk.sh` (a DRAFT: one pasted
   command, no sudo, no Full Disk Access, leaves "Upload me to xnu-wasm.dmg"
   on the Desktop). Note every macOS prompt it triggers (the owner remembers
   answering some during the prep: likely the one-time "Terminal would like
   to access files in your Desktop folder" / removable-volume prompts); the
   goal is as few as possible.
5. **Dynamic programs (hello_dyn)**: the shared region: `pmap_nest` in
   port/osfmk-wasm/wasm_pmap.c, the arm64e auth rebases of the shared cache
   (slide info v5, docs/mac-prep/shared-cache.txt), per-process PAC keys, then
   dyld from the cache. agent-log "Next steps" 3-6 has the detail.
6. **Graphics, vendor first** (agent-log "Toward any Mac program" ->
   Graphics):
   - Stage 1 (works today elsewhere): AFK-surf/xnulinux's CPU Metal stack
     (gpu/xnu-cpu-metal: Metal plugin -> metal2vulkan -> Mesa lavapipe; its
     README has the build, needs Xcode) plus porting its two kexts
     (XnuDisplay, XnuCpuMetal) into our kernel and blitting the framebuffer to
     a canvas.
   - Stage 2 (GPU speed): evaluate BrowserPorts/AirWgsl (needs its intrinsic
     table from Apple's metal compiler, on this Mac) on the same fixtures as
     experiments/metal2webgpu, side by side with the metal2vulkan + naga (and
     Tint) path. Report pass rates; the owner decides on AGPL.
   - The owner wants it to run on Windows too, through WebGPU: keep the host
     side browser/WebGPU only, and show the desktop in the browser test (a
     screenshot of the canvas).
7. **Profile and speed up** (the owner asked explicitly): profile the kernel
   and kwemu (`node --cpu-prof`), and the graphics paths once they run;
   tests/darwin/bench_static.c is a CPU benchmark guest (build with
   tools/macho/build-guest.sh; it exits 0 but prints nothing yet under the
   kernel: debug that first), XNU_TS=1 timestamps console lines. Profile in
   the browser too (Chrome's performance profiler through Playwright), since
   that is where it has to be fast. Speed up
   what dominates (Asyncify -O1, kwemu's JIT tier, fewer copies around
   kw_run).

## Where things are
- agent-log.md: everything; docs/machine-layer.md: the machine layer;
  docs/mac-prep/: this Mac's facts (sysctl, commpage, shared cache, dyld,
  Kernel.framework listing); experiments/metal2webgpu/README.md: shader
  translation measurements; tests/guests/run.py: the regression runner.
- The cloud session that wrote this (its commits carry its link):
  https://claude.ai/code/session_013DTvNKiQ1W66CksUKwfH6s
