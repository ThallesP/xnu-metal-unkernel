#!/usr/bin/env python3
"""Python stand-in for XNU's SETUP/config/doconf + config (which need csh,
flex and unifdef): computes a kernel configuration and writes, per component,
what config would.

Usage: gen_config.py XNU_SRC OUT_DIR [SYS] [SOC]
  SYS: RELEASE | DEVELOPMENT (default) | DEBUG     SOC: vmapple (default)
Writes:
  OUT/options/<comp>/<name>.h   config's headers for that component: OPTIONS/<name>
                           entries and the first dependency of each optional file
                           (#define NAME 0|1, or N<DEV> count for pseudo-devices),
                           plus that component's meta_features.h
  OUT/defines.txt          -D flags for the selected options (config's IDENT)
  OUT/files-<comp>.txt     source files config would compile for <comp>
                           (standard + optional deps satisfied), with a trailing
                           " xnu-library" when marked so
  OUT/config.txt           the expanded configuration (selected lines)
"""
import os, re, sys

X, OUT = sys.argv[1], sys.argv[2]
SYS = sys.argv[3] if len(sys.argv) > 3 else 'DEVELOPMENT'
SOC = sys.argv[4] if len(sys.argv) > 4 else 'vmapple'
CPU, PLATFORM = 'arm64', 'MacOSX'
defined = {f'PLATFORM_{PLATFORM}', f'CPU_{CPU}', f'SOC_CONFIG_{SOC}', f'SYS_{SYS}'}
if SOC.startswith('vm'):
    defined.add('SOC_IS_VIRTUALIZED')


def cond(expr):
    """Evaluate an #if expression: defined symbols are true, all others false."""
    e = re.sub(r'defined\s*\(\s*(\w+)\s*\)', lambda m: '1' if m.group(1) in defined else '0', expr)
    e = re.sub(r'defined\s+(\w+)', lambda m: '1' if m.group(1) in defined else '0', e)
    e = re.sub(r'/\*.*?\*/', '', e)
    e = re.sub(r'\b([A-Za-z_]\w*)\b', lambda m: '1' if m.group(1) in defined else '0', e)
    e = e.replace('&&', ' and ').replace('||', ' or ').replace('!', ' not ')
    return bool(eval(e))


def unifdef(lines):
    out, stack = [], []  # stack of (taking, any_taken)
    for ln in lines:
        s = ln.strip()
        m = re.match(r'#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)', s)
        if m:
            k, rest = m.group(1), m.group(2).strip()
            parent = all(t for t, _ in stack)
            if k in ('if', 'ifdef', 'ifndef'):
                v = cond(rest) if k == 'if' else ((rest.split()[0] in defined) == (k == 'ifdef'))
                stack.append((parent and v, v))
            elif k == 'elif':
                t, any_ = stack.pop()
                v = (not any_) and cond(rest)
                stack.append((all(t for t, _ in stack) and v, any_ or v))
            elif k == 'else':
                t, any_ = stack.pop()
                stack.append((all(t for t, _ in stack) and not any_, True))
            else:
                stack.pop()
            continue
        if all(t for t, _ in stack):
            out.append(ln)
    return out


cfgdir = os.path.join(X, 'config')
master = os.path.join(cfgdir, 'MASTER')
for cand in (f'MASTER.{CPU}.{SOC}.{PLATFORM}', f'MASTER.{CPU}.{SOC}', f'MASTER.{CPU}.{PLATFORM}', f'MASTER.{CPU}'):
    if os.path.exists(os.path.join(cfgdir, cand)):
        master_cpu = os.path.join(cfgdir, cand)
        break
text = unifdef(open(master).read().splitlines() + open(master_cpu).read().splitlines())

macros = {}
for ln in text:
    m = re.match(r'^#\s*(\S+)\s*=\s*\[(.*)\]', ln.replace('\t', ' '))
    if m:
        macros.setdefault(m.group(1), []).extend(m.group(2).split())
attrs, todo = set(), [SYS]
while todo:
    a = todo.pop()
    if a in macros:
        todo.extend(macros[a])
    else:
        attrs.add(a)

selected = []
for ln in text:
    if not ln.strip() or ln.lstrip().startswith('#'):
        continue
    m = re.match(r'^([^#]*).*#[ \t]*<(.*)>[ \t]*$', ln)
    if m:
        body, tags = m.group(1), m.group(2)
        neg = tags.startswith('!')
        names = tags.lstrip('!').split(',')
        ok = any(n in attrs for n in names)
        if ok != neg:
            selected.append(body.strip())
    else:
        selected.append(ln.split('#')[0].strip())

options, pseudo, pseudo_init = {}, {}, {}
for ln in selected:
    ln = ln.replace('\t', ' ')
    m = re.match(r'^options\s+(.*)$', ln)
    if m:
        for item in m.group(1).split(','):
            item = item.strip()
            if not item:
                continue
            if '=' in item:
                k, v = item.split('=', 1)
                options[k.strip()] = v.strip().strip('"')
            else:
                options[item] = None
        continue
    m = re.match(r'^pseudo-device\s+(\S+)\s*(\d+)?', ln)
    if m:
        pseudo[m.group(1)] = int(m.group(2) or 1)
        i = re.search(r'\binit\s+(\w+)', ln)
        if i:
            pseudo_init[m.group(1)] = i.group(1)

os.makedirs(os.path.join(OUT, 'options'), exist_ok=True)
with open(os.path.join(OUT, 'config.txt'), 'w') as f:
    f.write(f'# SYS={SYS} SOC={SOC} master_cpu={os.path.basename(master_cpu)}\n# attrs: {" ".join(sorted(attrs))}\n')
    f.write('\n'.join(selected) + '\n')
