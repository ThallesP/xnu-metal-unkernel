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
//   "XNUWSNP2", parts (each one zstd frame: the memory's runs, kwemu's JIT modules, the host GPU's state), the header (JSON: what the parts
//   are), u32 its length, sha256 of all that (32 bytes)
// It is written as it is made, a part at a time (at most 8 MiB of memory, or one texture): nothing of the machine's size is copied.
// Of the memory only pages that have ever been touched are looked at (touched.mjs): the others are zero, and reading them would make them resident.
// openSnapshot() checks everything (hash, stamp, disk) before anything is changed; a problem is { refused: why }.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { stampMismatch } from '../../host/snapshot.mjs';
import { hfsVolume } from '../../host/kernel.mjs';
import { touchedPages } from './touched.mjs';

const CHUNK = 16 << 10, PART = 8 << 20, MAGIC = 'XNUWSNP2', SUM = 32, TAIL = 4 + SUM;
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
  for (const f of ['../../host/kernel.mjs', '../../host/sysregs.mjs', '../../host/wasmsig.mjs', '../../host/gpu.mjs', '../../host/gpustate.mjs', '../../host/formats.mjs', '../../host/planes.mjs', '../../host/snapshot.mjs', './snapshot.mjs', './touched.mjs', './touched.c']) h.update(fs.readFileSync(new URL(f, import.meta.url)));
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

// a memory's 16 KiB pages that are not zero, joined into runs of at most PART bytes: [offset, length]
export function nonzeroRuns(u8, touched = touchedPages(u8.buffer)) {
  const runs = [], w = new BigUint64Array(u8.buffer, u8.byteOffset, Math.floor(u8.byteLength / 8)), n = CHUNK / 8;
  if (touched && (u8.byteOffset || touched.length !== Math.ceil(u8.byteLength / CHUNK))) touched = null;
  const isZero = (off) => { if (touched && !touched[off / CHUNK]) return true; const a = off / 8, e = Math.min(w.length, a + n); for (let i = a; i < e; i++) if (w[i] !== 0n) return false; return true; };
  for (let off = 0; off < u8.byteLength;) {
    if (isZero(off)) { off += CHUNK; continue; }
    let end = off + CHUNK;
    while (end < u8.byteLength && end - off < PART && !isZero(end)) end += CHUNK;
    runs.push([off, Math.min(end, u8.byteLength) - off]);
    off = end;
  }
  return runs;
}

// a hash of a memory's contents: where its pages that are not zero are, and what they hold
export function memoryHash(u8, runs = nonzeroRuns(u8)) {
  const h = memoryHasher(u8.byteLength);
  for (const r of runs) h.add(r, u8);
  return h.hex();
}
function memoryHasher(size) {   // (runs may be cut differently: adjacent ones count as one)
  const h = crypto.createHash('sha256').update(`memory ${size}`);
  let from = -1, end = -1;
  const close = () => { if (from >= 0) h.update(`|${from}-${end}`); };
  return { add([off, n], u8) { if (off !== end) { close(); from = off; } h.update(u8.subarray(off, off + n)); end = off + n; }, hex() { close(); return h.digest('hex'); } };
}

// the runs of several parts of about PART bytes
function* grouped(runs) {
  let g = [], n = 0;
  for (const r of runs) { if (n + r[1] > PART && g.length) { yield g; g = []; n = 0; } g.push(r); n += r[1]; }
  if (g.length) yield g;
}

