#!/bin/bash
# run.sh STEP [RUNLIST] : the clean rerun, one step at a time. Appends to work/rerun/results.txt. Raw output in work/rerun/step<N>/.
#  Every step starts with one discarded WARMUP run (first arm; step 2: a whole warm-up pass) so the host file cache holds the blocks. Logged "warmup", not in means.
#  STEP 1: production kernel (work/site-smp), ws bench, cpus sequence 4,3,2,1,4,3,2,1,4 (override: RUNLIST="4 1 2")
#  Polling shots are clipped JPEGs (work/rerun/*-bench-jpg.mjs); WARMUP run has CHECK=1 (also takes the old full PNG and records old1/old2 for comparison).
#  STEP 2: ceiling replays in Chrome, 3 alternating passes (base / oracle (flat identity map; q9 clean prefix only) / epoch)
#  STEP 3: work/bi-ws1-smp, arm A base / arm B wasm_ws_cpu=3, ABABAB (override RUNLIST="A B A B A B")
#  STEP 4: vsync-launch-bench, work/bi-smps, arms c60 h30 h15 rm (c60+Reduce Motion/Transparency), 2 runs per arm interleaved (RUNLIST override)
# Every run: lock -> quiet.sh -> disk check -> run -> unlock. Image clone and profile deleted right after.
. /Users/lucasgelfond/Projects/xnu-wasm/work/rerun/lib.sh
cd $P; STEP=$1; O=$R/step$STEP; mkdir -p $O
serve() { # $1 smp build, $2 port
  $NODE web/serve.mjs --port $2 --host 127.0.0.1 --smp-build $1 > $O/serve.log 2>&1 & SP=$!; echo $SP > $O/serve.pid; sleep 3; export QUIET_ALLOW="$SP"; }
# boot_run LABEL BENCH ARGS... (BENCH args after --img). Needs $SP set, $PORT.
boot_run() {
  L=$1; B=$2; shift 2
  lock_take "step $STEP $L" || return 1
  disk_ok || { lock_free; return 1; }
  quiet_wait "step$STEP $L" || { lock_free; say "step$STEP $L SKIPPED (never quiet)"; return 1; }
  l0=$(load); cp -c work/isa-warm18.img $O/$L.img
  say "step$STEP $L start $(date +%T) load $l0 (E-core threads: not recorded, powermetrics needs sudo)"
  $NODE $B --base http://127.0.0.1:$PORT/ --profile $O/$L.prof --out $O/$L --img $O/$L.img "$@" > $O/$L.json 2> $O/$L.err
  l1=$(load); rm -f $O/$L.img; rm -rf $O/$L.prof; lock_free
  say "step$STEP $L end $(date +%T) load-at-end $l1 $(cut -c1-330 $O/$L.json)"
}
case $STEP in
1) PORT=8097; serve work/site-smp $PORT; n=0
   CHECK=1 boot_run warmup-c4 work/rerun/ws-bench-jpg.mjs --cpus 4 --settle 60
   for c in ${RUNLIST:-4 3 2 1 4 3 2 1 4}; do n=$((n+1)); boot_run r$n-c$c work/rerun/ws-bench-jpg.mjs --cpus $c --settle 60; done ;;
3) PORT=8096; serve work/bi-ws1-smp $PORT; n=0
   boot_run warmup-A work/rerun/ws-bench-jpg.mjs --ba "" --settle 60
   for a in ${RUNLIST:-A B A B A B}; do n=$((n+1)); BA=""; [ $a = B ] && BA="wasm_ws_cpu=3"
     boot_run r$n-$a work/rerun/ws-bench-jpg.mjs --ba "$BA" --settle 60
     grep -h "bound to cpu" $O/r$n-$a/output.txt 2>/dev/null | head -1 | sed "s/^/step3 r$n-$a kernel log: /" | tee -a $RES; done ;;
4) PORT=8098; serve work/bi-smps $PORT; n=0
   boot_run warmup-c60 work/rerun/vsync-bench-jpg.mjs --hz 60 --settle 60
   for a in ${RUNLIST:-c60 h30 h15 rm c60 h30 h15 rm}; do n=$((n+1))
     case $a in c60) X="--hz 60";; h30) X="--hz 30";; h15) X="--hz 15";; rm) X="--hz 60 --prefs 1";; esac
     boot_run r$n-$a work/rerun/vsync-bench-jpg.mjs $X --settle 60; done ;;
2) C=$P/work/ceiling; H=$C/kw/out-ep/bin/kwemu-harness-jit.wasm; HOST=$C/kw/test/kwemu-jit-host.mjs
   for pass in 0 1 2 3; do   # pass 0 = warm-up, discarded
     python3 -I - $pass > $O/jobs$pass.jsonl <<PY
import json,sys
P='$P/work/aot/'; H='$H'; HOST='$HOST'
def job(tag,tr,spec,aot,lax,extra={}):
    d=dict(tag=tag,h=H,host=HOST,trace=P+tr,spec=P+spec,aot=aot,pre=True,mem32=False,repeat=3,lax=lax); d.update(extra); print(json.dumps(d))
# q9 clean prefix (3900 of 7609 slices), lax: base / oracle (flat identity map, no TLB) / epoch
job('q9prefix base','t1/q9.trace','t1/q9.0.99.spec',20,True,{'max':3900})
job('q9prefix oracle','t1/q9.trace','t1/q9.0.99.spec',21,True,{'max':3900,'env':{'FLATBITS':'32'}})
job('q9prefix epoch','t1/q9.trace','t1/q9.0.99.spec',4194324,True,{'max':3900})
for n,tr,sp in (('q9','t1/q9.trace','t1/q9.0.99.spec'),('ws','t2/ws.trace','t2/ws.99.spec'),('l3','t2/l3.trace','t2/l3.99.spec')):
    job(n+' base',tr,sp,20,False); job(n+' epoch',tr,sp,4194324,False)
PY
     lock_take "step 2 pass $pass"; disk_ok || { lock_free; exit 1; }
     quiet_wait "step2 pass$pass" || { lock_free; say "step2 pass$pass SKIPPED"; continue; }
     say "step2 pass$pass start $(date +%T) load $(load)"
     HEADED=1 $NODE --max-old-space-size=8192 $C/rch.mjs < $O/jobs$pass.jsonl > $O/pass$pass.out 2> $O/pass$pass.err
     lock_free; say "step2 pass$pass end $(date +%T) load-at-end $(load)"
     $NODE $C/sumc.mjs $O/pass$pass.out | sed "s/^/step2 pass$pass /" | tee -a $RES
   done ;;
esac
[ -n "$SP" ] && kill $SP 2>/dev/null
say "step$STEP DONE $(date +%T)"
