#!/usr/bin/env python3
"""The kernel link's symbol aliases, as XNU makes them.

Apple links the kernel with -alias_list all-alias.exp (makedefs/MakeInc.def,
config/generate_linker_aliases.sh): every "_name:_target" line of
config/*.exports defines name in the kernel as target, so kernel code that
calls mach_vm_deallocate() reaches mach_vm_deallocate_external(). wasm-ld has
no -alias_list; gen_stubs.py makes each alias the link needs a call to its
target.

    kernel_aliases.py XNU_SRC > aliases.json

The files are config/Makefile's EXPORTS_FILES for arm64 macOS: each
component's .exports, .arm64.exports and .arm64.MacOSX.exports.
"""
import json, os, re, sys

cfg = os.path.join(sys.argv[1], 'config')
mk = open(os.path.join(cfg, 'Makefile')).read()
comps = re.search(r'SYMBOL_COMPONENT_LIST\s*:=((?:.*\\\n)*.*)', mk).group(1).replace('\\', ' ').split()
if not comps:
    sys.exit('kernel_aliases.py: no SYMBOL_COMPONENT_LIST in config/Makefile')
out = {}
for c in comps:
    for suffix in ('', '.arm64', '.arm64.MacOSX'):
        p = os.path.join(cfg, c + suffix + '.exports')
        if not os.path.exists(p):
            continue
        for line in open(p):
            m = re.fullmatch(r'_(\S+?)\s*:\s*_(\S+)', line.split('#', 1)[0].strip())
            if m:
                if out.setdefault(m.group(1), m.group(2)) != m.group(2):
                    sys.exit(f'kernel_aliases.py: {m.group(1)} has two targets: {out[m.group(1)]}, {m.group(2)}')
json.dump(out, sys.stdout, indent=0, sort_keys=True)
