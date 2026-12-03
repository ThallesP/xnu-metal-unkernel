#!/bin/bash
# quiet.sh [MAX_WAIT_S] : wait until the Mac is quiet enough for a timed benchmark run.
# Exit 0 when quiet, 1 after MAX_WAIT_S (default 1800).
# Quiet means all of these hold:
#   - 1-minute load average under 1.5;
#   - no process other than the allowed ones using over 20 % CPU (second `top` sample);
#   - swap used under 8 GB;
#   - over 15 GiB free on /.
# QUIET_ALLOW="pid ..." lists pids to ignore (the run's own server, for example).
# This script only reports contenders; it never kills anything.
MAX=${1:-1800}; t0=$(date +%s)
ok_sys='kernel_task|WindowServer|launchd|logd|mds|mds_stores|mdworker|top|quiet.sh'
while :; do
  load=$(sysctl -n vm.loadavg | awk '{print $2}')
  swap=$(sysctl -n vm.swapusage | sed -E 's/.*used = ([0-9.]+)M.*/\1/')
  free=$(df -g / | awk 'NR==2{print $4}')
  cont=$(top -l 2 -s 2 -o cpu -n 15 -stats pid,cpu,command | awk '/^PID/{n++; next} n==2 && $2+0>20 {print}' \
    | grep -vE "^ *($(echo ${QUIET_ALLOW:-0} | tr ' ' '|')) " | grep -vE " ($ok_sys)\$")
  if awk -v l=$load 'BEGIN{exit !(l<1.5)}' && [ -z "$cont" ] && awk -v s=$swap 'BEGIN{exit !(s<8192)}' && [ "$free" -gt 15 ]; then
    echo "quiet $(date +%T) load $load swapMB $swap freeGiB $free"; exit 0; fi
  if [ $(( $(date +%s) - t0 )) -ge $MAX ]; then
    echo "NOT QUIET after ${MAX}s: load $load swapMB $swap freeGiB $free"; [ -n "$cont" ] && echo "contenders:" && echo "$cont"; exit 1; fi
  sleep 30
done
