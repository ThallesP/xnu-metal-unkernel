#!/usr/bin/env python3
"""Entitlement test inputs: mkcases.py OUT BIN...  (queries.txt, expect.json, bad/*)
Expected values come from this Mac: codesign -d --entitlements - --xml."""
import hashlib, json, os, plistlib, struct, subprocess, sys
out, bins = sys.argv[1], sys.argv[2:]
Q, X = [], []
def ents(p):
    r = subprocess.run(['codesign', '-d', '--entitlements', '-', '--xml', p], capture_output=True)
    return plistlib.loads(r.stdout.rstrip(b'\0')) if r.stdout.strip() else {}
def ask(p, name, value, exp, strexp):
    if len(name) + len(value or '') > 220 or '\t' in (value or ''): return
    Q.append('\t'.join([p, name] + ([value] if value is not None else []))); X.append([p, name, value or '', exp, strexp])
for p in bins:
    for k, v in sorted(ents(p).items()):
        s = v if isinstance(v, str) else next((e for e in v if isinstance(e, str)), None) if isinstance(v, list) else None
        s = s or None
        ask(p, k, s, ['v', v], 1 if s else 0)
        if s: ask(p, k, 'not-' + s, ['v', v], 0)
    ask(p, 'com.example.xnu-wasm.absent', 'x', ['absent'], 0)
# one program, its signature's XML entitlements damaged (the hash in the code directory updated unless said)
b = os.path.join(out, 'bad'); os.makedirs(b, exist_ok=True); g = '/usr/local/bin/ent-'
src = os.path.join(b, 's.c'); open(src, 'w').write('int main(void){return 0;}\n')
pl = os.path.join(b, 'e.plist'); plistlib.dump({'t.bool': True, 't.str': 'a string', 't.arr': ['x', 'y'], 't.num': 7, 't.false': False}, open(pl, 'wb'))
def make(tag, f, rehash=True, ents=None):
    if ents is not None: plistlib.dump(ents, open(pl, 'wb'))
    o = os.path.join(b, 'ent-' + tag)
    subprocess.run(['clang', '-arch', 'arm64e', '-o', o, src], check=True)
    subprocess.run(['codesign', '-s', '-', '-f', '-i', 't.' + tag, '--entitlements', pl, o], check=True, capture_output=True)
    d = bytearray(open(o, 'rb').read()); p = 32
    for _ in range(struct.unpack_from('<I', d, 16)[0]):
        c, n = struct.unpack_from('<II', d, p)
        if c == 0x1d: sb = struct.unpack_from('<I', d, p + 8)[0]
        p += n
    sl = {}
    for i in range(struct.unpack_from('>I', d, sb + 8)[0]):
        t, off = struct.unpack_from('>II', d, sb + 12 + 8 * i); sl[t] = sb + off
    e = sl[5]; n = struct.unpack_from('>I', d, e + 4)[0]
    body = f(bytes(d[e + 8:e + n])); assert len(body) == n - 8, tag
    d[e + 8:e + n] = body
    if rehash:
        cd = sl[0]; ho = struct.unpack_from('>I', d, cd + 16)[0]; hs = d[cd + 36]
        d[cd + ho - 5 * hs:cd + ho - 4 * hs] = hashlib.sha256(d[e:e + n]).digest()[:hs]
    open(o, 'wb').write(d); os.chmod(o, 0o755); return g + tag
pad = lambda s, x: s[:len(x)].ljust(len(x), b' ')
good = {'t.bool': True, 't.str': 'a string', 't.arr': ['x', 'y'], 't.num': 7, 't.false': False}
for tag, v in (('c-bool', True), ('c-str', 'a string'), ('c-arr', ['x', 'y']), ('c-num', 7), ('c-false', False), ('c-dict', {'k': 'v'}), ('c-empty', [])):   # each type alone
    ask(make(tag, lambda x: x, ents={'t.v': v}), 't.v', None, ['v', v], 0)
p = make('good', lambda x: x, ents=good)
for k, v in good.items(): ask(p, k, 'a string' if k == 't.str' else 'y' if k == 't.arr' else None, ['v', v], 1 if k in ('t.str', 't.arr') else 0)
for tag, f, rh in (('cut', lambda x: x[:len(x) // 2] + b' ' * (len(x) - len(x) // 2), True), ('array', lambda x: pad(b'<plist version="1.0"><array><true/></array></plist>', x), True),
                   ('noise', lambda x: bytes((i * 37 + 11) & 255 for i in range(len(x))), True), ('zeros', lambda x: b'\0' * len(x), True),
                   ('deep', lambda x: pad(b'<dict><key>t.bool</key>' + b'<array>' * 40, x), True), ('badhash', lambda x: x.replace(b'a string', b'A string'), False)):
    ask(make(tag, f, rh), 't.bool', 'x', ['absent'], 0)
for f in ('s.c', 'e.plist'): os.remove(os.path.join(b, f))
Q += ['xml\t' + t for t in ('<true/>', '<false/>', '<array><false/></array>', '<array><true/><false/></array>', '<dict><key>a</key><false/></dict>', '<dict><key>a</key><false/><key>b</key><true/></dict>',
    '<false ></false>', '<foo/>', '<integer>0</integer>', '<integer/>', '<string/>', '<data/>', '<array/>', '<dict/>', '<set/>', '<string>false</string>')]
open(os.path.join(out, 'queries.txt'), 'w').write('\n'.join(Q) + '\n'); json.dump(X, open(os.path.join(out, 'expect.json'), 'w'))
print(len(Q), 'queries')
