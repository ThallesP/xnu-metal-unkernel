#!/bin/bash
# One machine-layer iteration: compile port/osfmk-wasm/*.c, link the kernel
# with stubs for the rest, and run kernel_bootstrap() in Node until the next
# missing piece. Needs the XNU objects from a previous run (OBJ_DIR) built by
# LLVM 18 (XNU_CC=clang), see agent-log.md.
# Usage: boot-iter.sh CFG_DIR OBJ_DIR OUT_DIR
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CFG=$1; OBJ=$2; OUT=$3
mkdir -p "$OUT/port"
cp -r "$OBJ/../stubs" "$OUT/port/" 2>/dev/null || true
export XNU_CC=${XNU_CC:-clang}
export XNU_CC_INCLUDE=${XNU_CC_INCLUDE:-$(clang -print-resource-dir)/include}
{ ls "$ROOT"/port/osfmk-wasm/*.c | sed 's/^/osfmk:/'; grep -v '^#' "$ROOT/port/reuse.txt" | grep .; } > "$OUT/port.txt"
python3 "$ROOT/tools/xnu-triage/tri3.py" --jobs 2 --only-wasm --obj --extra-flags=-O1 "$OUT/port" $(cat "$OUT/port.txt") | tail -1
python3 - "$OUT/port/results.json" <<'EOF'
import json, sys
for f, a, w, rc in json.load(open(sys.argv[1])):
    if rc:
        print('PORT FILE FAILED:', f, w[:3])
        sys.exit(1)
EOF
"$ROOT/tools/xnu-link/stub_link.sh" "$CFG" "$OUT/link" "$OBJ" "$OUT/port/obj" | tail -2
python3 "$ROOT/tools/xnu-link/table32.py" "$OUT/link/xnu.wasm" "$OUT/xnu.wasm" > /dev/null
node --experimental-wasm-memory64 "$ROOT/tools/xnu-node/run.mjs" "$OUT/xnu.wasm" --boot
