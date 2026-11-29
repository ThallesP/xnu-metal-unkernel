#!/bin/bash
# kwemu's coverage of the code macOS's GUI path runs: every distinct word of
# __TEXT,__text of the frameworks below (as loaded on this Mac) through
# kwemu-a64-classify; the ILLEGAL ones named by llvm-mc, by mnemonic.
#   tools/xnu-isa/coverage.sh [OUT_DIR]   (needs work/unkernel built, llvm-mc)
# OUT/report.txt: all classes; OUT/nonsve.txt: without SVE/SME, udf and
# undecodable words (data in __text): what is left there is real coverage gap
# or code gated by a feature sysregs.mjs does not claim (MTE, SB, ...).
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd); O=${1:-$(mktemp -d "${TMPDIR:-/tmp}/isacov.XXXXXX")}; mkdir -p "$O"
clang -O2 -framework Foundation -o "$O/textwords" "$R/tools/xnu-isa/textwords.m"
F=/System/Library/Frameworks; P=/System/Library/PrivateFrameworks; L=()
for f in $F/AppKit $F/QuartzCore $P/SkyLight $F/Metal $F/CoreImage $F/CoreGraphics $F/ImageIO $F/Accelerate $F/CoreText; do
	L+=(-l "$f.framework/$(basename "$f")")
done
"$O/textwords" "${L[@]}" / > "$O/words.txt" 2> "$O/textwords.err"
"$R/work/unkernel/zig-out/bin/kwemu-a64-classify" "$O/words.txt" > "$O/class.txt"
python3 "$R/tools/xnu-isa/report.py" "$O/words.txt" "$O/class.txt" --out "$O/ill.tsv" > "$O/report.txt"
python3 - "$O/ill.tsv" > "$O/nonsve.txt" <<'EOF'
import re, sys, collections
by = collections.defaultdict(lambda: [0, 0, None])
skip = re.compile(r'<invalid>|^udf|\b(z\d+|p\d+|pn\d+|za\S*|zt0)\b|smstart|smstop|rdsvl|rdvl|addvl|addsvl|addpl|\bcnt[bhwd]\b|\b(inc|dec)[bhwd]\b|ptrue|pfalse|\bvl\b')
for l in open(sys.argv[1]):
    f = l.rstrip('\n').split('\t'); w, n, ex = f[0], f[1], f[-1]; nm = ' '.join(f[2:-1])
    if skip.search(nm): continue
    m = nm.split()[0]; a = re.findall(r'\.(\d+[bhsdq])\b', nm); k = m + ('.' + a[0] if a else '')
    b = by[k]; b[0] += int(n); b[1] += 1
    if b[2] is None: b[2] = nm + '  ' + ex
for k, (o, d, e) in sorted(by.items(), key=lambda kv: -kv[1][0]): print('%7d %5d %-12s %s' % (o, d, k, e))
EOF
head -1 "$O/report.txt"; echo "non-SVE/SME ILLEGAL classes ($O/nonsve.txt):"; head -15 "$O/nonsve.txt"