// state: { meta, memory: Uint8Array, jit, gpu (host/gpustate.mjs), planes }; diskFile: the image the kernel runs on (no writes may follow before
// the exit, inplace). The guest stands still until it resolves. -> { ms, raw, packed, runs, gpuMs, id }
export async function saveSnapshot(file, state, opts) {
  const g = saving(file, state, opts);
  for (let r = g.next(); ;) {
    if (r.done) return r.value;
    let v;
    try { v = await r.value; } catch (e) { r = g.throw(e); continue; }
    r = g.next(v);
  }
}
// The same, done before it returns: for a state without the host GPU's textures (those are read back asynchronously). The kernel's
// synchronous fiber loop (no network, no GPU) does not wait for a Promise: its guest runs on, and nothing after an await would happen.
export function saveSnapshotSync(file, state, opts) {
  const g = saving(file, state, opts), r = g.next();
  if (!r.done) g.throw(new Error('the host GPU\'s state is read back asynchronously: saveSnapshot()'));
  return r.value;
}
// the save, as a generator: it yields a Promise where it must wait (a texture read back) and is given what it resolved to
function* saving(file, state, { diskFile = null, diskMode = 'clone', stamp = {}, extra = {} } = {}) {
  const t0 = performance.now(), id = crypto.randomBytes(6).toString('hex'), u8 = state.memory;
  const tmp = `${file}.${id}.part`, fd = fs.openSync(tmp, 'w'), sum = crypto.createHash('sha256');
  let packed = 0, raw = 0;
  const out = (b) => { sum.update(b); writeAll(fd, b); };
  const part = (b) => { const z = zlib.zstdCompressSync(b, zopts); out(z); packed += z.length; return z.length; };
  try {
    let disk = null;
    if (diskFile && diskMode === 'inplace') { syncPath(diskFile); disk = { mode: 'inplace', ...diskStamp(diskFile) }; }
    else if (diskFile) {
      syncPath(diskFile);
      const d = diskName(file, id);
      execFileSync('cp', ['-c', diskFile, d]);
      syncPath(d);
      disk = { mode: 'clone', ...diskStamp(d) };
    }
    out(Buffer.from(MAGIC));
    // memory: [compressed length, offset, length, offset, length...] of each part
    const runs = nonzeroRuns(u8), hash = memoryHasher(u8.byteLength), mem = [], buf = Buffer.alloc(PART);
    for (const g of grouped(runs)) {
      let n = 0;
      for (const r of g) { buf.set(u8.subarray(r[0], r[0] + r[1]), n); n += r[1]; hash.add(r, u8); }
      mem.push([part(buf.subarray(0, n)), ...g.flat()]);
      raw += n;
    }
    // kwemu's JIT modules: [u32 slot][u32 length][bytes]..., a few MiB
    let jit = null;
    if (state.jit?.length) {
      const recs = [];
      for (const [slot, bytes] of state.jit) {
        const h = Buffer.alloc(8); h.writeUInt32LE(slot >>> 0, 0); h.writeUInt32LE(bytes.length, 4);
        recs.push(h, Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength));
      }
      jit = { count: state.jit.length, zLen: part(Buffer.concat(recs)) };
    }
    let gpu = null;
    if (state.gpu) {   // its textures are read back one after another, as they are written
      const t1 = performance.now();
      gpu = { sizes: [] };
      const add = (b) => gpu.sizes.push([b.length, part(b)]);
      add(Buffer.from(state.gpu.json));
      for (const b of state.gpu.blobs) add(b);
      for (const it = state.gpu.textures(); ;) { const r = yield it.next(); if (r.done) break; add(r.value); }
      gpu.ms = Math.round(performance.now() - t1);
    }
    const header = Buffer.from(JSON.stringify({ ...state.meta, id, memSha: hash.hex(), mem, jit, gpu, planes: packPlanes(state.planes), disk, stamp, extra }));
    const len = Buffer.alloc(4); len.writeUInt32LE(header.length);
    out(header); out(len);
    writeAll(fd, sum.digest());
    fs.fsyncSync(fd); fs.closeSync(fd);
    fs.renameSync(tmp, file);   // the commit
    syncPath(dirOf(file));
    sweep(file, id);
    return { ms: performance.now() - t0, raw, packed, runs: runs.length, gpuMs: gpu?.ms, id };
  } catch (e) {   // nothing of it stays
    try { fs.closeSync(fd); } catch {}
    fs.rmSync(tmp, { force: true }); fs.rmSync(diskName(file, id), { force: true });
    throw e;
  }
}

// what interrupted or older saves left beside FILE (keep: the id FILE names now)
function sweep(file, keep) {
  const dir = dirOf(file), base = path.basename(file), re = /^\.([0-9a-f]{12})\.(part|disk)$/;
  for (const f of fs.readdirSync(dir)) {
    const m = f.startsWith(base) && re.exec(f.slice(base.length));
    if (m && !(m[1] === keep && m[2] === 'disk')) fs.rmSync(path.join(dir, f), { force: true });
  }
}

