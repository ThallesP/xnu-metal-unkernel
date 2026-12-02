#!/bin/bash
# jobs.sh KIND TRACE REPEAT -> one JSON job line.  KIND: p24 | up24 | up24nc (no chain) | up24nt (no tail)
K=$1; T=$2; R=${3:-2}; W=/Users/lucasgelfond/Projects/xnu-wasm/work/kwfix
case $K in
 p24) J='{}';; up24) J='{"chain":true}';; up24nc) J='{}';; up24nt) J='{"chain":false,"tail":false}';;
esac
D=${K%nc}; D=${D%nt}
echo "{\"h\":\"$W/$D/out/bin/kwemu-harness-jit.wasm\",\"host\":\"$W/$D/test/kwemu-jit-host.mjs\",\"trace\":\"$T\",\"repeat\":$R,\"tag\":\"$K\",\"jit\":$J}"
