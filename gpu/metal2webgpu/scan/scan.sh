#!/bin/bash
# Offline coverage scan of the host GPU path's shader translation (like tools/xnu-isa for instructions): AirWgsl,
# built natively, over every function of every system metallib on this Mac, against the host GPU's WebGPU caps;
# each either compiles to WGSL that naga validates or is refused with a tracked item. The report ranks the refusals
# by how many functions of the GUI's libraries (WindowServer's compositor first) they block.
#   gpu/metal2webgpu/scan/scan.sh [OUT]          (default work/m2w/scan; needs cargo)
# Out: OUT/libs.txt, OUT/corpus (AIR modules), OUT/gate/results.tsv (per function), OUT/report.txt.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd); W=$R/work/m2w; OUT=${1:-$W/scan}
N=${NODE:-$HOME/.nvm/versions/node/v24.22.1/bin/node}
mkdir -p "$OUT"
rm -rf "${W:?}/tree"; "$R/gpu/metal2webgpu/airwgsl-js/source.sh" "$W/tree" > /dev/null; A=$W/tree/third_party/AirWgsl   # the patched tree
cp "$R/gpu/metal2webgpu/tools/m2w_extract.rs" "$A/patched/examples/"
export CARGO_TARGET_DIR=$W/target AIRWGSL_INTRINSICS=$A/intrinsics.toml
(cd "$A/patched" && cargo build -q --release --example m2w_extract --example wgsl_gate)
find /System/Library /System/iOSSupport/System/Library /usr/lib -name '*.metallib' 2>/dev/null | sort > "$OUT/libs.txt"
echo "metallibs: $(wc -l < "$OUT/libs.txt")"
rm -rf "$OUT/corpus" "$OUT/gate"
"$CARGO_TARGET_DIR/release/examples/m2w_extract" "$OUT/libs.txt" "$OUT/corpus" | tail -2
[ -f "$W/hostcaps.json" ] || "$N" "$R/gpu/metal2webgpu/scan/hostcaps.mjs" > "$W/hostcaps.json"
eval "$(python3 - "$W/hostcaps.json" <<'PY'
import json, sys
c = json.load(open(sys.argv[1]))
print("export AW_FEATURES=%s AW_WGSL_FEATURES=%s AW_LIMITS=%s" % (','.join(c['features']), ','.join(c['wgsl_language_features']),
      ','.join('%s=%d' % kv for kv in c['limits'].items())))
PY
)"
"$CARGO_TARGET_DIR/release/examples/wgsl_gate" "$OUT/corpus" "$OUT/gate" "$(sysctl -n hw.ncpu)" > "$OUT/gate.log" 2>&1 || true
python3 "$R/gpu/metal2webgpu/scan/report.py" "$OUT/corpus" "$OUT/gate" > "$OUT/report.txt"
cat "$OUT/report.txt" | head -60