// { meta, file } of a snapshot that may be resumed here and now, or { refused: why }; changes nothing.
// stamp: this machine's; diskFile: the image it would run on (inplace: it must be the saved one, untouched).
export function openSnapshot(file, { stamp, diskFile = null }) {
  let fd;
  try { fd = fs.openSync(file, 'r'); } catch { return { refused: 'no snapshot' }; }
  try {
    const size = fs.fstatSync(fd).size;
    if (size < MAGIC.length + TAIL) return { refused: 'not a snapshot (too short)' };
    if (readAt(fd, 8, 0).toString() !== MAGIC) return { refused: 'not a snapshot' };
    const sum = crypto.createHash('sha256');
    for (let pos = 0; pos < size - SUM; pos += 8 << 20) sum.update(readAt(fd, Math.min(8 << 20, size - SUM - pos), pos));
    const tail = readAt(fd, TAIL, size - TAIL);
    if (!sum.digest().equals(tail.subarray(4))) return { refused: 'damaged (its checksum differs)' };
    const hlen = tail.readUInt32LE(0), meta = JSON.parse(readAt(fd, hlen, size - TAIL - hlen).toString());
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
    return { meta, file };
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
const jitAt = (meta) => MAGIC.length + meta.mem.reduce((a, p) => a + p[0], 0);
// the host GPU's state, for gpu.load() (blob(i): read when it is wanted), or null; close() it
export function readSnapshotGpu({ meta, file }) {
  if (!meta.gpu) return null;
  const fd = fs.openSync(file, 'r'), at = [];
  let pos = jitAt(meta) + (meta.jit?.zLen ?? 0);
  for (const [, z] of meta.gpu.sizes) { at.push(pos); pos += z; }
  const blob = (i) => {
    const [n, z] = meta.gpu.sizes[i], d = zlib.zstdDecompressSync(readAt(fd, z, at[i]));
    if (d.length !== n) throw new Error('the GPU state is damaged');
    return new Uint8Array(d.buffer.byteLength === n ? d.buffer : d.buffer.slice(d.byteOffset, d.byteOffset + n));   // (a buffer of its own: typed arrays are made over it)
  };
  return { json: Buffer.from(blob(0)).toString(), blob: (i) => blob(i + 1), close: () => fs.closeSync(fd) };
}

// the saved JIT modules ([slot, bytes] pairs), or null
export function readSnapshotJit({ meta, file }) {
  if (!meta.jit) return null;
  const fd = fs.openSync(file, 'r');
  let z;
  try { z = readAt(fd, meta.jit.zLen, jitAt(meta)); } finally { fs.closeSync(fd); }
  const d = zlib.zstdDecompressSync(z), out = [];
  for (let p = 0; p < d.length;) {
    const slot = d.readUInt32LE(p), len = d.readUInt32LE(p + 4);
    out.push([slot, new Uint8Array(d.buffer, d.byteOffset + p + 8, len)]);
    p += 8 + len;
  }
  return out;
}

// for createKernel().restore(meta, writeMemory): the memory (zero but for what its module's data segments filled, which restore() clears), then
// what it holds is compared with the saved one's hash
export function snapshotWriter({ meta, file }) {
  return (u8) => {
    const fd = fs.openSync(file, 'r'), hash = memoryHasher(u8.byteLength);
    try {
      let pos = MAGIC.length;
      for (const [zLen, ...runs] of meta.mem) {
        const d = zlib.zstdDecompressSync(readAt(fd, zLen, pos)); pos += zLen;
        let n = 0;
        for (let i = 0; i < runs.length; i += 2) { u8.set(d.subarray(n, n + runs[i + 1]), runs[i]); n += runs[i + 1]; hash.add([runs[i], runs[i + 1]], u8); }
        if (n !== d.length) throw new Error(`a part of ${d.length} bytes, expected ${n}`);
      }
    } finally { fs.closeSync(fd); }
    if (hash.hex() !== meta.memSha) throw new Error('the restored memory differs from the saved one');
  };
}
export const savedBytes = (meta) => meta.mem.reduce((a, [, ...runs]) => a + runs.reduce((b, v, i) => b + (i % 2 ? v : 0), 0), 0);
