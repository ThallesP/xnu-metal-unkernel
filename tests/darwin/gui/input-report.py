"""input-report.py OUTDIR: what input-boot.sh's log and frames show. Exit 0: events reached WindowServer's queue; 1: not; 3: the run did not finish."""
import collections, os, re, struct, sys, zlib
O = sys.argv[1]; log = open(os.path.join(O, 'boot.log'), errors='replace').read().replace('\r', '')
L = log.split('\n')


def frame(p):
    d = open(p, 'rb').read(); i = 8; z = b''
    while i < len(d):
        n, t = struct.unpack('>I4s', d[i:i + 8])
        if t == b'IHDR': w, h, _, ct = struct.unpack('>IIBB', d[i + 8:i + 18])
        if t == b'IDAT': z += d[i + 8:i + 8 + n]
        i += 12 + n
    r = zlib.decompress(z); b = {2: 3, 6: 4}[ct]; o = []; prev = bytes(w * b); k = 0
    for _ in range(h):
        f, l = r[k], bytearray(r[k + 1:k + 1 + w * b]); k += 1 + w * b
        for x in range(w * b if f else 0):
            a, u, c = (l[x - b] if x >= b else 0), prev[x], (prev[x - b] if x >= b else 0)
            q = a + u - c; pa, pb, pc = abs(q - a), abs(q - u), abs(q - c)
            l[x] = (l[x] + (a if f == 1 else u if f == 2 else (a + u) // 2 if f == 3 else a if pa <= pb and pa <= pc else u if pb <= pc else c)) & 255
        o.append(bytes(l)); prev = bytes(l)
    return w, h, [[row[x * b:x * b + 3] for x in range(w)] for row in o]


def box(pts):
    return 'none' if not pts else f'{len(pts)} pixels in x {min(x for x, _ in pts)}..{max(x for x, _ in pts)}, y {min(y for _, y in pts)}..{max(y for _, y in pts)}'


imgs = {}
for n in ('before', 'after'):
    p = os.path.join(O, n + '.png')
    if not os.path.exists(p): print(f'{n}.png: not captured'); continue
    w, h, px = imgs[n] = frame(p); c = collections.Counter(v for r in px for v in r); top = c.most_common(1)[0][0]
    bars = len(c) == 9 and c.get(bytes((0x20, 0x20, 0x20)), 0) > 50000
    print(f'{n}.png: {w}x{h}, {len(c)} colours{" (the start-up colour bars: nothing was swapped)" if bars else ""}, background {top.hex()}, rest: ' + box([(x, y) for y in range(h) for x in range(w) if px[y][x] != top]))
if len(imgs) == 2:
    (w, h, a), (_, _, b) = imgs['before'], imgs['after']
    print('changed between them: ' + box([(x, y) for y in range(h) for x in range(w) if a[y][x] != b[y][x]]))
for x in L:
    if re.search(r'Sleep Reason|Enter Sleep|^PM |SystemCapabilityChange: (?!will 0xf->0xf|did 0xf->0xf)|display: (first frame|surfaces of format|surface .* has pixel format)|stub:|panic|^HL |^WS |\[fibers\]|crash: pid \d+ \((WindowServer|loginwindow)', x): print(x[:230])
if not any(x.startswith('hi-end') for x in L):
    print('NOT FINISHED: the last mark is ' + next((x for x in reversed(L) if re.match(r'hi-\w+$', x)), 'none')); sys.exit(3)


def counts(tag):
    r, who = {}, None
    for x in L:
        if x.startswith(tag + ' '):
            m = re.search(r'"EnqueueEventCount"=(\d+)', x); c = re.search(r'Creator" = "([^"]*)"', x)
            if c: who = c[1]
            # ioreg prints an object's properties in no promised order: pair them only when there is one of each
            if m: r.setdefault('counts', []).append(int(m[1]))
            if c: r.setdefault('creators', []).append(c[1])
    return r


# the kernel leaves EnqueueEventCount out while it is 0 (serializeDebugState)
u1, u2 = counts('U1'), counts('U2'); print('HID event service clients before:', u1, 'after:', u2)
ws = any('WindowServer' in c for c in u2.get('creators', []))
print('(a client without a count has 0)'); grew = sum(u2.get('counts', [])) > sum(u1.get('counts', []))
print('VERDICT:', 'WindowServer holds the event service' if ws else 'WindowServer does NOT hold the event service', 'and' if ws == grew else 'but', 'the queued-event count ' + ('grew' if grew else 'did not grow'))
sys.exit(0 if ws and grew else 1)
