// SPDX-License-Identifier: GPL-2.0-or-later
// The compile Worker of host/aot.mjs: its own kwemu instance (the kernel's kwemu.wasm over a memory of its own) translates a
// snapshot (a spec with words) into one wasm module (kw_aot_translate), then V8 compiles every function of it here (each
// is called once with cpu 0, which returns at once): the CPU's thread only instantiates the module, whose code is shared.
// Messages in: {init: {kwemu, caps, shared, mem32}}, then {spec, seq, descAt}; out: {module, desc, n, bytes, insns,
// translateMs, compileMs, seq, descAt} or {err}. Node (worker_threads) and browsers.
const node = typeof globalThis.process?.versions?.node === 'string' && typeof globalThis.WorkerGlobalScope === 'undefined';
const port = node ? (await import('node:worker_threads')).parentPort : globalThis;
const post = (m, t) => (node ? port.postMessage(m, t) : globalThis.postMessage(m, t));
let ex = null, mem = null, cpu = 0n, caps = 0, shared = false, mem32 = false;
const MiB = 1n << 20n;
// the layout of the private memory (kwemu's own data and stack sit below 64 MiB: its --global-base)
const CPU = 64n * MiB, SPEC = 128n * MiB, RES = 120n * MiB, WORK = 256n * MiB, WORK_LEN = 512n * MiB, OUT = 768n * MiB, OUT_LEN = 256n * MiB, TOTAL = 1024n * MiB;

function init(m) {
  caps = m.caps; shared = m.shared; mem32 = m.mem32;
  const pages = Number(TOTAL / 65536n);
  mem = new WebAssembly.Memory({ initial: BigInt(pages), maximum: BigInt(pages), address: 'i64', shared });
  const nop = () => 0;
  const inst = new WebAssembly.Instance(m.kwemu instanceof WebAssembly.Module ? m.kwemu : new WebAssembly.Module(m.kwemu), {
    env: { memory: mem },
    unkernel: { kw_host_jit_caps: () => caps, kw_host_jit_compile: () => -1, kw_host_jit_free: nop, kw_host_aot_base: () => 1, kw_host_aot: () => -1, kw_host_aot_ready: nop, kw_host_aot_want: nop },
  });
  ex = inst.exports;
  cpu = CPU;
  ex.kw_cpu_init(cpu);
  ex.kw_set_isa(cpu, ex.kw_isa_supported() | (1n << 8n) | (1n << 9n)); // as the kernel: PAuth, its instructions as no-ops
}

async function translate(m) {
  const t0 = performance.now();
  new BigUint64Array(mem.buffer, Number(SPEC), m.spec.length).set(m.spec);
  const len = Number(ex.kw_aot_translate(cpu, SPEC, (20 | 1 << 30) >>> 0, WORK, WORK_LEN, OUT, OUT_LEN, RES));
  if (!len) throw new Error('kw_aot_translate failed');
  const res = new BigUint64Array(mem.buffer, Number(RES), 4);
  const bytes = new Uint8Array(mem.buffer, Number(OUT), len).slice();
  const desc = new BigUint64Array(mem.buffer, Number(res[0]), Number(res[1])).slice();
  const n = Number(desc[0]);
  const t1 = performance.now();
  const module = await WebAssembly.compile(bytes);
  // compile every function now, here: instantiate over stand-ins and call each with cpu 0
  const idx = mem32 ? 'i32' : 'i64', I = (v) => (mem32 ? Number(v) : BigInt(v));
  const sm = new WebAssembly.Memory({ initial: I(1), maximum: I(1), address: idx, shared: (caps & 8) !== 0 });
  const tab = () => new WebAssembly.Table({ element: 'anyfunc', initial: I(1 + n + 2), address: idx });
  const aot = tab(), g = (v, t) => new WebAssembly.Global({ value: t }, t === 'i64' ? BigInt(v) : Number(v));
  new WebAssembly.Instance(module, { env: { memory: sm, table: tab(), aot, base: g(0, 'i64'), link: g(0, 'i64'), tbase: g(1, idx) } });
  for (let i = 1; i <= n; i++) aot.get(I(i))?.(0n, 0n, 0n, 0n);
  post({ module, desc, n, bytes: len, insns: Number(res[2]), translateMs: t1 - t0, compileMs: performance.now() - t1, seq: m.seq, descAt: m.descAt }, [desc.buffer]);
}

const handle = async (m) => {
  try { if (m.init) init(m.init); else await translate(m); } catch (e) { post({ err: e.message + '\n' + e.stack }); }
};
if (node) port.on('message', handle); else globalThis.onmessage = (e) => handle(e.data);
