# The guest's Metal device

## Now: CPU Metal in the guest (works, 2026-11-29)

    kernel  port/iokit-wasm/XNUWasmAccelerator.cpp: an IOAccelerator on /arm-io/gpu,
            MetalPluginName XnuCpuMetal, MetalPluginClassName XnuCpuMetalDevice
    disk    /Library/GPUBundles/XnuCpuMetal.bundle (scripts/make-disk.sh installs a built one)
    bundle  xnulinux gpu/xnu-cpu-metal: Metal API -> XnuCpuMetalDevice (IOGPUMetalDevice
            subclass) -> metal2vulkan (AIR -> SPIR-V, Metal runtime on Vulkan)
            -> Vulkan loader -> Mesa lavapipe (llvmpipe JIT), all in the calling process

Build and test (no Xcode; shaders compile at run time through
newLibraryWithSource, which the plugin sends to the system's Metal compiler):

    tools/xnu-gpu/build.sh                                  # arm64 bundle, ~3 min after deps
    cc -arch arm64 -fobjc-arc -framework Foundation -framework Metal \
       -o work/bin/metalprobe-arm64 tests/darwin/probes/metalprobe.m
    work/bin/metalprobe-arm64 work/xnulinux/gpu/xnu-cpu-metal/dist/XnuCpuMetal.bundle   # host
    cc -arch arm64e ... -o work/bin/metalprobe tests/darwin/probes/metalprobe.m
    cp -c work/macos-full.img work/gpu-1.img
    tools/xnu-gpu/stage.sh work/gpu-1.img $PWD/work/bin/metalprobe                     # bundle + probe
    # guest: /usr/local/bin/metalprobe (single-user: export HOME=/var/root
    #        XNU_CPU_METAL_CACHE_DIR=/tmp/xcm; there is no per-user cache dir there)

Evidence (single-user, full image): MTLCopyAllDevices 1, device "llvmpipe (LLVM
22.1.8, 128 bits)", blit fill, render-pass clear + readback, a compute kernel
from source: all correct; boot + probe 9.5 s wall.

What it took:
- arm64 instead of arm64e: kwemu runs PAC as NOPs, so arm64 images relabeled
  arm64e (cpusubtype 0x80000002, the system's; clang's 0x81000002 "arm64e.v1"
  is refused: "have 'arm64e.v1', need 'arm64e'") load into arm64e processes
  (tools/xnu-gpu/relabel-arm64e.py). No arm64e LLVM build (~40 min).
- dyld takes only chained fixups for arm64e ("bad bind opcode 0x00"):
  lavapipe and the Rust bridge link with -Wl,-fixup_chains
  (patches/xnulinux/0001).
- No CSR change: Metal loaded the plugin from /Library/GPUBundles as is.
- The shader cache needs a writable per-user cache dir (DARWIN_USER_CACHE_DIR,
  or XNU_CPU_METAL_CACHE_DIR).

Slow parts to profile (all emulated arm64 under kwemu): device open (llvmpipe
init, LLVM's static constructors), shader compile (Metal compiler +
metal2vulkan + llvmpipe JIT of every pipeline), and every draw (llvmpipe's
JIT code runs in kwemu). The guest clock ran ~10x ahead of wall time in this
run (device open "81 s" in a 9.5 s boot): check mach_absolute_time's timebase.

## Without WebGPU: a prefilled shader cache for lavapipe (plan; 2026-11-30)

Where the browser has no WebGPU, lavapipe draws everything, and its first draw
with each shader runs LLVM under kwemu: 0.8-3.5 s per shader in
tests/darwin/probes/fsbench.m (six UI-like shaders: 10.5-13.5 s; with Mesa's disk
cache filled 0.64-0.75 s; agent-log 2026-11-30). Measured in the guest, single-user.

**Tested:**
- A cache filled in the guest, copied, keeps working: in another directory, owned
  by another uid, after touching the driver files, after a reboot. 2.2 MB and 23 files
  for the six shaders (about 370 KB each), plus 164 KB of metal2vulkan's own (`v1`,
  next to `mesa`). With `v1` too 677 ms, without 956-1236 ms.
- The process must be able to write the directory: root-owned and readable only, it
  is ignored (10.1 s). So: a copy per user.
- `GALLIVM_PERF=nopt` (no LLVM optimization): 4.7-5.8 s cold instead of 10.5-13.5 s,
  same pixels, and the second draws are no slower (10-63 ms against 12-60 ms). The
  draws are 64x64; a full-screen one with nopt was not timed. Entries of the two
  modes are not shared, so a seed is for one of them.

**What invalidates it** (read in Mesa 26.3.1's source, lp_screen.c and disk_cache.h;
the second and last lines also seen): the cache's key is
- the LC_UUID of libvulkan_lvp.dylib (and of LLVM, linked into it), so any rebuild
  of lavapipe that changes the code; not the mtime, the path, the signature or
  make-disk's arm64e relabel;
