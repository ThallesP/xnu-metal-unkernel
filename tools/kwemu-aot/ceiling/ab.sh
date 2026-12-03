#!/bin/bash
# ab.sh LABEL HARNESS TRACE SPEC FLAGS [PASSES]: one line: host insn / guest insn per pass, ns/insn per pass
L=$1; shift
out=$(./run.sh "$@" 2>&1 | grep trace | tail -1 | sed "s/(diverged[^)]*)//g")
h=$(echo "$out" | grep -o "host insn/guest [0-9.]*" | awk '{print $3}' | tr '\n' ' ')
n=$(echo "$out" | sed 's/\[[^]]*\]//g' | grep -o "[0-9]\+\.[0-9]\+" | tr '\n' ' ')
echo "$L | host insn/guest: $h | ns/insn: $n"
