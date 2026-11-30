#!/usr/bin/env python3
"""Offline dependency check for a staged macOS tree (what make-disk.sh builds).

  check-disk-deps.py ROOT [--cache FILE] [--host-fill] [--weak]

ROOT is the staged tree (the mounted image). Roots of the walk: every program
named by a launchd plist (System/Library and Library/Apple LaunchDaemons and
LaunchAgents) and every executable in a bundle's Contents/MacOS (apps, XPC
services, plug-ins). From each, the walk follows LC_LOAD_DYLIB, LC_REEXPORT_DYLIB,
LC_LOAD_UPWARD_DYLIB (and with --weak LC_LOAD_WEAK_DYLIB) through @rpath,
@loader_path, @executable_path and absolute paths, into every dylib that is on
the image. A dependency is satisfied when it is a file on the image (also under
System/Cryptexes/OS, where dyld looks for the OS cryptex's files) or an image
in the dyld shared cache (--cache: parsed from the cache file's own image list;
default: the cache under ROOT/System/Library/dyld).

Prints each missing hard dependency with who needs it; exit status 1 if any.
With --host-fill it prints instead, one per line, the paths on THIS Mac that
provide them (the file and each symlink on the way, in order): make-disk copies
those and runs the check again until nothing new turns up (the closure).
"""
import os, struct, sys, plistlib, argparse

LOAD = {0xC: 'dylib', 0x80000018: 'weak', 0x8000001F: 'dylib', 0x23 | 0x80000000: 'dylib'}
LC_RPATH = 0x8000001C
CACHE_DEFAULT = 'System/Library/dyld/dyld_shared_cache_arm64e'


def cache_images(path):
    with open(path, 'rb') as f:
        h = f.read(0x200)
        off, cnt = struct.unpack_from('<II', h, 0x1C0)
        if cnt == 0:
            off, cnt = struct.unpack_from('<II', h, 0x18)
        f.seek(off)
        tab = f.read(cnt * 32)
        names = set()
        for i in range(cnt):
            f.seek(struct.unpack_from('<I', tab, i * 32 + 24)[0])
            names.add(f.read(512).split(b'\0')[0].decode())
    return names


def macho(path):
    """(filetype, [(kind, name)], [rpath]) of the arm64e (else arm64) slice, or None."""
    try:
        with open(path, 'rb') as f:
            head = f.read(8)
            if len(head) < 8:
                return None
            base = 0
            if head[:4] == b'\xca\xfe\xba\xbe':
                n = struct.unpack('>I', head[4:])[0]
                if n > 8:
                    return None
                best = None
                for _ in range(n):
                    ct, cs, off, _sz, _al = struct.unpack('>iiIII', f.read(20))
                    if ct == 0x0100000C and (best is None or cs & 0xFFFFFF == 2):
                        best = off
                if best is None:
                    return None
                base = best
            f.seek(base)
            hdr = f.read(32)
            if len(hdr) < 32 or hdr[:4] != b'\xcf\xfa\xed\xfe':
                return None
            _, cput, _, ftype, ncmds, sizeofcmds, _, _ = struct.unpack('<8I', hdr)
            if cput != 0x0100000C:
                return None
            cmds = f.read(sizeofcmds)
    except OSError:
        return None
    deps, rpaths, p = [], [], 0
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', cmds, p)
        if cmd in LOAD or cmd == LC_RPATH:
            o = struct.unpack_from('<I', cmds, p + 8)[0]
            s = cmds[p + o:p + size].split(b'\0')[0].decode(errors='replace')
            if cmd == LC_RPATH:
                rpaths.append(s)
            else:
                deps.append((LOAD[cmd], s))
        p += size
    return ftype, deps, rpaths


class Tree:
    def __init__(self, root, listing=None):
        # listing: the paths (files and symlinks) a copy would put on the image,
        # read from ROOT (this Mac, "/") instead of a staged tree; None: ROOT is the tree
        self.root = os.path.realpath(root)
        self.listing = listing

    def has(self, rel):   # rel: tree path without the leading slash
        return self.listing is None or ('/' + rel) in self.listing

    def find(self, path):
        """The file `path` names inside the tree (absolute symlinks are the tree's
        own), also under the OS cryptex; None if absent."""
        for pre in ('', '/System/Cryptexes/OS'):
            parts, out, n = [x for x in (pre + path).split('/') if x], [], 0
            while parts:
                p = parts.pop(0)
                if p == '.':
                    continue
                if p == '..':
                    if out:
                        out.pop()
                    continue
                cur = os.path.join(self.root, *out, p)
                if os.path.islink(cur) and self.has(os.path.join(*out, p)):
                    n += 1
                    if n > 40:
                        break
                    t = os.readlink(cur)
                    if t.startswith('/'):
                        out = []
                    parts = [x for x in t.split('/') if x] + parts
                    continue
                out.append(p)
            else:
                full = os.path.join(self.root, *out)
                if os.path.isfile(full) and not os.path.islink(full) and self.has(os.path.relpath(full, self.root)):
                    return full
        return None


def plist_program(path):
    try:
        with open(path, 'rb') as f:
            pl = plistlib.load(f)
    except Exception:
        return
    p = pl.get('Program') or (pl.get('ProgramArguments') or [None])[0]
    if isinstance(p, str) and p.startswith('/'):
        yield p


