#!/bin/bash
# Development: prepare an expanded make-disk.sh image (before its first boot:
# a volume this kernel mounted read-write may not be clean for macOS) for
# a multi-user boot, by swapping in stand-ins for daemons that need hardware
# a VM does not have. The originals are kept as NAME.apple.
#   applekeystored: AppleKeyStore / Secure Enclave keybags (keystore-init
#   boot task): a program that exits 0 (tests/darwin/mac-built/hello_static).
# Usage: tools/xnu-node/multiuser-standins.sh IMAGE.img
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
img=$1
mnt=$(mktemp -d)
hdiutil attach -imagekey diskimage-class=CRawDiskImage -nobrowse -noverify -noautofsck -mountpoint "$mnt" "$img" >/dev/null
trap 'hdiutil detach -quiet "$mnt"; rmdir "$mnt"' EXIT
d=$mnt/usr/libexec
[ -e "$d/applekeystored.apple" ] || mv "$d/applekeystored" "$d/applekeystored.apple"
cp "$ROOT/tests/darwin/mac-built/hello_static" "$d/applekeystored"
echo "multiuser-standins: $img: applekeystored -> stand-in"
