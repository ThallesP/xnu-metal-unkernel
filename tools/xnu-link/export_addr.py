#!/usr/bin/env python3
"""Print the address a wasm64 module exports for a data symbol (an exported
immutable global with an i64.const/i32.const initializer).
Usage: export_addr.py module.wasm symbol
"""
import sys

b = open(sys.argv[1], 'rb').read()
want = sys.argv[2]
p = 8


def leb(signed=False):
    global p
    r = s = 0
    while True:
        x = b[p]
        p += 1
        r |= (x & 0x7f) << s
        s += 7
        if not x & 0x80:
            break
    if signed and x & 0x40:
        r -= 1 << s
    return r


nimported_globals = 0
globals_init = []
export_gidx = None
while p < len(b):
    sid = b[p]
    p += 1
    size = leb()
    end = p + size
    if sid == 2:  # imports
        for _ in range(leb()):
            n = leb(); p += n
            n = leb(); p += n
            kind = b[p]; p += 1
            if kind == 0:
                leb()
            elif kind == 1:
                p += 1; f = leb(); leb()
                if f & 1: leb()
            elif kind == 2:
                f = leb(); leb()
                if f & 1: leb()
            elif kind == 3:
                p += 2; nimported_globals += 1
            elif kind == 4:
                p += 1; leb()
    elif sid == 6:  # globals
        for _ in range(leb()):
            p += 2  # valtype, mut
            op = b[p]; p += 1
            v = leb(signed=True) if op in (0x41, 0x42) else None
            while b[p] != 0x0b:
                p += 1
            p += 1
            globals_init.append(v)
    elif sid == 7:  # exports
        for _ in range(leb()):
            n = leb(); name = b[p:p + n].decode(); p += n
            kind = b[p]; p += 1
            idx = leb()
            if kind == 3 and name == want:
                export_gidx = idx
    p = end
if export_gidx is None:
    sys.exit(f'{want}: not exported')
print(globals_init[export_gidx - nimported_globals])
