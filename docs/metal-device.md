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
