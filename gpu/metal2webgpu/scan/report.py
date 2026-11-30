#!/usr/bin/env python3
"""The coverage scan's report: report.py CORPUS GATE_OUT. Pass rates per library, then the refusal items ranked by
the functions they block, GUI libraries weighted first (what WindowServer and apps draw with)."""
import csv, collections, sys
root, gate = sys.argv[1], sys.argv[2]
GUI = ('QuartzCore', 'SkyLight', 'CoreImage', 'CoreDisplay', 'AppKit', 'CoreUI', 'UIFoundation', 'CoreGraphics', 'HIToolbox')
lib = {}
for l in open(f'{root}/system/modules.tsv'):
    if l.startswith('#'):
        continue
    c = l.rstrip('\n').split('\t')
    p = c[0]
    name = next((s for s in p.split('/') if s.endswith('.framework')), p.rsplit('/', 1)[-1]).replace('.framework', '')
    lib[(c[4], c[2])] = name
    lib.setdefault(c[4], name)
rows = list(csv.DictReader(open(f'{gate}/results.tsv'), delimiter='\t'))
stat = collections.defaultdict(collections.Counter)
items = collections.Counter()
items_gui = collections.Counter()
examples = {}
for r in rows:
    k = lib.get((r['module'], r['function']), lib.get(r['module'], '?'))
    stat[k][r['status']] += 1
    if r['status'] != 'compiled':
        it = r['item'] or r['status']
        items[it] += 1
        if k in GUI:
            items_gui[it] += 1
        examples.setdefault(it, f"{k}:{r['function']}: {r['reason'][:160]}")
tot = collections.Counter()
for v in stat.values():
    tot.update(v)
print(f"functions: {sum(tot.values())}, " + ', '.join(f'{k} {v}' for k, v in tot.most_common()))
print("\nGUI libraries:")
for k in sorted(stat, key=lambda k: (k not in GUI, -sum(stat[k].values()))):
    if k not in GUI:
        continue
    t = sum(stat[k].values())
    print(f"  {k}: {stat[k]['compiled']}/{t} compiled")
print("\nRefusals, by functions blocked in GUI libraries (all libraries):")
for it, n in sorted(items.items(), key=lambda kv: (-items_gui[kv[0]], -kv[1])):
    print(f"  {items_gui[it]:5d} ({n:5d})  {it}\n         e.g. {examples[it]}")
print("\nOther libraries:")
for k in sorted(stat, key=lambda k: -sum(stat[k].values())):
    if k in GUI:
        continue
    t = sum(stat[k].values())
    print(f"  {k}: {stat[k]['compiled']}/{t}")
