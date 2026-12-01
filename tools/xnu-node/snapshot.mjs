// Machine snapshots for the Node runner (run.mjs --snapshot-save / --snapshot-load): boot once, resume in seconds.
// What is saved is host/kernel.mjs capture(): linear memory (only its non-zero 64 KiB chunks, zstd), the fiber to run next, the
// system registers and the clock, kwemu's JIT modules; plus `extra` (run.mjs: the console tail, the TCP connections) and `stamp`
// (the kernel, kwemu, host code and machine it belongs to; compared field by field on load).
//
// The disk and the memory must be of one moment (the kernel's buffer cache and the mounted file system are in memory):
//   clone   (default): FILE.<id>.disk, an APFS clone (cp -c) of the image, beside FILE; a load clones it onto --disk. Reusable (tests).
//   inplace: the image itself, as it was left. FILE holds its stamp (inode, size, mtime, ctime, a hash of the parts every mount
//            writes: the HFS+ volume header and journal); any other disk is refused, and a load deletes FILE
//            before the guest runs (once only: the first write makes it stale). A crash after that is a normal boot.
//
// One file, written beside and renamed, so a kill at any point leaves the old snapshot, the new one, or none:
//   "XNUWSNP1", u32 header length, header JSON, the memory runs (zstd), the JIT blob (zstd), the host GPU's state (gpustate.mjs: JSON and
//   blobs, each zstd), sha256 of all that (32 bytes)
// openSnapshot() checks everything (hash, stamp, disk) before anything is changed; a problem is { refused: why }.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { stampMismatch } from '../../host/snapshot.mjs';
import { hfsVolume } from '../../host/kernel.mjs';

const CHUNK = 64 << 10, RUN_MAX = 64 << 20, MAGIC = 'XNUWSNP1', SUM = 32;
const zopts = { params: { [zlib.constants.ZSTD_c_compressionLevel]: 1 } };

export const fileHash = (buf) => crypto.createHash('sha256').update(buf).digest('hex').slice(0, 16);

function writeAll(fd, buf) { for (let at = 0; at < buf.length;) at += fs.writeSync(fd, buf, at, buf.length - at); }
function readAt(fd, len, pos) {
  const b = Buffer.alloc(len);
  for (let at = 0; at < len;) {
    const n = fs.readSync(fd, b, at, len - at, pos + at);
    if (n <= 0) throw new Error('the file ends early');
    at += n;
  }
  return b;
}
function syncPath(p) { const fd = fs.openSync(p, 'r'); try { fs.fsyncSync(fd); } finally { fs.closeSync(fd); } }
const dirOf = (file) => path.dirname(path.resolve(file));
const diskName = (file, id) => `${file}.${id}.disk`;

// the host code a fiber's saved state and the meta depend on
export function hostHash() {
  const h = crypto.createHash('sha256');
  for (const f of ['../../host/kernel.mjs', '../../host/sysregs.mjs', '../../host/wasmsig.mjs', '../../host/gpu.mjs', '../../host/gpustate.mjs', '../../host/formats.mjs', '../../host/planes.mjs', '../../host/snapshot.mjs', './snapshot.mjs']) h.update(fs.readFileSync(new URL(f, import.meta.url)));
  return h.digest('hex').slice(0, 16);
}

// the parts of an image that a mount writes: the partition table's MiB, and the HFS+ volume's first 32 MiB (volume header, allocation
// file, journal) and last MiB (alternate header)
export function diskStamp(file) {
  const st = fs.statSync(file, { bigint: true }), size = Number(st.size), h = crypto.createHash('sha256');
  const fd = fs.openSync(file, 'r');
  try {
    const raw = { size, ro: true, read: (u8, pos) => fs.readSync(fd, u8, 0, u8.length, pos), write: () => 0 };
    const vol = hfsVolume(raw, file, () => {}), b = Buffer.alloc(1 << 20);
    const add = (dev, pos) => { const u8 = b.subarray(0, Math.max(0, Math.min(b.length, dev.size - pos))); if (u8.length && dev.read(u8, pos) !== u8.length) throw new Error('the disk ends early'); h.update(u8); };
    add(raw, 0);
    for (let pos = 0; pos < Math.min(vol.size, 32 << 20); pos += 1 << 20) add(vol, pos);
    add(vol, Math.max(0, vol.size - (1 << 20)));
  } finally { fs.closeSync(fd); }
  return { ino: String(st.ino), size: String(size), mtime: String(st.mtimeNs), ctime: String(st.ctimeNs), head: h.digest('hex').slice(0, 32) };
}

// a hash of a memory's contents: the [offset, length) runs that are not all zero (nonzeroRuns)
export function memoryHash(u8, runs = nonzeroRuns(u8)) {
  const h = crypto.createHash('sha256').update(JSON.stringify([u8.byteLength, runs]));
  for (const [off, len] of runs) h.update(u8.subarray(off, off + len));
  return h.digest('hex');
}

