#!/usr/bin/env python3
"""kwemu coverage report: words.txt (textwords) + class.txt (kwemu-a64-classify)
-> ILLEGAL words named by llvm-mc, grouped by mnemonic, weighted by occurrences.
   report.py words.txt class.txt [--mc llvm-mc] [--out ill.tsv]"""
import subprocess, sys, collections, re
words, cls = sys.argv[1], sys.argv[2]
mc = '/opt/homebrew/opt/llvm/bin/llvm-mc'
if '--mc' in sys.argv: mc = sys.argv[sys.argv.index('--mc') + 1]
out = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else None
cnt, ex = {}, {}
for l in open(words):
    w, n, e = l.split()[:3]
    cnt[w] = int(n); ex[w] = e
ill = [l.split()[0] for l in open(cls) if ' ILLEGAL ' in l]
total = sum(cnt.values())
# one llvm-mc run: valid words print one line each, in order; invalid ones
# only warn on stderr with their input line number ("<stdin>:N:")
src = '\n'.join(' '.join('0x%s' % w[i:i+2] for i in (6, 4, 2, 0)) for w in ill) + '\n'
r = subprocess.run([mc, '--disassemble', '-triple=arm64-apple-macos', '-mcpu=apple-m4', '-mattr=+all'], input=src, capture_output=True, text=True)
bad = set(int(m) for m in re.findall(r'<stdin>:(\d+):\d+: warning: invalid instruction encoding', r.stderr))
lines = iter([l.strip() for l in r.stdout.splitlines() if l.strip() and not l.strip().startswith('.')])
names = {}
for i, w in enumerate(ill, 1):
    names[w] = '<invalid>' if i in bad else next(lines, '?')
by = collections.defaultdict(lambda: [0, 0, None, None])
for w in ill:
    nm = names[w]
    m = nm.split()[0] if nm else '?'
    # vector arrangement helps tell FP16 (.4h/.8h) apart
    arr = re.findall(r'\.(\d+[bhsdq])\b', nm)
    key = m + (('.' + arr[0]) if arr else ('.h' if re.search(r'\bh\d+\b', nm) else ''))
    b = by[key]; b[0] += cnt[w]; b[1] += 1
    if b[2] is None: b[2] = nm; b[3] = ex[w]
illtot = sum(cnt[w] for w in ill)
print('words %d (%d distinct), ILLEGAL %d occurrences (%d distinct, %.3f%%)' % (total, len(cnt), illtot, len(ill), 100.0 * illtot / total))
print('%-22s %9s %7s  %-40s %s' % ('class', 'occur', 'words', 'example', 'where'))
for k, (o, d, nm, e) in sorted(by.items(), key=lambda kv: -kv[1][0]):
    print('%-22s %9d %7d  %-40s %s' % (k, o, d, nm[:40], e))
if out:
    with open(out, 'w') as f:
        for w in ill: f.write('%s\t%d\t%s\t%s\n' % (w, cnt[w], names[w], ex[w]))
