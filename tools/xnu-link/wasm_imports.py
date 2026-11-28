#!/usr/bin/env python3
"""List a wasm module's imports with their signatures (a tiny binary reader,
no wabt needed).

Usage: wasm_imports.py module.wasm [--json out.json]
Prints "module.name: (params) -> (results)" for function imports and
"module.name: memory/table/global" otherwise.
"""
import json, sys

VT = {0x7f: 'i32', 0x7e: 'i64', 0x7d: 'f32', 0x7c: 'f64', 0x7b: 'v128', 0x70: 'funcref', 0x6f: 'externref'}


def leb(b, i, signed=False):
    r = s = 0
    while True:
        x = b[i]
        i += 1
        r |= (x & 0x7f) << s
        s += 7
        if not x & 0x80:
            break
    if signed and x & 0x40:
        r -= 1 << s
    return r, i


def name(b, i):
    n, i = leb(b, i)
    return b[i:i + n].decode(), i + n


def limits(b, i):
    flags, i = leb(b, i)
    lo, i = leb(b, i)
    if flags & 1:
        _, i = leb(b, i)
    return flags, i


def read(path):
    b = open(path, 'rb').read()
    assert b[:4] == b'\0asm'
    i, types, imports = 8, [], []
    while i < len(b):
        sid = b[i]
        size, i = leb(b, i + 1)
        end = i + size
        if sid == 1:  # types
            n, j = leb(b, i)
            for _ in range(n):
                assert b[j] == 0x60
                j += 1
                pc, j = leb(b, j)
                ps = [VT[b[j + k]] for k in range(pc)]
                j += pc
                rc, j = leb(b, j)
                rs = [VT[b[j + k]] for k in range(rc)]
                j += rc
                types.append((ps, rs))
        elif sid == 2:  # imports
            n, j = leb(b, i)
            for _ in range(n):
                mod, j = name(b, j)
                nm, j = name(b, j)
                kind = b[j]
                j += 1
                if kind == 0:
                    t, j = leb(b, j)
                    imports.append({'module': mod, 'name': nm, 'kind': 'func', 'params': types[t][0], 'results': types[t][1]})
                elif kind == 1:
                    j += 1
                    _, j = limits(b, j)
                    imports.append({'module': mod, 'name': nm, 'kind': 'table'})
                elif kind == 2:
                    flags, j = limits(b, j)
                    imports.append({'module': mod, 'name': nm, 'kind': 'memory', 'memory64': bool(flags & 4)})
                elif kind == 3:
                    vt, mut = b[j], b[j + 1]
                    j += 2
                    imports.append({'module': mod, 'name': nm, 'kind': 'global', 'type': VT.get(vt), 'mutable': bool(mut)})
            break
        i = end
    return imports


if __name__ == '__main__':
    imps = read(sys.argv[1])
    for x in imps:
        if x['kind'] == 'func':
            print(f"{x['module']}.{x['name']}: ({', '.join(x['params'])}) -> ({', '.join(x['results'])})")
        else:
            print(f"{x['module']}.{x['name']}: {x['kind']}")
    if '--json' in sys.argv:
        json.dump(imps, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)