def roots(t):
    if t.listing is not None:
        by = {}
        for p in t.listing:
            by.setdefault(os.path.dirname(p), []).append(p)
        for d in ('System/Library/LaunchDaemons', 'System/Library/LaunchAgents',
                  'Library/Apple/System/Library/LaunchDaemons', 'Library/Apple/System/Library/LaunchAgents'):
            for p in sorted(by.get('/' + d, [])):
                yield from plist_program(p)
        for p in sorted(t.listing):
            if '/Contents/MacOS/' in p and p.count('/Contents/MacOS/') == 1 and p.endswith(p.rsplit('/', 1)[1]) \
                    and p.rsplit('/', 2)[1] == 'MacOS':
                yield p
        return
    for d in ('System/Library/LaunchDaemons', 'System/Library/LaunchAgents',
              'Library/Apple/System/Library/LaunchDaemons', 'Library/Apple/System/Library/LaunchAgents'):
        dd = os.path.join(t.root, d)
        if not os.path.isdir(dd):
            continue
        for n in sorted(os.listdir(dd)):
            yield from plist_program(os.path.join(dd, n))
    for top in ('System', 'Library/Apple', 'Applications', 'usr/libexec'):
        for dp, dns, fns in os.walk(os.path.join(t.root, top)):
            if os.path.basename(dp) == 'MacOS' and os.path.basename(os.path.dirname(dp)) == 'Contents':
                for fn in fns:
                    yield '/' + os.path.relpath(os.path.join(dp, fn), t.root)
            dns[:] = [x for x in dns if not os.path.islink(os.path.join(dp, x))]


def host_paths(path):
    """This Mac's paths that provide `path`: each symlink on the way, then the file."""
    out, parts, cur, n = [], [x for x in path.split('/') if x], '', 0
    while parts:
        p = parts.pop(0)
        if p == '..':
            cur = os.path.dirname(cur)
            continue
        nxt = cur + '/' + p
        if os.path.islink(nxt):
            out.append(nxt)
            t = os.readlink(nxt)
            if t.startswith('/'):
                cur = ''
            parts = [x for x in t.split('/') if x] + parts
            n += 1
            if n > 40:
                return []
            continue
        cur = nxt
    if os.path.isfile(cur):
        out.append(cur)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('root')
    ap.add_argument('--cache')
    ap.add_argument('--host-fill', action='store_true')
    ap.add_argument('--weak', action='store_true')
    ap.add_argument('--list', help='file of the paths a copy would stage, read from ROOT (use / for this Mac)')
    a = ap.parse_args()
    listing = set(l.rstrip('\n') for l in open(a.list)) if a.list else None
    t = Tree(a.root, listing)
    cache = cache_images(a.cache or ('/System/Volumes/Preboot/Cryptexes/OS/' + CACHE_DEFAULT if listing is not None else os.path.join(t.root, CACHE_DEFAULT)))

    def in_cache(p):
        # also through the symlinks this Mac has (Framework/Name -> Versions/Current/Name)
        return p in cache or p.replace('/Versions/Current/', '/Versions/A/') in cache or os.path.realpath(p) in cache

    missing, seen = {}, set()
    work = []
    for p in roots(t):
        r = t.find(p)
        if r:
            work.append((r, p, os.path.dirname(p), []))
    while work:
        real, name, exec_dir, inherited = work.pop()
        if (real, exec_dir) in seen:
            continue
        seen.add((real, exec_dir))
        m = macho(real)
        if not m:
            continue
        ftype, deps, rpaths = m
        if ftype == 2:
            exec_dir = os.path.dirname(name)
        sub = lambda s: s.replace('@loader_path', os.path.dirname(name)).replace('@executable_path', exec_dir)
        rp = [sub(r) for r in rpaths] + inherited
        for kind, d in deps:
            if kind == 'weak' and not a.weak:
                continue
            if d.startswith('@rpath/'):
                cands = [os.path.normpath(os.path.join(r, d[7:])) for r in rp]
                # a plug-in bundle is loaded by an app whose rpaths we do not see:
                # try the Frameworks folders of the bundles around it
                parts = name.split('/')
                for i in range(len(parts) - 1, 0, -1):
                    if parts[i] == 'Contents':
                        cands.append(os.path.normpath('/'.join(parts[:i] + ['Contents/Frameworks', d[7:]])))
            elif d.startswith('@'):
                cands = [os.path.normpath(sub(d))]
            else:
                cands = [d]
            hit = None
            for c in cands:
                if in_cache(c):
                    hit = 'cache'
                    break
                f = t.find(c)
                if f:
                    hit = (f, c)
                    break
            if hit is None:
                key = (cands[0] if cands else d) + ('  (weak)' if kind == 'weak' else '')
                missing.setdefault(key, set()).add(name)
            elif hit != 'cache':
                work.append((hit[0], hit[1], exec_dir, rp))
    if a.host_fill:
        out = []
        for dep in sorted(missing):
            for p in host_paths(dep.split('  ')[0]):
                if p not in out:
                    out.append(p)
        print('\n'.join(out))
        return 0
    for dep in sorted(missing):
        who = sorted(missing[dep])
        print('MISSING %s\n    needed by %s%s' % (dep, ', '.join(who[:3]), ' (+%d more)' % (len(who) - 3) if len(who) > 3 else ''))
    print('checked %d images; %d shared-cache images; %d missing hard dependencies' % (len(seen), len(cache), len(missing)))
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main())
