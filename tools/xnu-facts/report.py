#!/usr/bin/env python3
"""Facts this Mac has that the guest lacks or reports differently (tools/xnu-facts).
   report.py mac.facts guest.facts [guest.log]
Sections: the kernel's "unimpl" lines of the boot, sysctls missing in the
guest (by prefix), sysctl values that differ (hw, kern, machdep; volatile ones
left out), sysctls only the guest has, IORegistry classes missing, and
property keys missing from classes both have."""
import collections, re, sys

def load(path):
    s, cls, props, paths = {}, {}, collections.defaultdict(dict), {}
    for l in open(path, errors='replace'):
        l = l.rstrip('\n')
        if not l.startswith('F '):
            continue
        kind, rest = l[2:3], l[4:]
        f = rest.split('\t')
        if kind == 'S' and len(f) >= 2:
            s[f[0]] = f[1]
        elif kind == 'C' and len(f) >= 2:
            cls[f[0]] = int(f[1]) if f[1].isdigit() else 1
        elif kind == 'P' and len(f) >= 3:
            props[f[0]][f[1]] = f[2]
        elif kind == 'N' and len(f) >= 2:
            paths[f[0]] = f[1]
    return s, cls, props, paths

mac, guest = load(sys.argv[1]), load(sys.argv[2])
log = sys.argv[3] if len(sys.argv) > 3 else None
ms, gs = mac[0], guest[0]
out = []
p = out.append

# values that change from boot to boot or second to second: not facts
VOLATILE = re.compile(r'(time|uptime|boot|uuid|seed|count|stats|load|usage|ticks|_cnt|nprocs|serial|stamp|'
                      r'entropy|random|hostname|wake|sleep|clock|sample|_bytes|pages|_ns$|_us$|latency|calls|'
                      r'aotmode|lastsleep|nextwake|thermal|pressure|battery|_free|_used|inflight|_tokens|_alloc|'
                      r'cur$|curr|avg|max_seen|total|^net\.|^vfs\.|^debug\.|^vm\.|^security\.mac\.amfi|^kern\.proc|'
                      r'^kern\.hv_|^kern\.memorystatus|^kern\.monotonic|^iogpu|^kern\.sched|^kern\.cpc|^kern\.coalition)', re.I)

p(f'facts: this Mac {len(ms)} sysctls, {len(mac[1])} IORegistry classes; guest {len(gs)} sysctls, {len(guest[1])} classes')
if not gs:
    p('guest: no facts (did the scan finish? see guest.log)')

if log:
    un = collections.OrderedDict()
    for l in open(log, errors='replace'):
        m = re.search(r'xnu-wasm: unimpl: (.*?) by pid \d+ \(([^)]*)\)', l)
        if m:
            un.setdefault(m.group(1), set()).add(m.group(2))
    p(f'\n== kernel "unimpl" lines in the guest boot ({len(un)})')
    for what, procs in un.items():
        p(f'  {what}  [{", ".join(sorted(procs))}]')

def by_prefix(title, names):
    """names grouped by their first two components; groups of one go under the first"""
    two = collections.Counter('.'.join(n.split('.')[:2]) for n in names)
    groups = collections.defaultdict(list)
    for n in names:
        g = '.'.join(n.split('.')[:2])
        groups[g if two[g] > 1 else n.split('.')[0]].append(n)
    p(f'\n== {title} ({len(names)}, by prefix)')
    for g, ns in sorted(groups.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        shown = ', '.join(x[len(g) + 1:] or x for x in ns[:16])
        p(f'  {g} ({len(ns)}): {shown}{" ..." if len(ns) > 16 else ""}')

by_prefix('sysctls this Mac has and the guest lacks', sorted(set(ms) - set(gs)))

p('\n== sysctl values that differ (hw, kern, machdep, sysctl; volatile ones left out)')
nd = 0
for n in sorted(set(ms) & set(gs)):
    if not re.match(r'(hw|kern|machdep|sysctl)\.', n) or VOLATILE.search(n):
        continue
    a, b = ms[n], gs[n]
    if a != b:
        nd += 1
        p(f'  {n}: mac {a[:80]!r} | guest {b[:80]!r}')
if not nd:
    p('  (none)')

by_prefix('sysctls only the guest has (DEVELOPMENT-kernel extras, stand-ins)', sorted(set(gs) - set(ms)))

mc, gc = mac[1], guest[1]
miss_c = sorted(set(mc) - set(gc), key=lambda c: (-mc[c], c))
p(f'\n== IORegistry classes this Mac has and the guest lacks ({len(miss_c)}; instances on the Mac)')
SHOW = 120   # hardware drivers dominate the tail
for i in range(0, min(len(miss_c), SHOW), 6):
    p('  ' + ', '.join(f'{c} ({mc[c]})' for c in miss_c[i:min(i + 6, SHOW)]))
if len(miss_c) > SHOW:
    p(f'  ... and {len(miss_c) - SHOW} more with fewer instances')

p('\n== properties missing from classes both have (first instance; keys only)')
for c in sorted(set(mc) & set(gc)):
    mk, gk = mac[2].get(c, {}), guest[2].get(c, {})
    lack = sorted(k for k in set(mk) - set(gk) if not k.startswith('IO') or k in ('IOPlatformUUID', 'IOPlatformSerialNumber'))
    if lack:
        p(f'  {c} ({len(lack)}): {", ".join(lack[:20])}{" ..." if len(lack) > 20 else ""}')

print('\n'.join(out))
