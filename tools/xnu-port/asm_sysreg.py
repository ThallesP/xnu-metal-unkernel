#!/usr/bin/env python3
"""Rewrite simple system-register inline asm for wasm, in place:

    __asm__ volatile ("mrs %0, MIDR_EL1" : "=r" (midr));
becomes
    #if defined(__XNU_WASM__)
    midr = (__typeof__(midr))__builtin_arm_rsr64("MIDR_EL1");
    #else
    __asm__ volatile ("mrs %0, MIDR_EL1" : "=r" (midr));
    #endif

(and msr likewise, with __builtin_arm_wsr64). wasm_compat.h turns the
builtins into host calls (the host's system-register model), arm64 keeps its
asm. Used to make reused arm64 sources build; prints what it changed.
Usage: asm_sysreg.py file.c...
"""
import re, sys

MRS = re.compile(r'^(?P<ind>[ \t]*)__asm__\s+(?:volatile|__volatile__)\s*\(\s*"mrs\s+%0,\s*(?P<reg>\w+)"\s*:\s*"=r"\s*\((?P<var>[^;]+?)\)\s*\);[ \t]*$', re.M)
MSR = re.compile(r'^(?P<ind>[ \t]*)__asm__\s+(?:volatile|__volatile__)\s*\(\s*"msr\s+(?P<reg>\w+),\s*%0"\s*:\s*:\s*"r"\s*\((?P<var>[^;]+?)\)\s*\);[ \t]*$', re.M)

for path in sys.argv[1:]:
    s = open(path).read()
    n = 0

    def mrs(m):
        global n
        n += 1
        i, reg, var = m['ind'], m['reg'], m['var']
        return (f'#if defined(__XNU_WASM__)\n{i}{var} = (__typeof__({var}))__builtin_arm_rsr64("{reg}");\n'
                f'#else\n{m.group(0)}\n#endif')

    def msr(m):
        global n
        n += 1
        i, reg, var = m['ind'], m['reg'], m['var']
        return (f'#if defined(__XNU_WASM__)\n{i}__builtin_arm_wsr64("{reg}", (uint64_t)({var}));\n'
                f'#else\n{m.group(0)}\n#endif')

    s = MRS.sub(mrs, s)
    s = MSR.sub(msr, s)
    if n:
        open(path, 'w').write(s)
    print(f'{path}: {n} sysreg asm statements')
