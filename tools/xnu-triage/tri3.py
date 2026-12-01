#!/usr/bin/env python3
"""Differential compile of XNU sources: arm64 (the reference) vs wasm64.

The wasm64 side keeps arm64's types and headers (-D__arm64__ on an LP64
little-endian wasm64 target), so an error that only wasm64 has is a real ISA
dependency (inline asm, __builtin_arm_*, ...), not a header-setup artefact.

Generated headers come from tools/xnu-gen (real MIG output, config's option
headers); Apple-internal headers that are not in the open-source tree are
stubbed empty on first use (listed in OUT/stubbed.txt).

Usage: tri3.py [--jobs N] [--only-wasm] [--extra-flags "..."] OUT file.c...
Env: XNU_SRC, XNU_GEN (dir with options/ and mig/), XNU_COMPAT (header
force-included on the wasm side, optional).
"""
import argparse, hashlib, json, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import prefix_map

ap = argparse.ArgumentParser()
ap.add_argument('--jobs', type=int, default=os.cpu_count())
ap.add_argument('--only-wasm', action='store_true')
ap.add_argument('--incremental', action='store_true', help='with --obj: skip files whose object is newer than all its inputs and was made by the same command')
ap.add_argument('--obj', action='store_true', help='wasm side: emit an object (-c) instead of -fsyntax-only')
ap.add_argument('--extra-flags', default='')
ap.add_argument('--print-cmd', action='store_true', help='print each file\'s wasm64 command line and exit')
ap.add_argument('out')
ap.add_argument('files', nargs='+')
a = ap.parse_args()

X = os.environ.get('XNU_SRC', '/tmp/xnu/src')
GEN = os.environ.get('XNU_GEN', '/tmp/xnugen')
COMPAT = os.environ.get('XNU_COMPAT')
OUT = a.out
ST = os.path.join(OUT, 'stubs')


def repoint_forwards():
    """Forwarded headers (stubs/<h> -> '#include "/abs/tree/path"') name the
    tree they were made from; a stubs dir copied from another work dir must
    forward into this run's XNU_SRC, or it mixes two trees' headers."""
    for root, _, files in os.walk(ST):
        for fn in files:
            p = os.path.join(root, fn)
            m = re.fullmatch(r'#include "(/[^"]+)"\n', open(p).read())
            if not m or m.group(1).startswith(X.rstrip('/') + '/'):
                continue
            parts = m.group(1).split('/')
            for i in range(1, len(parts)):
                cand = os.path.join(X, *parts[i:])
                if os.path.exists(cand):
                    open(p, 'w').write(f'#include "{cand}"\n')
                    break


repoint_forwards()
os.makedirs(ST, exist_ok=True)
CC = os.environ.get('XNU_CC', 'zig clang').split()
R = os.environ.get('XNU_CC_INCLUDE') or os.path.join(os.path.dirname(subprocess.run(['python3', '-c', 'import ziglang,os;print(ziglang.__file__)'], capture_output=True, text=True, env={**os.environ, 'PYTHONPATH': os.environ.get('ZIG_PYTHONPATH', '')}).stdout.strip() or '/nonexistent'), 'lib', 'include')
TOOLCHAIN_COMPAT = os.environ.get('XNU_TOOLCHAIN_COMPAT', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'port', 'include', 'apple_clang_compat.h'))

defines = ['-DAPPLE', '-DKERNEL', '-DKERNEL_PRIVATE', '-DXNU_KERNEL_PRIVATE', '-DPRIVATE', '-D__MACHO__=1',
           '-Dvolatile=__volatile', '-DXNU_KERN_EVENT_DATA_IS_VLA', '-DCURRENT_MACHINE_CONFIG_LC=vmapple',
           '-DARM64_BOARD_CONFIG_VMAPPLE', '-Darm64', '-DARM64', '-D__ARM64__', '-DLP64', '-DPAGE_SIZE_FIXED', '-D__API__=v4',
           '-DXNU_TARGET_OS_OSX=1', '-DTARGET_OS_OSX=1', '-DXNU_PLATFORM_MacOSX',  # macOS VM layout (47-bit user VA)
           '-DOS_FIREHOSE_SPI=1']  # libdispatch's os/firehose_buffer_private.h hides everything behind it
