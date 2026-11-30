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
        if f.endswith('__src__version.c.o'):
            continue   # newvers' version.c: port/bsd-wasm/wasm_version.c has the machine profile's
        if '__port__' in f or f.startswith(('kext__', 'pthread__')):  # our machine layer; kexts built in (HFS)
            pass
        elif '____' in f:  # generated source: comp:/abs/path
            # the port's object dir holds only what boot-iter.sh asked for (e.g.
            # libdispatch's firehose_buffer.c); the tree build's, what config selects
            if f.rsplit('__', 1)[-1][:-2] not in sel and not d.rstrip('/').endswith('port/obj'):
                continue
        elif md.search(f) and not d.rstrip('/').endswith(('port/obj',)):
            continue  # arm64 MD code, unless it came from the port's reuse list
        keep[f] = os.path.join(d, f)
# XNU's link order (MakeInc.def COMPONENT_LIST, then conf/files order):
# wasm-ld runs static constructors (.init_array, one priority) in input order,
# and IOKit's initializers need libkern's (OSSymbol's pool) to have run.
COMPS = ('osfmk', 'bsd', 'libkern', 'iokit', 'pexpert', 'libsa', 'security', 'san')
rank = {}
for ci, comp in enumerate(COMPS):
    p = os.path.join(cfg, f'files-{comp}.txt')
    if os.path.exists(p):
        for li, l in enumerate(open(p)):
            if l.strip():
                rank.setdefault(l.split()[0].lstrip('./').replace('/', '__') + '.o', (ci, li))
# Object names of generated and port sources hold the source's absolute path:
# sort without the checkout's (and work directory's) part, so that the link
# order, and with it the module's bytes, is the same wherever the repo is.
ROOT_ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PREFIXES = [((os.environ.get('W') or ROOT_ + '/work').rstrip('/').replace('/', '__') + '__', '__work__'),
            (ROOT_.replace('/', '__') + '__', '__')]
def neutral(name):
    for p, n in PREFIXES:
        if p in name:
            return name.replace(p, n, 1)
    return name
def order(name):
    if 'wasm_lastctor' in name:
        return (3, 0, 0)   # last static constructor (port/osfmk-wasm/wasm_lastctor.c)
    if name in rank:
        return (0,) + rank[name]
    return (1, len(COMPS), 0) if '__port__' not in name and not name.startswith(('kext__', 'pthread__')) else (1, 0, 0)
print('\n'.join(keep[f] for f in sorted(keep, key=lambda f: (order(f), neutral(f)))))
