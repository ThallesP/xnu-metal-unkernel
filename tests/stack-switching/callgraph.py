import re, sys, collections, json
S=sys.argv[1]
types={}; fsig={}; table=[]; names={}
for l in open(S+'/w/obj_noasync.txt'):
    m=re.match(r' - type\[(\d+)\] (\(.*\) -> .*)$',l)
    if m: types[int(m.group(1))]=m.group(2); continue
    m=re.match(r' - func\[(\d+)\] sig=(\d+) <(.*)>(?: <- (\S+))?$',l)
    if m: fsig[int(m.group(1))]=int(m.group(2)); names[int(m.group(1))]=m.group(3)+('@import' if m.group(4) else ''); continue
    m=re.match(r'  - elem\[\d+\] = ref.func:(\d+) ',l)
    if m: table.append(int(m.group(1)))
fs_idx=[i for i,n in names.items() if n.startswith('xnu_host_fiber_switch')][0]
funcs=[];calls=collections.defaultdict(set);ind=collections.defaultdict(set)
for l in open(S+'/w/edges2.txt'):
    p=l.split()
    if p[0]=='F': funcs.append(int(p[1]))
    elif p[0]=='C': calls[int(p[1])].add(int(p[2]))
    elif p[0]=='I': ind[int(p[1])].add(types[int(p[2])])
allf=set(funcs); print('defined',len(allf),'table',len(table),'unique table',len(set(table)),'fiber_switch idx',fs_idx)
callers=collections.defaultdict(set)
for f,cs in calls.items():
    for c in cs: callers[c].add(f)
def rev(seeds):
    seen=set(seeds); st=list(seeds)
    while st:
        x=st.pop()
        for c in callers.get(x,()):
            if c not in seen: seen.add(c); st.append(c)
    return seen
direct=(rev([fs_idx])-{fs_idx})&allf
ci=set(ind)&allf
dflt=(rev([fs_idx]+list(ci))-{fs_idx})&allf
print('A direct callers* of fiber_switch (asyncify-ignore-indirect):',len(direct))
print('B call_indirect functions:',len(ci),'; default asyncify set:',len(dflt))
tbl=set(table)&allf
sigOf={i:types[v] for i,v in fsig.items()}
bytype=collections.defaultdict(set)
for t in tbl: bytype[sigOf[t]].add(t)
blk=set(direct)
changed=True; it=0
while changed:
    changed=False; it+=1
    blockT={s for s,fs in bytype.items() if fs&blk}
    for f in allf-blk:
        if calls.get(f,set())&blk or (ind.get(f,set())&blockT):
            blk.add(f); changed=True
blockT={s for s,fs in bytype.items() if fs&blk}
print('C typed-indirect fixpoint (call_indirect type T reaches only table funcs of type T):',len(blk),'iterations',it)
print(' signatures with blocking table fn:',len(blockT),'of',len(bytype),'; address-taken funcs that block:',len(tbl&blk),'of',len(tbl))
# how much of that set comes from the first level: functions with ci but blockers by type only
json.dump({'direct':sorted(direct),'dflt':sorted(dflt),'typed':sorted(blk),'ci':sorted(ci),'names':{i:names.get(i,'?') for i in allf}},open(S+'/w/sets2.json','w'))

# hubs: functions whose removal from the blocking relation (treated as non-blocking) drops the most
def blockset(removed, use_ind=True):
    # default asyncify semantics: blockers = callers* of fiber_switch; any call_indirect function also; with 'removed' not propagating
    seeds=set([fs_idx])|ci if use_ind else {fs_idx}
    seen=set(seeds); st=list(seeds)
    while st:
        x=st.pop()
        for c in callers.get(x,()):
            if c in removed or c in seen: continue
            seen.add(c); st.append(c)
    return (seen-{fs_idx})&allf
base=blockset(set())
print('baseline (default asyncify semantics):',len(base))
# candidates: direct callers of fiber_switch and their callers of high fan-in
cands=sorted(allf,key=lambda f:-len(callers.get(f,())))[:300]
res=[]
for h in cands:
    if h not in base: continue
    d=len(base)-len(blockset({h}))
    res.append((d,h))
