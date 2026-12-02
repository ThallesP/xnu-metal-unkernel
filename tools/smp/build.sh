#!/bin/bash
# build.sh OUT: the kernel for several CPUs from work/smp-tree
set -uo pipefail
R=/Users/lucasgelfond/Projects/xnu-wasm; T=$R/work/smp-tree; S=$(cd $(dirname $0) && pwd); cd $T
export PATH=$R/work/bin:/opt/homebrew/opt/node@24/bin:$PATH PYTHONDONTWRITEBYTECODE=1 XNU_JOBS=6 ASYNCIFY_OPT=-O1; unset XNU_COMPAT XNU_KEXT_FLAGS XNU_KW_STATS XNU_DISK_RO XNU_BOOTARGS
export ROOT=$T W=$T/work XNU_SRC=$T/work/xnu KWEMU_O=${KWEMU_O:-$S/kwsmp/lib/kwemu-jit.o} XNU_GEN=$R/work/xnugen XNU_TIMEOUT=3
export XNU_SMP=1 XNU_SHARED_MIB=8192 XNU_ATOMICS_FILES=$T/port/smp-atomics.txt XNU_EXTRA_REBUILD=$T/port/smp-rebuild.txt
XNU_EXTRA_CFLAGS="-DXNU_WASM_SMP=1 -DKW_CPU_MIB=16 ${SMP_CFLAGS:-}" bash tools/xnu-node/boot-iter.sh $XNU_GEN/cfg $R/work/triage/objects/obj $1 > $1.log 2>&1
grep -a -E "PORT FILE|link rc|error|undefined|\[iter\]|primary|secondary|import" $1.log | cut -c1-220 | head -20
