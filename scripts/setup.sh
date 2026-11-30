#!/bin/bash
# Fetch pinned upstreams, apply our kwemu patches, build kwemu, run the A64 tests.
# Linux x86_64 or arm64; needs git, python3, clang (for tools/xnu-triage), node.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
W=${W:-$ROOT/work}
UNKERNEL_REV=c4a2fb0fa97190beef4cc0d6d470744658f125ec   # pithings/unkernel, 2026-11-28
XNU_REV=ac9718fb1af618d5ce8678d0dc6e8a58f252216f        # apple-oss-distributions/xnu, xnu-12377.121.6
XNULINUX_REV=b180a6a425fb8b67f1a064deadeda5df897bc74c   # AFK-surf/xnulinux
HFS_REV=124b970fd5390f1c2cd6f985478616a04f6eeb1f       # apple-oss-distributions/hfs, hfs-715.120.4 (built into the kernel)
PTHREAD_REV=1f4f5265b319111142f1bf3a27d4484ef5a98314   # apple-oss-distributions/libpthread, libpthread-539.100.4 (kern/, built in)
HID_REV=e31e90a24c27ad6cbe981650d12a1a4124065b03       # apple-oss-distributions/IOHIDFamily, IOHIDFamily-2238.120.5 (the HID kext, built in)
HID_DEFS_TAG=IOHIDFamily-1915.140.3                     # the last tag with its generated event-definition headers (tools/xnu-hid)
mkdir -p "$W"

fetch() { # url dir rev
  if [ ! -d "$2/.git" ]; then git init -q "$2" && git -C "$2" remote add origin "$1"; fi
  git -C "$2" fetch -q --depth 1 origin "$3" && git -C "$2" checkout -q --force FETCH_HEAD
}
fetch https://github.com/pithings/unkernel "$W/unkernel" $UNKERNEL_REV
fetch https://github.com/apple-oss-distributions/xnu "$W/xnu" $XNU_REV
fetch https://github.com/AFK-surf/xnulinux "$W/xnulinux" $XNULINUX_REV
fetch https://github.com/apple-oss-distributions/hfs "$W/hfs" $HFS_REV
for p in "$ROOT"/patches/hfs/*.patch; do git -C "$W/hfs" apply "$p"; done
fetch https://github.com/apple-oss-distributions/libpthread "$W/libpthread" $PTHREAD_REV
for p in "$ROOT"/patches/libpthread/*.patch; do git -C "$W/libpthread" apply "$p"; done
fetch https://github.com/apple-oss-distributions/IOHIDFamily "$W/IOHIDFamily" $HID_REV
for p in "$ROOT"/patches/IOHIDFamily/*.patch; do git -C "$W/IOHIDFamily" apply "$p"; done
git -C "$W/IOHIDFamily" fetch -q --depth 1 origin tag $HID_DEFS_TAG
mkdir -p "$W/IOHIDFamily-defs"
for f in IOHIDEventTypes.h IOHIDEventStructDefs.h IOHIDEventMacroDefs.h IOHIDEventFieldDefs.h; do
  git -C "$W/IOHIDFamily" show $HID_DEFS_TAG:IOHIDFamily/$f > "$W/IOHIDFamily-defs/$f"
done

# zig 0.16 (ziglang.org is often unreachable from sandboxes; PyPI has it)
if ! command -v zig >/dev/null || [ "$(zig version)" != 0.16.0 ]; then
  python3 -m venv "$W/zigenv" && "$W/zigenv/bin/pip" install -q ziglang==0.16.0
  ZIG="$("$W/zigenv/bin/python" -c 'import ziglang,os;print(os.path.dirname(ziglang.__file__))')/zig"
  mkdir -p "$W/bin" && ln -sf "$ZIG" "$W/bin/zig"; export PATH="$W/bin:$PATH"
fi

cd "$W/unkernel"
git checkout -q --force . && git clean -qfd src include test
for p in "$ROOT"/patches/kwemu/*.patch; do git apply "$p"; done
# ReleaseFast: the upstream harness reads undefined memory in Debug/ReleaseSafe (0xaa fill)
zig build -Doptimize=ReleaseFast

H=$W/unkernel/zig-out/bin/kwemu-harness
for t in pactest fnbench ldapr dot ldapur tbi; do
  zig cc -target aarch64-linux-musl -mcpu=generic+v8_4a+rcpc_immo+dotprod+lse -mbranch-protection=pac-ret+b-key -static -O2 \
    "$ROOT/tests/a64/$t.c" -o "$W/$t.elf"
done
cp "$W/pactest.elf" zig-out/guest/a64/pactest.elf
for m in "" "--ref" "--lockstep 7"; do echo "== pactest $m"; $H $m "$W/pactest.elf"; done
for t in ldapr dot ldapur tbi; do for m in "" "--ref" "--lockstep 3"; do $H $m "$W/$t.elf" && echo "$t $m: ok"; done; done
echo "== forged call (must fault)"; $H "$W/pactest.elf" forge || echo "faulted as expected (exit $?)"
for g in hello inttest simdmovetest cryptotest atomictest lsetest simdtest fptest simdfptest; do
  a=""; [ $g = hello ] && a="x y"
  $H zig-out/guest/a64/$g.elf $a >/dev/null 2>&1 || s=$?; echo "upstream guest $g: exit ${s:-0}"; unset s
done
# Darwin: a static arm64e Mach-O (Darwin syscall ABI, Mach trap, PAC) through the harness's Mach-O loader
zig cc -c -target aarch64-freestanding-none -mcpu=generic+v8_3a -mbranch-protection=pac-ret+b-key -ffreestanding -fno-pic -O2 \
  "$ROOT/tests/darwin/hello.c" -o "$W/darwin-hello.o"
zig ld.lld -T "$ROOT/tools/macho/static.ld" -static --build-id=none -z max-page-size=0x4000 "$W/darwin-hello.o" -o "$W/darwin-hello.elf"
python3 "$ROOT/tools/macho/mkstatic.py" "$W/darwin-hello.elf" "$W/darwin-hello.macho"
for m in "" "--ref" "--lockstep 5"; do echo "== darwin hello $m"; $H $m "$W/darwin-hello.macho"; done
echo "setup ok. JIT tests need Node >= 24 (table64/memory64): node test/a64-test.mjs zig-out"
