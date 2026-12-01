#!/bin/bash
# port/smp for the tests (tests/smp): xnu_smp.c and a test file linked into one module over an imported shared memory.
# Not part of the kernel build. Usage: build-smp.sh OUT_DIR [test.c...]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$1; shift
. "$ROOT/tools/env.sh"
LD=${SMP_WASM_LD:-$(dirname "$XNU_CC")/wasm-ld}
mkdir -p "$OUT"
CF="--target=wasm64-unknown-unknown -O1 -Wall -Wextra -matomics -mbulk-memory -ffreestanding -nostdinc -I$ROOT/port/smp"
$XNU_CC $CF -c "$ROOT/port/smp/xnu_smp.c" -o "$OUT/xnu_smp.o"
for t in "$@"; do
  b=$(basename "$t" .c)
  $XNU_CC $CF -c "$t" -o "$OUT/$b.o"
  "$LD" -mwasm64 --no-entry --import-memory --shared-memory --max-memory=1073741824 -z stack-size=65536 \
    --export-all --export=__stack_pointer --export=__heap_base --export-table "$OUT/xnu_smp.o" "$OUT/$b.o" -o "$OUT/$b.wasm"
done
