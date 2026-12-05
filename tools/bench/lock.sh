#!/bin/bash
# The machine's timing lock, first come first served. One heavy job at a time (builds, test runs, boots, replays).
#
#   tools/bench/lock.sh run NAME SECONDS -- CMD...   wait your turn, take the lock, run CMD under a timeout, release
#   tools/bench/lock.sh take NAME                    wait your turn and take the lock (then: lock.sh free NAME)
#   tools/bench/lock.sh free NAME                    release it (only if NAME holds it)
#   tools/bench/lock.sh status                       holder and queue
#
# Queue: work/.timing-queue/<seq>.<NAME> holds the waiter's pid. The lowest seq whose pid is alive goes next; a dead
# waiter's entry is dropped. The lock is the directory work/.timing-lock (owner: who, pid, since), the same one
# work/rerun/lib.sh uses, so old scripts still exclude each other; they just do not queue fairly. A lock whose
# holder pid is dead is taken over. Never delete a lock you do not hold.
set -u
P=$(cd "$(dirname "$0")/../.." && pwd)
Q=$P/work/.timing-queue L=$P/work/.timing-lock
mkdir -p "$Q"

alive() { [ -n "${1:-}" ] && kill -0 "$1" 2>/dev/null; }
holder_pid() { sed -n 's/^pid=//p' "$L/owner" 2>/dev/null | head -1; }

take() {  # NAME [PID]
	local name=$1 me=${2:-$PPID} seq ent
	seq=$(perl -MTime::HiRes=time -e 'printf "%d", time*1e6')
	ent=$Q/$seq.$name
	echo "$me" > "$ent"
	trap 'rm -f "$ent"; exit 143' INT TERM
	while :; do
		local first=""
		for f in $(ls "$Q" 2>/dev/null | grep -E "^[0-9]+\." | sort -n); do
			if alive "$(cat "$Q/$f" 2>/dev/null)"; then first=$f; break; fi
			rm -f "$Q/$f"
		done
		if [ "$Q/$first" = "$ent" ]; then
			if [ -d "$L" ]; then
				local h; h=$(holder_pid)
				if [ -n "$h" ] && ! alive "$h"; then echo "lock.sh: taking over a lock whose holder pid $h is gone: $(tr '\n' ' ' < "$L/owner")" >&2; rm -rf "$L"; fi
			fi
			if mkdir "$L" 2>/dev/null; then
				printf 'who=%s\npid=%s\nsince=%s\n' "$name" "$me" "$(date +%T)" > "$L/owner"
				rm -f "$ent"; trap - INT TERM
				return 0
			fi
		fi
		sleep 5
	done
}

free() {  # NAME
	if [ -d "$L" ] && grep -q "^who=$1\$" "$L/owner" 2>/dev/null; then rm -rf "$L"; else echo "lock.sh: $1 does not hold the lock: $(tr '\n' ' ' < "$L/owner" 2>/dev/null)" >&2; return 1; fi
}

case "${1:-}" in
	take) take "$2" "${3:-$PPID}" ;;
	free) free "$2" ;;
	run)
		name=$2 secs=$3; shift 3; [ "${1:-}" = "--" ] && shift
		take "$name" $$
		trap 'free "$name"; exit 143' INT TERM
		"$P/tools/bench/quiet.sh" 1800 >&2 || echo "lock.sh: machine never got quiet; running anyway" >&2
		# in the background with our stdin passed on, so a TERM to lock.sh stops CMD at once and frees the lock
		perl -e 'alarm shift; exec @ARGV or die "exec: $!"' "$secs" "$@" 0<&0 & c=$!
		trap 'kill $c 2>/dev/null; free "$name"; exit 143' INT TERM
		wait $c; rc=$?
		free "$name"
		exit $rc ;;
	status)
		echo "holder: $(cat "$L/owner" 2>/dev/null | tr "\n" " ")"
		for f in $(ls "$Q" 2>/dev/null | grep -E "^[0-9]+\." | sort -n); do p=$(cat "$Q/$f"); echo "queued: ${f#*.} pid $p $(alive "$p" && echo alive || echo dead)"; done ;;
	*) sed -n '2,13p' "$0"; exit 2 ;;
esac
