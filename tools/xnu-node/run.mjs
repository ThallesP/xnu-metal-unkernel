// Run the linked XNU wasm64 kernel in Node (the fast dev loop; the product is
// the browser host in web/, which shares host/kernel.mjs with this CLI).
//   node tools/xnu-node/run.mjs xnu.wasm [--boot] [--ramdisk FILE] [--disk FILE]
// Node >= 24 (memory64). kwemu.wasm next to the kernel (or KWEMU_WASM) runs
// user mode.
//   --ramdisk FILE: the root device (with mockfs, a Mach-O run as /sbin/launchd)
//   --disk FILE: the host disk (port/bsd-wasm/wasm_disk.c, root with rd=wd0); a
//     GPT image (hdiutil UDRW/raw) exposes its first HFS+ partition.
//     XNU_DISK_RO=1: read-only.
// Without --boot it only calls a few self-contained kernel routines.
import fs from 'node:fs';
import { createKernel, hfsVolume } from '../../host/kernel.mjs';
Error.stackTraceLimit = 64;

const argv = process.argv;
const path = argv[2];
const opt = (name) => { const i = argv.indexOf(name); return i > 0 ? argv[i + 1] : null; };
const print = (s) => process.stdout.write(s);

function nodeDisk(file) {
  const ro = !!process.env.XNU_DISK_RO;
  const fd = fs.openSync(file, ro ? 'r' : 'r+');
  return {
    size: fs.fstatSync(fd).size, ro,
    read: (u8, pos) => fs.readSync(fd, u8, 0, u8.length, pos),
    write: (u8, pos) => fs.writeSync(fd, u8, 0, u8.length, pos),
  };
}

const diskFile = opt('--disk'), rdFile = opt('--ramdisk');
const kwPath = process.env.KWEMU_WASM ?? path.replace(/[^/]*$/, 'kwemu.wasm');
const k = await createKernel({
  kernel: fs.readFileSync(path),
  kwemu: fs.existsSync(kwPath) ? fs.readFileSync(kwPath) : null,
  ramdisk: rdFile ? fs.readFileSync(rdFile) : null,
  disk: diskFile ? hfsVolume(nodeDisk(diskFile), diskFile, print) : null,
  env: process.env,
  print,
});
k.selfTest();
if (argv.includes('--boot')) k.boot();
