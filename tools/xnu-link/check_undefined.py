#!/usr/bin/env python3
"""Fail the build when a linked object needs a symbol nothing defines and
nobody has looked at: such a symbol becomes a trap stub (the first call stops
the machine) or zero-filled data (a silent wrong value). A kernel base change
brings new ones without any link error (mach_vm_deallocate, 12377.121).

    check_undefined.py undefined.txt aliases.json port/undefined-baseline.txt port/undefined-allow.txt

undefined.txt: wasm-ld's list, so every name in it is referenced by a linked
object. Names the kernel's alias list defines are not missing. The baseline
is what 12377.1.9's link left undefined: known, not reviewed one by one; only
shrink it. The allow list is "name | reason" per line, for reviewed ones.
"""
import json, sys

undef, aliases, basef, allowf = sys.argv[1:5]
names = {l.strip() for l in open(undef) if l.strip()}
al = json.load(open(aliases))
base = {l.rstrip('\n') for l in open(basef) if l.strip() and not l.startswith('#')}
allow, bad = {}, []
for i, l in enumerate(open(allowf), 1):
    if not l.strip() or l.startswith('#'):
        continue
    n, sep, why = l.partition(' | ')
    if not sep or not why.strip():
        bad.append(f'{allowf}:{i}: no " | reason"')
    allow[n.strip()] = why.strip()
new = sorted(n for n in names if n not in al and n not in base and n not in allow)
for b in bad:
    print('check_undefined:', b, file=sys.stderr)
for n in new:
    print(f'check_undefined: {n}: needed by a linked object, defined by nothing (define it, or port/undefined-allow.txt with a reason)', file=sys.stderr)
stale = sorted(n for n in allow if n not in names)
print(f'undefined: {len(names)} ({len(names & set(al))} by kernel aliases, {len([n for n in names if n in base and n not in al])} baseline, '
      f'{len([n for n in names if n in allow])} allowed, {len(new)} new)' + (f'; allow entries not needed: {", ".join(stale)}' if stale else ''))
sys.exit(1 if new or bad else 0)
