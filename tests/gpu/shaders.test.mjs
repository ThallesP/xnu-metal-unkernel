// Pixels of AirWgsl's WGSL on the host GPU path against the Mac's own Metal, for shader features whose lowering
// this project added or changed (patches/airwgsl/airwgsl-xnu-wasm-gaps.patch): the same MSL (shaders.metal), drawn
// by Metal (shaders-native.m) and, as a metallib, by host/gpu.mjs on Dawn. macOS with clang; no boot.
//   node --test tests/gpu/shaders.test.mjs      (XNU_AIRWGSL: the wasm; XNU_WEBGPU_PKG: Dawn's node_modules)
// Known differences are listed as such and must stay differences (a fix must move them up).
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createRequire } from 'node:module';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { createGpu } from '../../host/gpu.mjs';

const here = path.dirname(fileURLToPath(import.meta.url)), root = path.join(here, '..', '..'), dir = fs.mkdtempSync(path.join(os.tmpdir(), 'shaders-'));
const { create, globals } = createRequire(path.resolve(process.env.XNU_WEBGPU_PKG ?? path.join(root, 'work/gpu-node/node_modules')) + '/')('webgpu');
Object.assign(globalThis, globals);
const airwgsl = fs.readFileSync(process.env.XNU_AIRWGSL ?? path.join(root, 'work/m2w/target-js/wasm32-unknown-unknown/release/airwgsl_js.wasm'));
const cc = (src, out, ...f) => execFileSync('clang', ['-fobjc-arc', '-O1', ...f, '-framework', 'Foundation', '-o', path.join(dir, out), src], { stdio: ['ignore', 'inherit', 'ignore'] });
cc(path.join(here, 'shaders-native.m'), 'native', '-framework', 'Metal');
cc(path.join(root, 'gpu/metal2webgpu/tools/msl2metallib.m'), 'msl2metallib');
const src = path.join(here, 'shaders.metal'), lib = path.join(dir, 's.metallib');
execFileSync(path.join(dir, 'msl2metallib'), [src, lib]);
// levels of noise, each unlike the others
const levels = [8, 4, 2, 1].map((w, k) => Uint8Array.from({ length: w * w * 4 }, (_, i) => ((i + 1) * 2654435761 >>> (8 + k)) & 255));
fs.writeFileSync(path.join(dir, 't.raw'), Buffer.concat(levels));

const NEAR = 0, LIN = 1, MIP = { none: 0, near: 1, lin: 2 }, EDGE = 0, REPEAT = 2, ZERO = 4;   // MTLSamplerDescriptor's numbers
//    function, min, mag, mip, address, normalized coordinates, largest difference allowed (of 1.0; null: known to differ)
const CASES = [
  ['pc', NEAR, NEAR, 0, EDGE, 1, 0], ['pch', NEAR, NEAR, 0, EDGE, 1, 0],
  ['norm', LIN, LIN, MIP.none, EDGE, 1, 1 / 200], ['norm', LIN, LIN, MIP.none, REPEAT, 1, 1 / 200], ['norm', NEAR, NEAR, MIP.none, ZERO, 1, 0],
  ['norm', LIN, LIN, MIP.none, ZERO, 1, 1 / 200],
  ['pixel', NEAR, NEAR, MIP.none, EDGE, 0, 0], ['pixel', LIN, LIN, MIP.none, EDGE, 0, 1 / 200], ['pixel', LIN, LIN, MIP.none, ZERO, 0, 1 / 200],
  ['half4t', LIN, LIN, MIP.none, ZERO, 1, 1 / 200], ['rd', NEAR, NEAR, 0, EDGE, 1, 0],
  ['lvl0', LIN, LIN, MIP.lin, ZERO, 1, 1 / 200], ['lvl1', LIN, LIN, MIP.near, ZERO, 1, 1 / 200], ['lvl1', LIN, LIN, MIP.lin, EDGE, 1, 1 / 200],
  ['cpixel', NEAR, NEAR, 0, EDGE, 1, 1 / 200], ['crepeat', NEAR, NEAR, 0, EDGE, 1, 1 / 200],
  ['lvlh', LIN, LIN, MIP.lin, ZERO, 1, null],      // between levels: the fetch path takes the nearest one
  ['mini', LIN, LIN, MIP.lin, ZERO, 1, null],      // an implicit level: the fetch path takes level 0
];
const want = execFileSync(path.join(dir, 'native'), [src, path.join(dir, 't.raw')], { input: CASES.map((c) => c.slice(0, 6).join(' ')).join('\n') + '\n', maxBuffer: 1 << 26 });