defines += [l.strip() for l in open(os.path.join(GEN, 'defines.txt')) if l.strip()]
comp_flags = {
    'osfmk': ['-DMACH_KERNEL_PRIVATE', '-DMACH_KERNEL'],
    'bsd': ['-DDRIVER_PRIVATE', '-D_KERNEL_BUILD', '-DKERNEL_BUILD', '-DMACH_KERNEL', '-DBSD_BUILD', '-DBSD_KERNEL_PRIVATE'],
    'libkern': ['-DLIBKERN_KERNEL_PRIVATE', '-DOSALLOCDEBUG=1'],
    'pexpert': ['-DPEXPERT_KERNEL_PRIVATE'],
    'security': ['-DBSD_KERNEL_PRIVATE'],
    'iokit': ['-DDRIVER_PRIVATE', '-DIOKIT_KERNEL_PRIVATE', '-DDRIVERKIT_PRIVATE=1'],
    'san': [],
}
# Component CFLAGS from */conf/Makefile.template ("CFLAGS+= -include meta_features.h -D..."),
# so the per-component defines stay exactly Apple's.
for comp_ in list(comp_flags):
    tp = os.path.join(X, comp_, 'conf', 'Makefile.template')
    if not os.path.exists(tp):
        continue
    text = open(tp).read().replace('\\\n', ' ')
    flags = []
    for m in re.finditer(r'^CFLAGS\s*\+=\s*(.*)$', text, re.M):
        flags += [t for t in m.group(1).split() if t.startswith('-D') and '$' not in t]
    if flags:
        comp_flags[comp_] = sorted(set(comp_flags[comp_]) | set(flags), key=(comp_flags[comp_] + flags).index)
inc = ['-I' + ST, '-I' + os.path.join(GEN, 'gen'), '-isystem', R]
inc += ['-I' + os.path.join(X, d) for d in ('osfmk', 'bsd', 'libkern', 'iokit', 'pexpert', 'security', 'san', 'EXTERNAL_HEADERS', '.')]
# Stand-ins for Apple-internal headers: ours first, then PureDarwin's EXTERNAL_HEADERS (CoreEntitlements, TrustCache, img4...)
HERE = os.path.dirname(os.path.abspath(__file__))
inc += ['-idirafter', os.path.join(HERE, '..', '..', 'port', 'include', 'apple-internal')]
inc += sum((['-idirafter', d] for d in os.environ.get('XNU_EXTRA_INC', '').split(':') if d), [])
# CFLAGS_GEN (makedefs/MakeInc.def) that change codegen: XNU relies on
# -ftrivial-auto-var-init=zero (e.g. zone_create_ext reads an out-parameter
# that is only written under KASAN; without it LLVM drops the stores)
common = ['-ferror-limit=0', '-w', '-ffreestanding', '-nostdinc', '-std=gnu2x', '-fblocks', '-fno-builtin', '-fno-common',
          '-ftrivial-auto-var-init=zero', '-fmerge-all-constants',
          '-include', 'meta_features.h'] + prefix_map.flags() + a.extra_flags.split()   # no build-machine paths in __FILE__
T = {'arm64': ['--target=arm64-apple-macos14', '-march=armv8.5a'],
     'wasm64': ['--target=wasm64-unknown-unknown', '-D__arm64__=1', '-D__LP64__=1', '-D__AARCH64EL__=1', '-D__APPLE__=1',
                '-D__MACH__=1', '-D__XNU_WASM__=1', '-mbulk-memory'] + (['-include', COMPAT] if COMPAT else [])}


# Per-object flags from */conf/Makefile.template (foo.o_CFLAGS_ADD, foo.o_INCFLAGS)
PER_OBJ = {}
for comp_ in comp_flags:
    tp = os.path.join(X, comp_, 'conf', 'Makefile.template')
    if not os.path.exists(tp):
        continue
    for ln in open(tp):
        m = re.match(r'^(\S+)\.o_(CFLAGS_ADD|INCFLAGS)\s*\+?=\s*(.*)$', ln.strip())
        if not m:
            continue
        val = re.sub(r'\$[({]SRCROOT[)}]', X, m.group(3))
        if '$' in val:
            continue
        PER_OBJ.setdefault((comp_, m.group(1)), []).extend(val.split())
    # FORCE_UNSAFE_TYPES over SEMANTIC_TYPES_SRC = $(notdir $(wildcard ${SRCROOT}/<dir>/*.c))
    for m in re.finditer(r'SEMANTIC_TYPES_SRC\s*=\s*\$\(notdir \$\(wildcard \$\{SRCROOT\}/(\S+?)/\*\.c\)\)', open(tp).read()):
        for v in os.listdir(os.path.join(X, m.group(1))):
            if v.endswith('.c'):
                PER_OBJ.setdefault((comp_, v[:-2]), []).append('-DVM_UNSAFE_TYPES')


def mig_inc(comp):
    """osfmk sees its own generated MIG headers first (KERNEL_SERVER/KERNEL_USER);
    every other component sees the exported (plain) ones."""
    exp = ['-I' + os.path.join(GEN, 'mig', 'export')]
    return (['-I' + os.path.join(GEN, 'mig', 'internal')] if comp == 'osfmk' else []) + exp


