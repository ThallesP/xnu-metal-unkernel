#!/usr/bin/env python3
"""Generate XNU's MIG headers on Linux, in the two flavours the kernel build has.

Usage: gen_mig.py XNU_SRC MIGCOM OUT_DIR [DEFINES_FILE]

DEFINES_FILE (gen_config.py's defines.txt): the config's -D options, which
the kernel build passes to MIG too (mach_types.defs imports e.g.
<kern/arcade.h> only #if CONFIG_ARCADE).

  OUT/export/<dir>/<name>.h, <name>_server.h
      Plain MIGFLAGS: the copies installed in EXPORT_HDRS, which every
      component except the one that owns the subsystem sees.
  OUT/internal/<dir>/...
      What osfmk's own build generates next to its objects (and finds first):
      server headers with -DKERNEL_SERVER=1 -mach_msg2 (MIG_KSHDRS), and
      sender headers with -DKERNEL_USER=1 for the subsystems a Makefile lists
      in MIG_KUHDRS. The Makefiles' file names win (UserNotification's
      UNDReplyServer.h is "$*Server.h", not "$*_server.h").

osfmk compiles with -I OUT/internal before -I OUT/export; the others with
OUT/export only. OUT/src/<dir>/ gets the matching _user.c / _server.c
sources, which osfmk compiles as part of the kernel.
"""
import os, re, subprocess, sys

X, MIGCOM, OUT = sys.argv[1:4]
config_defines = [l.strip() for l in open(sys.argv[4]) if l.strip()] if len(sys.argv) > 4 else []
arch = ['--target=arm64-apple-macos14', '-D__arm64__=1', '-D__LP64__=1']
inc = [f'-I{X}/{d}' for d in ('osfmk', 'bsd', 'libkern', 'EXTERNAL_HEADERS', 'iokit')]
base = ['clang', '-E', '-x', 'c', '-nostdinc', '-D__MACH30__', '-DKERNEL', '-DKERNEL_PRIVATE', '-DPRIVATE',
        '-DXNU_KERNEL_PRIVATE', '-DMACH_KERNEL_PRIVATE'] + config_defines + arch + inc


def make_lists(path):
    """MIG_KUHDRS / MIG_KSHDRS entries of a Makefile."""
    out = {k: [] for k in ('MIG_KUHDRS', 'MIG_KSHDRS', 'MIG_UUHDRS', 'MIG_USHDRS', 'MIG_KUSRC', 'MIG_KSSRC', 'EXPORT_MI_GEN_LIST')}
    if not os.path.exists(path):
        return out
    text = open(path).read().replace('\\\n', ' ')
    for k in out:
        m = re.search(rf'^{k}\s*=\s*(.*)$', text, re.M)
        if m:
            out[k] = re.findall(r'[\w]+\.[ch]\b', m.group(1))
    return out


def run(defs_path, flags, extra, hdr_args, cwd):
    cpp = subprocess.run(base + flags + [defs_path], capture_output=True)
    if cpp.returncode:
        return 'cpp: ' + cpp.stderr.decode()[:200]
    io = [] if '-user' in hdr_args else ['-user', '/dev/null']
    io += [] if '-server' in hdr_args else ['-server', '/dev/null']
    m = subprocess.run([MIGCOM, '-novouchers', *extra, *hdr_args, *io],
                       input=cpp.stdout, capture_output=True, cwd=cwd)
    return None if m.returncode == 0 else 'mig: ' + m.stderr.decode()[:200]


ok = fail = 0
for root in ('osfmk', 'bsd'):
    for r, _, fs in os.walk(os.path.join(X, root)):
        if '/tests' in r:
            continue
        defs = [f for f in fs if f.endswith('.defs')]
        if not defs:
            continue
        rel = os.path.relpath(r, os.path.join(X, root))
        lists = make_lists(os.path.join(r, 'Makefile'))
        listed = any(lists.values())  # no lists (bsd/, device/): generate everything
        uu = {h[:-2] for h in lists['MIG_UUHDRS']}
        us = {h[:-2][:-7] for h in lists['MIG_USHDRS'] if h.endswith('_server.h')}
        # internal sender side: MIG_KUSRC (x_user.c, or x.c as in gssd) and MIG_KUHDRS
        ku = {}  # defs name -> user .c file name
        for c in lists['MIG_KUSRC']:
            if c.endswith('.c'):
                n = c[:-2]
                ku[n[:-5] if n.endswith('_user') else n] = c
        for h in lists['MIG_KUHDRS']:
            ku.setdefault(h[:-2], h[:-2] + '_user.c')
        # internal receiver side: MIG_KSSRC / MIG_KSHDRS (x_server or xServer)
        ks = {}  # defs name -> server header file name
        for h in lists['MIG_KSHDRS'] + [c[:-2] + '.h' for c in lists['MIG_KSSRC'] if c.endswith('.c')]:
            n = h[:-2]
            ks.setdefault(n[:-7] if n.endswith('_server') else n[:-6] if n.endswith('Server') else n, h)
        # generated headers exported in their kernel-user flavour (gssd_mach.h)
        gen_export = {h[:-2] for h in lists['EXPORT_MI_GEN_LIST'] if h.endswith('.h')}
        for f in defs:
            name = f[:-5]
            p = os.path.join(r, f)
            jobs = []
            # Only the headers the Makefiles name: e.g. notify.defs must not
            # shadow the hand-written <mach/notify.h>.
            ed = os.path.join(OUT, 'export', rel)
            if not listed or name in uu:
                jobs.append((ed, [], [], ['-header', os.path.join(ed, name + '.h'), '-sheader', '/dev/null']))
            if not listed or name in us:
                jobs.append((ed, [], [], ['-header', '/dev/null', '-sheader', os.path.join(ed, name + '_server.h')]))
            idir = os.path.join(OUT, 'internal', rel)
            sdir = os.path.join(OUT, 'src', rel)
            if name in ku:  # sender stubs the kernel calls (exc, mach_notify, ...): header + user .c
                jobs.append((idir, ['-DKERNEL_USER=1'], [], ['-header', os.path.join(idir, name + '.h'), '-sheader', '/dev/null',
                                                              '-user', os.path.join(sdir, ku[name])]))
                if name in gen_export and name not in uu:
                    jobs.append((ed, ['-DKERNEL_USER=1'], [], ['-header', os.path.join(ed, name + '.h'), '-sheader', '/dev/null']))
            if not listed or name in ks:  # receivers: header + _server.c
                sh = ks.get(name, name + '_server.h')
                jobs.append((idir, ['-DKERNEL_SERVER=1'], ['-mach_msg2'], ['-header', '/dev/null', '-sheader', os.path.join(idir, sh),
                                                                          '-server', os.path.join(sdir, sh[:-2] + '.c')]))
            for d, flags, extra, hdr in jobs:
                os.makedirs(d, exist_ok=True)
                os.makedirs(sdir, exist_ok=True)
                err = run(p, flags, extra, hdr, d)
                if err:
                    fail += 1
                    if 'no SubSystem' not in err:  # *_types.defs: include-only, expected
                        print('FAIL', rel, f, flags, err)
                else:
                    ok += 1
print(f'mig: {ok} ok, {fail} failed (include-only *_types.defs fail by design)')
