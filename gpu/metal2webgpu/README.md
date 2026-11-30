# metal2webgpu

Host-side replay of a guest's Metal command stream on wgpu (native backends, or
WebGPU in the browser via wasm32). Design and status: `docs/metal2webgpu.md`.
License of this directory's code: MIT OR Apache-2.0, except
`patches/airwgsl/*.patch`, which modify AirWgsl and are AGPL-3.0-only like it.

## Try it (on a Mac, no Xcode)

    # the translator (AGPL-3.0, fetched, never committed)
    W=$PWD/work/m2w; mkdir -p $W && git clone --depth 1 https://github.com/BrowserPorts/AirWgsl $W/AirWgsl
    (cd $W/AirWgsl && git apply ../../../gpu/metal2webgpu/patches/airwgsl/airwgsl-macos26.patch)
    (cd $W/AirWgsl && git apply ../../../gpu/metal2webgpu/patches/airwgsl/airwgsl-xnu-wasm-gaps.patch)   # QuartzCore's shaders
    (cd $W/AirWgsl && git apply ../../../gpu/metal2webgpu/patches/airwgsl/airwgsl-zz-host-math.patch)   # the host's own fast math (a host that passes the rounding self-test)
    cp gpu/metal2webgpu/tools/m2w_extract.rs $W/AirWgsl/examples/
    python3 gpu/metal2webgpu/tools/intrinsics_table.py $W/AirWgsl/tables/gen/families.toml > $W/intrinsics-stub.toml
    export CARGO_TARGET_DIR=$W/target
    (cd $W/AirWgsl && AIRWGSL_INTRINSICS=$W/intrinsics-stub.toml cargo build --release --example m2w_extract)
    printf '%s\n' /System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/SkyLightShaders.air64.metallib > $W/libs.txt
    $W/target/release/examples/m2w_extract $W/libs.txt $W/corpus          # AIR modules + air.* names
    python3 gpu/metal2webgpu/tools/intrinsics_table.py $W/AirWgsl/tables/gen/families.toml $W/corpus/names.txt > $W/intrinsics.toml
    (cd $W/AirWgsl && AIRWGSL_INTRINSICS=$W/intrinsics.toml cargo build --release --example wgsl_gate)
    $W/target/release/examples/wgsl_gate $W/corpus $W/gate 8              # WGSL per function, naga-validated
    python3 gpu/metal2webgpu/tools/gate_by_lib.py $W/corpus $W/gate

    # the replayer (ours)
    (cd gpu/metal2webgpu && cargo build --release)
    G=$W/gate; V=$(grep -P "\tSimpleVertex\t" $G/results.tsv | cut -f9); F=$(grep -P "\tSimpleTextureFragment\t" $G/results.tsv | cut -f9)
    python3 gpu/metal2webgpu/tools/record_skylight.py $G/wgsl/$V.wgsl $G/wgsl/$F.wgsl > /tmp/skylight.jsonl
    $CARGO_TARGET_DIR/release/m2w-replay /tmp/skylight.jsonl /tmp/m2w-out   # -> skylight-quad.ppm

wasm32 check: `cargo check --lib --no-default-features --features web --target wasm32-unknown-unknown`.
