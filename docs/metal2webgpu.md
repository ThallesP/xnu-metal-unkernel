# metal2webgpu: the guest's Metal on the host's GPU

The fast path for graphics (agent-log "Graphics"): a guest Metal driver records
what its command buffers do; the host translates the shaders (AIR -> WGSL) and
replays the commands on one wgpu device: wgpu's native backend under Node (Metal
on a Mac), WebGPU in the browser. The CPU path (xnulinux's XnuCpuMetal:
metal2vulkan + lavapipe inside the guest) is the bring-up route; this is the one
that is fast enough for a desktop.

Status (2026-11-29, host-only prototype, no guest yet): **shader translation of
the system's own metallibs works for most of what the desktop needs, and a
translated SkyLight draw replays correctly on wgpu.** Code: `gpu/metal2webgpu/`.

## 0. The guest -> host path (2026-11-29, works in Node and in Chrome)

The guest's Metal now renders on the host GPU: the XnuCpuMetal plugin
(unchanged) over our `libxnu_m2v.dylib` host backend, the XNUWasmGPU user
client (arena + doorbell), `host/gpu.mjs` replaying on WebGPU, AirWgsl for
AIR -> WGSL. Evidence, single-user boot of the full image on this Mac (Dawn's
`webgpu` npm package on Metal under Node):

| guest test | host GPU (this) | lavapipe in the guest | the Mac's own Metal |
|---|---|---|---|
| metalprobe: fill / clear / compute from source | all correct | all correct | - |
| device open | 368 ms | 4,262-6,035 ms | 24 ms |
| metalbench: textured quad, 1024x768, pixels | 0xff000000 0xff428075 0xff81e912 | same | same |
| metalbench: frame (after the first) | 0.70 ms mean, 0.32 best (Chrome: 0.44 / 0.25; both 8.5-9 ms before batches ran in the doorbell) | 491 ms mean | 0.46 ms |
| boot + metalbench, wall | 6 s | 28 s | - |

