// The host GPU in a Worker of its own, for a kernel on several CPUs. host/gpu.mjs needs its thread's event loop: a
// read-back (mapAsync) completes there, and the canvas shows a frame only when that thread returns to it. CPU 0's Worker
// spends seconds at a time in the kernel (waiting for the kernel lock, idle, user code), so with the GPU there the guest
// polled a read-back that never finished and the display stopped. Here every CPU calls the GPU Worker directly (its calls
// are made under the kernel lock: one at a time) and the GPU Worker answers from its event loop (Atomics.waitAsync).
//
//   kernel side: const g = gpuChannel(sab, area, cpu)  ->  { present, surfaceCpu, submit, busy }   (createKernel's `gpu`)
//   GPU Worker:  serveGpu(sab, gpu)                    (gpu: host/gpu.mjs createGpu's object)
import { Rpc, rpcBuffer } from './rpc.mjs';

export const GPU_CALLS = ['present', 'surfaceCpu', 'submit'];
export const gpuChannelBuffer = rpcBuffer;

export function gpuChannel(sab, getArea, cpu, log) {
  const rpc = new Rpc(sab, GPU_CALLS, log, () => Atomics.notify(rpc.ctl, 0));
  const call = (id, a) => rpc.call(getArea(), id, a, cpu);
  return {
    present: (...a) => call(0, a) === 1,
    surfaceCpu: (...a) => call(1, a) === 1,
    submit: (...a) => { call(2, a); },
    busy: () => false,      // the GPU Worker's own event loop does that work: nothing for the kernel's loop to yield for
    rpc,
  };
}

export async function serveGpu(sab, gpu, log) {
  const rpc = new Rpc(sab, GPU_CALLS, log);
  const host = { present: (...a) => gpu.present(...a), surfaceCpu: (...a) => gpu.surfaceCpu(...a), submit: (...a) => { gpu.submit(...a); } };
  for (;;) {
    const s = Atomics.load(rpc.ctl, 0);
    if (s === 1) { rpc.serve(host); continue; }      // ASKED
    const w = Atomics.waitAsync(rpc.ctl, 0, s);
    if (w.async) await w.value;
  }
}
