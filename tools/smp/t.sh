S=/private/tmp/claude-501/-Users-lucasgelfond-Projects-xnu-wasm/d3fb89aa-9a4c-41ed-a828-e1279feec5af/scratchpad/smp
for i in $(seq 1 $2); do IN=${IN:-$S/in-pl2.txt} TMO=${TMO:-60} K=$S/$1 $S/b.sh ${3:-4} x $S/runs/q-$1.log ${@:4} > /dev/null 2>&1; printf "%s/%s " $(grep -a -c 'crash: pid' $S/runs/q-$1.log) $(grep -a -c 'input done' $S/runs/q-$1.log); done; echo " <- $1"
