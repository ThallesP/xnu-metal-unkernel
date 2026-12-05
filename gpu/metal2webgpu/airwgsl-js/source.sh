#!/bin/bash
# The complete source of airwgsl_js.wasm as one tree, and that module built from it: what a site serving the
# module must offer with it (AirWgsl is AGPL-3.0-only).
#   gpu/metal2webgpu/airwgsl-js/source.sh TREE      (TREE: a new directory)
# From third_party/AirWgsl (the vendored upstream commit, checked to be it; the ordered patches; intrinsics.toml) and this
# directory. Needs git, cargo with wasm32-unknown-unknown. Writes only TREE. Build the result: TREE/build.sh.
set -euo pipefail
AIRWGSL_REV=16e99622d3523693afd9541c1c9b90bb6962b0b1   # BrowserPorts/AirWgsl, 2026-11-20
AIRWGSL_TREE=67df8e651dad6d81783cc352fab1ac9048aa281e   # that commit's git tree: third_party/AirWgsl/upstream
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
V=$ROOT/third_party/AirWgsl
TREE=${1:?usage: source.sh TREE}
[ ! -e "$TREE" ] || { echo "source.sh: $TREE exists" >&2; exit 1; }
# the vendored tree is upstream's, byte for byte (git's own tree id over its files)
G=$(mktemp -d); trap 'rm -rf "${G:?}"' EXIT
git init -q "$G"
have=$(GIT_DIR=$G/.git GIT_WORK_TREE=$V/upstream sh -c 'git -c core.autocrlf=false add -A -f . && git write-tree')
[ "$have" = "$AIRWGSL_TREE" ] || { echo "source.sh: third_party/AirWgsl/upstream is tree $have, not $AIRWGSL_TREE ($AIRWGSL_REV)" >&2; exit 1; }
mkdir -p "$TREE/third_party/AirWgsl" "$TREE/gpu/metal2webgpu/airwgsl-js"
TREE=$(cd "$TREE" && pwd)
cp -R "$V/upstream" "$TREE/third_party/AirWgsl/patched"
cp -R "$V/patches" "$V/intrinsics.toml" "$V/README.vendor.md" "$TREE/third_party/AirWgsl/"   # (intrinsics.toml: the table AirWgsl's build.rs wants)
for p in "$V"/patches/*.patch; do   # in order
  patch -p1 -s --no-backup-if-mismatch -d "$TREE/third_party/AirWgsl/patched" < "$p"
done
cp -R "$ROOT/gpu/metal2webgpu/airwgsl-js/"{Cargo.toml,Cargo.lock,build.rs,src,source.sh} "$TREE/gpu/metal2webgpu/airwgsl-js/"
cp "$ROOT/LICENSE" "$TREE/gpu/metal2webgpu/airwgsl-js/LICENSE-MIT"
(cd "$TREE/gpu/metal2webgpu/airwgsl-js" && mkdir .cargo &&
 cargo vendor --locked --versioned-dirs --quiet vendor > .cargo/config.toml)
cat > "$TREE/build.sh" <<'SH'
#!/bin/bash
# Build airwgsl_js.wasm from this tree, offline (the crates are in vendor/). Needs cargo and wasm32-unknown-unknown.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd -P)   # physical: rustc records /private/var/... for a /var/... temp dir, and the remap must match it
export AIRWGSL_INTRINSICS=$HERE/third_party/AirWgsl/intrinsics.toml CARGO_TARGET_DIR=$HERE/target
export RUSTFLAGS="--remap-path-prefix=$HERE=/airwgsl-js --remap-path-prefix=${CARGO_HOME:-$HOME/.cargo}=/cargo --remap-path-prefix=$(rustc --print sysroot)=/rust"
cd "$HERE/gpu/metal2webgpu/airwgsl-js"
cargo build --release --locked --offline --target wasm32-unknown-unknown
cp "$CARGO_TARGET_DIR/wasm32-unknown-unknown/release/airwgsl_js.wasm" "$HERE/airwgsl_js.wasm"
SH
chmod +x "$TREE/build.sh"
cat > "$TREE/README.md" <<MD
airwgsl_js.wasm: AirWgsl (https://github.com/BrowserPorts/AirWgsl at $AIRWGSL_REV, AGPL-3.0-only:
third_party/AirWgsl/patched/LICENSE and NOTICE) **modified by xnu-wasm, 2026-11-29 and later**: third_party/AirWgsl/patched
is that commit with third_party/AirWgsl/patches/ applied (AGPL-3.0-only too). The JSON interface is
gpu/metal2webgpu/airwgsl-js (this project's, MIT); the module as a whole is AGPL-3.0-only. Crates:
gpu/metal2webgpu/airwgsl-js/vendor, each with its license. third_party/AirWgsl/intrinsics.toml is the table of air.* names
the build reads.
Build: ./build.sh ($(rustc --version)).
MD