const mem = new ArrayBuffer(64 << 20), dv = new DataView(mem), u8 = new Uint8Array(mem), A = 1 << 20, logs = [];
dv.setUint32(A, 0x4757324d, true); dv.setUint32(A + 4, 1, true);
let heap = A + 4096, seq = 0n, ids = 100;
const alloc = (n) => { const p = heap; heap += Math.ceil(n / 256) * 256; return p; };
const g = await createGpu({ gpu: create([]), memory: () => mem, airwgsl, log: (s) => logs.push(s) });
const u64 = (x) => { const b = Buffer.alloc(8); b.writeBigUInt64LE(BigInt(x)); return b; };
const f64 = (x) => { const b = Buffer.alloc(8); b.writeDoubleLE(x); return b; };
const f32 = (x) => { const b = Buffer.alloc(8); b.writeFloatLE(x); return b; };   // a float has an 8-byte word (m2w_guest.c putf)
const str = (s) => { const b = Buffer.from(s); return Buffer.concat([u64(b.length), b, Buffer.alloc((8 - b.length % 8) % 8)]); };
async function cmd(...cmds) {
  const b = Buffer.concat(cmds.map(([op, ...f]) => { const body = Buffer.concat(f.map((x) => (Buffer.isBuffer(x) ? x : u64(x)))), h = Buffer.alloc(8); h.writeUInt32LE(op, 0); h.writeUInt32LE(8 + body.length, 4); return Buffer.concat([h, body]); }));
  const p = alloc(b.length); u8.set(b, p); const errs = dv.getBigUint64(A + 24, true), n = logs.length;
  g.submit(BigInt(p), BigInt(b.length), BigInt(A), ++seq); await g.idle(); await g.device.queue.onSubmittedWorkDone();
  const bad = logs.slice(n).filter((l) => /error|refused|op \d/i.test(l));
  assert.ok(dv.getBigUint64(A + 24, true) === errs && !bad.length, bad.join('\n'));
}
const put = (b) => { const p = alloc(b.length); u8.set(b, p); return p; };
const bytes = fs.readFileSync(lib), reply = alloc(65536);
await cmd([9, 1, put(bytes), bytes.length, reply, 65536], [10, 2, 1, str('vs'), 0], [3, 3, 2, 70, 8, 8, 1, 4, 1, 1, 1, 0, 0]);
for (const [k, l] of levels.entries()) { const w = 8 >> k; await cmd([6, 3, 0, 0, 0, w, w, 1, k, 0, w * 4, 0, put(l)]); }
test.after(() => { fs.rmSync(dir, { recursive: true, force: true }); setTimeout(() => process.exit(process.exitCode ?? 0), 50); });
for (const [k, [fn, mn, mg, mp, ad, nc, tol]] of CASES.entries()) {
  test(`${fn} min ${mn} mag ${mg} mip ${mp} address ${ad} ${nc ? 'normalized' : 'pixel'}${tol === null ? ' (known difference)' : ''}`, async () => {
    const [f, s, p, t] = [ids++, ids++, ids++, ids++], out = alloc(16 * 16 * 16);
    const color = [125, 0, 0, 0, 1, 0, 1, 0, 15], none = [0, 0, 0, 0, 1, 0, 1, 0, 15];
    await cmd([10, f, 1, str(fn), 0], [8, s, mn, mg, mp, ad, ad, ad, 1, 0, f32(0), f32(1000), nc], [3, t, 2, 125, 16, 16, 1, 1, 1, 1, 4, 0, 0],
      [12, p, 2, f, 1, ...color, ...Array(7).fill(none).flat(), 0, 0, 1, 0, 0],
      [20, 1, t, 0, 0, 2, 1, f64(0), f64(0), f64(0), f64(0), 0, 0, 0, f64(1)], [21, p], [24, 1, 0, 3], [25, 1, 0, s], [28, 3, 0, 3, 1, 0], [30],
      [7, t, 0, 0, 0, 16, 16, 1, 0, 0, 256, 0, out]);
    const a = new Float32Array(want.buffer.slice(want.byteOffset + k * 4096, want.byteOffset + (k + 1) * 4096)), b = new Float32Array(mem.slice(out, out + 4096));
    let worst = 0, at = 0;
    for (let i = 0; i < 1024; i++) { const d = Math.abs(a[i] - b[i]); if (!(d <= worst)) { worst = d; at = i; } }
    const say = `largest difference ${worst.toFixed(4)} at pixel ${(at >> 2) % 16},${at >> 6} channel ${at & 3}: Metal ${a[at]}, host ${b[at]}`;
    if (tol === null) assert.ok(worst > 1 / 200, `no longer differs (${say}): move it up`);
    else assert.ok(worst <= tol, say);
  });
}
