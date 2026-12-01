#!/usr/bin/env python3
"""Name what `sysctl -n kern.wasm_prof` (port/osfmk-wasm/wasm_prof.c, boot-arg wasm_prof=1) printed, on a Mac with the guest's macOS build.
    prof-report.py LOG [NAME ...]      LOG: a file holding the records (a boot log will do); NAME: programs to detail (default: the ten that ran most)
Prints, per program: user instructions and time, the calls it makes most (BSD syscalls and Mach traps by name), and the functions its
samples are in, with the callers. Shared-cache addresses are named with lldb (its Python: `lldb -P`); others are printed as they are."""
import collections, os, re, subprocess, sys

log = open(sys.argv[1], errors='replace').read().replace('\r', '')
progs, calls, samples, paths = {}, collections.defaultdict(list), collections.defaultdict(list), collections.defaultdict(list)
for l in log.split('\n'):
    f = l.split()
    if len(f) == 6 and f[0] == 'P' and f[2].isdigit():
        progs[f[1]] = [int(x) for x in f[2:]]
    elif len(f) == 4 and f[0] in 'BMO' and f[2].isdigit() and f[3].isdigit():
        calls[f[1]].append((int(f[3]), f[0], int(f[2])))
    elif len(f) == 5 and f[0] == 'S' and f[2].startswith('0x'):
        samples[f[1]].append((int(f[4]), int(f[2], 16), int(f[3], 16)))
    elif len(f) >= 5 and f[0] == 'F' and f[2].isdigit() and f[3].isdigit():
        paths[f[1]].append((int(f[3]), int(f[2]), l.split(None, 4)[4]))
if not progs:
    sys.exit('no records')
SDK = subprocess.run(['xcrun', '--show-sdk-path'], capture_output=True, text=True).stdout.strip()
bsd = {int(m[1]): m[0] for m in re.findall(r'#define\s+SYS_(\w+)\s+(\d+)', open(os.path.join(SDK, 'usr/include/sys/syscall.h')).read())}
MACH = {10: 'vm_allocate', 11: 'vm_purgable', 12: 'vm_deallocate', 14: 'vm_protect', 15: 'vm_map', 16: 'port_allocate', 18: 'port_deallocate', 19: 'port_mod_refs', 20: 'port_move_member', 21: 'port_insert_right',
        24: 'port_construct', 25: 'port_destruct', 26: 'mach_reply_port', 27: 'thread_self', 28: 'task_self', 29: 'host_self', 31: 'mach_msg', 32: 'mach_msg_overwrite', 33: 'semaphore_signal', 36: 'semaphore_wait',
        38: 'semaphore_timedwait', 40: 'port_get_attributes', 41: 'port_guard', 43: 'mach_generate_activity_id', 45: 'task_for_pid', 47: 'mach_msg2', 58: 'pfz_exit', 59: 'swtch_pri', 60: 'swtch', 61: 'thread_switch', 62: 'clock_sleep',
        70: 'host_create_mach_voucher', 76: 'port_type', 77: 'port_request_notification', 89: 'mach_timebase_info', 90: 'mach_wait_until', 91: 'mk_timer_create', 92: 'mk_timer_destroy', 93: 'mk_timer_arm', 94: 'mk_timer_cancel', 95: 'mk_timer_arm_leeway', 100: 'iokit_user_client'}
names = sys.argv[2:] or [n for n, _ in sorted(progs.items(), key=lambda x: -x[1][1])[:10]]
want = {a for n in names for _, pc, c in samples[n] for a in (pc, c) if 0x180000000 <= a < 0x300000000}
sym = {}
if want:
    py = subprocess.run(['lldb', '-P'], capture_output=True, text=True).stdout.strip()
    code = ("import lldb,sys\nd=lldb.SBDebugger.Create();t=d.CreateTarget('/System/Library/CoreServices/Finder.app/Contents/MacOS/Finder')\n"
            "for l in sys.stdin:\n a=int(l,16);s=t.ResolveFileAddress(a);y=s.GetSymbol();m=s.GetModule().GetFileSpec().GetFilename()\n"
            " print('%x\\t%s\\t%s\\t%d'%(a,m,y.GetName() if y else '?',(a-y.GetStartAddress().GetFileAddress()) if y else 0))\n")
    r = subprocess.run(['/usr/bin/python3', '-c', code], input='\n'.join('%x' % a for a in want), capture_output=True, text=True, env={**os.environ, 'PYTHONPATH': py})
    for l in r.stdout.split('\n'):
        f = l.split('\t')
        if len(f) == 4:
            sym[int(f[0], 16)] = f'{f[2]} ({f[1]})'
name = lambda a: sym.get(a, '%#x' % a)
total = sum(p[1] for p in progs.values()) or 1
print(f'{len(progs)} programs, {total / 1e9:.1f} G user instructions, {sum(len(s) for s in samples.values())} distinct samples; {(re.findall(r"^L lost .*", log, re.M) or ["?"])[-1]}')
for n, p in sorted(progs.items(), key=lambda x: -x[1][1])[:25]:
    print(f'  {n:34s} {100 * p[1] / total:5.1f} %  {p[1] / 1e9:8.2f} G instr  {p[2] / 1e6:8.1f} s user  {p[0]:>9d} returns to user  {p[3]:>8d} faults')
for n in names:
    if n not in progs:
        continue
    s = samples[n]
    tot = sum(x[0] for x in s) or 1
    print(f'\n== {n}: {progs[n][1] / 1e9:.2f} G instructions, {progs[n][2] / 1e6:.1f} s user, {tot} samples')
    top = sorted(calls[n], reverse=True)[:12]
    print('   calls: ' + ', '.join(f'{bsd.get(k, k) if t == "B" else MACH.get(k, f"trap{k}") if t == "M" else "machdep"} {c}' for c, t, k in top))
    for c, k, q in sorted(paths[n], reverse=True)[:12]:
        print(f'   {c:7d} {bsd.get(k, k)} {q}')
    f, e = collections.Counter(), collections.Counter()
    for c, pc, cl in s:
        f[name(pc)] += c
        e[(name(pc), name(cl))] += c
    for k, c in f.most_common(12):
        print(f'   {100 * c / tot:5.1f} %  {k}')
        for (a, b), d in [x for x in e.most_common() if x[0][0] == k][:2]:
            print(f'            {100 * d / tot:5.1f} %  from {b}')
