#!/bin/bash
# rep.sh TREE(p24|up24) TRACE [env...]   (REPEAT=2 default)
P=/Users/lucasgelfond/Projects/xnu-wasm; T=$1; shift; TR=$1; shift
env "$@" REPEAT=${REPEAT:-2} JITHOST=$P/work/kwfix/$T/test/kwemu-jit-host.mjs nice -n 10 /opt/homebrew/opt/node@24/bin/node $P/tools/kwemu-aot/replay.mjs $P/work/kwfix/${OUTD:-$T/out}/bin/kwemu-harness-jit.wasm $TR 2>&1 | tail -4
