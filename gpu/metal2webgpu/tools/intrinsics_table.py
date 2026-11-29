#!/usr/bin/env python3
"""Make an intrinsic table for AirWgsl (AIRWGSL_INTRINSICS) without Xcode.

AirWgsl's own generator (tables/gen/gen_intrinsics.py) needs Apple's Metal front end
(Xcode) and the ipsw tool. The compiler only uses the table to map air.* names to the
families of its tables/gen/families.toml (decision, owner). This script takes the
families from families.toml, and the names from a list (one air.* name per line: the
names the metallibs to be translated use, as `m2w-survey names` prints them), and
classifies each name with the families' stem (functions) or match (other names)
patterns, as gen_intrinsics.py does.

Usage: intrinsics_table.py FAMILIES_TOML [NAMES_FILE] > intrinsics.toml
"""
import re, sys, tomllib

fams = tomllib.load(open(sys.argv[1], 'rb'))['family']
names = [l.strip() for l in open(sys.argv[2])] if len(sys.argv) > 2 else []
names = sorted({n for n in names if n.startswith('air.')})

def q(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'

out = []
for f in fams:
    out.append('[[family]]')
    out.append(f'id = {q(f["id"])}')
    out.append(f'decision = {q(f["decision"])}')
    if 'owner' in f:
        out.append(f'owner = {q(f["owner"])}')
    out.append('')
stems = [(f['id'], [re.compile(p) for p in f.get('stem', [])]) for f in fams]
matches = [(f['id'], [re.compile(p) for p in f.get('match', [])]) for f in fams]
unclassified = 0
funcs, others = [], []
for n in names:
    # a function name is a stem followed by type tokens: try the name, then shorter dotted prefixes
    hit, c = [], n
    while not hit:
        hit = [fid for fid, ps in stems if any(p.fullmatch(c) for p in ps)]
        if hit or '.' not in c[4:]:
            break
        c = c.rsplit('.', 1)[0]
    if hit:
        funcs.append((n, hit[0]))
        continue
    hit = [fid for fid, ps in matches if any(p.fullmatch(n) for p in ps)]
    if hit:
        others.append((n, hit[0]))
    else:
        unclassified += 1
        print(f'# unclassified: {n}', file=sys.stderr)
# the build wants at least one row of each kind
if not funcs:
    funcs.append(('air.wg.barrier', 'threadgroup-barrier'))
if not others:
    others.append(('air.buffer', 'metadata-arguments'))
for n, fid in funcs:
    out += ['[[function]]', f'name = {q(n)}', f'family = {q(fid)}', '']
for n, fid in others:
    out += ['[[name]]', f'name = {q(n)}', f'family = {q(fid)}', '']
print('\n'.join(out))
print(f'intrinsics: {len(fams)} families, {len(funcs)} functions, {len(others)} names, {unclassified} unclassified', file=sys.stderr)
