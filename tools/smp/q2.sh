S=/private/tmp/claude-501/-Users-lucasgelfond-Projects-xnu-wasm/d3fb89aa-9a4c-41ed-a828-e1279feec5af/scratchpad/smp; export K=$S/k6 TMO=1000
for x in $1; do L=$S/runs/dk-$2-$x.log; f=$(df -k /System/Volumes/Data | awk 'NR==2{print $4}'); [ $f -lt 4300000 ] && { echo "low disk $f" >> $S/runs/dk-$2.txt; break; }
 echo "== cpus $x $(date +%T) load $(sysctl -n vm.loadavg) free $((f/1048576)) swap $(sysctl -n vm.swapusage | awk '{print $6}')" >> $S/runs/dk-$2.txt; $S/desk.sh $x $L >> $S/runs/dk-$2.txt 2>&1
 grep -a -E "^gi-t" $L | cut -c1-110 >> $S/runs/dk-$2.txt; grep -a "crash: pid" $L | sed -E 's/.*crash: pid [0-9]+ \(([^)]*)\) signal ([0-9]+).*/\1 \2/' | sort | uniq -c >> $S/runs/dk-$2.txt
 grep -a -o "Safari\b.*" $L | head -0; grep -a smpstat $L | awk 'NR%6==0' | cut -c1-200 >> $S/runs/dk-$2.txt; done; echo finished >> $S/runs/dk-$2.txt
