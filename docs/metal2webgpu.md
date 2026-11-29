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