In the page (tests/browser/gpu.spec.mjs, headless Chrome 159 on this Mac's
Metal through navigator.gpu in the kernel's Worker): the same results and
pixels; boot to the prompt 8 s with the 24 GB image read in place
(`?direct=1`: web/worker.mjs reads the picked File with FileReaderSync,
writes go to a RAM overlay; no OPFS copy), both probes 3.4 s.

Latency: a batch without readbacks is replayed and submitted inside the
doorbell call (`xnu_host.gpu_submit`), so done_seq is set before the guest's
next instruction; before, replay waited for the kernel loop's next yield
(~8 ms), which was the whole frame time. Batches that read back (getBytes,
shared buffers a shader wrote, memory-backed textures) finish in the event
loop after mapAsync; while one is pending the kernel loop yields on every
fiber switch (`gpu.busy()`). metalbench's 35 batches in Chrome: 0.52 ms each
on average on the host (decode, encode, submit; including the pipeline
compile and three 1-pixel readbacks, 0.27 ms of it waiting on the GPU);
`window.xnu.gpuStats()` gives the counters.

### The display from the GPU (scanout)

What WindowServer does for each frame (tests/darwin/probes/metalscanout.m):
Metal renders into an IOSurface-backed texture (two surfaces, alternating),
then an IOMobileFramebuffer swap puts the surface on the display. XnuCpuMetal
keeps an IOSurface texture as a GPU texture and copies it back into the
surface after each command buffer (a whole-texture getBytes); the host backend
reads and writes IOSurface memory in place (wired, one kernel address while it lives;
no other guest memory but the process's arena: host/gpu.mjs memoryRange),
so the host learns which surface mirrors which texture. On a swap the display
(XNUWasmDisplay.cpp) asks the host first (`xnu_host.fb_present_surface`):
host/gpu.mjs finds the texture and shows it itself, copying it into the page's
WebGPU canvas (an OffscreenCanvas in the Worker, `#gpuscreen` over `#screen`)
or reading it back for Node's `XNU_FB=*.png`; the kernel's scanout copy and
fb_present are skipped. From then on that texture's copy back into guest
memory is skipped too (`XNU_GPU_SCANOUT_READBACK=1` keeps it, for guests that
read their surfaces with the CPU; CPU-drawn surfaces still take the copy path).

metalscanout, 30 frames 1024x768: render + wait 2.80 -> 0.74-0.81 ms, swap
0.38 -> 0.06-0.10 ms per frame (Node and Chrome alike); 28 of 30 3-MB
readbacks gone. Tests: tests/gpu/scanout.test.mjs (Node, PNG pixels) and
tests/browser/gpu.spec.mjs (the canvas's pixels from a screenshot).

CPU access: IOSurface lock/unlock reach the host (`xnu_host.surface_cpu`): a read
lock waits for a read-back of a GPU-newer texture, a write unlock merges the
CPU's changes (a diff against the memory as it was when it went stale).

Fences: IOSurfaceSharedEvent is in the kernel (XNUWasmIOSurface.cpp), Metal
shared events of the plugin are tied to it (`newSharedEventWithMachPort:`,
`eventPort`, added from m2w_guest.c), and IOMFB swaps wait on and signal their
events. That is what WindowServer's CompositorMetal needs per frame; with it
WindowServer composites and swaps frames on this path (agent-log).

Half-float surfaces (IOSurface 'RGhA', rgba16float textures) are converted on the GPU by the
rule of the kernel's copy path (port/iokit-wasm/wasm_scanout.h): below 0 and NaN 0, 1.0 and above
255, else the nearest of 255 steps. The values are taken as display values: no transfer function, no
tone mapping. Not verified against what CoreAnimation writes (its surfaces' colour space is not read).
Other formats, and textures of another format than the surface, go through the kernel's copy.

### Coverage, cache, pre-translation

The system's shader libraries are fixed per macOS build, so their coverage is
measured up front: `gpu/metal2webgpu/scan/scan.sh` runs AirWgsl natively over
every function of every system metallib (naga validates the WGSL) against the
host device's caps and ranks refusals by the GUI libraries they block
(`scan/report-macos-26.6.txt`). Gaps are fixed in that order
(`third_party/AirWgsl/patches/0002-gaps.patch`).

Translations are cached by (translator build, request with function
constants, bindings and formats, AIR bytes): `work/gpu-cache` under Node,
IndexedDB in the page (`?gpucache=PACK.json` adds a pack). The host records
each request as a template without Apple bytes (`requests.jsonl`);
`scan/pretranslate.mjs` rebuilds them from the user's own metallibs at
make-disk time with the same keys (36/36 of a WindowServer run hit). Within a
run, shader modules and pipelines are reused across equal requests.

The guest's Metal device reports GPU families Mac1-2 and Common1-3 (an Intel
Mac's), not Apple ones: Apple1+ makes QuartzCore use framebuffer fetch more and
Apple4+ imageblock kernels. QuartzCore's generic fragment function still fetches
under WindowServer (2 of 166 draws of the login boot): host/gpu.mjs draws such a
pipeline one primitive at a time, each from a copy of the target (AirWgsl's
PerPrimitive pass plan; its overlap prover is not used).

Arithmetic: at start the host runs AirWgsl's self-test of f32 `+ - *` and `fma` on
the device (8 ms). Passed, fast-math AIR uses WGSL's own operations and the host's
powr, sqrt, exp, sin... (requests carry `math`, `fast_math`); else, or with
`XNU_GPU_MATH=exact`, every one is an integer soft-float call, exact and slow: the
same function compiled in 95 s instead of 9.5 s. tests/gpu/shaders.test.mjs compares
both with the Mac's Metal.

Frame rate (host/framerate.mjs): `window.xnu.gpuStats()` has `frames` (fps, fps10,
longestGapMs, presents, drawn, overwritten); `?fps=1` or `xnu.showFps()` shows it on
the page; Node prints it at exit, with `XNU_FPS=SECONDS` that often. A frame is a swap
of a picture drawn into since it was last shown, and, on the canvas, one the browser took:
an idle screen is 0.

Pipelines compile in the background (createRenderPipelineAsync); a batch that needs
one waits, with those after it, and the guest goes on. Each is written down
(`pipelines.jsonl`, or `pipeline:` entries of the page's cache or a pack) and made
at the start of the next run (`warm`).

QuartzCore draws with a generic function (2.4 MB of WGSL) until a specialized
pipeline exists; stage-host-backend.sh gives WindowServer CA_DISABLE_GENERIC_SHADERS.

What does not fit WebGPU is handled by class (tests/gpu/robust.test.mjs): a resource read and
written in one pass or dispatch (copies, split passes), resources that share guest memory
(written back within a batch), empty argument slots (zeros), released or refused objects (kept
for 8 batches; refused with what they were). host/formats.mjs has every MTLPixelFormat. What is
not done is counted by process and kind: `(await window.xnu.gpuStats()).drops`, Node's exit line, and the
first of each kind in `drops/` of the cache directory (XNU_GPU_CACHE).

Textures over guest memory (buffers' linear textures, IOSurfaces) are uploaded
at the first use in each batch, sampled ones included, and what a shader or a
render pass writes to them goes back to the memory.

Pieces:
- `gpu/metal2webgpu/guest/m2w_proto.h`: the wire protocol (commands as u64
  fields; object ids; host addresses; header with submit/done sequence numbers).
- `gpu/metal2webgpu/guest/m2w_guest.c`: the bridge's C ABI (145 `xm2v_*`
  functions) encoding into the arena: buffers live in the arena (zero copy),
  textures on the host, readbacks synchronous, events signaled at completion.
- Large copies to and from a texture's memory: in place where the memory is a surface (the pages are touched first, as an untouched one has
  no translation), else through the arena by bands of rows; a surface copy that fails is tried again at the next use. A full arena grows by
  segments (`wasm_gpu_max_mb`, 64 MiB of arena and segments for a client). Looking for a lost copy: `XNU_GPU_CAPTURE=NAME` (guest data: local).
- `port/iokit-wasm/XNUWasmGPU.cpp`: per-process 64 MiB arena (wired kernel
  memory = host linear memory), doorbell `xnu_host.gpu_submit`, user range
  translation (IOSurfaces); published only when the host has a GPU
  (`xnu_host.gpu_present`).
- `host/gpu.mjs`: the executor (WebGPU objects per guest id, pipeline variants
  compiled by AirWgsl per draw/dispatch bindings, buffers uploaded on first use
  per batch and read back when GPU-written, memory-backed textures synced both
  ways, completion without a GPU wait when nothing is read back).
- `gpu/metal2webgpu/airwgsl-js`: AirWgsl as a 2.9 MB wasm32 module with a JSON
  C ABI (Node and the page); AGPL-3.0 through AirWgsl: built locally, served at
  `/gpu/` by web/serve.mjs, never committed.
- `tests/gpu/replay.test.mjs` (host only), `tests/darwin/probes/metalbench.m`.

Run:

    (cd work/gpu-node && npm install --ignore-scripts webgpu@0.6.2)        # Dawn for Node
    gpu/metal2webgpu/airwgsl-js/default.sh      # work/m2w/target-js/.../airwgsl_js.wasm from the patches here, in a fresh tree
                                                # (not cargo on a tree of your own: its patches may be older). The module says what it is
                                                # built from; tests refuse one that is older (source-id.mjs)
    cp -c work/macos-full-gpu.img work/gfx.img
    gpu/metal2webgpu/tools/stage-host-backend.sh work/gfx.img $PWD/work/bin/metalbench
    XNU_GPU=1 XNU_BOOTARGS=-s node tools/xnu-node/run.mjs KERNEL --boot --disk work/gfx.img
    # page: ?gpu=1 (navigator.gpu in the Worker; /gpu/airwgsl_js.wasm); test:
    cp -c work/macos-full-gpu.img work/gfx.img && gpu/metal2webgpu/tools/stage-host-backend.sh work/gfx.img \
      $PWD/work/bin/metalprobe $PWD/work/bin/metalbench
    (cd tests/browser && XNU_BUILD=$PWD/../../work/bi-gfx npx playwright test gpu.spec.mjs)

Lessons: Dawn's Node binding needs the GPU instance kept alive (a collected
instance crashes in `InstanceBase::ProcessEvents`) and cannot take guest-memory
views above 4 GiB (memory64): uploads copy the range first. Metal reads and
writes only `width x bytes-per-pixel` of each row in getBytes/replaceRegion.

Next: an automatic backend choice in one bundle (host GPU when XNUWasmGPU
exists, lavapipe otherwise); function constants and argument buffers; the
display scanning out host textures directly (no IOSurface readback); compute
non-uniform grids (AirWgsl's A10X profile refuses them); a page test.

## 1. Shader translation: which translator

| candidate | result on this Mac (macOS 26.6.1, AIR from system metallibs, no Xcode) |
|---|---|
| BrowserPorts/AirWgsl (AIR -> WGSL directly; Rust, no deps, wasm32-ready) | works: numbers below. License **AGPL-3.0-only** (owner's call; it would run host-side, in the page or Node). Needs an intrinsic table (`air.*` name -> family) that its repo does not ship: `gpu/metal2webgpu/tools/intrinsics_table.py` builds one from AirWgsl's own `tables/gen/families.toml` and the names the metallibs use (no Xcode, no ipsw). Two macOS 26 differences needed a patch (`gpu/metal2webgpu/patches/airwgsl/airwgsl-macos26.patch`): the `SDK Version` module flag is `[3 x i32]`, and constant samplers are `[2 x i64]` whose first word is the iPadOS sampler word without its valid bit 63. |
| metal2vulkan AIR -> SPIR-V, then naga spv-in -> WGSL | 0/787 end to end (agent-log, naga 30 and trunk: push constants / "immediate data" types). Not rerun. |
| Tint's SPIR-V reader | not tried (needs a Dawn build); would replace only naga in the row above. |
| BrowserPorts/WebMetal (guest driver + wire protocol + host executor on WebGPU, uses AirWgsl) | cloned, not built here; same AGPL-3.0. Its design is what this doc proposes; whether to adopt it whole is the owner's call. |

**Decision for the prototype: AirWgsl**, the only path that turns real AIR into
valid WGSL today. Our own code (`gpu/metal2webgpu`, MIT/Apache) does not link
it: the replayer takes WGSL in the stream, so the translator is swappable.

AirWgsl gate (`examples/wgsl_gate.rs`: every function lowered on its own,
function constants zero, the WGSL validated by naga 29), after the patch:

| corpus | functions | compiled (naga-valid WGSL) |
|---|---|---|
| SkyLight (WindowServer's compositor, `SkyLightShaders.air64.metallib`) | 31 | **22** |
| QuartzCore (Core Animation, `default.metallib`) | 180 | **135** |
| CoreImage `default.metallib` | 60 | 31 |
| all 169 system metallibs (GPU drivers' runtime libraries excluded) | 21,650 | 7,135 (naga rejected 1) |

Of the 14,514 refusals over all metallibs, 8,734 are visible/stitchable
functions (linked into other shaders, not pipeline stages; they translate
when linked into a pipeline). Most of the rest are AirWgsl's device profile
(it targets the A10X / Apple3 family: simdgroup functions, ray tracing, bfloat
are refused as "above family", though WebGPU's subgroups could cover part) or
its exactness policy. Results: `gpu/metal2webgpu/results/`.

SkyLight's 9 refusals are all `texture-fetch-filtering`: linear filtering with
`clampToZero` addressing or unnormalized coordinates. WebGPU has neither, and
AirWgsl refuses rather than emulate them approximately (Metal states no
filter-weight precision). For a desktop an emulation in the shader (manual
bilinear with a zero border) is fine: a "relaxed" lowering mode is the first
translator change to make. QuartzCore's next blockers: `air.get_read_sampler`
(16, not in AirWgsl's families), imageblocks/tile shaders (16).

## 2. Replay: `gpu/metal2webgpu`

`m2w-replay STREAM.jsonl OUT_DIR` replays a command stream on wgpu and writes
presented frames as PPM. The library (`src/lib.rs`) is target-independent: it
builds for wasm32 with wgpu's WebGPU backend (`--no-default-features --features
web --target wasm32-unknown-unknown`; checked, not yet run in a page).

Demo (`tools/record_skylight.py`): SkyLight's own `SimpleVertex` +
`SimpleTextureFragment`, as AirWgsl translated them from the system metallib,
draw a textured, linearly filtered quad (what the compositor does for every
window), then a blit and two presents: correct image, 0 validation errors,
17 commands, 4 submits, 14 ms replay (warm; first run 240 ms, mostly pipeline
compilation) on this Mac's Metal backend.

## 3. Wire protocol (sketch)

Object ids chosen by the guest, as Metal's objects are (one id space per
guest process, mapped per connection). Commands (prototype: JSON lines with hex
blobs; production: a binary encoding in a shared-memory ring):

- resources: `buffer {id, size, data?}`, `write_buffer {id, offset, data}`
  (dirty ranges of shared buffers at commit), `texture {id, w, h, format,
  data?}`, `sampler {id, filters, address}`
- programs: `shader {id, wgsl, group_remap}` (production: `air_module {hash,
  bitcode}` once, then the host translates per pipeline variant, as AirWgsl's
  `compile` wants: modules + pipeline state + bindings at the draw),
  `render_pipeline {id, vs, fs, format, topology, blend}`
- encoding: `bind_group`, `render_pass {target, clear, draws}`, `copy_texture`,
  then compute passes, indirect draws, events/fences
- presentation: `present {texture}`: the IOSurface the display (our
  AppleParavirtDisplay) scans out, or a CAMetalLayer drawable

Transport in xnu-wasm: guest memory is the host's wasm linear memory, so no
copies are needed: a ring in memory the guest process maps from an
IOAccelerator user client (our `XNUWasmAccelerator` already names
`IOUserClientClass`), and one doorbell host import (`xnu_host.gpu_submit(ring,
head)`) that the kernel calls; the host reads commands straight out of guest
memory, replays them, and signals completion (MTLSharedEvent values) back.
IOSurfaces the GPU writes are host textures; the display's scanout reads them
without a round trip through guest memory when both sides are on the host.

## 4. Guest side: what feeds it

- (A) A Metal plugin in /Library/GPUBundles (as XnuCpuMetal is) whose
  MTLDevice/encoders record into the ring instead of executing: WebMetal's guest
  driver is exactly this (AGPL); xnulinux's XnuCpuMetalDevice shows the ABI a
  plugin must present (IOGPUMetalDevice subclass, MTLDeviceSPI). Recommended:
  the protocol stays at Metal's level, which maps 1:1 onto WebGPU objects.
- (B) Keep XnuCpuMetal (Metal -> metal2vulkan -> Vulkan) and forward Vulkan
  (Venus) to the host. Works under Node on a Mac (host Vulkan = MoltenVK), but a
  browser has no Vulkan: it would need a Vulkan-on-WebGPU layer that does not
  exist off the shelf. Not recommended for the browser.

## 5. Next

1. Translator: relaxed filtering mode (SkyLight 31/31), `air.get_read_sampler`,
   compile whole render pipelines with `airwgsl::compile` (joint binding
   layout, instead of per-stage translation + `group_remap`).
2. Replay: binary ring encoding, compute passes, the wasm32 build presenting to
   the page's canvas (the UI work's canvas), readback for IOSurfaces the guest
   CPU reads.
3. Guest: the recording Metal plugin (A) behind the same IOAccelerator, a ring
   user client in the kernel, the doorbell import.
4. Owner decision: AGPL-3.0 for the host-side translator (AirWgsl), or invest
   in the naga/Tint path (SPIR-V from metal2vulkan).
