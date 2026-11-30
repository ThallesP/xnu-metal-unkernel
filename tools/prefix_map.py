#!/usr/bin/env python3
"""Compiler flags that keep this machine's paths out of what we build.

__FILE__ (XNU's assert and panic strings), debug info and coverage data name
source files by the path the compiler was given; -ffile-prefix-map rewrites
the directories below to neutral names ("xnu/osfmk/vm/vm_map.c", "port/osfmk-wasm/x.c"), the
same wherever the repository is checked out. Every
compile of kernel code uses these flags: tri3.py imports flags(), the shell
routes (boot-iter.sh's port/raw, stub_link.sh's stubs) run this file, which
prints them. tools/check_build_paths.py checks the result.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))


def flags(env=os.environ):
    root = os.path.dirname(HERE)
    w = env.get('W') or os.path.join(root, 'work')
    dirs = [   # (directory, name); ones that are not set are left out
        (env.get('HOME') or os.path.expanduser('~'), 'build'),   # the net: whatever is not listed
        (root, ''),                     # port/..., tools/..., work/...
        (w, 'work'),
        (env.get('XNU_SRC') or os.path.join(w, 'xnu'), 'xnu'),
        (env.get('XNU_GEN') or os.path.join(w, 'xnugen'), 'xnugen'),
        (env.get('HFS_SRC') or os.path.join(w, 'hfs'), 'hfs'),
        (env.get('PTHREAD_SRC') or os.path.join(w, 'libpthread'), 'libpthread'),
        (env.get('HID_SRC') or os.path.join(w, 'IOHIDFamily'), 'IOHIDFamily'),
        (os.path.join(w, 'hidgen'), 'hidgen'),
        (os.path.join(w, 'libdispatch'), 'libdispatch'),
        (os.path.join(w, 'unkernel'), 'kwemu'),
        # headers reached through tri3.py's own directory
        (os.path.join(root, 'tools', 'xnu-triage', '..', '..', 'port'), 'port'),
    ]
    maps = {}
    for d, name in dirs:
        for p in (d.rstrip('/'), os.path.abspath(d), os.path.realpath(d)):   # as given, and through symlinks
            if len(p) > 1:
                maps[p + '/'] = name + '/' if name else ''
    # A nested directory must win over its parent. LLVM 18 tries longer
    # prefixes first, later versions the last option first: shortest to longest
    # is right for both.
    return [f'-ffile-prefix-map={p}={n}' for p, n in sorted(maps.items(), key=lambda m: (len(m[0]), m[0]))]


if __name__ == '__main__':
    print(' '.join(flags()))
