#!/bin/bash
# tri3.py file list of the IOHIDFamily kext built into the kernel ("hid:" component)
ROOT=$(cd "$(dirname "$0")/../.." && pwd); . "$ROOT/tools/env.sh"
while read -r f; do
  case "$f" in ''|\#*) ;; iig:*) echo "hid:$W/hidgen/src/${f#iig:}.iig.cpp" ;; *) echo "hid:$HID_SRC/$f" ;; esac
done < "$ROOT/tools/xnu-hid/sources.txt"
ls "$ROOT"/port/hid-wasm/*.cpp | sed 's/^/hid:/'
