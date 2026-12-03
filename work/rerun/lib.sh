# lib.sh: shared helpers for the clean-benchmark rerun (source me). Timing lock + FIFO queue + quiet check + disk check.
P=/Users/lucasgelfond/Projects/xnu-wasm; R=$P/work/rerun; NODE=/opt/homebrew/opt/node@24/bin/node
RES=$R/results.txt; NAME=rerun
say() { echo "$*" | tee -a $RES; }
disk_ok() { g=$(df -g /System/Volumes/Data | awk 'NR==2{print $4}'); if [ "$g" -lt 15 ]; then say "STOP: only ${g} GiB free"; return 1; fi; }
lock_take() {  # $1 = what
  mkdir -p $P/work/.timing-queue; Q=$P/work/.timing-queue/$NAME; touch $Q
  while :; do
    if [ ! -d $P/work/.timing-lock ]; then old=0
      for f in $P/work/.timing-queue/*; do [ "$f" = "$Q" ] && continue; [ -e "$f" ] && [ "$f" -ot "$Q" ] && old=1; done
      if [ $old = 0 ] && mkdir $P/work/.timing-lock 2>/dev/null; then break; fi; fi
    sleep 5
  done
  echo "rerun agent (session 241d38b9): clean benchmark rerun: $1, $(date +%T)" > $P/work/.timing-lock/owner; rm -f $Q
}
lock_free() { rm -rf $P/work/.timing-lock; }
# quiet_wait LABEL : waits for a quiet machine (QUIET_ALLOW = own pids); logs its line; returns 1 if never quiet (lock released by caller)
quiet_wait() { l=$($P/tools/bench/quiet.sh 1800 2>&1); rc=$?; say "$1 quiet.sh rc=$rc: $(echo "$l" | tr '\n' ' ')"; return $rc; }
load() { sysctl -n vm.loadavg | tr -d '{}' | xargs; }