// a memory's 64 KiB chunks that are not zero, joined into runs of at most 64 MiB: [offset, length]
export function nonzeroRuns(u8) {
  const runs = [], w = new BigUint64Array(u8.buffer, u8.byteOffset, Math.floor(u8.byteLength / 8)), n = CHUNK / 8;
  const isZero = (off) => { const a = off / 8, e = Math.min(w.length, a + n); for (let i = a; i < e; i++) if (w[i] !== 0n) return false; return true; };
  for (let off = 0; off < u8.byteLength;) {
    if (isZero(off)) { off += CHUNK; continue; }
    let end = off + CHUNK;
    while (end < u8.byteLength && end - off < RUN_MAX && !isZero(end)) end += CHUNK;
    runs.push([off, Math.min(end, u8.byteLength) - off]);
    off = end;
  }
  return runs;
}

// state: { meta, memory: Uint8Array, jit }; diskFile: the image the kernel runs on (no writes may follow before the exit, inplace)
export function saveSnapshot(file, state, { diskFile = null, diskMode = 'clone', stamp = {}, extra = {} } = {}) {
  const t0 = performance.now(), id = crypto.randomBytes(6).toString('hex');
  const mem = Buffer.from(state.memory.buffer, state.memory.byteOffset, state.memory.byteLength);
  const nz = nonzeroRuns(state.memory), runs = [], parts = [];
  let raw = 0, packed = 0;
  for (const [off, n] of nz) {
    const z = zlib.zstdCompressSync(mem.subarray(off, off + n), zopts);
    runs.push([off, n, z.length]); parts.push(z);
    raw += n; packed += z.length;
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
  let gpu = null;
  if (state.gpu) {
    const t1 = performance.now();
    gpu = { sizes: [] };
    for (const b of [Buffer.from(state.gpu.json), ...state.gpu.blobs]) { const z = zlib.zstdCompressSync(b, zopts); gpu.sizes.push([b.length, z.length]); parts.push(z); packed += z.length; }
    gpu.ms = Math.round(performance.now() - t1);
  }
  const memSha = memoryHash(state.memory, nz);
  let disk = null;
  if (diskFile && diskMode === 'inplace') { syncPath(diskFile); disk = { mode: 'inplace', ...diskStamp(diskFile) }; }
  else if (diskFile) {
    syncPath(diskFile);
    const d = diskName(file, id);
    execFileSync('cp', ['-c', diskFile, d]);
    syncPath(d);
    disk = { mode: 'clone', ...diskStamp(d) };
  }
  const header = Buffer.from(JSON.stringify({ ...state.meta, id, memSha, runs, jit, gpu, planes: packPlanes(state.planes), disk, stamp, extra }));
  const len = Buffer.alloc(4); len.writeUInt32LE(header.length);
  const sum = crypto.createHash('sha256'), all = [Buffer.from(MAGIC), len, header, ...parts];
  const tmp = `${file}.${id}.part`, fd = fs.openSync(tmp, 'w');
  for (const p of all) { sum.update(p); writeAll(fd, p); }
  writeAll(fd, sum.digest());
  fs.fsyncSync(fd); fs.closeSync(fd);
  fs.renameSync(tmp, file);   // the commit
  syncPath(dirOf(file));
  sweep(file, id);
  return { ms: performance.now() - t0, raw, packed, runs: runs.length, memSha };
}

// what interrupted or older saves left beside FILE (keep: the id FILE names now)
function sweep(file, keep) {
  const dir = dirOf(file), base = path.basename(file), re = /^\.([0-9a-f]{12})\.(part|disk)$/;
  for (const f of fs.readdirSync(dir)) {
    const m = f.startsWith(base) && re.exec(f.slice(base.length));
    if (m && !(m[1] === keep && m[2] === 'disk')) fs.rmSync(path.join(dir, f), { force: true });
  }
}

// { meta, dataAt, file } of a snapshot that may be resumed here and now, or { refused: why }; changes nothing.
// stamp: this machine's; diskFile: the image it would run on (inplace: it must be the saved one, untouched).
export function openSnapshot(file, { stamp, diskFile = null }) {
  let fd;
  try { fd = fs.openSync(file, 'r'); } catch { return { refused: 'no snapshot' }; }
  try {
    const size = fs.fstatSync(fd).size;
    if (size < 12 + SUM) return { refused: 'not a snapshot (too short)' };
    const head = readAt(fd, 12, 0);
    if (head.subarray(0, 8).toString() !== MAGIC) return { refused: 'not a snapshot' };
    const sum = crypto.createHash('sha256');
    for (let pos = 0; pos < size - SUM; pos += 16 << 20) sum.update(readAt(fd, Math.min(16 << 20, size - SUM - pos), pos));
    if (!sum.digest().equals(readAt(fd, SUM, size - SUM))) return { refused: 'damaged (its checksum differs)' };
    const hlen = head.readUInt32LE(8), meta = JSON.parse(readAt(fd, hlen, 12).toString());
    if (meta.version !== 2) return { refused: `snapshot version ${meta.version}` };
    const bad = stampMismatch(meta.stamp, stamp);
    if (bad) return { refused: `another machine (${bad})` };
    if (!!meta.disk !== !!diskFile) return { refused: meta.disk ? 'it needs its disk' : 'it was saved without a disk' };
    if (meta.disk) {
      const { mode, ...saved } = meta.disk, at = mode === 'clone' ? diskName(file, meta.id) : diskFile;
      if (!fs.existsSync(at)) return { refused: `its disk ${at} is gone` };
      const d = stampMismatch(saved, diskStamp(at));
      if (d) return { refused: `the disk changed after it was saved (${d})` };
    }
    return { meta, dataAt: 12 + hlen, file };
  } catch (e) {
    return { refused: `unreadable (${e.message})` };
  } finally { fs.closeSync(fd); }
}

// Commits to a snapshot openSnapshot() returned, after its memory has been read back and before the guest runs:
// clone: its disk onto diskFile (instant); inplace: the disk is looked at again, and the snapshot is deleted, durably
export function takeSnapshot({ meta, file }, diskFile) {
  if (meta.disk?.mode === 'inplace') {
    const { mode, ...saved } = meta.disk, d = stampMismatch(saved, diskStamp(diskFile));
    if (d) throw new Error(`the disk changed while the snapshot was read (${d})`);
  }
  if (meta.disk?.mode === 'clone') {
    if (fs.existsSync(diskFile) && fs.realpathSync(diskFile) === fs.realpathSync(diskName(file, meta.id))) throw new Error('--disk is the snapshot\'s own disk');
    fs.rmSync(diskFile, { force: true });
    execFileSync('cp', ['-c', diskName(file, meta.id), diskFile]);
  } else if (meta.disk) {
    fs.rmSync(file);
    syncPath(dirOf(file));
  }
}

// the display's planes (host/planes.mjs) in the header: their images are a cursor's, some KiB
const packPlanes = (p) => p && JSON.parse(JSON.stringify(p, (k, v) => (v instanceof Uint8Array || v instanceof Uint8ClampedArray ? { b64: Buffer.from(v.buffer, v.byteOffset, v.byteLength).toString('base64'), type: v.constructor.name } : typeof v === 'bigint' ? { big: String(v) } : v)));
export const readSnapshotPlanes = ({ meta }) => meta.planes && JSON.parse(JSON.stringify(meta.planes), (k, v) => (v === null || typeof v !== 'object' ? v : v.b64 !== undefined ? new globalThis[v.type](new Uint8Array(Buffer.from(v.b64, 'base64')).buffer) : v.big !== undefined ? BigInt(v.big) : v));
// the host GPU's state, for gpu.load(), or null
export function readSnapshotGpu({ meta, dataAt, file }) {
  if (!meta.gpu) return null;
  const fd = fs.openSync(file, 'r'), out = [];
  let at = dataAt + meta.runs.reduce((a, r) => a + r[2], 0) + (meta.jit?.zLen ?? 0);
  try {
    for (const [n, z] of meta.gpu.sizes) {
      const d = zlib.zstdDecompressSync(readAt(fd, z, at)); at += z;
      if (d.length !== n) throw new Error('the GPU state is damaged');
      out.push(new Uint8Array(d.buffer.slice(d.byteOffset, d.byteOffset + d.length)));   // (a buffer of its own: typed arrays are made over it)
    }
  } finally { fs.closeSync(fd); }
  return { json: Buffer.from(out[0]).toString(), blobs: out.slice(1) };
}

// the saved JIT modules ([slot, bytes] pairs), or null
export function readSnapshotJit({ meta, dataAt, file }) {
  if (!meta.jit) return null;
  const fd = fs.openSync(file, 'r');
  let z;
  try { z = readAt(fd, meta.jit.zLen, dataAt + meta.runs.reduce((a, r) => a + r[2], 0)); } finally { fs.closeSync(fd); }
  const d = zlib.zstdDecompressSync(z), out = [];
  for (let p = 0; p < d.length;) {
    const slot = d.readUInt32LE(p), len = d.readUInt32LE(p + 4);
    out.push([slot, new Uint8Array(d.buffer, d.byteOffset + p + 8, len)]);
    p += 8 + len;
  }
  return out;
}

// for createKernel().restore(meta, writeMemory): the memory, then compared with the hash of the saved one
export function snapshotWriter({ meta, dataAt, file }) {
  return (u8) => {
    const fd = fs.openSync(file, 'r');
    try {
      let pos = dataAt;
      for (const [off, rawLen, zLen] of meta.runs) {
        const d = zlib.zstdDecompressSync(readAt(fd, zLen, pos)); pos += zLen;
        if (d.length !== rawLen) throw new Error(`snapshot run at 0x${off.toString(16)}: ${d.length} bytes, expected ${rawLen}`);
        u8.set(d, off);
      }
    } finally { fs.closeSync(fd); }
    // (the fresh memory is zero elsewhere: restore() clears what the module's data segments filled; reading it all would make it resident)
    if (memoryHash(u8, meta.runs.map(([off, n]) => [off, n])) !== meta.memSha) throw new Error('the restored memory differs from the saved one');
  };
}
