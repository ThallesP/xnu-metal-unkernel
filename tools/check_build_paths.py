#!/usr/bin/env python3
"""Does anything built here name the machine or person that built it?

    tools/check_build_paths.py [--show] FILE|DIR...

Looks through every file's raw bytes (data segments, name and producers
sections, object files), in any letter case, for the home directory, the
account name and the host's names. One line per file with hits; exit status
0: none, 1: hits, 2: could not check (no files, a missing or unreadable one,
no home directory): an empty check must not pass.
--show prints the surrounding text too (it holds the paths: local use only).

Account and host names that are ordinary words ("root", "runner", "mac") or
under 4 characters cannot be searched for; that is said on stderr. The home
directory always is.
"""
import os, pwd, re, socket, subprocess, sys

COMMON = set('root admin user runner build builder ubuntu debian test guest nobody mac macbook imac '
             'localhost host kernel apple darwin node docker vagrant github'.split())


def needles():
    home = (os.environ.get('HOME') or pwd.getpwuid(os.getuid()).pw_dir).rstrip('/')
    if not home:
        fail('no home directory to look for')
    out = {home + '/': 'home'}
    hosts = {socket.gethostname()}
    if sys.platform == 'darwin':
        for k in ('LocalHostName', 'ComputerName', 'HostName'):
            hosts.add(subprocess.run(['scutil', '--get', k], capture_output=True, text=True).stdout.strip())
    hosts |= {h.split('.')[0] for h in hosts}
    for kind, names in (('account', {pwd.getpwuid(os.getuid()).pw_name}), ('host', hosts)):
        for n in sorted(x for x in names if x):
            if n.lower() in COMMON or len(n) < 4:
                print(f'check_build_paths: the {kind} name is an ordinary word or too short: not checked', file=sys.stderr)
            else:
                out.setdefault(n, kind)
    return {n.lower().encode(): k for n, k in out.items()}


def fail(msg):
    print(f'check_build_paths: {msg}', file=sys.stderr)
    sys.exit(2)


def main():
    args = sys.argv[1:]
    show = '--show' in args
    args = [a for a in args if a != '--show']
    if not args:
        fail('usage: check_build_paths.py [--show] FILE|DIR...')
    files = []
    for a in args:
        if os.path.isdir(a):
            for d, _, fs in os.walk(a, followlinks=True, onerror=lambda e: fail(str(e))):
                files += [os.path.join(d, f) for f in fs]
        elif os.path.isfile(a):
            files.append(a)
        else:
            fail(f'no file or directory: {a}')
    if not files:
        fail('no files to check')
    look, bad = needles(), 0
    for f in files:
        try:
            b = open(f, 'rb').read()
        except OSError as e:
            fail(str(e))
        low = b.lower()
        hits = {}
        for n, kind in look.items():
            c = low.count(n)
            if c:
                hits[kind] = hits.get(kind, 0) + c
        if hits:
            bad += 1
            print(f'{f}: ' + ' '.join(f'{k}={c}' for k, c in sorted(hits.items())))
            if show:
                for n in look:
                    for m in list(re.finditer(re.escape(n), low))[:5]:
                        print('    ' + re.sub(rb'[^\x20-\x7e]', b'.', b[max(0, m.start() - 40):m.end() + 80]).decode())
    print(f'check_build_paths: {len(files)} files, {bad} with hits ({len(look)} names looked for)')
    sys.exit(1 if bad else 0)


main()