def split(f):
    """'osfmk/kern/task.c' (in the tree) or 'osfmk:/abs/generated.c' (a generated
    source compiled as part of a component)."""
    if ':' in f:
        comp, path = f.split(':', 1)
        return comp, path
    return f.split('/')[0], os.path.join(X, f)


# XNU_ATOMICS_FILES: a file of source names compiled with real atomics (port/smp-atomics.txt; several CPUs)
ATOMIC_FILES = set()
if os.environ.get('XNU_ATOMICS_FILES'):
    ATOMIC_FILES = {l.strip().split('/')[-1] for l in open(os.environ['XNU_ATOMICS_FILES']) if l.strip() and not l.startswith('#')}


def cmd(f, t):
    comp, path = split(f)
    per = PER_OBJ.get((comp, os.path.basename(f)[:-2]), [])
    if t == 'wasm64' and f.split('/')[-1] in ATOMIC_FILES:
        per = per + ['-matomics']
    msrc = os.path.join(GEN, 'mig', 'src') + os.sep
    if path.startswith(msrc):  # MIG sources include their headers as "x.h"
        per = per + ['-iquote', os.path.join(GEN, 'mig', 'internal', os.path.dirname(path[len(msrc):]))]
    mode = ['-c', '-o', objpath(f), '-MMD', '-MF', objpath(f) + '.d'] if (a.obj and t == 'wasm64') else ['-fsyntax-only']
    lang = common
    if path.endswith('.cpp'):  # CXXFLAGS_GEN; -fapple-kext's ABI is Apple-only, so on wasm the plain equivalents
        lang = [x if x != '-std=gnu2x' else '-std=gnu++2b' for x in common] + ['-fsized-deallocation', '-fno-exceptions', '-fno-rtti',
                                                                            '-fno-c++-static-destructors']
        lang += ['-fapple-kext'] if t == 'arm64' else ['-fno-use-cxa-atexit']
    if comp in ('kext', 'pthread', 'hid'):  # a kext (HFS; libpthread kern/) built into the kernel: KPI view of the headers, as Kernel.framework's PrivateHeaders give
        # (those are unifdef'd without XNU_KERNEL_PRIVATE, so libpthread's -DXNU_KERNEL_PRIVATE there exposes nothing of the tree's)
        # no meta_features.h (XNU's config options are not a kext's), C17 (K&R definitions in HFS)
        kd = [x for x in defines if x != '-DXNU_KERNEL_PRIVATE' and not x.startswith('-DCONFIG_') and not (comp == 'hid' and x == '-DIOKITSTATS')] + os.environ.get({'kext': 'XNU_KEXT_FLAGS', 'pthread': 'XNU_PTHREAD_FLAGS', 'hid': 'XNU_HID_FLAGS'}[comp], '').split()
        kl = [x if x != '-std=gnu2x' else '-std=gnu17' for x in lang]   # (C++ sources keep gnu++2b)
        i = kl.index('meta_features.h'); del kl[i - 1:i + 1]
        kd = ['-include', os.path.join(HERE, '..', '..', 'port', 'include', 'kext_aliases.gen.h')] + kd  # the kext linker's KPI aliases
        return CC + mode + ['-include', TOOLCHAIN_COMPAT] + kl + T[t] + kd + per + ['-I' + os.path.join(GEN, 'options', 'bsd')] + mig_inc(comp) + inc + [path]
    if '/libdispatch/src/firehose/' in path:   # the kernel's firehose buffer (libdispatch builds it as libfirehose_kernel)
        per = per + os.environ.get('XNU_FIREHOSE_FLAGS', '').split()
    return CC + mode + ['-include', TOOLCHAIN_COMPAT] + lang + T[t] + defines + comp_flags.get(comp, []) + per + ['-I' + os.path.join(GEN, 'options', comp)] + mig_inc(comp) + inc + ['-I' + os.path.join(X, comp)] + ([f'-I{X}/osfmk/libsa'] if comp == 'osfmk' else []) + [path]


if a.obj:
    os.makedirs(os.path.join(OUT, 'obj'), exist_ok=True)

if a.print_cmd:
    import shlex
    for f_ in a.files:
        print(shlex.join(cmd(f_, 'wasm64')))
    sys.exit(0)


def objpath(f):
    return os.path.join(OUT, 'obj', f.replace(':', '__').replace('/', '__') + '.o')


def fingerprint(f):
    return hashlib.sha256('\0'.join(cmd(f, 'wasm64')).encode()).hexdigest()


