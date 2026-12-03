#!/bin/bash
# chrome-lock.sh JOBS OUT : one lock hold (queue entry "ceiling"), Chrome headed
P=/Users/lucasgelfond/Projects/xnu-wasm; Q=$P/work/.timing-queue/ceiling; L=$P/work/.timing-lock
mkdir -p $P/work/.timing-queue; touch $Q
while :; do
  if [ ! -d $L ]; then old=0; for f in $P/work/.timing-queue/*; do [ "$f" = "$Q" ] && continue; [ -e "$f" ] && [ "$f" -ot "$Q" ] && old=1; done
    if [ $old = 0 ] && mkdir $L 2>/dev/null; then break; fi; fi
  sleep 5
done
echo "ceiling agent (session 241d38b9): kwemu ceiling replays in Chrome, $(date +%T)" > $L/owner; rm -f $Q
echo "# $(date +%T) load $(sysctl -n vm.loadavg)" >> $2
HEADED=1 /opt/homebrew/opt/node@24/bin/node --max-old-space-size=8192 $P/work/ceiling/rch.mjs < $1 >> $2 2>&1
rm -rf $L
