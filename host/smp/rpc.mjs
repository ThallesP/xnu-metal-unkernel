// Host calls that only CPU 0's Worker can make (it owns the disk's sync handle, the GPU device, the network, the
// console). Another CPU that runs kernel code (so holds the kernel lock: one caller at a time) asks CPU 0 with
// XNU_SMP_RPC in its pending word and blocks; CPU 0 answers without the lock, wherever it is: kw_run returns, the wait
// for the lock and the idle wait end on the word's change (port/smp/xnu_smp.c, answer_unlocked()).
//
// CPU 0 must not sit in its event loop holding nothing else back: a Worker in `await` answers when its yield ends
// (serve() after each yield).
import { IRQ } from './layout.mjs';

const IDLE = 0, ASKED = 1, DONE = 2, THREW = 3;
const ARGS = 8, BYTES = 16 + 8 * (ARGS + 1) + 1024;
export const rpcBuffer = () => new SharedArrayBuffer(BYTES);

export class Rpc {
  // names: the calls, in the same order everywhere
  constructor(sab, names) {
    this.ctl = new Int32Array(sab, 0, 4);          // state, function, argument types (bit set: BigInt; bits 24..27 the count), result type
    this.val = new BigInt64Array(sab, 16, ARGS + 1);
    this.msg = new Uint8Array(sab, 16 + 8 * (ARGS + 1), 1024);
    this.names = names; this.calls = 0;
  }
  // a caller CPU's imports
  proxies(area) {
    return Object.fromEntries(this.names.map((n, id) => [n, (...a) => this.call(area, id, a)]));
  }
  call(area, id, a) {
    if (a.length > ARGS) throw new Error(`rpc ${this.names[id]}: ${a.length} arguments`);
    let types = a.length << 24;
    a.forEach((x, i) => {
      if (typeof x === 'bigint') { types |= 1 << i; this.val[i] = x; } else if (Number.isSafeInteger(x)) this.val[i] = BigInt(x); else throw new Error(`rpc ${this.names[id]}: argument ${x}`);
    });
    this.ctl[1] = id; this.ctl[2] = types;
    if (Atomics.compareExchange(this.ctl, 0, IDLE, ASKED) !== IDLE) throw new Error('rpc: two callers (a host call without the kernel lock)');
    area.raise(0, IRQ.RPC);
    Atomics.wait(this.ctl, 0, ASKED);
    const st = Atomics.load(this.ctl, 0), r = this.val[ARGS], t = this.ctl[3];
    const text = st === THREW ? new TextDecoder().decode(this.msg.slice(4, 4 + new DataView(this.msg.buffer, this.msg.byteOffset).getUint32(0, true))) : null;
    Atomics.store(this.ctl, 0, IDLE);
    if (text !== null) throw new Error(`rpc ${this.names[id]}: ${text}`);
    return t === 0 ? undefined : t === 1 ? r : Number(r);
  }
  // CPU 0: make the call that is waiting, if one is
  serve(host) {
    if (Atomics.load(this.ctl, 0) !== ASKED) return false;
    const n = this.names[this.ctl[1]], types = this.ctl[2], a = [];
    for (let i = 0; i < types >>> 24; i++) a.push(types & (1 << i) ? this.val[i] : Number(this.val[i]));
    let st = DONE;
    this.calls++;
    try {
      const r = host[n](...a);
      if (r === undefined) this.ctl[3] = 0;
      else if (typeof r === 'bigint') { this.ctl[3] = 1; this.val[ARGS] = r; } else { this.ctl[3] = 2; this.val[ARGS] = BigInt(r); }
    } catch (e) {
      const u = new TextEncoder().encode(String(e?.message ?? e)).subarray(0, 1000);
      new DataView(this.msg.buffer, this.msg.byteOffset).setUint32(0, u.length, true);
      this.msg.set(u, 4);
      st = THREW; this.error = e;                 // CPU 0 also ends (a halt, an error): its host decides
    }
    Atomics.store(this.ctl, 0, st);
    Atomics.notify(this.ctl, 0, 1);
    return true;
  }
}

// which of host/kernel.mjs's imports go to CPU 0; the rest is per CPU (registers, time, fibers) or pure
export const CPU0_CALLS = ['halt', 'ramdisk_size', 'ramdisk_read', 'disk_size', 'disk_readonly', 'disk_read', 'disk_write', 'console_write', 'console_read',
  'fb_present', 'fb_present_surface', 'fb_layer', 'surface_cpu', 'input_events', 'gpu_present', 'gpu_submit', 'net_mac', 'net_send', 'net_recv', 'random_bytes'];
