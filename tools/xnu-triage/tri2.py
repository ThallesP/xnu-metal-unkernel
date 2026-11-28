import subprocess, re, os, sys, collections, json
from concurrent.futures import ThreadPoolExecutor
X=os.environ.get('XNU_SRC','/tmp/xnu/src'); ST=os.environ.get('XNU_STUBS','/tmp/xtri/stubs2'); os.makedirs(ST, exist_ok=True)
R=subprocess.run(['clang','-print-resource-dir'],capture_output=True,text=True).stdout.strip()+'/include'
inc=['-I'+ST,'-isystem',R]+['-I'+os.path.join(X,d) for d in ['osfmk','bsd','libkern','iokit','pexpert','security','san','EXTERNAL_HEADERS','osfmk/libsa','libsa']]
defs=('-DKERNEL -DKERNEL_PRIVATE -DPRIVATE -DMACH_KERNEL_PRIVATE -DXNU_KERNEL_PRIVATE -DBSD_KERNEL_PRIVATE -DMACH_KERNEL -DBSD_BUILD '
      '-DAPPLE -DNeXT -DARM64_BOARD_CONFIG_VMAPPLE -DCONFIG_DTRACE=0 -DXNU_TARGET_OS_OSX=1 -DTARGET_OS_OSX=1 -DMACH_BSD -DCONFIG_KERNEL_TAGGING=0').split()
T={'arm64':['--target=arm64-apple-macos14','-march=armv8.5a'],
   'wasm64':['--target=wasm64-unknown-unknown','-D__arm64__=1','-D__LP64__=1','-D__AARCH64EL__=1','-D__APPLE__=1','-D__MACH__=1']}
tree={}
for r,_,fs in os.walk(X):
    for f in fs:
        if f.endswith('.h') and '/tests' not in r: tree.setdefault(f,[]).append(os.path.join(r,f))
def run(f,t):
    return subprocess.run(['clang','-fsyntax-only','-ferror-limit=0','-w','-ffreestanding','-nostdinc','-std=gnu2x','-fblocks']+T[t]+defs+inc+[os.path.join(X,f)],capture_output=True,text=True)
def ensure(f):
    for it in range(80):
        p=run(f,'arm64')
        m=re.search(r"fatal error: '([^']+)' file not found",p.stderr)
        if not m: return
        h=m.group(1); dst=os.path.join(ST,h); os.makedirs(os.path.dirname(dst),exist_ok=True)
        if os.path.exists(dst): return
        open(dst,'w').write('/* stub: generated header */\n')
def errs(p):
    out=set()
    for m in re.finditer(r"^(\S+?):(\d+):\d+: error: (.*)$",p.stderr,re.M):
        out.add((m.group(1).replace(X+'/',''),m.group(2),m.group(3)))
    return out
files=sys.argv[1:]
for f in files: ensure(f)   # serial: stubs are shared
def both(f):
    a=errs(run(f,'arm64')); b=errs(run(f,'wasm64'))
    return f,a,b
res=list(ThreadPoolExecutor(4).map(both,files))
json.dump([[f,sorted(a),sorted(b)] for f,a,b in res],open(os.environ.get('XNU_RES','/tmp/xtri/res.json'),'w'))
for f,a,b in res: print(f"{f:45s} arm64_errs={len(a):4d} wasm_only={len(b-a):4d}")
