// Machine snapshots for the Node runner (run.mjs --snapshot-save / --snapshot-load):
// boot multi-user once, then resume at its prompt in seconds for each test.
// What is saved is host/kernel.mjs capture(): linear memory (only its non-zero
// 64 KiB chunks, zstd), the fiber to run next, the system registers and the
// clock, the entropy seed; plus `extra` (run.mjs: the console tail, so the
// first --input line goes out at once). The disk is saved next to it as
// FILE.disk, an APFS clone (cp -c) of the running image taken at the same
// moment: the kernel's own buffer cache is in memory, so memory + disk agree.
// A restore clones FILE.disk onto the --disk path (each run starts from the
// saved disk) and must use the same xnu.wasm and kwemu.wasm (checked).
// Not restored: network connections (a new NetStack; the guest's TCP sessions
// are gone, its addresses and routes stay) and kwemu's JIT code (recompiled).
import fs from 'node:fs';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';

const CHUNK = 64 << 10, RUN_MAX = 64 << 20, MAGIC = 'XNUWSNP1';
const zero = Buffer.alloc(CHUNK);
const zopts = { params: { [zlib.constants.ZSTD_c_compressionLevel]: 1 } };

export const fileHash = (buf) => crypto.createHash('sha256').update(buf).digest('hex').slice(0, 16);

// state: { meta, memory: Uint8Array }; diskFile: the image the kernel runs on
export function saveSnapshot(file, state, { diskFile = null, extra = {} } = {}) {
  const t0 = performance.now();
  const mem = Buffer.from(state.memory.buffer, state.memory.byteOffset, state.memory.byteLength);
  const runs = [], parts = [];
  let raw = 0, packed = 0;
  for (let off = 0; off < mem.length;) {
    if (mem.subarray(off, off + CHUNK).equals(zero.subarray(0, Math.min(CHUNK, mem.length - off)))) { off += CHUNK; continue; }
    let end = off + CHUNK;
    while (end < mem.length && end - off < RUN_MAX && !mem.subarray(end, end + CHUNK).equals(zero.subarray(0, Math.min(CHUNK, mem.length - end)))) end += CHUNK;
    end = Math.min(end, mem.length);
    const z = zlib.zstdCompressSync(mem.subarray(off, end), zopts);
    runs.push([off, end - off, z.length]); parts.push(z);
    raw += end - off; packed += z.length;
    off = end;
  }
  // kwemu's JIT modules: [u32 slot][u32 length][bytes]..., one zstd blob
  let jit = null;
  if (state.jit?.length) {
    const recs = [];
    for (const [slot, bytes] of state.jit) {
      const h = Buffer.alloc(8); h.writeUInt32LE(slot >>> 0, 0); h.writeUInt32LE(bytes.length, 4);
      recs.push(h, Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength));
    }
    const z = zlib.zstdCompressSync(Buffer.concat(recs), zopts);
    jit = { count: state.jit.length, zLen: z.length };
    parts.push(z); packed += z.length;
  }
  const header = Buffer.from(JSON.stringify({ ...state.meta, runs, jit, extra }));
  const len = Buffer.alloc(4); len.writeUInt32LE(header.length);
  const fd = fs.openSync(file + '.part', 'w');
  fs.writeSync(fd, Buffer.from(MAGIC)); fs.writeSync(fd, len); fs.writeSync(fd, header);
  for (const p of parts) fs.writeSync(fd, p);
  fs.closeSync(fd);
  fs.renameSync(file + '.part', file);
  if (diskFile) {
    fs.rmSync(file + '.disk', { force: true });
    execFileSync('cp', ['-c', diskFile, file + '.disk']);
  }
  return { ms: performance.now() - t0, raw, packed, runs: runs.length };
}

export function readSnapshotHeader(file) {
  const fd = fs.openSync(file, 'r');
  const head = Buffer.alloc(12);
  fs.readSync(fd, head, 0, 12, 0);
  if (head.subarray(0, 8).toString() !== MAGIC) throw new Error(`${file}: not a snapshot`);
  const hlen = head.readUInt32LE(8);
  const hb = Buffer.alloc(hlen);
  fs.readSync(fd, hb, 0, hlen, 12);
  fs.closeSync(fd);
  return { meta: JSON.parse(hb.toString()), dataAt: 12 + hlen };
}

// the saved JIT modules ([slot, bytes] pairs), or null
export function readSnapshotJit(file, { meta, dataAt }) {
  if (!meta.jit) return null;
  const at = dataAt + meta.runs.reduce((a, r) => a + r[2], 0);
  const fd = fs.openSync(file, 'r');
  const z = Buffer.alloc(meta.jit.zLen);
  fs.readSync(fd, z, 0, z.length, at);
  fs.closeSync(fd);
  const d = zlib.zstdDecompressSync(z), out = [];
  for (let p = 0; p < d.length;) {
    const slot = d.readUInt32LE(p), len = d.readUInt32LE(p + 4);
    out.push([slot, new Uint8Array(d.buffer, d.byteOffset + p + 8, len)]);
    p += 8 + len;
  }
  return out;
}

// for createKernel().restore(meta, writeMemory)
export function snapshotWriter(file, { meta, dataAt }) {
  return (u8) => {
    const fd = fs.openSync(file, 'r');
    let pos = dataAt;
    for (const [off, rawLen, zLen] of meta.runs) {
      const z = Buffer.alloc(zLen);
      fs.readSync(fd, z, 0, zLen, pos); pos += zLen;
      const d = zlib.zstdDecompressSync(z);
      if (d.length !== rawLen) throw new Error(`snapshot run at 0x${off.toString(16)}: ${d.length} bytes, expected ${rawLen}`);
      u8.set(d, off);
    }
    fs.closeSync(fd);
  };
}

// the saved disk onto `diskFile` (a clone: instant, no space until written)
export function restoreDisk(file, diskFile) {
  if (!fs.existsSync(file + '.disk')) return false;
  fs.rmSync(diskFile, { force: true });
  execFileSync('cp', ['-c', file + '.disk', diskFile]);
  return true;
}
