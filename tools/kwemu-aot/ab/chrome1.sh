#!/bin/bash
# chrome1.sh KIND TRACE [REPEAT]: one Chrome replay job under one lock hold (fair queue). Appends the JSON line to chrome.out
P=/Users/lucasgelfond/Projects/xnu-wasm; W=$P/work/kwfix; Q=$P/work/.timing-queue/kwfix; L=$P/work/.timing-lock
mkdir -p $P/work/.timing-queue; touch $Q
while :; do
  if [ ! -d $L ]; then
    old=0; for f in $P/work/.timing-queue/*; do [ "$f" = "$Q" ] && continue; [ -e "$f" ] && [ "$f" -ot "$Q" ] && old=1; done
    if [ $old = 0 ] && mkdir $L 2>/dev/null; then break; fi
  fi
  sleep 2
done
touch $W/holding; echo "kwfix agent (session 241d38b9): replay-chrome $1 $2, $(date +%T)" > $L/owner; rm -f $Q
echo "# $(date +%T) load $(sysctl -n vm.loadavg)" >> $W/chrome.out
$W/jobs.sh $1 $2 ${3:-2} | HEADED=1 /opt/homebrew/opt/node@24/bin/node $W/replay-chrome.mjs >> $W/chrome.out 2>&1
rm -rf $L; rm -f $W/holding
