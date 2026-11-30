#!/usr/bin/env python3
"""compare.py expect.json guest-output: the kernel's answers against this Mac's signatures."""
import collections, json, re, sys, plistlib
import xml.etree.ElementTree as ET
X = {(p, n, v): (e, s) for p, n, v, e, s in json.load(open(sys.argv[1]))}
def val(x, ids):
    if 'IDREF' in x.attrib: return ids[x.attrib['IDREF']]
    t = x.tag
    v = (True if t == 'true' else False if t == 'false' else (x.text or '') if t == 'string' else int(x.text, 0) if t == 'integer' else
         [val(c, ids) for c in x] if t in ('array', 'set') else {x[i].text: val(x[i + 1], ids) for i in range(0, len(x), 2)} if t == 'dict' else ('?', t))
    if 'ID' in x.attrib: ids[x.attrib['ID']] = v
    return v
seen, bad, kinds, dis = set(), [], collections.Counter(), []
for ln in open(sys.argv[2], errors='replace'):
    ln = ln.rstrip('\r\n')
    if ln.startswith('E\t'): bad.append(ln); continue
    if not ln.startswith('R\t'): continue
    _, p, n, v, r = ln.split('\t', 4); k = (p, n, v)
    if k not in X: bad.append('unexpected ' + ln[:150]); continue
    seen.add(k); (e, s), m = X[k], re.match(r'bool=(\d) string=(\d) object=(.*)$', r)
    if not m: bad.append('unparsed ' + ln[:150]); continue
    got = ['absent'] if m[3] == 'absent' else ['v', val(ET.fromstring(m[3]), {})]
    if got != e: bad.append(f'OBJECT {p} {n}: {str(got)[:80]} != {str(e)[:80]}')
    if int(m[2]) != s: bad.append(f'STRING {p} {n} {v}: {m[2]} != {s}')
    kinds[e[0] if e[0] == 'absent' else type(e[1]).__name__] += 1
    if m[1] == '1' and (got == ['absent'] or got == ['v', False]): dis.append((p, n, got[-1]))
print(f'{len(seen)}/{len(X)} answered, {len(bad)} mismatches; by type {dict(kinds)}; boolean granted but object absent/false: {len(dis)}')
for b in bad[:25]: print('  ', b)
for d in dis[:20]: print('   bool=1,', d)
sys.exit(bool(bad) or len(seen) != len(X))
