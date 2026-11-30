# metal2webgpu

Host-side replay of a guest's Metal command stream on wgpu (native backends, or
WebGPU in the browser via wasm32). Design and status: `docs/metal2webgpu.md`.
License of this directory's code: MIT. The translator it calls, AirWgsl, is in `third_party/AirWgsl` (AGPL-3.0-only,
vendored, with our patches); `airwgsl-js` links it, so the built wasm is AGPL-3.0-only.

## Try it (on a Mac, no Xcode)

    # the translator's default module (third_party/AirWgsl, AGPL-3.0-only)
    gpu/metal2webgpu/airwgsl-js/default.sh
    # its tree and the crate natively, for the scan's tools
    gpu/metal2webgpu/airwgsl-js/source.sh $PWD/work/m2w/tree
    W=$PWD/work/m2w; A=$W/tree/third_party/AirWgsl/patched; export CARGO_TARGET_DIR=$W/target AIRWGSL_INTRINSICS=$W/tree/third_party/AirWgsl/intrinsics.toml
    cp gpu/metal2webgpu/tools/m2w_extract.rs $A/examples/
    (cd $A && cargo build --release --example m2w_extract --example wgsl_gate)
    printf '%s\n' /System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/SkyLightShaders.air64.metallib > $W/libs.txt
    $W/target/release/examples/m2w_extract $W/libs.txt $W/corpus          # AIR modules + air.* names
    $W/target/release/examples/wgsl_gate $W/corpus $W/gate 8              # WGSL per function, naga-validated
    python3 gpu/metal2webgpu/tools/gate_by_lib.py $W/corpus $W/gate

    # the replayer (ours)
    (cd gpu/metal2webgpu && cargo build --release)
    G=$W/gate; V=$(grep -P "\tSimpleVertex\t" $G/results.tsv | cut -f9); F=$(grep -P "\tSimpleTextureFragment\t" $G/results.tsv | cut -f9)
    python3 gpu/metal2webgpu/tools/record_skylight.py $G/wgsl/$V.wgsl $G/wgsl/$F.wgsl > /tmp/skylight.jsonl
    $CARGO_TARGET_DIR/release/m2w-replay /tmp/skylight.jsonl /tmp/m2w-out   # -> skylight-quad.ppm

wasm32 check: `cargo check --lib --no-default-features --features web --target wasm32-unknown-unknown`.
