// What this browser can do, checked before a boot (the page and the Worker
// both import this). The kernel needs:
//   - wasm memory64 + table64 (xnu.wasm's memory and kwemu's table are 64-bit),
//     SIMD (kwemu's JIT emits v128 blocks; XNU_JIT_SIMD=0 turns that off), bulk memory;
//   - a module Worker with synchronous APIs: Atomics.wait (idle sleeps, the
//     keyboard), FileSystemSyncAccessHandle (OPFS disks) or FileReaderSync (?direct=1);
//   - linear memory growable to the guest's RAM (XNU_DRAM_MIB) plus the kernel image;
//   - cross-origin isolation (SharedArrayBuffer rings for keyboard and pointer input);
//   - optionally WebGPU (?gpu=1: the guest's Metal on the host GPU; else the
//     in-guest CPU renderer draws everything).
// probePage() runs on the page, plan() picks the kernel build (w64, or w32
// where memory64 is missing), probeWorker() runs inside the Worker, pickDram()
// chooses the guest's RAM. tests/browser/compat-matrix.mjs prints all of it per browser.

const MAGIC = [0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00];
const mod = (...sections) => new Uint8Array([...MAGIC, ...sections.flat()]);
// a memory64 memory, min 1 page, no maximum (xnu.wasm declares exactly this shape)
export const MEM64 = mod([0x05, 0x03, 0x01, 0x04, 0x01]);
// a 64-bit funcref table, min 1 (kwemu.wasm's table: flags 5 = has max + i64)
const TABLE64 = mod([0x04, 0x05, 0x01, 0x70, 0x05, 0x01, 0x01]);
// a function returning a v128 (i32x4.splat of 0)
const SIMD = mod([0x01, 0x05, 0x01, 0x60, 0x00, 0x01, 0x7b], [0x03, 0x02, 0x01, 0x00],
  [0x0a, 0x08, 0x01, 0x06, 0x00, 0x41, 0x00, 0xfd, 0x11, 0x0b]);
// memory.fill in a function (bulk memory)
const BULK = mod([0x01, 0x04, 0x01, 0x60, 0x00, 0x00], [0x03, 0x02, 0x01, 0x00], [0x05, 0x03, 0x01, 0x00, 0x01],
  [0x0a, 0x0d, 0x01, 0x0b, 0x00, 0x41, 0x00, 0x41, 0x00, 0x41, 0x00, 0xfc, 0x0b, 0x00, 0x0b]);

const valid = (b) => { try { return typeof WebAssembly === 'object' && WebAssembly.validate(b); } catch { return false; } };

export function probeWasm() {
  return {
    wasm: typeof WebAssembly === 'object',
    memory64: valid(MEM64),
    table64: valid(TABLE64),
    simd: valid(SIMD),
    bulkMemory: valid(BULK),
  };
}

export function probePage() {
  const g = globalThis;
  return {
    ...probeWasm(),
    crossOriginIsolated: !!g.crossOriginIsolated,
    sharedArrayBuffer: typeof g.SharedArrayBuffer === 'function',
    moduleWorker: typeof g.Worker === 'function',
    offscreenCanvas: typeof g.HTMLCanvasElement === 'function' && !!g.HTMLCanvasElement.prototype.transferControlToOffscreen,
    webgpu: !!g.navigator?.gpu,
    opfs: !!g.navigator?.storage?.getDirectory,
    deviceMemoryGiB: g.navigator?.deviceMemory ?? null,   // Chromium only (rounded, capped at 8)
    cores: g.navigator?.hardwareConcurrency ?? null,
    userAgent: g.navigator?.userAgent ?? '',
  };
}

// How far a memory64 memory grows here, in MiB (stops at limitMiB). Growing
// reserves address space; engines commit pages only when touched, so the
// probe costs no RAM. Each step doubles, then the last gap is bisected to 64 MiB.
export function probeMemoryMiB(limitMiB = 8192) {
  if (!valid(MEM64)) return 0;
  let mem;
  try { mem = new WebAssembly.Instance(new WebAssembly.Module(mod([0x05, 0x03, 0x01, 0x04, 0x01], [0x07, 0x07, 0x01, 0x03, 0x6d, 0x65, 0x6d, 0x02, 0x00]))).exports.mem; }
  catch { return 0; }
  const PAGES_PER_MIB = 16;
  const grow = (pages) => { try { mem.grow(BigInt(pages)); return true; } catch { try { mem.grow(pages); return true; } catch { return false; } } };
  let have = 1, step = 64 * PAGES_PER_MIB;
  // doubling
  while (have / PAGES_PER_MIB < limitMiB) {
    const want = Math.min(step, limitMiB * PAGES_PER_MIB - have);
    if (!grow(want)) break;
    have += want; step *= 2;
  }
  // bisect the failed step down to 64 MiB
  step = Math.floor(step / 2);
  while (step >= 64 * PAGES_PER_MIB && have / PAGES_PER_MIB < limitMiB) {
    if (grow(step)) have += step; else step = Math.floor(step / 2);
  }
  return Math.floor(have / PAGES_PER_MIB);
}

