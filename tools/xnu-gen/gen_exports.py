#!/usr/bin/env python3
"""Forwarding headers for XNU's EXPORT_HDRS remaps that the source tree
doesn't mirror: san/<sub>/x.h -> <san/x.h>, bsd/skywalk/<sub>/x.h ->
<skywalk/x.h>. (A plain -I can't express these, and __has_include() checks
such as libsa/string.h's <san/memintrinsics.h> fail silently without them.)

Usage: gen_exports.py XNU_SRC OUT_DIR
"""
import os, sys
X, OUT = sys.argv[1:3]
maps = [('san', 'san'), ('bsd/skywalk', 'skywalk')]
n = 0
for src, dst in maps:
    root = os.path.join(X, src)
    for r, _, fs in os.walk(root):
        if r == root or '/tests' in r:
            continue
        for f in fs:
            if not f.endswith('.h'):
                continue
            out = os.path.join(OUT, dst, f)
            if os.path.exists(out):
                continue  # first one wins (no duplicates in practice)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            open(out, 'w').write(f'#include "{os.path.join(r, f)}"\n')
            n += 1
print(f'{n} forwarding headers')
