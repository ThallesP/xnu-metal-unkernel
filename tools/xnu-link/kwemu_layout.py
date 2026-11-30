#!/usr/bin/env python3
"""Fail the build when the kernel image and kwemu overlap in the memory they share.

  kwemu_layout.py KERNEL.wasm KWEMU.wasm [AREA_SYMBOL_SOURCE.c]

kwemu is its own module over the kernel's memory; its data and stack belong in
the kernel's xnu_wasm_emu_area. (Linked with --stack-first its stack was at
0..256 KiB, over the kernel's read-only data from 0x4000: string literals such
as "false" changed under the kernel.) Nothing in wasm stops such a write, so
the layout is checked:
  kernel: data from VM_MIN_KERNEL_ADDRESS (0x4000), the boot stack above all
          data, the emu area inside the data;
  kwemu:  every data segment, and the whole stack below __stack_pointer, inside
          the emu area, the stack not over the data.
KERNEL.wasm: a module with its exported addresses (link/xnu.wasm, or xnu.wasm;
the memory64-lowered pair works too).
"""
import os, re, sys

STACK = 262144          # boot-iter.sh's -z stack-size for kwemu


def parse(path):
    b = open(path, 'rb').read()
    pos = [8]

    def leb(signed=False):
        r = s = 0
        while True:
            x = b[pos[0]]; pos[0] += 1
            r |= (x & 0x7f) << s; s += 7
            if not x & 0x80:
                break
        return r - (1 << s) if signed and x & 0x40 else r

    def const():
        op = b[pos[0]]; pos[0] += 1
        v = leb(True) if op in (0x41, 0x42) else (leb(), None)[1]
        assert b[pos[0]] == 0x0b, f'{path}: initializer'
        pos[0] += 1
        return v
    nimp, inits, muts, exports, segs = 0, [], [], {}, []
    while pos[0] < len(b):
        sid = b[pos[0]]; pos[0] += 1
        size = leb(); end = pos[0] + size
        if sid == 2:
            for _ in range(leb()):
                for _ in (0, 1):
                    n = leb(); pos[0] += n
                k = b[pos[0]]; pos[0] += 1
                if k == 0:
                    leb()
                elif k == 1:
                    pos[0] += 1; f = leb(); leb(); f & 1 and leb()
                elif k == 2:
                    f = leb(); leb(); f & 1 and leb()
                elif k == 3:
                    pos[0] += 2; nimp += 1
        elif sid == 6:
            for _ in range(leb()):
                pos[0] += 1; muts.append(b[pos[0]]); pos[0] += 1; inits.append(const())
        elif sid == 7:
            for _ in range(leb()):
                n = leb(); name = b[pos[0]:pos[0] + n].decode(); pos[0] += n
                k = b[pos[0]]; pos[0] += 1; i = leb()
                if k == 3 and i >= nimp:
                    exports[name] = inits[i - nimp]
        elif sid == 11:
            for _ in range(leb()):
                f = leb(); a = None
                if f == 2:
                    leb()
                if f in (0, 2):
                    a = const()
                n = leb(); segs.append((a, n)); pos[0] += n
        pos[0] = end
    sp = next((v for v, m in zip(inits, muts) if m), None)      # kwemu exports no __stack_pointer: its first mutable global
    return exports, segs, exports.get('__stack_pointer', sp)


def main():
    kernel, kwemu = sys.argv[1:3]
    src = sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'port', 'osfmk-wasm', 'wasm_user.c')
    m = re.search(r'xnu_wasm_emu_area\[1 << (\d+)\]', open(src).read())
    if not m:
        sys.exit(f'kwemu_layout: no xnu_wasm_emu_area[1 << N] in {src}')
    area = 1 << int(m.group(1))
    ke, kseg, ksp = parse(kernel)
    we, wseg, wsp = parse(kwemu)
    bad = []

    def need(ok, what):
        if not ok:
            bad.append(what)
    for k in ('xnu_wasm_emu_area', '__data_end', '__stack_low', '__stack_high', '__heap_base'):
        if k not in ke:
            sys.exit(f'kwemu_layout: {kernel} does not export {k}: not a kernel module?')
    emu = ke['xnu_wasm_emu_area']; end = emu + area
    need(min(a for a, _ in kseg) >= 0x4000, f'kernel data starts at {min(a for a, _ in kseg):#x}, below 0x4000')
    need(max(a + n for a, n in kseg) <= ke['__data_end'], 'kernel data segments pass __data_end')
    need(end <= ke['__data_end'], f'emu area {emu:#x}..{end:#x} passes the kernel\'s __data_end {ke["__data_end"]:#x}')
    need(ke['__stack_low'] >= ke['__data_end'] and ksp <= ke['__stack_high'] <= ke['__heap_base'],
         f'kernel boot stack {ke["__stack_low"]:#x}..{ksp:#x} not above its data (__data_end {ke["__data_end"]:#x})')
    for a, n in wseg:
        need(a is not None and emu <= a and a + n <= end, f'kwemu data {a:#x}..{a + n:#x} outside the emu area {emu:#x}..{end:#x}')
    need('__data_end' in we, 'kwemu does not export __data_end (boot-iter.sh --export=__data_end)')
    low = wsp - STACK
    need(emu <= low and wsp <= end, f'kwemu stack {low:#x}..{wsp:#x} outside the emu area {emu:#x}..{end:#x} (--stack-first?)')
    need(low >= we.get('__data_end', low + 1), f'kwemu stack {low:#x}..{wsp:#x} over its data (to {we.get("__data_end", 0):#x})')
    for x in bad:
        print('kwemu_layout:', x, file=sys.stderr)
    if bad:
        sys.exit(1)
    print(f'kwemu_layout: kernel data {min(a for a, _ in kseg):#x}..{ke["__data_end"]:#x}, stack {ke["__stack_low"]:#x}..{ksp:#x}; '
          f'kwemu data {emu:#x}..{we["__data_end"]:#x}, stack {low:#x}..{wsp:#x} in area {emu:#x}..{end:#x}')


main()
