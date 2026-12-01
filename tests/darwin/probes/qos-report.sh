#!/bin/bash
# The scheduling of a few processes in this guest (root), for a saturated desktop: which type and role the kernel gave each, whether a
# boost is held, its priority, and what its threads do. qos-report.sh [NAME ...]; default: an app, the services of a login and the display.
# A Mac's values: a focused app UI focal (47), background daemons 4, adaptive ones 4 or 31 while a boost is held (QOS at tests/darwin/probes/qosapp.c).
[ $# -gt 0 ] || set -- TextEdit Finder Dock WindowServer loginwindow launchd secinitd iconservicesagent WallpaperAgent chronod extensionkitservice linkd siriactionsd NotificationCenter WeatherWidget runningboardd lsd opendirectoryd cfprefsd
echo "== qos-report $(date +%H:%M:%S) load $(sysctl -n vm.loadavg) sched $(sysctl -n kern.sched) quantum_us $(sysctl -n kern.quantum_us 2>/dev/null)"
for n in "$@"; do
	for p in $(ps axo pid=,comm= | awk -v n="$n" '{c = $0; sub(/^ *[0-9]+ +/, "", c); sub(/.*\//, "", c); if (c == n) print $1}' | head -2); do
		echo "QR $n $p pri $(ps -p $p -o pri= | tr -d ' ') cpu $(ps -p $p -o time= | tr -d ' ') state $(ps -p $p -o state= | tr -d ' ') $(taskinfo --boosts $p 2>/dev/null | egrep -a 'req apptype|req role|eff role|boosts:|req darwin BG|idle-exit' | sed -E 's/^[ \t]*//; s/\(PRIO[^)]*\)//; s/TASK_(APPTYPE_)?//g' | paste -sd'|' -)"
		ps -M -p $p 2>/dev/null | awk '{for (i = 1; i <= NF; i++) if ($i ~ /^[0-9]+[TRF]$/) {n[$i]++; break}} END {for (k in n) printf "QR   threads at pri %s: %d\n", k, n[k]}' | sort -k6 -n -r | head -6
	done
done
echo "== end"
