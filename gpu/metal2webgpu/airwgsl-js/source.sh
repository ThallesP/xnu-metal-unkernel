#!/bin/bash
# The complete source of airwgsl_js.wasm as one tree, and that module built from it: what a site serving the
# module must offer with it (AirWgsl is AGPL-3.0-only).
#   gpu/metal2webgpu/airwgsl-js/source.sh TREE      (TREE: a new directory)
# Needs work/m2w/AirWgsl (a clone with the pinned commit), work/m2w/intrinsics.toml (gpu/metal2webgpu/README.md),
# cargo with wasm32-unknown-unknown. Writes only TREE. Build the result: TREE/build.sh.
set -euo pipefail
AIRWGSL_REV=16e99622d3523693afd9541c1c9b90bb6962b0b1   # BrowserPorts/AirWgsl, 2026-11-20
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
M2W=${M2W:-$ROOT/work/m2w}
TREE=${1:?usage: source.sh TREE}
[ ! -e "$TREE" ] || { echo "source.sh: $TREE exists" >&2; exit 1; }
git -C "$M2W/AirWgsl" cat-file -e "$AIRWGSL_REV^{commit}" || { echo "source.sh: $M2W/AirWgsl lacks $AIRWGSL_REV" >&2; exit 1; }
mkdir -p "$TREE/work/m2w/AirWgsl" "$TREE/gpu/metal2webgpu/airwgsl-js" "$TREE/gpu/metal2webgpu/patches"
TREE=$(cd "$TREE" && pwd)
git -C "$M2W/AirWgsl" archive "$AIRWGSL_REV" | tar -x -C "$TREE/work/m2w/AirWgsl"
cp -R "$ROOT/gpu/metal2webgpu/patches/airwgsl" "$TREE/gpu/metal2webgpu/patches/"
for p in airwgsl-macos26 airwgsl-xnu-wasm-gaps airwgsl-zz-host-math; do   # README.md's order
  patch -p1 -s -d "$TREE/work/m2w/AirWgsl" < "$TREE/gpu/metal2webgpu/patches/airwgsl/$p.patch"
done
cp "$M2W/intrinsics.toml" "$TREE/work/m2w/intrinsics.toml"   # the table AirWgsl's build.rs wants: air.* names and their families
cp -R "$ROOT/gpu/metal2webgpu/airwgsl-js/"{Cargo.toml,Cargo.lock,build.rs,src,source.sh} "$TREE/gpu/metal2webgpu/airwgsl-js/"
cp "$ROOT/LICENSE" "$TREE/gpu/metal2webgpu/airwgsl-js/LICENSE-MIT"
(cd "$TREE/gpu/metal2webgpu/airwgsl-js" && mkdir .cargo &&
 cargo vendor --locked --versioned-dirs --quiet vendor > .cargo/config.toml)
cat > "$TREE/build.sh" <<'SH'
#!/bin/bash
# Build airwgsl_js.wasm from this tree, offline (the crates are in vendor/). Needs cargo and wasm32-unknown-unknown.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
export AIRWGSL_INTRINSICS=$HERE/work/m2w/intrinsics.toml CARGO_TARGET_DIR=$HERE/target
export RUSTFLAGS="--remap-path-prefix=$HERE=/airwgsl-js --remap-path-prefix=${CARGO_HOME:-$HOME/.cargo}=/cargo --remap-path-prefix=$(rustc --print sysroot)=/rust"
cd "$HERE/gpu/metal2webgpu/airwgsl-js"
cargo build --release --locked --offline --target wasm32-unknown-unknown
cp "$CARGO_TARGET_DIR/wasm32-unknown-unknown/release/airwgsl_js.wasm" "$HERE/airwgsl_js.wasm"
SH
chmod +x "$TREE/build.sh"
cat > "$TREE/README.md" <<MD
airwgsl_js.wasm: AirWgsl (https://github.com/BrowserPorts/AirWgsl at $AIRWGSL_REV, AGPL-3.0-only:
work/m2w/AirWgsl/LICENSE and NOTICE) **modified by xnu-wasm on 2026-11-29**: work/m2w/AirWgsl is that commit with
gpu/metal2webgpu/patches/airwgsl/ applied. The JSON interface is gpu/metal2webgpu/airwgsl-js (this project's,
MIT OR Apache-2.0); the module as a whole is AGPL-3.0-only. Crates: gpu/metal2webgpu/airwgsl-js/vendor, each with its
license. work/m2w/intrinsics.toml is the table of air.* names the build reads.
Build: ./build.sh ($(rustc --version)).
MD