def up_to_date(f):
    """--incremental: the object is newer than the source and every header in
    its .d file, and its command line (flags, include path, compiler) is the
    one it was made with (OBJ.cmd; an object without one is rebuilt)."""
    o = objpath(f)
    try:
        if open(o + '.cmd').read() != fingerprint(f):
            return False
        t = os.path.getmtime(o)
        deps = open(o + '.d').read().replace('\\\n', ' ').split(':', 1)[1].split()
        return all(os.path.getmtime(d) <= t for d in deps)
    except (OSError, IndexError):
        return False


TREE = {}
for r_, _, fs_ in os.walk(X):
    for f_ in fs_:
        if f_.endswith('.h'):
            TREE.setdefault(f_, []).append(os.path.join(r_, f_))


def ensure(f):
    """Stub missing (Apple-internal) headers until the arm64 side gets past
    preprocessing; returns the final arm64 run."""
    for _ in range(100):
        p = subprocess.run(cmd(f, 'arm64'), capture_output=True, text=True)
        m = re.search(r"fatal error: '([^']+)' file not found", p.stderr)
        if not m:
            return p
        h = m.group(1)
        dst = os.path.join(ST, h)
        if os.path.exists(dst):
            continue  # another worker just made it
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        # Exported under another path (XNU's EXPORT_HDRS remaps, e.g. san/memory/kasan.h -> <san/kasan.h>)?
        base = os.path.basename(h)
        # kernel headers only (libsyscall/libkdd/tools are user space: libsyscall's mach/string.h
        # once won <string.h> over osfmk/libsa's on macOS, whose directory walk order differs)
        # machine-dependent copies (arm/, machine/) last: <string.h> is osfmk/libsa's, <_types.h> bsd/sys's
        allc = sorted((c for c in TREE.get(base, []) if not re.search(r'/(tests|i386|x86_64|libsyscall|libkdd|tools|SETUP)/', c[len(X):])),
                      key=lambda c: (bool(re.search(r'/(arm|arm64|machine)/', c[len(X):])), c))
        cands = [c for c in allc if c.endswith(h.split('/', 1)[-1]) or os.path.dirname(h).split('/')[0] in c]
        if not cands and len(allc) == 1:
            cands = allc  # exported under another directory (e.g. libkern/firehose -> <os/...>)
        if cands:
            open(dst, 'w').write(f'#include "{cands[0]}"\n')
            log = 'forwarded.txt'
        else:
            open(dst, 'w').write('/* stub: not in the open-source tree */\n')
            log = 'stubbed.txt'
        with open(os.path.join(OUT, log), 'a') as s:
            s.write(f'{h}\t{f}\t{cands[0] if cands else ""}\n')
    return p


def errs(p):
    if p.returncode and 'error:' in p.stderr and not re.search(r'^\S+?:\d+:\d+: (?:fatal )?error', p.stderr, re.M):
        return [('<driver>', 0, p.stderr.strip().splitlines()[0][:200])]
    return sorted({(m.group(1).replace(X + '/', ''), int(m.group(2)), m.group(3))
                   for m in re.finditer(r'^(\S+?):(\d+):\d+: (?:fatal )?error: (.*)$', p.stderr, re.M)})


def both(f):
    if a.incremental and a.obj and up_to_date(f):
        return f, [], [], 0
    ar = [] if a.only_wasm else errs(ensure(f))
    if os.environ.get('TRI_DEBUG') == 'cmd':
        print(json.dumps(cmd(f, 'wasm64')), file=sys.stderr)
    if a.obj and os.path.exists(objpath(f) + '.cmd'):
        os.remove(objpath(f) + '.cmd')
    wp = subprocess.run(cmd(f, 'wasm64'), capture_output=True, text=True)
    if a.obj and wp.returncode == 0:
        open(objpath(f) + '.cmd', 'w').write(fingerprint(f))
    if os.environ.get('TRI_DEBUG'):
        print(f, 'wasm rc', wp.returncode, wp.stderr[:600], file=sys.stderr)
    return f, ar, errs(wp), wp.returncode


res = list(ThreadPoolExecutor(a.jobs).map(both, a.files))
json.dump([[f, ar, wr, rc] for f, ar, wr, rc in res], open(os.path.join(OUT, 'results.json'), 'w'))
clean_arm = sum(1 for _, ar, _, _ in res if not ar)
wasm_only = {}
for f, ar, wr, _ in res:
    for e in set(map(tuple, wr)) - set(map(tuple, ar)):
        wasm_only.setdefault(tuple(e), f)
print(f'{len(res)} files; arm64 clean: {clean_arm}; wasm64 rc==0: {sum(1 for r in res if r[3] == 0)}; '
      f'unique wasm-only error sites: {len(wasm_only)}')
