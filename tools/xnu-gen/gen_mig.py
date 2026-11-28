#!/usr/bin/env python3
"""Generate XNU's MIG headers (kernel user-side and server-side) on Linux.

Usage: gen_mig.py XNU_SRC MIGCOM OUT_DIR [ARCH_DEFINES...]
For every .defs under osfmk/ and bsd/, writes:
  OUT/<dir>/<name>.h          (sender side, -DKERNEL_USER)
  OUT/<dir>/<name>_server.h   (receiver side, -DKERNEL_SERVER -mach_msg2)
where <dir> is the defs file's include directory (mach/, device/, ...).
"""
import os, subprocess, sys
X, MIGCOM, OUT = sys.argv[1:4]
arch = sys.argv[4:] or ['--target=arm64-apple-macos14', '-D__arm64__=1', '-D__LP64__=1']
inc = [f'-I{X}/{d}' for d in ('osfmk', 'bsd', 'libkern', 'EXTERNAL_HEADERS', 'iokit')]
base = ['clang', '-E', '-x', 'c', '-nostdinc', '-D__MACH30__', '-DKERNEL', '-DKERNEL_PRIVATE', '-DPRIVATE',
        '-DXNU_KERNEL_PRIVATE', '-DMACH_KERNEL_PRIVATE'] + arch + inc
ok = fail = 0
for root in ('osfmk', 'bsd'):
    for r, _, fs in os.walk(os.path.join(X, root)):
        if '/tests' in r: continue
        for f in fs:
            if not f.endswith('.defs'): continue
            rel = os.path.relpath(r, os.path.join(X, root))  # e.g. mach, device, UserNotification
            name = f[:-5]
            od = os.path.join(OUT, rel); os.makedirs(od, exist_ok=True)
            for side, defs, extra, hdr in (
                ('user', ['-DKERNEL_USER=1'], [], ['-header', os.path.join(od, name + '.h'), '-sheader', '/dev/null']),
                ('server', ['-DKERNEL_SERVER=1'], ['-mach_msg2'], ['-header', '/dev/null', '-sheader', os.path.join(od, name + '_server.h')])):
                cpp = subprocess.run(base + defs + [os.path.join(r, f)], capture_output=True)
                if cpp.returncode:
                    fail += 1; print('cpp FAIL', rel, f, side, cpp.stderr.decode()[:200]); continue
                m = subprocess.run([MIGCOM, '-novouchers', *extra, *hdr, '-user', '/dev/null', '-server', '/dev/null'],
                                   input=cpp.stdout, capture_output=True, cwd=od)
                if m.returncode:
                    fail += 1; print('mig FAIL', rel, f, side, m.stderr.decode()[:200])
                else: ok += 1
print(f'mig: {ok} ok, {fail} failed')
