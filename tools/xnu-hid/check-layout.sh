#!/bin/bash
# The IOHIDEvent wire format of the IOHIDFamily built into the kernel vs this
# Mac's IOKit.framework: tests/darwin/probes/hideventlayout.c (user space)
# against tools/xnu-hid/layoutmodel.c (the kernel's headers, $W/hidgen from
# prepare.sh). Prints the differences; exit 1 if any. Expected and filtered:
# types 40-42 (the kernel never creates them) and variable-length payload
# fields (vendor-defined data, unicode text: "pastN" in the model).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd); . "$ROOT/tools/env.sh"
T=$(mktemp -d "${TMPDIR:-/tmp}/hidlayout.XXXXXX"); trap 'rm -rf "$T"' EXIT
clang -o "$T/probe" "$ROOT/tests/darwin/probes/hideventlayout.c" -framework IOKit -framework CoreFoundation
clang++ -x c++ -std=gnu++20 -w -I"$W/hidgen/inc" -o "$T/model" "$ROOT/tools/xnu-hid/layoutmodel.c"
"$T/probe" 64 | grep -v '^[TFD] 4[012] ' > "$T/mac.txt"
"$T/model" 64 | grep -v 'past' > "$T/kernel.txt"
if diff "$T/kernel.txt" "$T/mac.txt"; then
  echo "hid layout: kernel = this Mac ($(grep -c '^T' "$T/mac.txt") event types, $(grep -c '^[FD]' "$T/mac.txt") field probes)"
else
  echo "hid layout: differences above (< kernel, > this Mac)"; exit 1
fi
