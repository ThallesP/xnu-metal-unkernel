#!/usr/bin/env python3
# Relabel thin arm64 Mach-O files as arm64e for xnu-wasm: kwemu runs PAC
# instructions as NOPs, so an arm64e process can run arm64 code; dyld only
# refuses the subtype. 0x80000002 is what the system's binaries carry; clang
# -arch arm64e writes 0x81000002 ("arm64e.v1"), which dyld refuses in a
# system arm64e process ("have 'arm64e.v1', need 'arm64e'"). Re-sign after.
import struct, sys
for p in sys.argv[1:]:
    with open(p, 'r+b') as f:
        magic, cpu, sub = struct.unpack('<III', f.read(12))
        if magic != 0xfeedfacf or cpu != 0x0100000c:
            print('skip (not thin arm64):', p); continue
        f.seek(8); f.write(struct.pack('<I', 0x80000002))
        print('arm64e:', p, hex(sub), '-> 0x80000002')
