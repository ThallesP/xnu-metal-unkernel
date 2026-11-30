// Make an HFS+ volume's files root:wheel, as the system files of a real Mac
// are. Disk images made by scripts/make-disk.sh (no sudo) hold the user's
// uid/gid on everything, and the kernel refuses some of them for that (the
// shared cache must be owned by root: vm_shared_region.c). Walks the catalog
// B-tree's leaf nodes and rewrites the BSD owner of every file and folder
// record: the uid/gid of the root folder (whoever copied the files) become
// 0/0, other owners are kept. Edits in place, outside the journal: the volume
// must be cleanly unmounted (an image straight from hdiutil is).
//
// vol: { size, read(u8, pos), write(u8, pos) } (host/kernel.mjs hfsVolume()).
// Returns { records, changed, uid, gid }.
const be = (u8) => new DataView(u8.buffer, u8.byteOffset, u8.byteLength);

// find: a file name to look for (e.g. a marker make-disk.sh leaves); the
// result's `found` says whether a catalog record of that name exists.
// from: { uid, gid } to convert instead of the root folder's (files added to
// an image whose root is already root's).
export function hfsRootOwn(vol, find = null, from = null) {
  const vh = new Uint8Array(512);
  vol.read(vh, 1024);
  const h = be(vh);
  const sig = h.getUint16(0);
  if (sig !== 0x482b && sig !== 0x4858) throw new Error('not an HFS+/HFSX volume');
  const blockSize = h.getUint32(40);
  // catalogFile fork data at 0x110: logicalSize, clumpSize, totalBlocks, extents[8]
  const extents = [];
  let covered = 0;
  for (let i = 0; i < 8; i++) {
    const start = h.getUint32(0x110 + 16 + i * 8), count = h.getUint32(0x110 + 20 + i * 8);
    if (count) { extents.push({ start, count, fileBlock: covered }); covered += count; }
  }
  const catBlocks = h.getUint32(0x110 + 12);
  if (covered < catBlocks) throw new Error('catalog uses the extents overflow file: not handled');
  // byte offset on the volume of catalog file offset `off`
  const catPos = (off) => {
    const fb = Math.floor(off / blockSize);
    const e = extents.find((x) => fb >= x.fileBlock && fb < x.fileBlock + x.count);
    return (e.start + fb - e.fileBlock) * blockSize + (off % blockSize);
  };
  const readNode = (n, size) => {
    const u8 = new Uint8Array(size);
    // a node may cross an extent boundary: read block by block
    for (let o = 0; o < size; o += Math.min(blockSize, size)) {
      const chunk = u8.subarray(o, Math.min(size, o + blockSize));
      vol.read(chunk, catPos(n * size + o));
    }
    return u8;
  };
  const writeNode = (n, size, u8) => {
    for (let o = 0; o < size; o += Math.min(blockSize, size)) {
      vol.write(u8.subarray(o, Math.min(size, o + blockSize)), catPos(n * size + o));
    }
  };
  const head = new Uint8Array(512);
  vol.read(head, catPos(0));
  const nodeSize = be(head).getUint16(32);
  const firstLeaf = be(head).getUint32(24);

  // BSDInfo at offset 32 of a folder (type 1) or file (type 2) record
  const records = [];
  let found = false;
  for (let n = firstLeaf; n; ) {
    const node = readNode(n, nodeSize), d = be(node);
    const next = d.getUint32(0), kind = d.getInt8(8), num = d.getUint16(10);
    if (kind !== -1) throw new Error(`catalog node ${n} is not a leaf`);
    for (let r = 0; r < num; r++) {
      const off = d.getUint16(nodeSize - 2 * (r + 1));
      const keyLen = d.getUint16(off);
      const rec = off + 2 + keyLen;
      const type = d.getInt16(rec);
      if (find && !found && type === 2) {
        const len = d.getUint16(off + 6);   // key: keyLength, parentID, name (length, UTF-16BE)
        if (len === find.length) {
          let name = '';
          for (let i = 0; i < len; i++) name += String.fromCharCode(d.getUint16(off + 8 + 2 * i));
          found = name === find;
        }
      }
      if (type === 1 || type === 2) records.push({ n, at: rec + 32, parent: d.getUint32(off + 2), id: d.getUint32(rec + 8) });
    }
    n = next;
  }
  // the root folder (ID 2) decides whose files these are
  const rootNode = records.find((x) => x.id === 2 && x.parent === 1);
  if (!rootNode) throw new Error('no root folder record');
  const rn = be(readNode(rootNode.n, nodeSize));
  const uid = from ? from.uid : rn.getUint32(rootNode.at), gid = from ? from.gid : rn.getUint32(rootNode.at + 4);
  let changed = 0;
  const byNode = new Map();
  for (const x of records) (byNode.get(x.n) ?? byNode.set(x.n, []).get(x.n)).push(x);
  if (uid !== 0 || gid !== 0) {
    for (const [n, xs] of byNode) {
      const node = readNode(n, nodeSize), d = be(node);
      let dirty = false;
      for (const x of xs) {
        if (uid !== 0 && d.getUint32(x.at) === uid) { d.setUint32(x.at, 0); dirty = true; changed++; }
        if (gid !== 0 && d.getUint32(x.at + 4) === gid) { d.setUint32(x.at + 4, 0); dirty = true; }
      }
      if (dirty) writeNode(n, nodeSize, node);
    }
  }
  return { records: records.length, changed, uid, gid, found };
}

