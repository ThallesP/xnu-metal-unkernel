# TODO: the whole macOS desktop, performant, in the browser

Ultimate goal (owner, 2026-11-30): full macOS 26.6 running in the page at xnu-wasm.lucasgelfond.online
at about 30 fps (measured there, not under Node), in Chrome; a Mac host is enough. Nothing of Apple's
closed software served. Keep production (what the site serves) apart from experiments, and say which a
result is from.

Production (live site) vs experiments, as of 2026-11-30 08:50:
- Live (deployed 02:20, commit ed09088): Shell and Full boot to a text console, from a disk image made on
  the user's Mac. `?gpu=1` is served but untested live with a desktop.
- Experiments, Node only: WindowServer drawing, login (gui/501), HID input reaching WindowServer, the host
  GPU path (AirWgsl -> WebGPU) and the software path (xnulinux's Metal driver + metal2vulkan + lavapipe
  inside the guest). No Dock, Finder or desktop frame yet; no frame rate measured.
- Graphics decision (owner, 2026-11-30): WebGPU only. No WebGPU: the page says so and stops (no software
  rendering). The software path (xnulinux's Metal front-end over metal2vulkan + lavapipe, in the guest) is
  parked, not deleted: docs/metal-device.md, tools/xnu-gpu, patches/xnulinux/0001, the shader-cache and
  GALLIVM_PERF=nopt measurements. Shared by both: xnulinux's Metal front-end (the XnuCpuMetal plugin,
  patches/xnulinux/0002), which the fast path keeps, with our host backend in place of metal2vulkan.
- Built, not deployed: patch 0106, the machine facts, the IOSurface fixes, kwemu 0007-0009.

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
- [x] WindowServer through WSInitialize: privileges, IOHIDSystem on IOResources +
      HIDParameters + getService; it composites with CompositorMetal on XnuCpuMetal.
- [ ] kwemu FEAT_FP16 (and whatever else the ISA coverage scan finds): fork in progress.
- [ ] First frame on the display; loginwindow (runs) -> autologin user xnu (staged).
- [x] OD authentication: opendirectoryd crashed after each correct password (NULL SecureToken
      context: no APFS/AKS); tools/guest/od-nullsafe-lock.c. dscl -authonly works.
- [x] Guest Metal on the host GPU in the page (?gpu=1, tests/browser/gpu.spec.mjs; 0.5 ms/frame).
- [ ] WindowServer on the host GPU path: starts, composites and swaps frames (cursor on black); draws are still
      refused or dropped and no frame was compared with lavapipe. The login boot of 2026-11-30 was black: textures
      over guest memory were never uploaded for sampling, and 2 draws fetched the framebuffer; both fixed
      (the next boot shows the logo and the progress bar, 193 draws, 0 dropped; agent-log). Not seen: anything after them.
- [x] Host GPU: the 95-186 s pipeline (QuartzCore's generic function): 9.5 s with the host's own f32 arithmetic, compiled
      in the background, and not needed with CA_DISABLE_GENERIC_SHADERS (stage-host-backend.sh). Not yet in a boot.
- [ ] Host GPU: isFramebufferReadSupported (our plugin says yes) makes QuartzCore fetch the framebuffer, not the GPU
      family; saying no is untried. RenderBox: 32 of 82 functions refused, SwiftUI processes will meet them.
- [ ] Host-GPU bundle in make-disk's full profile, versions between page and disk, the request list for the page: plan in docs/gpu-install.md
- [ ] CoreImage's ci_stdlib and ci_filters metallibs: all 840 functions are visible stitchable ones, whose HASH is not the
      module's SHA-256 (AirWgsl's check is for the others); iconservicesagent's 12 dropped dispatches are 3 kernels with
      air.stitching_modules_signature metadata. Scope in agent-log.
- [ ] lavapipe path: a prefilled Mesa shader cache at make-disk time (12 s -> 1 s for 6 shaders; must be writable by
      each user; agent-log), and its Metal plugin's missing completionHandler: pipeline forms.
