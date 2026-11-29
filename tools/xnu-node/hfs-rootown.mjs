// Make an HFS+ disk image's files root:wheel (host/hfs-rootown.mjs), in place.
//   node tools/xnu-node/hfs-rootown.mjs IMAGE      (GPT images: the first HFS+ partition)
import fs from 'node:fs';
import { hfsVolume } from '../../host/kernel.mjs';
import { hfsRootOwn } from '../../host/hfs-rootown.mjs';
const file = process.argv[2];
const fd = fs.openSync(file, 'r+');
const raw = {
  size: fs.fstatSync(fd).size, ro: false,
  read: (u8, pos) => fs.readSync(fd, u8, 0, u8.length, pos),
  write: (u8, pos) => fs.writeSync(fd, u8, 0, u8.length, pos),
};
const r = hfsRootOwn(hfsVolume(raw, file, (s) => process.stdout.write(s)));
console.log(`${file}: ${r.records} catalog records, files of uid ${r.uid}/gid ${r.gid} -> root:wheel (${r.changed} owners changed)`);
