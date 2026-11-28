// Load the linked XNU wasm64 module in Node and call into it.
//   node --experimental-wasm-memory64 tools/xnu-node/run.mjs xnu.wasm [--boot]
// Node's V8 needs a 32-bit function table: link objects built by LLVM <= 18
// (LLVM 19+ emits table64 for wasm64), see tools/xnu-link/stub_link.sh.
//
// It calls a few self-contained kernel routines (libkern, osfmk printf), then,
// with --boot, kernel_bootstrap() until the first machine-layer stub.
import fs from 'node:fs';
import { makeSysregs } from './sysregs.mjs';

const path = process.argv[2];
const boot = process.argv.includes('--boot');
const bytes = fs.readFileSync(path);
let mem;
const dec = new TextDecoder();
const cstr = (p) => {
  const u8 = new Uint8Array(mem.buffer);
  let e = Number(p);
  while (u8[e]) e++;
  return dec.decode(u8.subarray(Number(p), e));
};
class Unimplemented extends Error {}
const now24MHz = () => performance.now() * 24000;
const sysregs = makeSysregs({ now24MHz, trace: !!process.env.XNU_TRACE_SYSREG });
const calls = [];
const host = {
  unimplemented(namePtr) {
    const name = cstr(namePtr);
    calls.push(name);
    throw new Unimplemented(name);
  },
  trap(code, fatal) {
    throw new Error(`XNU trap 0x${code.toString(16)}${fatal ? ' (fatal)' : ''}`);
  },
  rsr64(regPtr) { return sysregs.read(cstr(regPtr)); },
  wsr64(regPtr, v) { sysregs.write(cstr(regPtr), v); },
  console_write(buf, len) {
    process.stdout.write(dec.decode(new Uint8Array(mem.buffer, Number(buf), Number(len))));
  },
  abstime() { return BigInt(Math.floor(now24MHz())); },  // 24 MHz
  console_read() { return -1; },
  random_bytes(buf, len) { crypto.getRandomValues(new Uint8Array(mem.buffer, Number(buf), Number(len))); },
  // user address spaces: the CPU emulator's page-table root and TLB (kwemu, later)
  user_set_root(root) { if (process.env.XNU_TRACE_MMU) console.log(`[mmu] root 0x${root.toString(16)}`); },
  user_tlb_flush(root, s, e) { if (process.env.XNU_TRACE_MMU) console.log(`[mmu] flush 0x${root.toString(16)} [0x${s.toString(16)}, 0x${e.toString(16)})`); },
  // TLB maintenance (arm64/tlb.h): nothing to do until user pmaps exist in kwemu
  tlbi(opPtr, operand) { if (process.env.XNU_TRACE_TLBI) console.log(`[tlbi] ${cstr(opPtr)} 0x${BigInt.asUintN(64, operand).toString(16)}`); },
  backtrace() {
    const frames = String(new Error().stack).split('\n').slice(2)
      .filter((l) => l.includes('wasm-function')).map((l) => l.trim().replace(/^at xnu\.wasm\.| \(wasm:.*$/g, ''));
    console.log('  wasm backtrace: ' + frames.slice(0, 24).join(' < '));
  },
  wfe() {},
};
const { instance } = await WebAssembly.instantiate(bytes, { xnu_host: host });
const ex = instance.exports;
mem = ex.memory;
console.log(`instantiated: ${Object.keys(ex).length} exports, memory ${(mem.buffer.byteLength / 2 ** 20).toFixed(1)} MiB`);

// scratch space: grow memory by one page and use it
const scratch = BigInt(mem.grow(1)) * 65536n;
const u8 = () => new Uint8Array(mem.buffer);
const put = (off, s) => { const b = new TextEncoder().encode(s + '\0'); u8().set(b, Number(scratch + BigInt(off))); return scratch + BigInt(off); };

const tryCall = (label, f) => {
  try { console.log(`${label} -> ${f()}`); }
  catch (e) {
    console.log(`${label} -> ${e instanceof Unimplemented ? "stub: " + e.message : e.message}`);
    if (process.env.XNU_STACK || !(e instanceof Unimplemented)) console.log(String(e.stack).split("\n").slice(1, 14).join("\n"));
  }
};

if (ex.crc32) tryCall('crc32(0, "hello", 5)', () => '0x' + (ex.crc32(0, put(0, 'hello'), 5n) >>> 0).toString(16));
if (ex.strtol) tryCall('strtol("-12345", NULL, 10)', () => ex.strtol(put(64, '-12345'), 0n, 10));
if (ex.OSKextParseVersionString) tryCall('OSKextParseVersionString("25.1.3b2")', () => ex.OSKextParseVersionString(put(128, '25.1.3b2')));
if (ex.snprintf) tryCall('snprintf(buf, 64, "Darwin Kernel %s", "25.0.0")', () => {
  // wasm C varargs: a pointer to an in-memory argument area (8-byte slots on wasm64)
  const fmt = put(256, 'Darwin Kernel %s');
  const arg = put(320, '25.0.0');
  const va = scratch + 512n;
  new DataView(mem.buffer).setBigUint64(Number(va), arg, true);
  const buf = scratch + 1024n;
  const n = ex.snprintf(buf, 64n, fmt, va);
  return `${n}, "${cstr(buf)}"`;
});
if (ex.version) tryCall('version[]', () => cstr(ex.version.value ?? ex.version));

if (boot) {
  if (ex.xnu_wasm_start) tryCall('xnu_wasm_start()', () => ex.xnu_wasm_start());
  else if (ex.kernel_bootstrap) tryCall('kernel_bootstrap()', () => ex.kernel_bootstrap());
}
if (calls.length) console.log(`machine-layer stubs hit: ${[...new Set(calls)].join(', ')}`);
