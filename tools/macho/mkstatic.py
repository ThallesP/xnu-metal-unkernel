#!/usr/bin/env python3
"""Wrap a static AArch64 ELF (linked with its first PT_LOAD at BASE+0x4000)
into a static arm64e Mach-O executable: __PAGEZERO, __TEXT (Mach-O header +
the first PT_LOAD), one segment per further PT_LOAD, LC_UNIXTHREAD.
No sections, no dyld: the shape of a static Darwin executable such as dyld
itself, for testing a Mach-O loader without Apple's toolchain.

Usage: mkstatic.py in.elf out.macho [--arm64]   (default cpusubtype: arm64e)
"""
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
arm64e = '--arm64' not in sys.argv
e = open(src, 'rb').read()
assert e[:4] == b'\x7fELF' and e[4] == 2 and struct.unpack_from('<H', e, 18)[0] == 183, 'need a 64-bit AArch64 ELF'
entry, phoff = struct.unpack_from('<QQ', e, 24)
phentsize, phnum = struct.unpack_from('<HH', e, 54)
loads = []
for i in range(phnum):
    p_type, p_flags, p_off, p_vaddr, _, p_filesz, p_memsz, _ = struct.unpack_from('<IIQQQQQQ', e, phoff + i * phentsize)
    if p_type == 1 and p_memsz:
        loads.append((p_flags, p_off, p_vaddr, p_filesz, p_memsz))
PAGE = 0x4000
BASE = loads[0][2] - PAGE
assert BASE % PAGE == 0, f'first PT_LOAD must sit at BASE+0x4000, got {loads[0][2]:#x}'

def prot(fl):  # ELF PF_X=1 PF_W=2 PF_R=4 -> VM_PROT_READ=1 WRITE=2 EXECUTE=4
    return (1 if fl & 4 else 0) | (2 if fl & 2 else 0) | (4 if fl & 1 else 0)

def seg(name, vmaddr, vmsize, fileoff, filesize, maxprot, initprot):
    return struct.pack('<II16sQQQQiiII', 0x19, 72, name.encode(), vmaddr, vmsize, fileoff, filesize, maxprot, initprot, 0, 0)

body = bytearray(PAGE)  # header page, filled in below
cmds = [seg('__PAGEZERO', 0, BASE, 0, 0, 0, 0)]
fl, off, va, fsz, msz = loads[0]
body += e[off:off + fsz]
text_end = va + msz
cmds.append(seg('__TEXT', BASE, (text_end - BASE + PAGE - 1) // PAGE * PAGE, 0, PAGE + fsz, prot(fl), prot(fl)))
for n, (fl, off, va, fsz, msz) in enumerate(loads[1:]):
    while len(body) % PAGE != va % PAGE:  # keep file offset congruent to the address
        body += b'\0'
    start_va, fileoff = va - va % PAGE, len(body) - va % PAGE
    body += e[off:off + fsz]
    end_va = (va + msz + PAGE - 1) // PAGE * PAGE
    cmds.append(seg('__DATA' if n == 0 else f'__DATA{n}', start_va, end_va - start_va, fileoff, len(body) - fileoff, prot(fl), prot(fl)))
# LC_UNIXTHREAD, ARM_THREAD_STATE64 (flavor 6, count 68): x0-x28, fp, lr, sp, pc, cpsr, pad
state = [0] * 33 + [0, 0]
state[32] = entry  # pc
thread = struct.pack('<IIII', 0x5, 16 + 68 * 4, 6, 68) + struct.pack('<33Q', *state[:33]) + struct.pack('<II', 0, 0)
cmds.append(thread)
lc = b''.join(cmds)
cpusub = (0x80000000 | 2) if arm64e else 0  # CPU_SUBTYPE_ARM64E | CPU_SUBTYPE_PTRAUTH_ABI
hdr = struct.pack('<IIIIIIII', 0xfeedfacf, 0x0100000c, cpusub, 2, len(cmds), len(lc), 0x1, 0)  # MH_EXECUTE, MH_NOUNDEFS
assert len(hdr) + len(lc) <= PAGE
body[:len(hdr) + len(lc)] = hdr + lc
open(dst, 'wb').write(body)
print(f'{dst}: {len(cmds)} load commands, entry {entry:#x}, {"arm64e" if arm64e else "arm64"}')
