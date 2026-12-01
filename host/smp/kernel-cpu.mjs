// The Worker of a further CPU: an instance of the kernel (xnu-cpu.wasm: memory imported, no data) and of kwemu
// (kwemu-cpu.wasm) on CPU 0's memory; it waits for xnu_host.cpu_start, then runs its own fiber loop.
import { createKernel } from '../kernel.mjs';

export async function run({ cpu, ncpus, memory, shared, kernel, kwemu, env, log }) {
  let print = log;
  if (typeof process !== 'undefined' && process.versions?.node) { const fs = await import('node:fs'); print = (s) => fs.writeSync(2, `[cpu${cpu}] ${s}`); }
  const k = await createKernel({ kernel, kwemu, env: { ...env, XNU_BOOTARGS: undefined, XNU_BOOTARGS_DROP: undefined, XNU_POKE: undefined, XNU_TIMEOUT: '0' }, print, smp: { cpu, ncpus, memory, shared } });
  try {
    k.smp.waitForStart();
    return String(await k.boot());
  } finally { k.smp.died(); }
}
