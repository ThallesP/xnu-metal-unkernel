#!/bin/bash
# The static trust cache of a directory tree, by make-disk's own generator
# (scripts/make-disk.sh "static trust cache": one implementation).
#   tools/xnu-amfi/trustcache.sh ROOT OUT
# For an existing image: attach it (hdiutil attach -imagekey
# diskimage-class=CRawDiskImage IMG), run this on its volume with
# OUT=VOLUME/System/Library/xnu-wasm/StaticTrustCache, detach.
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
src=$(awk '/^perl -MDigest::SHA/{p=1} p{print} /^'"'"' "\$MNT" "\$MNT\/System\/Library\/xnu-wasm\/StaticTrustCache"$/{p=0}' "$R/scripts/make-disk.sh" |
	sed 's|^'"'"' "\$MNT" .*|'"'"' "$1" "$2"|')
[ -n "$src" ] || { echo "trustcache.sh: no generator in make-disk.sh" >&2; exit 1; }
mkdir -p "$(dirname "$2")"
bash -c "$src" trustcache "$1" "$2"
