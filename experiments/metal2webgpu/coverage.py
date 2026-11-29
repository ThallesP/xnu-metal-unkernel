#!/usr/bin/env python3
"""AIR -> SPIR-V (metal2vulkan, WebGPU-shaped device) -> WGSL (naga) over the fixtures; tally."""
import collections, concurrent.futures as cf, glob, json, os, re, subprocess, sys
M2V = '/tmp/m2v-build/release/metal2vulkan'; NAGA = '/tmp/m2v-tools/naga/bin/naga'
DEV = '/tmp/m2v-tools/webgpu-floor.json'; OUT = '/tmp/m2v-cov'; os.makedirs(OUT, exist_ok=True)
env = dict(os.environ, METAL2VULKAN_LLVM_AS='/tmp/m2v-tools/llvm-as', METAL2VULKAN_REPRO_DIR='/tmp/m2v-cov/repros')
def one(ll):
    base = os.path.join(OUT, os.path.basename(ll)[:-3])
    r = subprocess.run([M2V, ll, base + '.spv', '--device', DEV, '--timeout-ms', '20000'], capture_output=True, text=True, env=env)
    if r.returncode:
        m = re.search(r'FALLBACK \((.*)\)', r.stderr + r.stdout)
        why = m.group(1) if m else (r.stderr.strip().splitlines() or ['?'])[-1]
        return ll, 'm2v', why
    spvs = sorted(f for f in glob.glob(base + '*.spv') if not f.endswith('.opt.spv'))
    for spv in spvs:
        if os.environ.get('OPT'):   # fold spec constants (values are known at pipeline creation)
            o = subprocess.run(['spirv-opt', '--freeze-spec-const', '--fold-spec-const-op-composite', '--eliminate-dead-const',
                                '--skip-validation', spv, '-o', spv[:-4] + '.opt.spv'], capture_output=True, text=True)
            if o.returncode:
                return ll, 'opt', o.stderr.strip()[:200]
            spv = spv[:-4] + '.opt.spv'
        n = subprocess.run([NAGA, spv, spv[:-4] + '.wgsl'], capture_output=True, text=True)
        if n.returncode:
            lines = [l for l in (n.stderr + n.stdout).splitlines() if l.strip() and 'WARN' not in l and 'Generating wgsl' not in l]
            return ll, 'naga', ' | '.join(lines[:2])[:200]
    return ll, 'ok', ''
files = sorted(glob.glob('/tmp/m2v-probe/crates/metal2vulkan-validation/fixtures/public/**/*.ll', recursive=True))
if len(sys.argv) > 1: files = files[:int(sys.argv[1])]
res = list(cf.ThreadPoolExecutor(2).map(one, files))
json.dump(res, open(os.path.join(OUT, 'results.json'), 'w'), indent=1)
c = collections.Counter(s for _, s, _ in res); print(dict(c), 'of', len(res))
def bucket(w):
    w = re.sub(r'\[\d+\]|%\d+|\d+', 'N', w); return w[:110]
for stage in ('m2v', 'naga'):
    print(f'--- {stage} failures by cause')
    for k, v in collections.Counter(bucket(w) for _, s, w in res if s == stage).most_common(14): print(f'{v:5d}  {k}')
