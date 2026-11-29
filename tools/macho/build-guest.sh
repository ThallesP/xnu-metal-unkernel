#!/bin/bash
# Build a static arm64e Mach-O test guest on Linux (no Apple toolchain):
# zig's clang for aarch64 (PAC as arm64e uses it), lld with static.ld, then
# mkstatic.py wraps the ELF. Usage: build-guest.sh SRC.c [OUT]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
src=$1; out=${2:-${src%.c}}; t=$(mktemp -d)
zig cc -c -target aarch64-freestanding-none -mcpu=generic+v8_3a -mbranch-protection=pac-ret+b-key \
  -ffreestanding -fno-pic -fno-builtin -O2 -I"$(dirname "$src")" "$src" -o "$t/g.o"
zig ld.lld -T "$ROOT/tools/macho/static.ld" -static --build-id=none -z max-page-size=0x4000 -e _start "$t/g.o" -o "$t/g.elf"
python3 "$ROOT/tools/macho/mkstatic.py" "$t/g.elf" "$out"
echo "$out"
