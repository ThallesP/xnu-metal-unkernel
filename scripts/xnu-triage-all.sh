#!/bin/bash
# The whole XNU -> wasm64 pipeline after scripts/setup.sh and scripts/xnu-prepare.sh:
#   1. arm64 vs wasm64 syntax check of every C/C++ file the config selects
#   2. wasm64 objects (-O1) for every file clean on both, plus generated sources
#   3. trial link: undefined symbols and signature mismatches
# Usage: scripts/xnu-triage-all.sh [OUT]     (all cores; ~1 h on 2 cores)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
W=${W:-$ROOT/work}
OUT=${1:-$W/triage}
"$ROOT/scripts/xnu-prepare.sh" >/dev/null   # idempotent
export W; . "$ROOT/tools/env.sh"   # the same compiler (LLVM 18) and paths as boot-iter.sh
J=${JOBS:-$(getconf _NPROCESSORS_ONLN)}
CFG=$W/xnugen/cfg
mkdir -p "$OUT"

# 1. syntax: tree sources (generated ./x.c entries are compiled in step 2)
cat "$CFG"/files-{osfmk,bsd,libkern,pexpert,security,san,iokit}.txt | awk '{print $1}' \
  | grep -E '\.(c|cpp)$' | grep -v '^\./' | sort -u \
  | while read -r f; do [ -f "$XNU_SRC/$f" ] && echo "$f"; done > "$OUT/sources.txt"
python3 "$ROOT/tools/xnu-triage/tri3.py" --jobs "$J" "$OUT/syntax" $(cat "$OUT/sources.txt") | tee "$OUT/syntax.txt"

# 2. objects: clean on both sides and not arm64 machine-dependent; generated sources
python3 - "$OUT" "$XNU_GEN" "$W/droidvm" > "$OUT/objsrc.txt" <<'EOF'
import glob, json, os, re, sys
out, gen, dvm = sys.argv[1:4]
md = re.compile(r'/arm64/|/arm/|pexpert/arm|/dev/arm|_arm64|/tests/|_tests?\.c$')
for f, a, w, rc in json.load(open(os.path.join(out, 'syntax', 'results.json'))):
    if not a and rc == 0 and not md.search(f):
        print(f)
for p in sorted(glob.glob(os.path.join(gen, 'mig', 'src', '**', '*.c'), recursive=True)):
    print('osfmk:' + p)
for n in ('init_sysent.c', 'syscalls.c', 'audit_kevents.c', 'systrace_args.c'):
    print('bsd:' + os.path.join(gen, 'src', 'bsd', n))
# not newvers' src/version.c (build user, host and path): port/bsd-wasm/wasm_version.c is linked instead
print('bsd:' + os.path.join(gen, 'src', 'ioconf.c'))
for p in sorted(glob.glob(os.path.join(dvm, 'k27/iig/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/DriverKit/*.iig.cpp'))):
    print('iokit:' + p)
EOF
mkdir -p "$OUT/objects" && cp -r "$OUT/syntax/stubs" "$OUT/objects/" 2>/dev/null || true
python3 "$ROOT/tools/xnu-triage/tri3.py" --jobs "$J" --only-wasm --obj --extra-flags=-O1 "$OUT/objects" $(cat "$OUT/objsrc.txt") | tee "$OUT/objects.txt"

# 3. link
"$ROOT/tools/xnu-link/link.sh" "$CFG" "$OUT/link" "$OUT/objects/obj" | tee "$OUT/link.txt"
