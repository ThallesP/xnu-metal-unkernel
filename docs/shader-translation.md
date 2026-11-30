# Shader translation: any AIR, in the page

Apps' shaders reach the host as AIR (Metal's LLVM bitcode): in system and downloaded metallibs, from `newLibraryWithSource` (the guest's own
Metal compiler makes AIR) and from function stitching. One program translates all of it: `airwgsl_js.wasm` (third_party/AirWgsl with our
patches, AGPL-3.0-only, behind the MIT wrapper gpu/metal2webgpu/airwgsl-js). 2.98 MB, 0.81 MB gzipped. It runs in the page and under Node.

## Two paths, one code

- **On the fly** (always there): a pipeline's modules (its stages and the functions linked into them) → link by name → specialize
  (function constants) → static initializers → inline → SROA, mem2reg, constant folding, dead code (`src/passes`) → WGSL (`src/wgsl`).
  Boot 11, Node: 590 translations, 14.6 ms each on average.
- **Cache** of the same code's output: key = hash of the module (so its source id: commit, tree, patches, table, wrapper), the request (pipeline
  state, bindings, formats, constants, the host's features and limits) and the AIR bytes. Filled by use (IndexedDB in the page, a directory under
  Node) and by a pack (`scan/pretranslate.mjs`); `pretranslate.mjs --check` says what a pack would have served. The pack holds WGSL made from
  Apple's shaders: made on the user's Mac, never served. Nothing depends on it.

**Where the time goes** (boot 11, 60 min): translation 8.6 s. `pipelineMs` (111.9 s) is not a cost of that size: it sums, over 977 pipelines, the
wall time from `create*PipelineAsync` to its promise, which overlap and include waiting for the event loop. What the guest waited is
`pipelineWaitMs`: 22.1 s in 777 waits, 28 ms each: the browser's (Dawn's) pipeline compilation at first use. So the cache of translations saves at
most the first 8.6 s; first-use stalls need the *pipelines* early: recipes (key + state) of earlier runs are compiled at start
(`warm`, 200 of them in that boot), which helps where the recipes are the same. Creation is asynchronous already; the stall is that a draw needs its
pipeline. Chrome keeps compiled pipelines on disk between visits (not under our control, not measured here); Node's Dawn does not.

## A separate bitcode-to-bitcode step?

Wanted for including the pass elsewhere. What it would take: AirWgsl reads bitcode and has the IR and the passes (AGPL); it has no bitcode
writer, and an independent step under MIT needs its own reader, IR, passes and writer, or LLVM's (Apache-2.0; `opt` with
the needed passes built for wasm is tens of MB, not built here). What it would give: no coverage (the passes run already, on the
whole pipeline), and little time (the 14.6 ms include them; function constants come at run time, so folding and dead-code removal
must run then in any case; only reading and inlining could be saved). Not built; proposed only if another consumer appears. The passes are in their own files
(`src/passes/`, ours: `visible.rs`), which is the boundary a package would have.

Needs the whole pipeline: function constants, linked functions, vertex/fragment interfaces, bound texture formats. These are known when the
first draw is made, so that is when a pipeline is translated.

## Coverage against the language

`gpu/metal2webgpu/language/table.mjs`: every builtin × value type × form of MSL 3.1 (upstream's generator), compiled by the Mac's runtime
compiler, translated, and run on real Metal and on ours. Gate: `table.tsv` may not get worse. And by weight: `scan/scan.sh`, every function of every
metallib of macOS 26.6.2, `baseline.tsv`.

First full run (2026-11-30, 25G83, M-series Mac): 47379 forms, of which 15026 are MSL (the compiler takes them).

| state | forms | |
|---|---|---|
| exact | 4286 | bytes equal to real Metal |
| close | 471 | floats within 3e-5 (half 4e-3) |
| differ | 139 | run, and not equal: `table.tsv` names them: 49 extract_bits/insert_bits (the random inputs go past the width, which MSL leaves undefined; not separated), 17 tanh, 10 pow, about 25 other transcendentals, 18 atomics (results depend on order), 10 pixel formats, 4 sRGB unpack, others; only the first few were looked at |
| translated | 2648 | valid WGSL, not run (textures, graphics stages, other arguments) |
| refused | 7392 | below |
| Metal refuses, aborts | 90 | no pipeline on the Mac either |

Before the intrinsics table had the language's names (it had those of macOS's libraries: 2743 were missing): 3034 exact, 1798 translated, 6752 refused
as `unregistered-lowering`. Now none is.

