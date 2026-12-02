// The host GPU's own Worker, for a kernel on several CPUs (host/smp/gpu-channel.mjs): it makes the GPU calls the CPUs ask
// for from its event loop, which nothing else blocks, so read-backs complete and the canvas shows frames.
// Messages in: { type: 'start', gpu: { airwgslUrl, canvas, cacheUrl }, env, sab }, { type: 'memory', memory },
// { type: 'gpuStats' }. Out: { type: 'ready', translator }, { type: 'failed', message }, { type: 'print', text } and, for
// the page, status, gpuFrame, gpuStats.
import { startHostGpu } from './gpu-host.mjs';
import { serveGpu } from '../host/smp/gpu-channel.mjs';

const post = (m) => self.postMessage(m);
let pending = '';
const flush = () => { if (pending) { post({ type: 'print', text: pending }); pending = ''; } };
const print = (s) => { pending += s; if (pending.length > 4096 || s.includes('\n')) flush(); };
let memory = null, h = null;
self.onmessage = async ({ data: m }) => {
  if (m.type === 'memory') { memory = m.memory; return; }
  if (m.type === 'gpuStats') { post({ type: 'gpuStats', stats: h?.stats() ?? null }); return; }
  if (m.type !== 'start') return;
  try {
    h = await startHostGpu({ opts: m.gpu, env: m.env, post, print, flush, memory: () => memory.buffer });
    post({ type: 'ready', translator: h.translator });
    await serveGpu(m.sab, h.gpu, (t) => print(t + '\n'));
  } catch (e) { flush(); post({ type: 'failed', message: String(e?.stack ?? e) }); }
};
