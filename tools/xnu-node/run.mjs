// Load the linked XNU wasm64 module in Node and call into it.
//   node --experimental-wasm-memory64 tools/xnu-node/run.mjs xnu.wasm [--boot]
// Node's V8 needs a 32-bit function table: link objects built by LLVM <= 18
// (LLVM 19+ emits table64 for wasm64), see tools/xnu-link/stub_link.sh.
//
// It calls a few self-contained kernel routines (libkern, osfmk printf), then,
// with --boot, kernel_bootstrap() until the first machine-layer stub.
import fs from 'node:fs';
import { makeSysregs } from './sysregs.mjs';
import { funcSigs, SIG_CODES } from './wasmsig.mjs';
Error.stackTraceLimit = 64;

const path = process.argv[2];
const boot = process.argv.includes('--boot');
// --ramdisk FILE: the root device (with mockfs, a Mach-O run as /sbin/launchd)
const rdi = process.argv.indexOf('--ramdisk');
const ramdisk = rdi > 0 ? fs.readFileSync(process.argv[rdi + 1]) : null;
// --disk FILE: the host disk (port/bsd-wasm/wasm_disk.c, root with rd=wd0).
// A GPT disk image (hdiutil UDRW/raw) exposes its first HFS+ partition;
// otherwise the whole file is the volume. XNU_DISK_RO=1: read-only.
const dki = process.argv.indexOf('--disk');
const disk = dki > 0 ? openDisk(process.argv[dki + 1]) : null;
function openDisk(file) {
  const ro = !!process.env.XNU_DISK_RO;
  const fd = fs.openSync(file, ro ? 'r' : 'r+');
  let base = 0, size = fs.fstatSync(fd).size;
  const hdr = Buffer.alloc(512);
  fs.readSync(fd, hdr, 0, 512, 512);
  if (hdr.toString('latin1', 0, 8) === 'EFI PART') {
    const entLba = Number(hdr.readBigUInt64LE(72)), n = hdr.readUInt32LE(80), esz = hdr.readUInt32LE(84);
    const ents = Buffer.alloc(n * esz);
    fs.readSync(fd, ents, 0, ents.length, entLba * 512);
    const HFS = Buffer.from('005346480000aa11aa1100306543ecac', 'hex');  // 48465300-0000-11AA-AA11-00306543ECAC
    let found = false;
    for (let i = 0; i < n && !found; i++) {
      const e = ents.subarray(i * esz, (i + 1) * esz);
      if (!e.subarray(0, 16).equals(HFS)) continue;
      const first = Number(e.readBigUInt64LE(32)), last = Number(e.readBigUInt64LE(40));
      base = first * 512; size = (last - first + 1) * 512; found = true;
    }
    if (!found) throw new Error(`${file}: GPT without an HFS+ partition`);
    console.log(`disk: ${file}: GPT, HFS+ partition at ${base}, ${size >> 20} MiB`);
  } else {
    console.log(`disk: ${file}: ${size >> 20} MiB`);
  }
  return { fd, base, size, ro };
}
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
class FiberRestart { constructor(to) { this.to = to; } }
let fiberPending = null;
let sigs = null;
let idleSpins = 0;
let seed = Number(process.env.XNU_SEED ?? 1);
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
  // returns 1 when the write leaves an unmasked interrupt pending: the
  // caller (port/raw/wasm_sysreg.c) then takes it (wasm_intr.c)
  wsr64(regPtr, v) { sysregs.write(cstr(regPtr), v); return sysregs.pending() ? 1 : 0; },
  intr_pending() { return sysregs.pending(); },
  ramdisk_size() { return BigInt(ramdisk ? ramdisk.length : 0); },
  ramdisk_read(dst, off, len) {
    new Uint8Array(mem.buffer, Number(dst), Number(len)).set(ramdisk.subarray(Number(off), Number(off) + Number(len)));
  },
  disk_size() { return BigInt(disk ? disk.size : 0); },
  disk_readonly() { return disk && disk.ro ? 1 : 0; },
  disk_read(dst, off, len) {
    if (!disk || off + len > BigInt(disk.size)) return 1;
    const b = new Uint8Array(mem.buffer, Number(dst), Number(len));
    return fs.readSync(disk.fd, b, 0, b.length, disk.base + Number(off)) === b.length ? 0 : 1;
  },
  disk_write(src, off, len) {
    if (!disk || disk.ro || off + len > BigInt(disk.size)) return 1;
    const b = new Uint8Array(mem.buffer, Number(src), Number(len));
    return fs.writeSync(disk.fd, b, 0, b.length, disk.base + Number(off)) === b.length ? 0 : 1;
  },
  irq_set(level) { sysregs.setIrq(level); return sysregs.pending() ? 1 : 0; },
  console_write(buf, len) {
    let t = dec.decode(new Uint8Array(mem.buffer, Number(buf), Number(len)));
    // XNU_TS=1: stamp each console line with host milliseconds (timing guests)
    if (process.env.XNU_TS) t = t.replace(/(^|\n)(?=.)/g, (m) => `${m}[${performance.now().toFixed(0)} ms] `);
    process.stdout.write(t);
  },
  abstime() { return sysregs.counter(); },  // 24 MHz
  console_read() { return -1; },
  fiber_switch(from, to) {
    if (ex.asyncify_get_state() === 2) { ex.asyncify_stop_rewind(); return; }   // resumed
    new DataView(mem.buffer).setBigUint64(Number(from) + 16, ex.__stack_pointer.value, true);
    fiberPending = to;
    ex.asyncify_start_unwind(from);
  },
  fiber_restart(to) { throw new FiberRestart(to); },
  // Signature class of the function behind a C function pointer (a table index).
  fn_sig(idx) {
    sigs ??= funcSigs(bytes);
    const f = ex.__indirect_function_table.get(Number(idx));
    if (!f) return 0;
    return SIG_CODES[sigs[Number(f.name)]] ?? 0;
  },
  // entropy: deterministic (seeded) unless XNU_RANDOM=1, so boots reproduce
  random_bytes(buf, len) {
    const out = new Uint8Array(mem.buffer, Number(buf), Number(len));
    if (process.env.XNU_RANDOM) { crypto.getRandomValues(out); return; }
    for (let i = 0; i < out.length; i++) { seed = (seed * 1103515245 + 12345) >>> 0; out[i] = seed >>> 24; }
  },
  // user address spaces: the CPU emulator's page-table root and TLB (kwemu, later)
  user_set_root(root) { if (process.env.XNU_TRACE_MMU) console.log(`[mmu] root 0x${root.toString(16)}`); },
  user_tlb_flush(root, s, e) { if (process.env.XNU_TRACE_MMU) console.log(`[mmu] flush 0x${root.toString(16)} [0x${s.toString(16)}, 0x${e.toString(16)})`); },
  // TLB maintenance (arm64/tlb.h): nothing to do until user pmaps exist in kwemu
  tlbi(opPtr, operand) { if (process.env.XNU_TRACE_TLBI) console.log(`[tlbi] ${cstr(opPtr)} 0x${BigInt.asUintN(64, operand).toString(16)}`); },
  backtrace() {
    const frames = String(new Error().stack).split('\n').slice(2)
      .filter((l) => l.includes('wasm-function')).map((l) => l.trim().replace(/^at xnu\.wasm\.| \(wasm:.*$/g, ''));
    console.log('  wasm backtrace: ' + frames.slice(0, 40).join(' < '));
  },
  // WFE/WFI: wait for an interrupt (Node: skip the clock to the timer)
  wfe() { if (!sysregs.idle()) idleSpins++; return sysregs.pending() ? 1 : 0; },
};
// User mode runs on kwemu, a second module over the kernel's memory
// (tools/xnu-node/boot-iter.sh links it next to the kernel as kwemu.wasm).
let kw = null;
const KW_FNS = ['kw_cpu_init', 'kw_run', 'kw_set_pgd', 'kw_flush_tlb_all', 'kw_flush_tlb_range',
  'kw_clear_reservation', 'kw_abi_version', 'kw_set_pac_keys', 'kw_set_tpidrro', 'kw_set_isa', 'kw_isa_supported'];
