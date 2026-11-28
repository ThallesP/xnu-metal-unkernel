#!/usr/bin/env python3
"""Pick the wasm64 objects for a trial link: every object from tri3.py --obj
runs (later dirs win), keeping generated sources only if config selects them
(./x.c entries of files-<comp>.txt) and dropping arm64 machine-dependent
code and tests.

Usage: select_objs.py CFG_DIR OBJ_DIR... > objs.txt
"""
import os, re, sys
cfg, dirs = sys.argv[1], sys.argv[2:]
sel = set()
for comp in ('osfmk', 'bsd', 'libkern', 'iokit', 'pexpert', 'security', 'san'):
    p = os.path.join(cfg, f'files-{comp}.txt')
    if os.path.exists(p):
        for l in open(p):
            if l.startswith('./'):
                sel.add(os.path.basename(l.split()[0]))
md = re.compile(r'__arm64__|__arm__|pexpert__arm|__dev__arm|__tests__|_tests?\.c\.o$')
keep = {}
for d in dirs:
    for f in os.listdir(d):
        if not f.endswith('.o'):
            continue
        if '__port__' in f or f.endswith('__version.c.o'):  # our machine layer; newvers' version.c
            pass
        elif '____' in f:  # generated source: comp:/abs/path
            if f.rsplit('__', 1)[-1][:-2] not in sel:
                continue
        elif md.search(f) and not d.rstrip('/').endswith(('port/obj',)):
            continue  # arm64 MD code, unless it came from the port's reuse list
        keep[f] = os.path.join(d, f)
print('\n'.join(keep.values()))