Shape of support of what is refused (a capability that is not offered is answered no: M2W_CAPS, `tests/gpu/caps.test.mjs`):

| refused as | forms | shape | |
|---|---|---|---|
| simd-quad-functions, simdgroup-matrix | 2939 | emulated or exact | WGSL subgroups where the device has them (not requested yet; quad functions too); else a one-lane emulation only where the shader cannot tell. Families imply them: no query says no |
| texture-above-family | 1508 | exact for r32 read_write; else emulated | WebGPU read-write storage: r32 always, more with texture-formats-tier2; ms arrays not expressible. Answered no |
| imageblock-tile | 1508 | not expressible | tile memory; Apple families only, which are not offered |
| texture-fence | 372 | exact | a storage barrier; follows read_write |
| bfloat | 336 | emulated | bit operations on u32; cheap; answered no |
| texture-atomic | 144 | not expressible on textures | would need buffers behind; not offered |
| texture-buffer, texture-null, texture-lod-query, texture-min-lod-clamp | 348 | emulated | buffer-backed textures by buffer reads; LOD query by derivatives; min LOD by clamped explicit levels |
| icb-layout | 89 | not expressible | commands encoded by shaders |
| unbounded-pointer-provenance, pointer-in-memory | 45 | emulated | a tag per buffer and an index; not built |
| (argument buffers) | 0 | exact, with a limit | below |
| ray-tracing, mesh-object, function-tables-dynamic | 21 | not expressible natively | ray tracing and mesh stages by compute, tables by a switch over the pipeline's functions; answered no |
| pack-unpack, atomic-float, atomic-int64, rasterization-rate, others | 40 | mixed | atomic float by compare-exchange; 64-bit atomics not expressible |

By weight (all functions of all 296 metallibs): 11234 of 15180 stage functions translate (10783 before this work, 11133 before argument buffers), `scan/baseline.tsv` has the rest by kind.

**Argument buffers** (both tiers' code; `argumentBuffersSupport` says tier 1). A handle in one is 8 bytes of guest memory: a buffer's `gpuAddress`, a
texture's or sampler's object id. The translator (`passes::arguments`) makes each handle a stage loads an argument of its own and gives the path
to it (buffer, offsets, through pointers); the host follows the path in guest memory at each draw or dispatch (what the GPU wrote there first goes
back to memory) and binds what it finds. `MTLArgumentEncoder` (by function or by descriptors) lays out as real Metal does
(`guest/m2w_args.h`). An array indexed at run time (one index, or one over structs and one into each) becomes one binding per element present and a
choice by the index: up to 128 elements, and no more than the device binds in a stage (`maxSampledTexturesPerShaderStage` and the like); more is a
loud drop of the draw. Not expressible: a pointer made from an integer, a pointer the shader stores to device memory, commands and pipeline states
in argument buffers (indirect command buffers), a pointer chased through a run-time-indexed element. `tests/gpu/arguments.test.mjs` is the gate against real Metal.

**A refused shader** is a drop with its saved request and batch (`drops/`, `refused/`). A software path for one draw exists in principle: AirWgsl's own
interpreter runs AIR (it is what the refinement check uses), so a refused compute kernel or fragment function could be run per thread on the CPU over
read-back memory: thousands of times slower than the GPU, needs a rasterizer for draws, textures and samplers in software. Not built.
