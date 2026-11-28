#!/usr/bin/env python3
"""Turn a wasm64 module's 64-bit function table back into a 32-bit one.

wasm-ld (LLVM 19+) always declares a table64 for -mwasm64, but code built by
LLVM <= 18 indexes the table with i32, and Node 22's V8 has memory64 but no
table64. This rewrites the table limits flag and the element segments'
offset expressions (i64.const -> i32.const); function bodies are untouched,
so only use it on modules whose code already uses i32 table indices
(objects from LLVM <= 18).

Usage: table32.py in.wasm out.wasm
"""
import sys

sys.path.insert(0, __import__('os').path.dirname(__file__))
from wasm_imports import leb


def enc(n):
    out = bytearray()
    while True:
        b = n & 0x7f
        n >>= 7
        out.append(b | (0x80 if n else 0))
        if not n:
            return bytes(out)


src, dst = sys.argv[1:3]
b = bytearray(open(src, 'rb').read())
out = bytearray(b[:8])
i = 8
changed = 0
while i < len(b):
    sid = b[i]
    size, j = leb(b, i + 1)
    body = bytearray(b[j:j + size])
    if sid == 4:  # table section: vec(reftype limits)
        n, k = leb(body, 0)
        for _ in range(n):
            k += 1  # reftype
            if body[k] & 0x04:
                body[k] &= ~0x04
                changed += 1
            flags = body[k]
            k += 1
            _, k = leb(body, k)
            if flags & 1:
                _, k = leb(body, k)
    elif sid == 9:  # element section: active segments' offset expressions
        n, k = leb(body, 0)
        for _ in range(n):
            kind, k = leb(body, k)
            if kind in (0, 2, 4, 6):  # active with an offset expression
                if kind in (2, 6):
                    _, k = leb(body, k)  # table index
                if body[k] == 0x42:  # i64.const -> i32.const (same LEB for small offsets)
                    body[k] = 0x41
                    changed += 1
                k += 1
                _, k = leb(body, k, signed=True)
                assert body[k] == 0x0b
                k += 1
            if kind in (1, 2, 3):
                k += 1  # elemkind
            if kind in (5, 6, 7):
                k += 1  # reftype
            cnt, k = leb(body, k)
            for _ in range(cnt):
                if kind < 4:
                    _, k = leb(body, k)
                else:
                    while body[k] != 0x0b:
                        k += 1
                    k += 1
    out += bytes([sid]) + enc(len(body)) + body
    i = j + size
open(dst, 'wb').write(out)
print(f'{changed} changes -> {dst}')