const kwemu = Object.fromEntries(KW_FNS.map((n) => [n, (...a) => {
  if (!kw) throw new Error(`kwemu not loaded (${n}): put kwemu.wasm next to the kernel or set KWEMU_WASM`);
  return kw.exports[n](...a);
}]));
const { instance } = await WebAssembly.instantiate(bytes, { xnu_host: host, kwemu });
const ex = instance.exports;
mem = ex.memory;
{
  const kwPath = process.env.KWEMU_WASM ?? path.replace(/[^/]*$/, 'kwemu.wasm');
  if (fs.existsSync(kwPath)) {
    kw = (await WebAssembly.instantiate(fs.readFileSync(kwPath), { env: { memory: mem } })).instance;
    console.log(`kwemu: ${kwPath}, ABI ${kw.exports.kw_abi_version()}`);
  }
}
// XNU_BOOTARGS: appended to the kernel's built-in boot-args
// (port/osfmk-wasm/wasm_init.c xnu_wasm_boot_args), e.g. wasm_user_trace=1
if (process.env.XNU_BOOTARGS && ex.xnu_wasm_boot_args) {
  const at = Number(ex.xnu_wasm_boot_args.value), u8b = new Uint8Array(mem.buffer);
  let e = at; while (u8b[e]) e++;
  const add = new TextEncoder().encode(' ' + process.env.XNU_BOOTARGS + '\0');
  if (e - at + add.length > 1024) throw new Error('XNU_BOOTARGS too long');
  u8b.set(add, e);
}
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
  if (ex.asyncify_start_unwind && ex.xnu_wasm_fiber_entry) tryCall('xnu_wasm_start() [fibers]', () => fiberLoop());
  else if (ex.xnu_wasm_start) tryCall('xnu_wasm_start()', () => ex.xnu_wasm_start());
  else if (ex.kernel_bootstrap) tryCall('kernel_bootstrap()', () => ex.kernel_bootstrap());
}

