#!/bin/bash
# launchd's overrides for this machine (make-disk.sh's "launchd overrides"
# block: one list) for an existing image.
#   tools/xnu-perf/vm-profile.sh plist system|user|failing   print the plist
#   tools/xnu-perf/vm-profile.sh lines > prep.txt    --input lines (single-user, root) that write both files
#   tools/xnu-perf/vm-profile.sh lines failing > prep.txt    only make-disk's default (applekeystored, mobileactivationd, cryptexd),
#       and only if the image has no disabled.plist
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
eval "$(awk '/^vm_no_answer_labels\(\)/{print; next} /^vm_disabled_labels\(\)/{p=1} p{print} /^disabled_plist\(\)/{d=1} d&&/^}/{exit}' "$R/scripts/make-disk.sh")"
case "${1:-}" in
plist) case "${2:-}" in system) { vm_no_answer_labels; vm_failing_labels; vm_disabled_labels; } | disabled_plist ;; failing) { vm_no_answer_labels; vm_failing_labels; } | disabled_plist ;; user) vm_user_disabled_labels | disabled_plist ;; *) exit 2 ;; esac ;;
lines)
	if [ "${2:-}" = failing ]; then
		f=/private/var/db/com.apple.xpc.launchd/disabled.plist
		echo 'mount -uw /'
		echo 'mkdir -p /private/var/db/com.apple.xpc.launchd; rm -f /tmp/d.b64'
		"$0" plist failing | base64 -b 72 | sed -e "s|^|echo |" -e "s|\$| >> /tmp/d.b64|"
		echo "[ -e $f ] && echo 'disabled.plist exists: left alone' || { base64 -D -i /tmp/d.b64 -o $f && chown root:wheel $f && chmod 644 $f; plutil -lint $f; }; rm -f /tmp/d.b64"
		exit 0
	fi
	echo 'mount -uw /'
	echo 'mkdir -p /private/var/db/com.apple.xpc.launchd'
	for w in system user; do
		f=/private/var/db/com.apple.xpc.launchd/disabled$(if [ $w = user ]; then echo .501; fi).plist
		"$0" plist $w | base64 -b 72 | sed -e "s|^|echo |" -e "s|\$| >> /tmp/d.b64|"
		echo "base64 -D -i /tmp/d.b64 -o $f && chown root:wheel $f && chmod 644 $f; rm -f /tmp/d.b64; plutil -lint $f"
	done
	;;
*) sed -n 2,10p "$0"; exit 2 ;;
esac