// The quick look the page takes at a disk before every boot, instead of
// walking the whole catalog (thousands of reads: ~30 s over HTTP): the root
// folder's owner (0/0 once hfsRootOwn ran, so nothing is left to convert) and
// whether `path` (names from the root folder) exists, by B-tree descent: a
// few node reads per path component. Returns null when it cannot tell (an
// unusual volume): the caller then takes the full walk.
export function hfsQuick(vol, path) {
  const vh = new Uint8Array(512);
  vol.read(vh, 1024);
  const h = be(vh);
  const sig = h.getUint16(0);
  if (sig !== 0x482b && sig !== 0x4858) return null;
  const blockSize = h.getUint32(40);
  const extents = [];
  let covered = 0;
  for (let i = 0; i < 8; i++) {
    const start = h.getUint32(0x110 + 16 + i * 8), count = h.getUint32(0x110 + 20 + i * 8);
    if (count) { extents.push({ start, count, fileBlock: covered }); covered += count; }
  }
  if (covered < h.getUint32(0x110 + 12)) return null;
  const catPos = (off) => {
    const fb = Math.floor(off / blockSize);
    const e = extents.find((x) => fb >= x.fileBlock && fb < x.fileBlock + x.count);
    return (e.start + fb - e.fileBlock) * blockSize + (off % blockSize);
  };
  const head = new Uint8Array(512);
  vol.read(head, catPos(0));
  const hd = be(head);
  const nodeSize = hd.getUint16(32), rootNode = hd.getUint32(16), firstLeaf = hd.getUint32(24);
  const binary = hd.getUint8(51) === 0xbc;   // HFSX case-sensitive: names compare as UTF-16 code units
  const readNode = (n) => {
    const u8 = new Uint8Array(nodeSize);
    for (let o = 0; o < nodeSize; o += Math.min(blockSize, nodeSize)) vol.read(u8.subarray(o, Math.min(nodeSize, o + blockSize)), catPos(n * nodeSize + o));
    return u8;
  };
  const fold = (c) => (!binary && c >= 65 && c <= 90 ? c + 32 : c);
  // compare a record key at `off` of node `d` with (parent, name)
  const cmp = (d, off, parent, name) => {
    const p = d.getUint32(off + 2);
    if (p !== parent) return p < parent ? -1 : 1;
    const len = d.getUint16(off + 6);
    for (let i = 0; i < Math.min(len, name.length); i++) {
      const a = fold(d.getUint16(off + 8 + 2 * i)), b = fold(name.charCodeAt(i));
      if (a !== b) return a < b ? -1 : 1;
    }
    return len === name.length ? 0 : len < name.length ? -1 : 1;
  };
  // the leaf record of (parent, name): { type, id } or null
  const lookup = (parent, name) => {
    let n = rootNode;
    for (let depth = 0; n && depth < 16; depth++) {
      const d = be(readNode(n)), kind = d.getInt8(8), num = d.getUint16(10);
      if (kind === -1) {
        for (let r = 0; r < num; r++) {
          const off = d.getUint16(nodeSize - 2 * (r + 1));
          if (cmp(d, off, parent, name) === 0) { const rec = off + 2 + d.getUint16(off); return { type: d.getInt16(rec), id: d.getUint32(rec + 8) }; }
        }
        return null;
      }
      if (kind !== 0) return undefined;
      let child = 0;
      for (let r = 0; r < num; r++) {
        const off = d.getUint16(nodeSize - 2 * (r + 1));
        if (cmp(d, off, parent, name) > 0) break;
        child = d.getUint32(off + 2 + d.getUint16(off));
      }
      if (!child) return null;
      n = child;
    }
    return undefined;
  };
  // the root folder: key (1, volume name), the first leaf's first folder record
  const d = be(readNode(firstLeaf));
  let uid = -1, gid = -1;
  for (let r = 0; r < d.getUint16(10); r++) {
    const off = d.getUint16(nodeSize - 2 * (r + 1)), rec = off + 2 + d.getUint16(off);
    if (d.getUint32(off + 2) === 1 && d.getInt16(rec) === 1 && d.getUint32(rec + 8) === 2) { uid = d.getUint32(rec + 32); gid = d.getUint32(rec + 36); break; }
  }
  if (uid < 0) return null;
  let parent = 2, found = true;
  for (let i = 0; i < path.length; i++) {
    const x = lookup(parent, path[i]);
    if (x === undefined) return null;
    if (!x || (i < path.length - 1 && x.type !== 1)) { found = false; break; }
    parent = x.id;
  }
  return { rootOwned: uid === 0 && gid === 0, found, exact: binary };
}
