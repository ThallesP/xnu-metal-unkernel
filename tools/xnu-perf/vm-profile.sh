#!/bin/bash
# launchd's overrides for this machine (make-disk.sh's "launchd overrides"
# block: one list) for an existing image.
#   tools/xnu-perf/vm-profile.sh plist system|user   print the plist
#   tools/xnu-perf/vm-profile.sh lines > prep.txt    --input lines (single-user, root) that write both files
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
eval "$(awk '/^vm_disabled_labels\(\)/{p=1} p{print} /^disabled_plist\(\)/{d=1} d&&/^}/{exit}' "$R/scripts/make-disk.sh")"
case "${1:-}" in
plist) case "${2:-}" in system) vm_disabled_labels | disabled_plist ;; user) vm_user_disabled_labels | disabled_plist ;; *) exit 2 ;; esac ;;
lines)
	echo 'mount -uw /'
	echo 'mkdir -p /private/var/db/com.apple.xpc.launchd'
	for w in system user; do
		f=/private/var/db/com.apple.xpc.launchd/disabled$(if [ $w = user ]; then echo .501; fi).plist
		"$0" plist $w | base64 -b 72 | sed -e "s|^|echo |" -e "s|\$| >> /tmp/d.b64|"
		echo "base64 -D -i /tmp/d.b64 -o $f && chown root:wheel $f && chmod 644 $f; rm -f /tmp/d.b64; plutil -lint $f"
	done
	;;
*) sed -n 2,8p "$0"; exit 2 ;;
esac
