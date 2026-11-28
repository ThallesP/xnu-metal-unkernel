#!/usr/bin/env python3
"""Give XNU's Mach-O linker sets a wasm meaning, by rewriting wasm objects.

XNU collects tables at link time (STARTUP entries, per-CPU data, kalloc_type
views, static_if keys, sysctl sets...) by placing data in a Mach-O section
"SEG,SECT" and asking ld64 for its bounds through magic symbols
"section$start$SEG$SECT" / "section$end$SEG$SECT". wasm-ld offers the same
thing as __start_NAME / __stop_NAME, but only for data segments whose name is
a C identifier. This tool, run on each object before linking, renames
  data segments  "SEG,SECT[,attrs]" -> "SEG_SECT"   (spaces dropped)
  symbols        "section$start$SEG$SECT" -> "__start_SEG_SECT"
                 "section$end$SEG$SECT"   -> "__stop_SEG_SECT"
in the object's "linking" custom section; nothing else changes.
(segment$start$SEG has no wasm equivalent and is left alone.)

Usage: macho_sections.py in.o out.o      (prints what it renamed)
       macho_sections.py --batch OUTDIR in.o...   (writes OUTDIR/<basename>, prints the new paths)
"""
import re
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


def estr(s):
    b = s.encode()
    return enc(len(b)) + b


def seg_name(name):
    if ',' not in name:
        return name
    parts = [p.strip() for p in name.split(',')]
    return parts[0] + '_' + parts[1]  # drop Mach-O section attributes ("regular", ...)


def sym_name(name):
    m = re.fullmatch(r'section\$(start|end)\$([^$]+)\$(.+)', name)
    if m:
        return ('__start_' if m.group(1) == 'start' else '__stop_') + m.group(2) + '_' + m.group(3)
    return name


def rewrite_linking(body, log):
    """body: the linking section after its name. Returns new bytes."""
    version, i = leb(body, 0)
    out = bytearray(enc(version))
    while i < len(body):
        sub = body[i]
        size, j = leb(body, i + 1)
        payload = body[j:j + size]
        i = j + size
        if sub == 5:  # WASM_SEGMENT_INFO
            n, k = leb(payload, 0)
            new = bytearray(enc(n))
            for _ in range(n):
                ln, k = leb(payload, k)
                name = payload[k:k + ln].decode()
                k += ln
                align, k = leb(payload, k)
                flags, k = leb(payload, k)
                nn = seg_name(name)
                if nn != name:
                    log.append(f'segment {name!r} -> {nn}')
                new += estr(nn) + enc(align) + enc(flags)
            payload = bytes(new)
        elif sub == 8:  # WASM_SYMBOL_TABLE
            n, k = leb(payload, 0)
            new = bytearray(enc(n))
            for _ in range(n):
                kind = payload[k]
                flags, k2 = leb(payload, k + 1)
                rec = bytearray([kind]) + enc(flags)
                k = k2
                undefined = flags & 0x10
                explicit = flags & 0x40
                if kind in (0, 2, 4, 5):  # function, global, event/tag, table
                    idx, k = leb(payload, k)
                    rec += enc(idx)
                    if not undefined or explicit:
                        ln, k = leb(payload, k)
                        rec += estr(payload[k:k + ln].decode())
                        k += ln
                elif kind == 1:  # data
                    ln, k = leb(payload, k)
                    name = payload[k:k + ln].decode()
                    k += ln
                    nn = sym_name(name)
                    if nn != name:
                        log.append(f'symbol {name} -> {nn}')
                    rec += estr(nn)
                    if not undefined:
                        for _ in range(3):  # segment index, offset, size
                            v, k = leb(payload, k)
                            rec += enc(v)
                elif kind == 3:  # section
                    idx, k = leb(payload, k)
                    rec += enc(idx)
                new += rec
            payload = bytes(new)
        out += bytes([sub]) + enc(len(payload)) + payload
    return bytes(out)


def main(src, dst):
    b = open(src, 'rb').read()
    assert b[:4] == b'\0asm'
    out = bytearray(b[:8])
    i = 8
    log = []
    while i < len(b):
        sid = b[i]
        size, j = leb(b, i + 1)
        sec = b[j:j + size]
        i = j + size
        if sid == 0:
            ln, k = leb(sec, 0)
            name = sec[k:k + ln].decode(errors='replace')
            if name == 'linking':
                body = rewrite_linking(sec[k + ln:], log)
                sec = estr(name) + body
        out += bytes([sid]) + enc(len(sec)) + sec
    open(dst, 'wb').write(out)
    return log


if __name__ == '__main__':
    if sys.argv[1] == '--batch':
        import os
        outdir = sys.argv[2]
        os.makedirs(outdir, exist_ok=True)
        for f in sys.argv[3:]:
            dst = os.path.join(outdir, os.path.basename(f))
            main(f, dst)
            print(dst)
    else:
        for line in main(sys.argv[1], sys.argv[2]):
            print(line)
