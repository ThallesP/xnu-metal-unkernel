#!/bin/bash
# One machine-layer iteration: compile port/osfmk-wasm/*.c, link the kernel
# with stubs for the rest, and run kernel_bootstrap() in Node until the next
# missing piece. Needs the XNU objects from a previous run (OBJ_DIR) built by
# LLVM 18 (XNU_CC=clang), see agent-log.md.
# Usage: boot-iter.sh CFG_DIR OBJ_DIR OUT_DIR
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CFG=$1; OBJ=$2; OUT=$3
mkdir -p "$OUT/port/obj"
cp -r "$OBJ/../stubs" "$OUT/port/" 2>/dev/null || true
. "$ROOT/tools/env.sh"
{ ls "$ROOT"/port/osfmk-wasm/*.c | sed 's/^/osfmk:/'; ls "$ROOT"/port/iokit-wasm/*.cpp | sed 's/^/iokit:/'; cat "$ROOT/port/reuse.txt" "$ROOT/port/rebuild.txt" | grep -v '^#' | grep .; } > "$OUT/port.txt"
# Incremental (.d files); drop objects whose source left the list (stale duplicates).
python3 "$ROOT/tools/xnu-node/prune_objs.py" "$OUT/port.txt" "$OUT/port/obj"
t0=$(date +%s); python3 "$ROOT/tools/xnu-triage/tri3.py" --jobs "$(nproc)" --incremental --only-wasm --obj --extra-flags=-O1 "$OUT/port" $(cat "$OUT/port.txt") | tail -1
# port/raw: no XNU headers (the sysreg/WFE hooks the XNU objects call)
for f in "$ROOT"/port/raw/*.c; do
  "${XNU_CC:-clang}" --target=wasm64-unknown-unknown -O1 -ffreestanding -nostdinc -c "$f" \
    -o "$OUT/port/obj/raw__port__$(basename "$f").o"
done
python3 - "$OUT/port/results.json" <<'EOF'
import json, sys
for f, a, w, rc in json.load(open(sys.argv[1])):
    if rc:
        print('PORT FILE FAILED:', f, w[:3])
        sys.exit(1)
EOF
t1=$(date +%s); "$ROOT/tools/xnu-link/stub_link.sh" "$CFG" "$OUT/link" "$OBJ" "$OUT/port/obj" | tail -2
python3 "$ROOT/tools/xnu-link/table32.py" "$OUT/link/xnu.wasm" "$OUT/xnu-noasync.wasm" > /dev/null
# Asyncify: kernel threads are fibers the host switches (wasm_cswitch.c). Only
# needed where JSPI is missing (Node 22); the browser build can skip it.
# Unoptimized by default: 45 s instead of ~6 min (ASYNCIFY_OPT=-O1 for size).
t2=$(date +%s); "$WASM_OPT" --enable-memory64 --enable-bulk-memory --enable-sign-ext --enable-mutable-globals \
  --enable-nontrapping-float-to-int --asyncify --pass-arg=asyncify-imports@xnu_host.fiber_switch \
  ${ASYNCIFY_OPT:-} -g "$OUT/xnu-noasync.wasm" -o "$OUT/xnu.wasm"
t3=$(date +%s); echo "[iter] compile $((t1-t0))s link $((t2-t1))s asyncify $((t3-t2))s"
node --experimental-wasm-memory64 "$ROOT/tools/xnu-node/run.mjs" "$OUT/xnu.wasm" --boot
