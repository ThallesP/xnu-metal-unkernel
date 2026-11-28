#!/usr/bin/env python3
"""Classify a trial link's undefined symbols by where XNU defines them today.

Usage: classify.py XNU_SRC undefined.txt > report.md   (also writes report.json next to it if given --json PATH)

Buckets: the arm64 machine layer (grouped by defining file: the wasm port's
work list), IOKit/libkern C++ not linked, sanitizers, corecrypto, other
machine-independent files not in the link, and symbols the open-source tree
does not define at all (Apple-internal libraries, compiler-rt, generated).
Definitions are found by XNU's style (function name at the start of a line,
asm labels, LEXT()), so the result is a good map, not a proof.
"""
import argparse, collections, json, os, re, sys

ap = argparse.ArgumentParser()
ap.add_argument('xnu')
ap.add_argument('undefined')
ap.add_argument('--json')
a = ap.parse_args()
X = a.xnu
names = [l.strip() for l in open(a.undefined) if l.strip()]
# wasm-ld prints demangled C++ names ("IOFoo::bar(int)"); match on the last component
key = {n: re.sub(r'\(.*$', '', n).split('::')[-1] for n in names}
want = set(key.values())
where = collections.defaultdict(set)
pat_fn = re.compile(r'^(?:LEXT\(|_)?([A-Za-z_]\w*)\s*(?:\(|:|\))', re.M)
pat_cpp = re.compile(r'^[\w\s\*&<>,]*?\b\w+::([A-Za-z_~]\w*)\s*\(', re.M)
pat_data = re.compile(r'^(?:[\w\s\*]+?)\b([A-Za-z_]\w*)\s*(?:\[|=)', re.M)
for r, _, fs in os.walk(X):
    if '/tests' in r or '/tools' in r or '/libsyscall' in r or '/SETUP' in r:
        continue
    for f in fs:
        if not f.endswith(('.c', '.cpp', '.s', '.S')):
            continue
        p = os.path.join(r, f)
        t = open(p, errors='ignore').read()
        rel = os.path.relpath(p, X)
        for pat in (pat_fn, pat_cpp, pat_data):
            for m in pat.finditer(t):
                if m.group(1) in want:
                    where[m.group(1)].add(rel)


def bucket(n):
    srcs = sorted(where.get(key[n], ()))
    if not srcs:
        return 'not defined in the open-source tree', None
    md = [s for s in srcs if re.search(r'^osfmk/arm64/|^osfmk/arm/|^pexpert/arm|^bsd/dev/arm|/arm64/|^osfmk/kdp/ml/arm', s)]
    if md:
        return 'arm64 machine layer (the wasm port replaces these)', md[0]
    if any(s.endswith('.cpp') or s.startswith('iokit/') for s in srcs):
        return 'IOKit / libkern C++ not in the link', srcs[0]
    if any(s.startswith('san/') for s in srcs):
        return 'sanitizers (san/)', srcs[0]
    if any('corecrypto' in s for s in srcs):
        return 'corecrypto', srcs[0]
    return 'machine-independent, but its file is not in the link', srcs[0]


groups = collections.defaultdict(lambda: collections.defaultdict(list))
for n in names:
    b, src = bucket(n)
    groups[b][src or '-'].append(n)
out = sys.stdout
out.write(f'# Undefined symbols: {len(names)}\n\n')
for b, files in sorted(groups.items(), key=lambda kv: -sum(map(len, kv[1].values()))):
    total = sum(map(len, files.values()))
    out.write(f'## {b}: {total}\n\n')
    for src, syms in sorted(files.items(), key=lambda kv: -len(kv[1])):
        out.write(f'- `{src}` ({len(syms)}): {", ".join(sorted(syms)[:12])}{" ..." if len(syms) > 12 else ""}\n')
    out.write('\n')
if a.json:
    json.dump({b: {s: v for s, v in f.items()} for b, f in groups.items()}, open(a.json, 'w'), indent=1)