res.sort(reverse=True)
for d,h in res[:25]: print(' remove',names.get(h,'?'),'-> drops',d,'(fan-in',len(callers.get(h,())),')')
print('direct callers of fiber_switch:',[names.get(c) for c in callers.get(fs_idx,())])
# call_indirect-only contribution: functions in base only because of an indirect call
only_ind=base-blockset(set(),False)
print('instrumented only because of call_indirect (not reaching fiber_switch by direct calls):',len(blockset(set()))-len(direct))

byname=collections.defaultdict(list)
for i in allf: byname[names.get(i,'?')].append(i)
def ids(*ns): return {i for n in ns for i in byname.get(n,[])}
def report(label, ns, use_ind=True):
    rm=ids(*ns); b=blockset(rm, use_ind); print(f'{label}: removelist {len(rm)} fns -> instrumented {len(b)} (was {len(base)}; -{len(base)-len(b)}, {100*(len(base)-len(b))/len(base):.1f}% of the set, {100*len(b)/len(allf):.1f}% of all functions)')
    return b
noret=['panic','assfail','__xnu_wasm_fatal_trap','OSMetaClass::reservedCalled(int) const']
report('no-return/fatal paths', noret)
diag=noret+['_os_log_internal','printf','kernel_debug','lck_mtx_assert','snprintf','mach_absolute_time','PE_parse_boot_argn']
report('+ logging/debug/assert helpers', diag)
# witness path panic -> fiber_switch
from collections import deque
def path(src, dst):
    prev={src:None}; q=deque([src])
    while q:
        x=q.popleft()
        if x==dst: break
        for c in calls.get(x,()):
            if c not in prev: prev[c]=x; q.append(c)
    if dst not in prev: return None
    p=[];x=dst
    while x is not None: p.append(names.get(x,'?')); x=prev[x]
    return p[::-1]
for n in ['panic','assfail','__xnu_wasm_fatal_trap','printf','_os_log_internal','OSMetaClass::reservedCalled(int) const']:
    for i in byname[n][:1]: print(n,'->',' > '.join(path(i,fs_idx) or ['no direct path']))

print('--- scenario: kernel preemption cannot switch (ast_taken_kernel, thread_preempted_in_kernel removed) ---')
b2=report('S1 + ast_taken_kernel', noret+['ast_taken_kernel','thread_preempted_in_kernel'])
b2d=report('same, plus asyncify-ignore-indirect (direct paths only)', noret+['ast_taken_kernel','thread_preempted_in_kernel'], False)
# hubs remaining
base=b2
cands=sorted(allf,key=lambda f:-len(callers.get(f,())))[:300]
res=[]
rm0=ids(*(noret+['ast_taken_kernel','thread_preempted_in_kernel']))
cur=blockset(rm0)
for h in cands:
    if h not in cur: continue
    d=len(cur)-len(blockset(rm0|{h}))
    res.append((d,h))
res.sort(reverse=True)
for d,h in res[:12]: print(' then remove',names.get(h,'?'),'-> drops',d)
# what fraction of code bytes? sizes by function index from noasync

sz=[int(x) for x in open(S+'/w/sz_noasync.txt')]
size={f:sz[f-44] for f in allf}
tot=sum(size.values())
def bytes_of(s): return sum(size[f] for f in s)
print('noasync code bytes',tot,'default set bytes',bytes_of(base0:=blockset(set())),f'{100*bytes_of(base0)/tot:.1f}%')
b1=blockset(ids(*noret)); print('after removing no-return paths: bytes',bytes_of(b1),f'(-{bytes_of(base0)-bytes_of(b1)} = {100*(bytes_of(base0)-bytes_of(b1))/bytes_of(base0):.1f}% of instrumented bytes)')
b3=blockset(ids(*noret),False); print('same with ignore-indirect: bytes',bytes_of(b3),f'(-{100*(bytes_of(base0)-bytes_of(b3))/bytes_of(base0):.1f}%)')
print('direct-only set (ignore-indirect, no removelist) bytes',bytes_of(direct),f'{100*bytes_of(direct)/bytes_of(base0):.1f}% of default')
