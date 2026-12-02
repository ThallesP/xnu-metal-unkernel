// The host GPU of a browser Worker (host/gpu.mjs on navigator.gpu): the kernel's Worker with one CPU, the GPU's own Worker
// (web/gpu-worker.mjs) with several. startHostGpu -> { gpu, stats }.
import { gpuLostNotice, gpuBlocker } from './compat.mjs';

// The devices this Worker gets from WebGPU (host/gpu.mjs's one): report(why) when one is lost, nothing draws after that
let adapterFacts = null;   // the adapter's own description (vendor, architecture, device): a snapshot belongs to it
export function watchLoss(gpu, report) {
  const request = gpu.requestAdapter.bind(gpu);
  gpu.requestAdapter = async (...a) => {
    const ad = await request(...a), device = ad?.requestDevice.bind(ad);
    if (ad?.info) { const { vendor, architecture, device: dv, description } = ad.info; adapterFacts = { vendor, architecture, device: dv, description }; }
    if (ad) ad.requestDevice = async (...d) => { const dev = await device(...d); dev.lost.then((l) => report(l.message || l.reason || '')); return dev; };
    return ad;
  };
}

// The host GPU's shader-translation cache in IndexedDB: read whole before the boot (host/gpu.mjs wants synchronous
// lookups), written back as translations come.
async function idbShaderCache(post) {
  const db = await new Promise((res, rej) => {
    const r = indexedDB.open('xnu-wasm-gpu', 1);
    r.onupgradeneeded = () => r.result.createObjectStore('shaders');
    r.onsuccess = () => res(r.result); r.onerror = () => rej(r.error);
  });
  const map = new Map();
  await new Promise((res, rej) => {
    const r = db.transaction('shaders').objectStore('shaders').openCursor();
    r.onsuccess = () => { const c = r.result; if (!c) return res(); map.set(c.key, c.value); c.continue(); };
    r.onerror = () => rej(r.error);
  });
  post({ type: 'status', text: `shader cache: ${map.size} translations` });
  return {
    get: (k) => map.get(k),
    recipes: () => [...map.keys()].filter((k) => k.startsWith('pipeline:')).map((k) => k.slice(9)),   // the WebGPU pipelines to make ahead
    recordPipeline(t) { this.set('pipeline:' + t, '1'); },
    keepDrop(name, json) { this.set('drop:' + name, json); },   // the first work of a kind that could not be done (local: IndexedDB xnu-wasm-gpu)
    set: (k, v) => { map.set(k, v); try { db.transaction('shaders', 'readwrite').objectStore('shaders').put(v, k); } catch {} },
  };
}

export async function startHostGpu({ opts, env, post, print, flush, memory }) {
  const { createGpu } = await import('../host/gpu.mjs');
  const aw = await fetch(opts.airwgslUrl).then((r) => (r.ok ? r.arrayBuffer() : null)).then((b) => b && new Uint8Array(b)).catch(() => null);
  let shown = 0, shownAt = 0;
  const cache = await idbShaderCache(post).catch(() => null);
  // a pre-translated pack (gpu/metal2webgpu/scan/pretranslate.mjs PACK.json): merged into the cache once
  if (cache && opts.cacheUrl) {
    try {
      const pack = await (await fetch(opts.cacheUrl)).json();
      let added = 0;
      for (const [k, v] of Object.entries(pack)) if (!cache.get(k)) { cache.set(k, v); added++; }
      post({ type: 'status', text: `shader cache: ${added} pre-translated added` });
    } catch (e) { print(`[gpu] shader pack ${opts.cacheUrl}: ${e.message}\n`); }
  }
  watchLoss(navigator.gpu, (why) => { const t = gpuLostNotice(why); print(`[gpu] ${t}\n`); flush(); post({ type: 'status', text: t }); });
  const gpu = await createGpu({ gpu: navigator.gpu, memory, airwgsl: aw, log: (t) => print(t + '\n'), env,
    canvas: opts.canvas ?? null, cache,
    // the page counts frames (a message at most every 100 ms: the canvas itself needs none)
    onPresent: (w, h) => { shown++; const t = performance.now(); if (shown === 1 || t - shownAt > 100) { shownAt = t; post({ type: 'gpuFrame', width: w, height: h, n: shown }); } } })
    .catch((e) => { throw new Error(gpuBlocker({ state: 'error', detail: e.message })); });   // gone since the page's check
  post({ type: 'status', text: `host GPU: WebGPU${aw ? '' : ' (no shader translator)'}` });
  return { gpu, translator: !!aw, adapter: () => adapterFacts, stats: () => ({ ...gpu.stats, frames: gpu.frameRate(), drops: gpu.drops() }) };
}
