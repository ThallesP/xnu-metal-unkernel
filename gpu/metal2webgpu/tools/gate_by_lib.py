#!/usr/bin/env python3
"""Per-library pass rates of a wgsl_gate run: gate_by_lib.py CORPUS GATE_OUT"""
import csv, collections, sys
root, gate = sys.argv[1], sys.argv[2]
lib = {}
for l in open(f'{root}/system/modules.tsv'):
    if l.startswith('#'):
        continue
    c = l.rstrip('\n').split('\t')
    p = c[0]
    lib[c[4]] = next((k for k in ('SkyLight', 'QuartzCore', 'CoreImage', 'CoreDisplay') if k in p), p.rsplit('/', 1)[-1])
stat = collections.defaultdict(collections.Counter)
items = collections.defaultdict(collections.Counter)
for r in csv.DictReader(open(f'{gate}/results.tsv'), delimiter='\t'):
    k = lib.get(r['module'], '?')
    stat[k][r['status']] += 1
    if r['status'] != 'compiled':
        items[k][r['item']] += 1
for k in sorted(stat):
    t = sum(stat[k].values())
    print(f"{k}: {stat[k]['compiled']}/{t} compiled; top refusals: {dict(items[k].most_common(4))}")
