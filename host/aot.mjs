// SPDX-License-Identifier: GPL-2.0-or-later
// Whole-function compile of guest code in the background (kwemu built with -Dkwemu-aot; patches/kwemu, aot.zig).
// The CPU keeps running on kwemu's interpreter and block JIT. kwemu counts the places `run` arrives at by a call, an
// indirect jump or a loop and records the code it decodes; now and then (after a kw_run, never inside one) this host
// takes a snapshot of every place past the threshold with the decoded code it reaches (kw_aot_snapshot: a spec with the
// words, read from the guest's memory now), and a compile Worker (host/aot-worker.mjs, its own kwemu instance) turns it
// into one wasm module of whole functions (direct calls between them) that V8 compiles there. Back here the module
// replaces the previous one (kw_aot_reset, instantiate, kw_aot_register); each function is checked against the guest's
// code before it first runs under a new chain generation (aot.zig validate), so changed or unmapped code is never run.
//
// env: XNU_AOT=0 off; XNU_AOT_THRESHOLD (16) arrivals before a place counts; XNU_AOT_MS (first snapshot after this
// much host time, 4000; the gap doubles up to XNU_AOT_MAX_MS, 60000); XNU_AOT_MIB (registry area, 128).
// createAot returns kwemu's imports (unkernel.kw_host_aot*) and afterRun(cpu), to call after each kw_run.
export function createAot({ env = {}, log, worker: makeWorker, kwemuBytes, caps }) {
  const on = env.XNU_AOT !== '0';
  let kw = null, mem = null, kwTable = null, aot = null, big = true, cpu0 = null, area = 0n, word = 0n;
  let w = null, inFlight = false, pending = null, next = 0, gap = Number(env.XNU_AOT_MS ?? 4000), seq = 0;
  const maxGap = Number(env.XNU_AOT_MAX_MS ?? 60000), threshold = Number(env.XNU_AOT_THRESHOLD ?? 16);
  const stats = { snapshots: 0, snapMs: 0, snapU64: 0, modules: 0, functions: 0, bytes: 0, translateMs: 0, compileMs: 0, installMs: 0, failures: 0, last: '' };
  const idx = (n) => (big ? BigInt(n) : Number(n));
  const B = (n) => BigInt(n);
  const counters = () => new BigUint64Array(mem.buffer, Number(kw.exports.kw_aot_counters(cpu0)), 13);

  function setup(cpu) {
    if (!on || cpu0 !== null || !kw.exports.kw_aot_area) return;
    const bytes = Number(env.XNU_AOT_MIB ?? 128) << 20;
    let page;
    try { page = mem.grow(B(bytes / 65536)); } catch { try { page = mem.grow(bytes / 65536); } catch (e) { log(`[aot] off: memory does not grow (${e.message})`); return; } }
    area = B(page) * 65536n;
    word = area + B(bytes) - 8n; // the last 64 bytes stay out of the registry: kw_aot_snapshot's *at
    if (!kw.exports.kw_aot_area(cpu, area, B(bytes - 64))) { log('[aot] off: registry area refused'); return; }
    kw.exports.kw_aot_config(cpu, (threshold | 0x40000000 | 0x08000000) >>> 0); // no return sites; full snapshots
    cpu0 = cpu;
    aot = big ? new WebAssembly.Table({ element: 'anyfunc', initial: 1n, address: 'i64' }) : new WebAssembly.Table({ element: 'anyfunc', initial: 1 });
    next = performance.now() + gap;
    w = makeWorker();
    w.onmessage = (e) => { inFlight = false; if (e.data.err) { stats.failures++; log(`[aot] translation failed: ${e.data.err}`); } else pending = e.data; };
    w.postMessage({ init: { kwemu: kwemuBytes, caps: caps(), shared: !(mem.buffer instanceof ArrayBuffer), mem32: !big } });
    log(`[aot] on: registry ${bytes >> 20} MiB at 0x${area.toString(16)}, threshold ${threshold}, first snapshot in ${gap} ms`);
  }

  function install() {
    const d = pending; pending = null;
    const t0 = performance.now(), ex = kw.exports;
    // the descriptor goes where kwemu reads it: its snapshot buffer (free between snapshots)
    const buf = d.descAt; // the snapshot buffer the spec came from
    new BigUint64Array(mem.buffer, Number(buf), d.desc.length).set(d.desc);
    ex.kw_aot_reset(cpu0);
    const n = d.n, tbase = 1;
    if (Number(aot.length) < tbase + n) aot.grow(idx(tbase + n - Number(aot.length)));
    const lk = ex.kw_aot_link(cpu0, B(n));
    if (!lk) { stats.failures++; log('[aot] registry full'); return; }
    const g = (v, t) => new WebAssembly.Global({ value: t }, t === 'i64' ? BigInt(v) : Number(v));
    const inst = new WebAssembly.Instance(d.module, { env: { memory: mem, table: kwTable, aot, base: g(0, 'i64'), link: g(lk, 'i64'), tbase: g(tbase, big ? 'i64' : 'i32') } });
    kwTable.set(idx(Number(counters()[4])), inst.exports.f); // kwemu's `enter` slot
    const k = Number(ex.kw_aot_register(cpu0, buf, B(tbase), lk, 0n));
    for (let i = tbase + n; i < Number(aot.length); i++) aot.set(idx(i), null); // the previous module's functions beyond
    stats.modules++; stats.functions = k; stats.bytes = d.bytes; stats.translateMs += d.translateMs; stats.compileMs += d.compileMs;
    stats.installMs += performance.now() - t0;
    stats.last = `module ${d.seq}: ${k} functions (${d.insns} instructions), ${(d.bytes / 2 ** 20).toFixed(1)} MiB, translated ${d.translateMs.toFixed(0)} ms + compiled ${d.compileMs.toFixed(0)} ms in the Worker, installed in ${(performance.now() - t0).toFixed(1)} ms`;
    log(`[aot] ${stats.last}`);
  }

  let said = 0;
  function afterRun() {
    if (cpu0 === null) return;
    if (pending) install();
    const now = performance.now();
    if (env.XNU_AOT_REPORT_MS && now - said > Number(env.XNU_AOT_REPORT_MS)) { said = now; log(report()); }
    if (inFlight || now < next) return;
    next = now + gap; gap = Math.min(gap * 2, maxGap);
    if (!Number(kw.exports.kw_aot_ready(cpu0)) && stats.snapshots) return;
    const t0 = performance.now();
    const n = Number(kw.exports.kw_aot_snapshot(cpu0, word)); // the spec's address goes to *word
    const specAt = new BigUint64Array(mem.buffer, Number(word), 1)[0];
    stats.snapMs += performance.now() - t0;
    if (!n) return;
    stats.snapshots++; stats.snapU64 = n;
    const spec = new BigUint64Array(mem.buffer, Number(specAt), n).slice();
    inFlight = true;
    w.postMessage({ spec, seq: ++seq, descAt: specAt }, [spec.buffer]);
  }

  const imports = {
    kw_host_aot_ready(cpu) { setup(cpu); },
    kw_host_aot_base: () => 1,
    kw_host_aot() { return -1; }, // kw_aot_build in the kernel: not used here
    kw_host_aot_want() {},
  };
  return {
    imports, stats, afterRun,
    attach(kwInstance, memory, table) {
      kw = kwInstance; mem = memory; kwTable = table;
      try { mem.grow(0n); } catch { big = false; }
    },
    report,
  };
  function report() {
      if (cpu0 === null) return '[aot] off';
      const c = counters();
      return `[aot] snapshots ${stats.snapshots} (${stats.snapMs.toFixed(0)} ms on the CPU, last ${stats.snapU64} u64), modules ${stats.modules}, ` +
        `functions ${stats.functions}; enters ${c[7]} hand-backs ${c[8]} finds ${c[10]} validates ${c[11]} instructions ${c[12]}; ${stats.last}`;
  }
}
