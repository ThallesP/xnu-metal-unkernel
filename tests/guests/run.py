#!/usr/bin/env python3
"""Boot regression: run each test guest as init under xnu-wasm and check it.

    python3 tests/guests/run.py [BUILD_DIR] [guest ...]

BUILD_DIR holds xnu.wasm and kwemu.wasm (tools/xnu-node/boot-iter.sh output,
default /tmp/bi). Each guest is a static arm64e Mach-O from
tests/darwin/mac-built, booted from the RAM disk as /sbin/launchd. A guest
passes when every line of its expected transcript appears, in order, in the
console output and init exits with status 0 ("initproc failed to start ...
exit status 0" is the kernel's reaction to init exiting, which is expected).

Expected transcripts are the dynamic twins' output on the real Mac
(*_dyn.out); numbers are normalized (0x... and decimal port names differ
between machines: compare the format, not the values).
"""
import concurrent.futures as cf, os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MB = os.path.join(ROOT, 'tests', 'darwin', 'mac-built')
RUN = os.path.join(ROOT, 'tools', 'xnu-node', 'run.mjs')

# guest -> expected transcript (list of lines) or file name in MB
GUESTS = {
    'hello_static': ['hi'],
    'trap_static': 'trap_dyn.out',
    'mem_static': 'mem_dyn.out',
    # file_static needs a real file system (/test/hello.c): HFS, Next steps
}
EXIT_OK = re.compile(r'initproc failed to start .*exit status 0 \)')


def norm(line):
    return re.sub(r'0x[0-9a-fA-F]+', '0xN', line).rstrip()


def expected(guest):
    e = GUESTS[guest]
    if isinstance(e, str):
        e = open(os.path.join(MB, e)).read().splitlines()
    return [norm(l) for l in e if l.strip()]


def run(build, guest, timeout):
    env = dict(os.environ, XNU_TIMEOUT=str(timeout))
    t = time.time()
    p = subprocess.run(['node', '--experimental-wasm-memory64', RUN,
                        os.path.join(build, 'xnu.wasm'), '--boot',
                        '--ramdisk', os.path.join(MB, guest)],
                       capture_output=True, text=True, env=env, timeout=timeout + 120)
    out = p.stdout + p.stderr
    got = [norm(l) for l in out.splitlines()]
    want = expected(guest)
    i = 0
    for l in got:
        if i < len(want) and l == want[i]:
            i += 1
    problems = []
    if i < len(want):
        problems.append(f'missing expected line {i + 1}: {want[i]!r}')
    if not EXIT_OK.search(out):
        m = re.search(r'panic\(.*', out)
        problems.append('init did not exit 0' + (f': {m.group(0)[:200]}' if m else ''))
    return guest, problems, time.time() - t, out


def main():
    args = sys.argv[1:]
    build = args.pop(0) if args and os.path.isdir(args[0]) else '/tmp/bi'
    guests = args or list(GUESTS)
    timeout = int(os.environ.get('XNU_TIMEOUT', '90'))
    jobs = int(os.environ.get('JOBS', '2'))
    logdir = os.path.join(build, 'guest-logs')
    os.makedirs(logdir, exist_ok=True)
    fails = 0
    with cf.ThreadPoolExecutor(jobs) as pool:
        for guest, problems, dt, out in pool.map(lambda g: run(build, g, timeout), guests):
            open(os.path.join(logdir, guest + '.log'), 'w').write(out)
            status = 'PASS' if not problems else 'FAIL'
            fails += bool(problems)
            print(f'{status} {guest} ({dt:.0f}s)' + ''.join(f'\n    {p}' for p in problems))
    print(f'{len(guests) - fails}/{len(guests)} passed; logs in {logdir}')
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
