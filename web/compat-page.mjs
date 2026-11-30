// web/compat.html: what web/compat.mjs finds in this browser, as a table.
import { probePage, plan, probeInWorker, workerBlockers, pickDram } from './compat.mjs';
const q = new URLSearchParams(location.search);
const p = probePage();
const pl = plan(q, {}, p);
const w = await probeInWorker({ memory: q.get('probe') === 'memory' });
const block = [...pl.blockers, ...(w.error ? [w.error] : workerBlockers(w))];
const t = document.getElementById('t');
const row = (k, v, good) => {
  const tr = t.insertRow();
  tr.insertCell().textContent = k;
  const c = tr.insertCell(); c.textContent = typeof v === 'boolean' ? (v ? 'yes' : 'no') : String(v ?? '-');
  if (good !== undefined) c.className = good ? 'ok' : 'bad';
};
row('kernel build', `${pl.build}: ${pl.kernelUrl}${pl.build === 'w32' ? ' (32-bit memory, no JIT)' : ''}`);
row('guest RAM', `${pickDram({}, p).mib} MiB`);
for (const k of ['memory64', 'table64', 'simd', 'bulkMemory', 'crossOriginIsolated', 'sharedArrayBuffer', 'moduleWorker', 'webgpu', 'offscreenCanvas']) row(k, p[k], k === 'webgpu' || k === 'offscreenCanvas' || k.startsWith('memory64') || k === 'table64' || k === 'simd' ? undefined : !!p[k]);
for (const k of ['atomicsWait', 'opfsSync', 'fileReaderSync', 'webgpuAdapter', 'memoryMiB']) row(`worker: ${k}`, w[k]);
row('device memory', p.deviceMemoryGiB ? `${p.deviceMemoryGiB} GiB` : 'unknown');
row('browser', p.userAgent);
document.getElementById('verdict').textContent = block.length ? `No: ${block.join('; ')}.` : `Yes (the ${pl.build === 'w32' ? '32-bit-memory' : 'memory64'} kernel${p.webgpu ? ', WebGPU available for ?gpu=1' : ''}).`;
document.getElementById('verdict').className = block.length ? 'bad' : 'ok';
window.compatResult = { page: p, plan: pl, worker: w, blockers: block };
