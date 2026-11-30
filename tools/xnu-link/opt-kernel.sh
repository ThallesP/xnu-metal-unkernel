#!/bin/bash
# An optimized copy of a finished build: boot-iter.sh's binaryen step (fpcast-emu, asyncify) rerun on
# BUILD/xnu-noasync.wasm with -O1 after it, the same kwemu beside it. No kernel build; about a minute.
# (boot-iter.sh does it itself with ASYNCIFY_OPT=-O1.)
#   tools/xnu-link/opt-kernel.sh BUILD OUT [LEVEL]      LEVEL: -O1 (default), -O2, or "" (must reproduce BUILD/xnu.wasm)
# A snapshot belongs to the kernel that made it: OUT cannot load BUILD's.
set -euo pipefail
B=$1; O=$2; L=${3--O1}
[ "$(cd "$B" && pwd)" != "$(mkdir -p "$O" && cd "$O" && pwd)" ] || { echo "opt-kernel.sh: OUT must not be BUILD" >&2; exit 2; }
"${WASM_OPT:-wasm-opt}" --enable-memory64 --enable-bulk-memory --enable-sign-ext --enable-mutable-globals \
  --enable-nontrapping-float-to-int --fpcast-emu --pass-arg=max-func-params@16 \
  --asyncify --pass-arg=asyncify-imports@xnu_host.fiber_switch $L -g "$B/xnu-noasync.wasm" -o "$O/xnu.wasm"
cp "$B/kwemu.wasm" "$O/kwemu.wasm"
cp "$B/xnu-noasync.wasm" "$O/xnu-noasync.wasm"   # the layout check and a later relink read it
if [ -z "$L" ]; then cmp "$B/xnu.wasm" "$O/xnu.wasm"; fi
echo "opt-kernel: $(wc -c < "$B/xnu.wasm") -> $(wc -c < "$O/xnu.wasm") bytes ($O/xnu.wasm)"
