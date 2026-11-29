#!/bin/bash
# Prepare the pinned XNU tree for wasm work: apply patches/xnu, build migcom,
# generate MIG headers and config option headers into $W/xnugen.
# Run scripts/setup.sh first (it fetches $W/xnu and installs zig).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
W=${W:-$ROOT/work}
X=$W/xnu
cd "$X"
if ! git rev-parse -q --verify refs/heads/wasm >/dev/null; then
  git checkout -q -b wasm
  for p in "$ROOT"/patches/xnu/*.patch; do
    git -c user.name=xnu-wasm -c user.email=xnu-wasm@localhost am -q "$p"
  done
fi
"$ROOT/tools/migcom/build.sh" "$X" "$W/migcom"
rm -rf "$W/xnugen" && mkdir -p "$W/xnugen"
python3 "$ROOT/tools/xnu-gen/gen_config.py" "$X" "$W/xnugen/cfg"
mv "$W/xnugen/cfg/options" "$W/xnugen/options"; mv "$W/xnugen/cfg/defines.txt" "$W/xnugen/"
mkdir -p "$W/xnugen/src"; mv "$W/xnugen/cfg/ioconf.c" "$W/xnugen/src/ioconf.c"   # pseudo_inits[] (config's ioconf.c)
# EXPORT_HDRS remaps the tree does not mirror (<san/x.h>, <skywalk/x.h>)
python3 "$ROOT/tools/xnu-gen/gen_exports.py" "$X" "$W/xnugen/gen"
# libkern/version.h and version.c (config/newvers.pl, perl)
mkdir -p "$W/xnugen/gen/libkern" "$W/xnugen/src"
echo "25.0.0" > "$W/xnugen/xnuVersion"
cp "$X/libkern/libkern/version.h.template" "$W/xnugen/gen/libkern/version.h"; cp "$X/config/version.c.template" "$W/xnugen/src/version.c"
( cd "$W/xnugen" && SRCROOT="$X" OBJROOT="$W/xnugen" perl "$X/config/newvers.pl" gen/libkern/version.h src/version.c >/dev/null )
python3 "$ROOT/tools/xnu-gen/gen_mig.py" "$X" "$W/migcom/migcom" "$W/xnugen/mig" "$W/xnugen/defines.txt" | tail -1
# BSD syscall tables (sys/syscall.h, sys/sysproto.h and the generated .c files)
mkdir -p "$W/xnugen/gen/sys" "$W/xnugen/src/bsd"
( cd "$W/xnugen/src/bsd" && cp "$X/bsd/kern/syscalls.master" bsd.syscalls.master &&
  for t in header proto table names audit systrace; do sh "$X/bsd/kern/makesyscalls.sh" bsd.syscalls.master $t >/dev/null; done &&
  mv syscall.h sysproto.h "$W/xnugen/gen/sys/" &&
  sed -i.bak 's/\\(/(/g; s/\\)/)/g' init_sysent.c && rm -f init_sysent.c.bak )  # BSD awk vs mawk/gawk: "\(" escapes survive
# Stand-ins for Apple-internal headers XNU includes (CoreEntitlements, TrustCache, img4...): PureDarwin's
PUREDARWIN_REV=65a1b18aa02baf0c29bb7edcd9af588308c308b0
if [ ! -d "$W/puredarwin/src/Kernel/xnu/EXTERNAL_HEADERS" ]; then
  rm -rf "$W/puredarwin"
  git clone -q --filter=blob:none --sparse https://github.com/PureDarwin/PureDarwin "$W/puredarwin"
  git -C "$W/puredarwin" checkout -q $PUREDARWIN_REV
  git -C "$W/puredarwin" sparse-checkout set src/Kernel/xnu/EXTERNAL_HEADERS
fi
# os/firehose_buffer_private.h (kernel logging): Apple ships it in libdispatch
LIBDISPATCH_REV=2361ffb78a76f7ee488cd052eb0bc5c767118bf9
if [ ! -f "$W/libdispatch/os/firehose_buffer_private.h" ]; then
  rm -rf "$W/libdispatch"
  git clone -q --filter=blob:none --sparse https://github.com/apple-oss-distributions/libdispatch "$W/libdispatch"
  git -C "$W/libdispatch" checkout -q $LIBDISPATCH_REV
  git -C "$W/libdispatch" sparse-checkout set os
fi
# ... and src/firehose: firehose_buffer.c is the kernel half of os_log (Apple links it
# into the kernel as libfirehose_kernel.a; tools/xnu-node/boot-iter.sh builds it in)
if [ ! -f "$W/libdispatch/src/firehose/firehose_buffer.c" ]; then
  git -C "$W/libdispatch" sparse-checkout add src/firehose
  for p in "$ROOT"/patches/libdispatch/*.patch; do git -C "$W/libdispatch" apply "$p"; done
fi
# DriverKit headers + .iig.cpp sources (Apple's iig is not open source): the
# macOS-DroidVM project's cached iig output for this very tree (xnu-12377)
DROIDVM_REV=524d27bf57ae92375aa39e3a81e11727c08973ff
if [ ! -d "$W/droidvm/k27/iig" ]; then
  rm -rf "$W/droidvm"
  git clone -q --filter=blob:none --no-checkout https://github.com/Droid-VM/macOS-DroidVM "$W/droidvm"
  git -C "$W/droidvm" sparse-checkout set k27/iig
  git -C "$W/droidvm" checkout -q $DROIDVM_REV
fi
IIG=$W/droidvm/k27/iig/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT
cat <<EOT
export XNU_SRC=$X XNU_GEN=$W/xnugen
export XNU_EXTRA_INC=$W/puredarwin/src/Kernel/xnu/EXTERNAL_HEADERS:$W/libdispatch:$IIG
export XNU_COMPAT=$ROOT/port/include/wasm_compat.h
export XNU_CC_INCLUDE=\$(dirname \$(readlink -f \$(command -v zig)))/lib/include
EOT
