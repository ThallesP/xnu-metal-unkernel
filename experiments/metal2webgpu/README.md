# metal2webgpu: first measurements (2026-11-28)

Goal (agent-log, "Toward any Mac program"): Metal for the hosted macOS on
WebGPU. The guest's Metal device encodes commands; the host replays them on
wgpu. Shaders go AIR -> SPIR-V (steelbrain/metal2vulkan, GPL, fetched, never
committed) -> WGSL (naga). This directory measures how far that chain gets
today over metal2vulkan's public fixtures (1414 AIR `.ll` modules,
synthesized or compiled with Apple's `metal`, checked against real Metal).

Setup (Linux, no Mac needed):
- metal2vulkan @ 89fb4207967f7a354d3ae96b9d5f09d3ba852ad4, built with stable
  Rust 1.97 (`--ignore-rust-version`, its `.cargo/config.toml` nightly flags
  set aside; static.rust-lang.org was unreachable for the pinned nightly):
  `cargo build --release -p metal2vulkan --features cli`.
- `llvm-as`: a wrapper over zig's clang 21 (`.ll` needs LLVM 21+; it
  rewrites the module triple, which the translator does not mind).
- naga-cli 30.0.2 (`cargo install naga-cli`); spirv-tools from apt.
- `devfile/`: builds the `--device` file for a WebGPU-shaped target: the
  lavapipe profile without bufferDeviceAddress, shaderInt64 and the float
  controls, under `DevicePolicy::RESIDENT_TABLES` (metal2vulkan's Profile F:
  buffers through descriptors, no raw device addresses). The default
  (identity) policy needs device addresses, which WGSL does not have.
- `coverage.py`: every fixture through both steps; `OPT=1` folds
  specialization constants with spirv-opt first.

Results (results-2026-11-28.txt, default function per fixture, OPT=1):
- 787/1414 reach naga; 627 stop in metal2vulkan, mostly for harness reasons
  (render pipelines need --function/--fragment and vertex descriptors; tile
  functions need attachments), a few real ones (pointers loaded from memory
  need device addresses: 11; GPU-encoded indirect command buffers: 8).
- 0 pass naga yet. Top causes: expression validation (233), PointSize builtin
  (80; WebGPU points are 1 px: drop it), invalid ids (73), workgroup size
  from frozen spec constants (68), storage images without a format (53),
  inf/NaN float literals (60; WGSL forbids them: bit-cast), workgroup
  variable initializers (34), binding collisions (34), 8/16-bit ints (14),
  maximal reconvergence (13).
Next: fix these one bucket at a time, in a naga fork or as SPIR-V passes
before naga; then run passing WGSL on wgpu (Vulkan/lavapipe here, Metal on
the Mac) against metal2vulkan's own Vulkan results.