- [ ] Login after SecurityAgent: securityd waits for com.apple.applekeystored, whose stand-in (make-disk: /usr/bin/true)
      exits without answering. Booted out of launchd, the login keychain was made at once. Then loginwindow waits
      (through syslog's lock) for analyticsd, which exits 1: no /private/var/db/analyticsd. Booted out too, gui/501
      starts. make-disk: applekeystored's job off and the account homes are in (work/isa-login2.img has both); both shown in the HID fork's boot (analyticsd up, applekeystored refused).
- [ ] Login stops in UserAccountUpdater (ScreenTimeUAU waits for ScreenTimeAgent): every App-Sandboxed process dies at launch
      ("invalid container extension": Sandbox call 5 answered without a token). Kernel: port/bsd-wasm/wasm_sandbox.c, call
      layout in agent-log (2026-11-30 ~09:10). Untried.
- [x] Shader coverage scan of all system metallibs (gpu/metal2webgpu/scan; "compiled" = valid WGSL, not checked
      pixels: tests/gpu/shaders.test.mjs compares some with Metal); translation cache, pre-translation.
- [x] Framebuffer fetch (PerPrimitive pass plan): one primitive per pass from a snapshot (tests/gpu/shaders.test.mjs).
- [ ] CoreImage's stitchable functions
      (45/2218); QuartzCore's remaining 21 (scan report). Point sprites: no use recorded.
- [ ] ?gpu=1 on the 32-bit-memory kernel (the page's default): the guest cannot open the GPU (64 MiB arena).
- [x] Memory-pressure panic fixed; XNU_DRAM_MIB=2048; 8 GiB on branch wasm-16g-va.
- [ ] Dock, Finder, menu bar, Terminal.app; then the frames in the page (canvas works).

## 2. Input
- [x] Apple's IOHIDFamily built into the kernel (tools/xnu-hid); the host's keyboard and
      pointer are a HID device (port/hid-wasm); page keys are HID usages (web/keymap.mjs).
      Event wire format verified against this Mac (tools/xnu-hid/check-layout.sh).
- [ ] An IOHIDEventSystem in user space sees the kernel's event services (hidprobe finds
      0 so far; keys already reach the BSD console via the real IOHIDSystem); then
      WindowServer's cursor/keys; then drop tools/guest/xnu-inputd + its make-disk block.

## 3. Performance (make it usable)
- [x] Guest clock (user CNTVCT from the host counter; user timebase via trap).
- [x] Commpage timebase: EL0 reads CNTVCT again (patch 0037; 0.12 us per mach_absolute_time).
- [ ] GPU: replace in-guest lavapipe (LLVM JIT under kwemu) with host rendering: a
      recording Metal plugin -> ring in guest memory -> wgpu replay (docs/metal2webgpu.md,
      docs/metal-device.md); Node: Venus/virglrenderer on MoltenVK as an interim.
- [ ] Profile kwemu (JIT coverage, PAC ops) and the kernel (sha256 code signing, idle);
      boot-to-desktop time budget; snapshots in the browser.
- [ ] Multi-user load: the guest is CPU-bound, 25-30 % of user instructions interpreted
      (agent-log perf section; XNU_KW_STATS=1). Open: boot-to-loginwindow budget, an A/B of
      the launchd overrides (XNU_VM_PROFILE=1, off: one boot was slower), kwemu cache sizes.
      patches/kwemu 0007-0009 (threshold 2^18, TPIDRRO inline) wait to be applied to
      work/unkernel and re-measured in multi-user.
- [ ] SMP: one CPU now (kwemu supports several; one Worker per CPU).

## 4. Networking in multi-user
- [x] DHCP/DNS/HTTPS by name in multi-user (tests/macos net-multi-user).

## 5. Apps ("any Mac program")
- [ ] Terminal.app, Ghostty (Metal), Chrome (GPU process, sandbox).
- [ ] Docker: QEMU TCG first (colima/lima), then Hypervisor.framework's kernel side
      (docs/hypervisor-plan.md: vCPU = kwemu at EL1 + stage 2).
- [ ] JIT for guest programs (MAP_JIT / pthread_jit_write_protect_np): tests/darwin/probes/jitprobe.c.

## 6. Quiet multi-user boot
- [x] UserEventAgent, nehelper, syspolicyd (CS_SIGNED), kmutil/warmd (device tree), amfid.
- [x] launchd malloc trap under memory pressure (wasm_pmap.c kernel refmod), swap
      directory /System/Volumes/VM, unencrypted swap, paging I/O without buf_map.
- [x] Swap under overcommit: compressor pool 1 GiB (512 MiB livelocked the pageout
      threads); multi-user memprobe 1100 MiB passes with swap. The vm_page_insert
      boot panic (2 GiB pool; 2 GiB of RAM with the 1 GiB pool) is 12377.1.9's kmem metadata
      fronts, not 4 GiB of KVA: gone in 121.6 (agent-log). 8 GiB KVA left at 3 GiB of RAM: ~130 MiB.
- [x] One machine profile (port/include/xnu_wasm_profile.h): VirtualMac2,1, macOS 26.6.
- [ ] IOKit classes daemons look up and find missing (boot log "IOKit lookup|wait"). Lookups and
      waits show who asks, not who is blocked: nothing in the logs read so far shows a daemon
      blocked by one (needs stacks). What a VZ guest has: the personalities of Apple's
      AppleVirtIO*/AppleVirtualPlatform kexts, not a VM that was run.
      - Future: the storage stack from Apple's IOStorageFamily (IOMedia, /dev/disk0; 8 processes
        ask). Of the 9 files tried (about 11,800 lines, 337.100.1) 8 compile against this tree with
        a stub TargetConditionals.h; IOBlockStorageDriver needs a DriverKit-generated header; not
        linked or run. Risk: it takes over the root disk's path (rd=wd0), and paging hands it
        IOMemoryDescriptors made from UPLs, which must follow wasm_disk.c's "current home" rule.
        Not a bare IOMedia named wd0: no driver beneath it, not what a VM reports.
      - Skipped: Ethernet (configd's IONetworkInterface is answered by XNUWasmEthernet.cpp;
        remoted's wait looks like USB-NCM; IONetworkingFamily: 8 of 12 files tried do not compile);
        IOPMPowerSource, AppleSMC (a desktop VM without a battery has none, as read from the
        kexts); AppleVirtIOEntropy, IOGPU (one process each; a class with no device behind it would
        be made up); AppleKeyStore, BootPolicy, AppleCredentialManager, AppleImage4 (state a VM
        gets from its host: not made up here).
      - Open, not looked at: IOHIDDevice. AppleVirtualPlatformARMPE (3 processes ask): renaming the
        platform expert, tried in one private single-user boot, changed no MobileGestalt answer
        (its one lookup matched); dropped.
- [ ] launchd SIGSEGV on the kernel without the pmap modified-bit fix (two runs): no fault address in
      the logs. The kernel wrote a core of pid 1 into the disk image both times; the images are gone.
      Keep the image of the next such run.
- [ ] cloudd: fails in sandbox_init_with_parameters before applying (under launchd, every policy call
      traced), cause unread, not a path length, not realpath (on the existing system paths tested;
      its own suffixed user directory was not). Read the error string with
      `log stream --process cloudd` in the next GUI boot.
- [ ] apsd, IOMFB_bics_daemon: count crashes on a build with 0b5b5c9 (before: 17 and 1 in one GUI boot).
- [ ] mobileactivationd, cryptexd: off in new cli/full images (make-disk; XNU_VM_PROFILE=0 keeps them);
      untested alone, with a login, or for cryptexd at all. cryptexd needs an answer for APFS grafts.
- [ ] mds (Spotlight dir: image rebuild).
- [ ] opendirectoryd: NULL lock, what the NULL-lock interposer covers; the HID fork's image
      does not have it (hid/logo, hid/in3: one SIGSEGV each).
- [ ] Read the boot's `xnu-wasm: unimpl:` lines and tools/xnu-facts/guest-scan.sh's
      report (missing sysctls, IORegistry classes/properties) for the next daemon fixes.

## 7. Ship
- [ ] Rebuild cli/full .dmg with all make-disk fixes; redeploy the site
      (`XNU_SITE_URL=https://xnu-wasm.lucasgelfond.online bash deploy/build-site.sh &&
      (cd deploy && wrangler pages deploy)`); network on by default; GUI mode in the page.
- [x] No import: disks read in place, on demand (web/lazydisk.mjs: a .dmg by its block table,
      ?disk=URL with Range requests, writes in an OPFS overlay); 233 MB fetched to boot a 3.8 GB .dmg.
- [ ] decmpfs LZFSE/LZVN; real WKdm/LZ4 for the VM compressor.

## 8. Any host: Chrome on any platform (docs/any-host.md; Firefox/Safari work, not targets)
- [x] Chrome, Firefox, WebKit (Safari's engine), Chrome-as-Pixel-7: boot cases 40/40
      (XNU_BROWSERS=all); web/compat.mjs checks and messages; web/compat.html.
- [x] 32-bit-memory kernel (patches/xnu/0046 XNU_WASM_KVA_GIB=4 + tools/xnu-link/lower32.sh) for
      browsers without memory64 (Safari 26 = all iOS); the page's default (faster in Firefox/WebKit);
      runs in this Mac's Safari 26.6 JSC (tools/xnu-jsc/run.mjs).
- [x] kwemu's JIT and up to 2 GiB of RAM in the 32-bit build (cap_mem32; patches/xnu/0047).
- [ ] Lower kwemu's JIT threshold for short programs, measured on an idle machine (compile cost itself is 1-2%; no boot regression found, docs/any-host.md).
- [ ] Full object build with -DXNU_WASM_KVA_GIB=4 (today port/kva4-rebuild.txt); carry 0046 into the 121.6 rebase.
- [ ] Real devices: iPhone/iPad Safari, Android Chrome, Windows (memory limits, OPFS quotas).
- [ ] A disk without a Mac, from Apple's restore image (docs/disk-from-ipsw.md; tools/ipsw/remote-zip.mjs).
