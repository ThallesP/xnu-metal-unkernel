# TODO: the whole macOS desktop, performant, in the browser

Goal (owner): `curl -fsSL https://xnu-wasm.lucasgelfond.online/make-disk.sh | bash`, drop
the .dmg on the page, and get standard macOS: its windows on screen, keyboard and mouse
working, and any Mac program runnable (Terminal, Ghostty, Chrome, Docker/Postgres...),
fast enough to use. Prefer off-the-shelf pieces (Apple's own user space, xnulinux,
metal2vulkan/lavapipe, wgpu/AirWgsl...) and few code changes; build what is missing.
History and how-tos: agent-log.md (read its last sections first).

## Works today
- make-disk.sh (cli/dev/full) -> .dmg; single-user and multi-user boot in Node and Chrome.
- Multi-user: logd, securityd, opendirectoryd membership (`id`, uid->uuid), XPC peers,
  networksetup; ~55+ daemons. Single-user: full networking (DNS by dig, HTTPS, downloads).
- Postgres 19 in the guest (tests/macos `postgres`, opt-in).
- GUI building blocks: display (IOMobileFramebuffer), IOSurfaceRoot, IOHIDSystem stand-in,
  IOAccelerator + /Library/GPUBundles/XnuCpuMetal.bundle (metal2vulkan + lavapipe):
  MTLCreateSystemDefaultDevice() works in the guest (blit/render/compute probe).
- The guest framebuffer on a page canvas (web/worker.mjs, tests/browser/fb.spec.mjs).
- run.mjs --snapshot-save/--snapshot-load: resume a booted machine in ~1 s.
- Host metal2webgpu prototype (gpu/metal2webgpu, docs/metal2webgpu.md): SkyLight's real
  shaders via AirWgsl (AGPL: owner's call) -> WGSL -> wgpu replay.
- Debugging: crash lines with backtraces, -disable_aslr + work/bin/cache-sym, user trace
  with syscall results, inject-lines.sh, OS_ACTIVITY_DT_MODE plist trick, `log stream`.

## 1. Desktop on screen (critical path)
- [x] WindowServer past user/temp dir, work intervals (privilege grant), HID shmem.
- [ ] WindowServer: from IOMFB/IOSurface setup to first composited frame (now idles after
      HID dispatch init; read its full `log stream` incl. Df/Db).
- [ ] loginwindow: started per session (logind?); autologin as root or a user.
- [ ] Full image with the Metal bundle (make-disk full now installs it when built).
- [ ] Kernel panic under memory pressure: "pn mapped at two kernel addresses" (wasm_pmap.c
      612, vm_compressor_put -> kernel_memory_populate). 1 GiB RAM: also try 2-4 GiB.
- [ ] Dock, Finder, menu bar, Terminal.app; then the frames in the page (canvas works).

## 2. Input
- [ ] Keyboard and mouse: IOHIDEventService stand-in (XNUWasmInput.cpp, in progress),
      host events from the page (web/keymap.mjs), hidd/WindowServer consume them.

## 3. Performance (make it usable)
- [ ] Guest clock runs ~10x fast (mach_absolute_time vs wall): timebase/RTC.
- [ ] GPU: replace in-guest lavapipe (LLVM JIT under kwemu) with host rendering: a
      recording Metal plugin -> ring in guest memory -> wgpu replay (docs/metal2webgpu.md,
      docs/metal-device.md); Node: Venus/virglrenderer on MoltenVK as an interim.
- [ ] Profile kwemu (JIT coverage, PAC ops) and the kernel (sha256 code signing, idle);
      boot-to-desktop time budget; snapshots in the browser.
- [ ] SMP: one CPU now (kwemu supports several; one Worker per CPU).

## 4. Networking in multi-user
- [ ] DHCP/DNS: en0 configured by configd, scutil --dns, curl by name (fork in progress).

## 5. Apps ("any Mac program")
- [ ] Terminal.app, Ghostty (Metal), Chrome (GPU process, sandbox).
- [ ] Docker: QEMU TCG first (colima/lima), then Hypervisor.framework's kernel side
      (docs/hypervisor-plan.md: vCPU = kwemu at EL1 + stage 2).
- [ ] JIT for guest programs (MAP_JIT / pthread_jit_write_protect_np): tests/darwin/probes/jitprobe.c.

## 6. Quiet multi-user boot
- [ ] Crash-loopers: UserEventAgent, nehelper (EXC_GUARD), mds/distnoted brk, amfid,
      syspolicyd (CloudKit), kmutil/warmd (fork in progress).

## 7. Ship
- [ ] Rebuild cli/full .dmg with all make-disk fixes; redeploy the site
      (`XNU_SITE_URL=https://xnu-wasm.lucasgelfond.online bash deploy/build-site.sh &&
      (cd deploy && wrangler pages deploy)`); network on by default; GUI mode in the page.
- [ ] Smaller disk, faster import: OPFS-resident .dmg, chunks on demand, overlay writes;
      decmpfs LZFSE/LZVN; real WKdm/LZ4 for the VM compressor.