// Kernel threads as fibers (port/osfmk-wasm/wasm_cswitch.c). struct wasm_fiber:
//   0 as_cur, 8 as_end (Asyncify save area), 16 sp, 24 state, 28 mode
// fiber_switch(from, to): unwind the current wasm stack into `from` (Asyncify),
// then run `to`: rewind its saved stack, or start it fresh in
// xnu_wasm_fiber_entry(). fiber_restart(to): abandon the current stack (throw
// through it) and run `to`.
function fiberLoop() {
  const view = () => new DataView(mem.buffer);
  let next = () => ex.xnu_wasm_start();
  let switches = 0;
  const limit = Number(process.env.XNU_TIMEOUT ?? 120) * 1000, t0 = performance.now();
  for (;;) {
    if (performance.now() - t0 > limit) return `stopped after ${limit / 1000} s (XNU_TIMEOUT), ${switches} switches`;
    let to = null;
    try {
      next();
      if (ex.asyncify_get_state() !== 1) return `kernel returned to the host after ${switches} switches`;
      ex.asyncify_stop_unwind();
      to = fiberPending; fiberPending = null;
    } catch (e) {
      if (!(e instanceof FiberRestart)) throw e;
      to = e.to;
    }
    switches++;
    const v = view();
    ex.__stack_pointer.value = v.getBigUint64(Number(to) + 16, true);
    const state = v.getUint32(Number(to) + 24, true);
    if (process.env.XNU_TRACE_FIBERS) console.log(`[fiber] -> 0x${to.toString(16)} ${state === 1 ? 'rewind' : 'fresh'} sp 0x${ex.__stack_pointer.value.toString(16)}`);
    if (state === 1) ex.asyncify_start_rewind(to);
    next = () => ex.xnu_wasm_fiber_entry(to);
  }
}
if (calls.length) console.log(`machine-layer stubs hit: ${[...new Set(calls)].join(', ')}`);
