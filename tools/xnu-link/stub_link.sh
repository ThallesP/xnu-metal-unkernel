#!/bin/bash
# Link XNU completely into one wasm64 module: real objects + generated trap
# stubs for whatever the machine layer does not provide yet. Prints the stub
# counts (the machine layer's progress meter) and the module's host imports.
# Usage: stub_link.sh CFG_DIR OUT_DIR OBJ_DIR...
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
CFG=$1; OUT=$2; shift 2
mkdir -p "$OUT"
python3 "$HERE/select_objs.py" "$CFG" "$@" > "$OUT/objs.raw.txt"
# Mach-O linker sets -> wasm-ld __start_/__stop_ (see macho_sections.py)
python3 "$HERE/macho_sections.py" --batch "$OUT/objs" $(cat "$OUT/objs.raw.txt") > "$OUT/objs.txt"
# 1. what is undefined, and with which wasm signatures
zig wasm-ld -mwasm64 --no-entry --export-all --no-gc-sections --error-limit=0 -o "$OUT/probe.wasm" $(cat "$OUT/objs.txt") 2> "$OUT/probe.err" || true
grep -o "undefined symbol: .*" "$OUT/probe.err" | sed 's/undefined symbol: //' | sort -u > "$OUT/undefined.txt"
zig wasm-ld -mwasm64 --no-entry --export-all --no-gc-sections --allow-undefined -o "$OUT/undef.wasm" $(cat "$OUT/objs.txt") 2>/dev/null
python3 "$HERE/wasm_imports.py" "$OUT/undef.wasm" --json "$OUT/imports.json" > /dev/null
# names Apple's kernel link defines as aliases (config/*.exports), and what nothing defines
python3 "$HERE/kernel_aliases.py" "${XNU_SRC:?}" > "$OUT/aliases.json"
python3 "$HERE/check_undefined.py" "$OUT/undefined.txt" "$OUT/aliases.json" "$HERE/../../port/undefined-baseline.txt" "$HERE/../../port/undefined-allow.txt"
# 2. stubs
python3 "$HERE/gen_stubs.py" "$OUT/imports.json" "$OUT/undefined.txt" "$OUT/stubs.c" "$HERE/../../port/stub-defaults.txt" "$OUT/aliases.json"
${XNU_CC:-zig clang} -c --target=wasm64-unknown-unknown -O1 -w $(python3 "$HERE/../prefix_map.py") -o "$OUT/stubs.o" "$OUT/stubs.c"   # same LLVM as the objects (table32 vs table64)
# 3. the complete module. --global-base: data starts at VM_MIN_KERNEL_ADDRESS
# (0x4000; page 0 is the NULL page); wasm-ld's default 1024 put ~15 KiB of
# strings below it, and copyout() of them panicked ("kaddr not in kernel":
# sysctl -a, at kern.proc.tty's name).
rc=0
zig wasm-ld -mwasm64 --no-entry --global-base=16384 --export-all --no-gc-sections --error-limit=0 -z stack-size=8388608 --export=__stack_pointer --export-table -o "$OUT/xnu.wasm" $(cat "$OUT/objs.txt") "$OUT/stubs.o" 2> "$OUT/link.err" || rc=$?
python3 "$HERE/wasm_imports.py" "$OUT/xnu.wasm" > "$OUT/host-imports.txt"
echo "link rc=$rc; $(wc -c < "$OUT/xnu.wasm") bytes; host imports: $(wc -l < "$OUT/host-imports.txt"); signature mismatches: $(grep -c 'signature mismatch' "$OUT/link.err")"
