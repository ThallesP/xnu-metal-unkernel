#!/bin/bash
cd /Users/lucasgelfond/Projects/xnu-wasm/work/ceiling; T=/Users/lucasgelfond/Projects/xnu-wasm/work/aot; B=$PWD/kw/out-ep/bin/kwemu-harness-jit.wasm; B32=$PWD/h32/ep32.wasm
export RU=1; unset LAX PREMAP
for t in "q9 t1/q9 t1/q9.0.99" "ws t2/ws t2/ws.99"; do read n tr sp <<<"$t"
 for v in "base:20" "lazyflags:16" "nogroup:4" "noguard:22" "lf+noguard:18" "epoch-validate:$((20|1<<22))" "epoch+lf:$((16|1<<22))"; do tg=${v%%:*}; f=${v##*:}
  ./ab.sh "$n $tg" $B $T/$tr.trace $T/$sp.spec $f 3; done
 MEM32=1 ./ab.sh "$n mem32" $B32 $T/$tr.trace $T/$sp.spec 20 3
 MEM32=1 ./ab.sh "$n mem32+epoch+lf" $B32 $T/$tr.trace $T/$sp.spec $((16|1<<22)) 3
done