with open(os.path.join(OUT, 'defines.txt'), 'w') as f:
    for k, v in sorted(options.items()):
        f.write(f'-D{k}\n' if v is None else f'-D{k}={v}\n')
# ioconf.c (what config writes for pseudo-devices): pseudo_inits[], run by
# bsd_autoconf() (random_init makes /dev/random, pty/ptmx the terminals, ...).
# Left out: DTrace's providers (fbt patches instructions; DTrace is off),
# CPU counters (monotonic) and ksancov.
SKIP_INIT = {'dtrace', 'helper', 'lockstat', 'lockprof', 'sdt', 'systrace', 'fbt', 'profile_prvd', 'monotonic', 'ksancov'}
with open(os.path.join(OUT, 'ioconf.c'), 'w') as f:
    inits = [(d, pseudo_init[d]) for d in pseudo if d in pseudo_init and d not in SKIP_INIT]
    f.write('/* Generated by tools/xnu-gen/gen_config.py (config\'s ioconf.c): do not edit. */\n')
    f.write('#include <sys/cdefs.h>\n#include <dev/busvar.h>\n\n')
    # each init function's real prototype (from its definition in the tree:
    # wasm checks call types), cast to ps_func in the table (fpcast-emu)
    def prototype(fn):
        for root, _, files in os.walk(os.path.join(X, 'bsd')):
            for name in files:
                if not name.endswith('.c'):
                    continue
                text = open(os.path.join(root, name), errors='replace').read()
                m = re.search(r'^([A-Za-z_][\w \t\*]*)\n' + fn + r'\(([^)]*)\)\s*\{', text, re.M)
                if m:
                    return f'extern {m.group(1).strip()} {fn}({" ".join(m.group(2).split())});'
        return f'extern int {fn}(int);'
    for _, fn in inits:
        f.write(prototype(fn) + '\n')
    f.write('\nstruct pseudo_init pseudo_inits[] = {\n')
    for d, fn in inits:
        f.write(f'\t{{ {pseudo[d]}, (int (*)(int)){fn} }},   /* {d} */\n')
    f.write('\t{ 0, 0 },\n};\n')


def satisfied(word):
    return word.upper() in options or word in pseudo or word.lower() in pseudo


all_headers = {}
for comp in ('osfmk', 'bsd', 'iokit', 'libkern', 'pexpert', 'security', 'san'):
    # config runs once per component, in that component's object directory:
    # its option headers and meta_features.h are the component's own.
    headers = {}
    conf = os.path.join(X, comp, 'conf')
    flist = []
    for fname in ('files', f'files.{CPU}'):
        p = os.path.join(conf, fname)
        if not os.path.exists(p):
            continue
        for ln in open(p):
            ln = ln.split('#')[0].strip()
            if not ln:
                continue
            w = ln.split()
            path, kind, rest = w[0], (w[1] if len(w) > 1 else ''), w[2:]
            flags = {'xnu-library'} & set(rest)
            if path.startswith('OPTIONS/'):
                dep = next((x for x in rest if x not in ('not', 'xnu-library')), None)
                if dep:
                    name = path[len('OPTIONS/'):]
                    if dep in pseudo:  # a configured pseudo-device: N<DEV> count
                        headers[name] = ('N' + dep.upper(), pseudo[dep])
                    else:
                        headers[name] = (dep.upper(), 1 if dep.upper() in options else 0)
                continue
            if kind == 'optional':
                # config writes a header for the first dependency of an optional file
                # when it is a configured pseudo-device (N<DEV> count) or unselected
                dep0 = next((x for x in rest if x not in ('not', 'xnu-library', '|', 'device-driver', 'profiling-routine')
                             and not x.startswith('bound-checks')), None)
                # (mkmakefile.c: a selected plain option clears "needs" -> no header;
                # an unselected one leaves a harmless N<OPT> 0)
                if dep0 and dep0 not in headers:
                    if dep0 in pseudo:
                        headers[dep0] = ('N' + dep0.upper(), pseudo[dep0])
                    elif dep0.upper() not in options:
                        headers[dep0] = ('N' + dep0.upper(), 0)
            if kind == 'standard':
                take = True
            elif kind == 'optional':
                take, neg = False, False
                for x in rest:
                    if x == 'not':
                        neg = not neg
                        continue
                    if x in ('xnu-library', 'device-driver', 'profiling-routine') or x.startswith('bound-checks') or x == '|':
                        continue
                    if satisfied(x) != neg:
                        take = True
                    neg = False
            else:
                continue
            if take:
                flist.append(path + (' xnu-library' if flags else ''))
    with open(os.path.join(OUT, f'files-{comp}.txt'), 'w') as f:
        f.write('\n'.join(flist) + '\n')
    od = os.path.join(OUT, 'options', comp)
    os.makedirs(od, exist_ok=True)
    for name, (macro, cnt) in headers.items():
        with open(os.path.join(od, name + '.h'), 'w') as f:
            f.write(f'#define {macro} {cnt}\n')
    with open(os.path.join(od, 'meta_features.h'), 'w') as f:
        f.write(''.join(f'#include <{n}.h>\n' for n in headers))
    all_headers.update(headers)
headers = all_headers
print(f'{SYS}/{SOC}: {len(attrs)} attrs, {len(options)} options, {len(pseudo)} pseudo-devices, {len(headers)} option headers')
