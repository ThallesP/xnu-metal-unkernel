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
python3 "$ROOT/tools/xnu-gen/gen_mig.py" "$X" "$W/migcom/migcom" "$W/xnugen/mig" | tail -1
# BSD syscall tables (sys/syscall.h, sys/sysproto.h and the generated .c files)
mkdir -p "$W/xnugen/gen/sys" "$W/xnugen/src/bsd"
( cd "$W/xnugen/src/bsd" && cp "$X/bsd/kern/syscalls.master" bsd.syscalls.master &&
  for t in header proto table names audit systrace; do sh "$X/bsd/kern/makesyscalls.sh" bsd.syscalls.master $t >/dev/null; done &&
  mv syscall.h sysproto.h "$W/xnugen/gen/sys/" )
# Stand-ins for Apple-internal headers XNU includes (CoreEntitlements, TrustCache, img4...): PureDarwin's
PUREDARWIN_REV=65a1b18aa02baf0c29bb7edcd9af588308c308b0
if [ ! -d "$W/puredarwin/src/Kernel/xnu/EXTERNAL_HEADERS" ]; then
  rm -rf "$W/puredarwin"
  git clone -q --filter=blob:none --sparse https://github.com/PureDarwin/PureDarwin "$W/puredarwin"
  git -C "$W/puredarwin" checkout -q $PUREDARWIN_REV
  git -C "$W/puredarwin" sparse-checkout set src/Kernel/xnu/EXTERNAL_HEADERS
fi
cat <<EOT
export XNU_SRC=$X XNU_GEN=$W/xnugen
export XNU_EXTRA_INC=$W/puredarwin/src/Kernel/xnu/EXTERNAL_HEADERS
export XNU_COMPAT=$ROOT/port/include/wasm_compat.h
export XNU_CC_INCLUDE=\$(dirname \$(readlink -f \$(command -v zig)))/lib/include
EOT
