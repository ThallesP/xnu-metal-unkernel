#!/bin/bash
# Trial link of XNU's wasm64 objects: lists what is still undefined (the
# machine layer, IOKit C++, Apple-internal pieces) and signature mismatches.
# Usage: link.sh CFG_DIR OUT_DIR OBJ_DIR...
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
CFG=$1; OUT=$2; shift 2
mkdir -p "$OUT"
python3 "$HERE/select_objs.py" "$CFG" "$@" > "$OUT/objs.txt"
zig wasm-ld -mwasm64 --no-entry --export-all --error-limit=0 -o "$OUT/xnu.wasm" $(cat "$OUT/objs.txt") 2> "$OUT/link.err"
grep -o "undefined symbol: .*" "$OUT/link.err" | sed 's/undefined symbol: //' | sort -u > "$OUT/undefined.txt"
echo "$(wc -l < "$OUT/objs.txt") objects; $(wc -l < "$OUT/undefined.txt") undefined symbols; $(grep -c 'signature mismatch' "$OUT/link.err") signature mismatches"