// memory: also find how far a memory64 grows (probeMemoryMiB); off by default:
// in WebKit growing toward 8 GiB takes ~10 s and its reservation lingers
// (later boots in the same process were killed). The kernel itself reports a
// failed growth (host/kernel.mjs memoryLimitMiB, XNU's "cannot grow linear memory").
export async function probeWorker({ memory = false } = {}) {
  const g = globalThis;
  const r = {
    ...probeWasm(),
    atomicsWait: false,
    fileReaderSync: typeof g.FileReaderSync === 'function',
    opfsSync: false,
    webgpuAdapter: null,
    // 8 GiB at most: WebKit kills the page (no exception) growing a memory64 toward 16 GiB
    memoryMiB: memory ? probeMemoryMiB(8192) : null,
  };
  try { Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 1, 0); r.atomicsWait = true; } catch {}
  try {
    const dir = await navigator.storage.getDirectory();
    const fh = await dir.getFileHandle('.xnu-probe', { create: true });
    if (fh.createSyncAccessHandle) { const h = await fh.createSyncAccessHandle(); h.close(); r.opfsSync = true; }
    await dir.removeEntry('.xnu-probe').catch(() => {});
  } catch {}
  try {
    const a = g.navigator?.gpu && await g.navigator.gpu.requestAdapter();
    r.webgpuAdapter = a ? (a.info?.vendor || a.info?.architecture || 'yes') : false;
  } catch { r.webgpuAdapter = false; }
  return r;
}

// Which kernel build the page loads, from probePage() and the query:
//   w32: build/xnu32.wasm + kwemu32.wasm (tools/xnu-link/lower32.sh: binaryen's --memory64-lowering
//        of a kernel built with a 4 GiB kernel VA top): the default. It is the
//        only one where memory64 is missing (Safari 26, so every iOS browser),
//        and no slower elsewhere: the mem_static guest's kernel boots ~0.5 s
//        faster in Firefox and WebKit, about equal in Chromium; a macOS boot to
//        a shell is ~20% faster in Firefox and undecided in WebKit (docs/any-host.md;
//        earlier single-run numbers overstated this). kwemu's JIT tier
//        emits memory32 blocks for it (host/kernel.mjs cap_mem32). Up to 2 GiB
//        of guest RAM (patches/xnu/0047 sizes the kernel map to fit).
//   w64: build/xnu.wasm + kwemu.wasm (memory64): with ?w32=0, or for
//        more guest RAM than 2 GiB (XNU_DRAM_MIB > 2048 needs the 8 GiB VA layout),
//        and the fallback when a build has no xnu32.wasm.
// ?kernel=/?kwemu= still pick any module by URL.
export function plan(q, env, p) {
  const bigRam = Number(env.XNU_DRAM_MIB || 0) > 2048;
  const w32 = q.get('w32') === '1' || (q.get('w32') !== '0' && p.wasm && (!p.memory64 || !bigRam));
  const out = {
    build: w32 ? 'w32' : 'w64',
    kernelUrl: q.get('kernel') || (w32 ? 'build/xnu32.wasm' : 'build/xnu.wasm'),
    kwemuUrl: q.get('kwemu') || (w32 ? 'build/kwemu32.wasm' : 'build/kwemu.wasm'),
    // a build without xnu32.wasm: the memory64 modules, where they can run
    fallback: w32 && p.memory64 && !q.get('kernel') ? { build: 'w64', kernelUrl: 'build/xnu.wasm', kwemuUrl: 'build/kwemu.wasm' } : null,
    env: { ...env },
    blockers: [],
  };
  if (!p.wasm) out.blockers.push('WebAssembly is off in this browser (iOS Lockdown Mode, or a policy)');
  else if (!p.bulkMemory) out.blockers.push('this browser is too old for the kernel (no WebAssembly bulk memory)');
  if (!p.moduleWorker) out.blockers.push('this browser cannot run module Workers');
  if (!p.crossOriginIsolated || !p.sharedArrayBuffer) out.blockers.push('the page is not cross-origin isolated (COOP/COEP headers missing): no SharedArrayBuffer for the keyboard and Worker sleeps');
  return out;
}

// probeWorker() in a throwaway Worker (web/compat-worker.mjs), from the page
export function probeInWorker({ memory = false, timeoutMs = 15000 } = {}) {
  return new Promise((res) => {
    let w;
    try { w = new Worker(new URL(`compat-worker.mjs${memory ? '?memory=1' : ''}`, import.meta.url), { type: 'module' }); }
    catch (e) { res({ error: String(e) }); return; }
    const t = setTimeout(() => { w.terminate(); res({ error: 'probe timed out' }); }, timeoutMs);
    w.onmessage = (e) => { clearTimeout(t); w.terminate(); res(e.data); };
    w.onerror = (e) => { clearTimeout(t); w.terminate(); res({ error: e.message || 'probe worker failed' }); };
  });
}

// What the Worker found that blocks a boot (messages for the user)
export function workerBlockers(w, { disk = false, direct = false } = {}) {
  const out = [];
  if (!w.atomicsWait) out.push('Workers cannot block on Atomics.wait here');
  if (disk && !direct && !w.opfsSync && !w.fileReaderSync) out.push('this browser has neither synchronous OPFS access nor FileReaderSync in Workers (a private window?)');
  if (w.memoryMiB && w.memoryMiB < 1024) out.push(`WebAssembly memory grows only to ${w.memoryMiB} MiB here (the guest needs ~1 GiB)`);
  return out;
}

// The guest's RAM in MiB: XNU_DRAM_MIB if given, else 1024, or 512 on small
// devices (Chromium's deviceMemory <= 2 GiB). host/kernel.mjs then lowers it
// to what the kernel's VA layout and this browser's memory limit allow.
export function pickDram(env, p) {
  const asked = Number(env.XNU_DRAM_MIB || 0);
  if (asked) return { mib: asked, why: 'XNU_DRAM_MIB' };
  if (p.deviceMemoryGiB && p.deviceMemoryGiB <= 2) return { mib: 512, why: `device memory ${p.deviceMemoryGiB} GiB` };
  return { mib: 1024, why: 'default' };
}