- `GALLIVM_PERF`;
- Mesa's CPU description: the number of CPUs, the feature flags (a guest with more
  CPUs or other FEAT_* bits misses), and the native vector width;
- per entry, the shader's NIR and the draw state compiled in. New metallibs (another
  macOS) or another metal2vulkan give misses, and the old entries are only unused.
A miss costs one compile. metal2vulkan's `v1` key was not read.

**The plan:**
1. *nopt by default* in the plugin (`configureLavapipeEnv`: `setenv("GALLIVM_PERF", "nopt", 0)`).
   Independent of the rest, about half of the cold cost. First time a blur-heavy frame both ways.
2. *The seed lives in the bundle*, not in user directories: make-disk puts `mesa/` and `v1/` in
   `XnuCpuMetal.bundle/Contents/Resources/seed` (root, readable). The plugin, when its own
   cache directory is new, copies the seed there: the copy is then the user's and writable. make-disk
   cannot do it itself: DARWIN_USER_CACHE_DIR does not exist before the user's first process runs, and
   every uid (WindowServer, loginwindow, SecurityAgent, the user, sandboxed apps) has another. Cost: the seed's
   size once per uid.
   Alternative without copies, not tried: Mesa's read-only Fossilize databases
   (`MESA_DISK_CACHE_COMBINE_RW_WITH_RO_FOZ`, `MESA_DISK_CACHE_READ_ONLY_FOZ_DBS`); the names are
   relative to the cache directory, so each directory needs a link.
3. *Filling it*: the shaders that matter are those WindowServer, RenderBox and AppKit use, so a run
   collects them: after a login boot (Node, on the Mac that makes the disk), take the cache directories
   of all users (/private/var/folders/*/*/C/xnu-cpu-metal-m2v), merge the files (content-named; the index
   file is not merged), and write them as the next disk's seed. It must run in the guest: a fill by the
   Mac's own lavapipe has another CPU description. Expected size: not measured for a login; at ~370 KB per
   shader, 100 shaders are about 37 MB (the plugin caps it at 256 MB).
4. *Not distributable*: the entries are machine code of Apple's shaders. Made on each user's Mac, never
   committed, never on the site. So a visitor without the Mac step fills it themselves, once.
It does not help the rest of a process's start on lavapipe: 2.7-6.8 s for the device and 1.7-3.2 s for
a library from source.

## Next: the host renders (the fast path)

The plugin already selects its Vulkan driver at device open
(XNU_CPU_METAL_DRIVER / XNU_CPU_METAL_ICD / XNU_CPU_METAL_BACKEND, or Venus
when an XnuDrm service exists). Two host-forwarding backends fit behind it
without touching Metal.framework, SkyLight or the plugin's Metal side:

1. **Vulkan forwarding (Venus-style), Node and native hosts.** A guest ICD
   that serializes Vulkan calls into a ring (shared memory: guest pages the
   host maps; doorbell = a new xnu_host import), the host decodes and calls a
   real Vulkan: MoltenVK on a Mac (-> Metal), native Vulkan elsewhere.
   Off the shelf: Mesa's Venus driver (guest, already in xnulinux gpu/venus)
   + virglrenderer's Venus renderer (host, C; build to native for Node).
   Replace virtio-gpu's transport with our ring; nothing else changes.
   Browser: no Vulkan there, so this alone does not serve the page.
2. **WebGPU replay, every host incl. the browser.** Forward at the
   Metal-plugin level instead of Vulkan: the plugin encodes Metal commands
   into the ring (BrowserPorts/WebMetal's wire protocol is the prior art),
   the host replays them on wgpu (wasm32 in the page's Worker on the
   browser's WebGPU; wgpu-native under Node). Shaders: AIR -> WGSL
   (BrowserPorts/AirWgsl, or metal2vulkan's AIR -> SPIR-V then naga/Tint
   SPIR-V -> WGSL; agent-log "Graphics" lists the lowering work: pointers ->
   storage offsets, argument buffers -> bind groups, u64 -> 2x u32).
   A cheaper first step on the same path: keep metal2vulkan, and make the
   forwarded API Vulkan *subset* WebGPU can express (render/compute, no
   sparse/pointers), translating SPIR-V to WGSL with naga on the host.

Surfaces: WindowServer composes into IOSurfaces (XNUWasmIOSurface.cpp); a
host-rendering backend must render into the same guest pages (or the host
keeps the master copy and the guest maps it), so the display's swap
(xnu_host.fb_present) can show the host's frame without a copy back.

Order: profile the CPU path first (it may be enough for a 1024x768 desktop
with CA's damage tracking); then (2) with naga for WebGPU, since the browser
is the product; (1) if Node hosts want native speed early.
