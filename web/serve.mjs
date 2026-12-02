// Dev server for the browser host, with COOP/COEP (cross-origin isolation:
// SharedArrayBuffer, precise timers, measureUserAgentSpecificMemory).
//   node web/serve.mjs [--port 8080] [--host ADDR] [--build DIR] [--disks DIR]
// Routes: / -> web/, /host/ -> host/, /build/ -> DIR (boot-iter.sh's output:
// xnu.wasm, kwemu.wasm; default $XNU_BUILD or work/bi), /guests/ ->
// tests/darwin/mac-built (our own test programs, built on the Mac), /vendor/ ->
// work/vendor (unkernel's network stack, tools/xnu-node/vendor-net.mjs);
// ws://.../wisp/: a Wisp server (web/wisp-server.mjs) for the page's network.
// Only our code and the user's own files: no Apple binaries are served.
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { upgradeWebSocket, wispSession } from './wisp-server.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const arg = (n, d) => { const i = process.argv.indexOf(n); return i > 0 ? process.argv[i + 1] : d; };
const port = Number(arg('--port', process.env.PORT || 8080));
// a build or tool directory under work/: this checkout's, else the main checkout's (a git worktree under work/ has none of its own)
function workDir(...p) {
  const own = path.join(ROOT, 'work', ...p);
  if (fs.existsSync(own)) return own;
  const main = path.resolve(ROOT, '..', '..', 'work', ...p);
  return fs.existsSync(main) ? main : own;
}
const build = path.resolve(arg('--build', process.env.XNU_BUILD || workDir('bi-d19')));
// ?cpus=N: the kernel built for several CPUs, <dir>/shared/{xnu,xnu-cpu,kwemu,kwemu-cpu}.wasm, served as /build/shared/
const smpBuild = path.resolve(arg('--smp-build', process.env.XNU_SMP_BUILD || workDir('bi-smp')));
function airwgslDir() {
  const f = arg('--airwgsl', process.env.XNU_AIRWGSL);
  if (f) return path.dirname(path.resolve(f));
  return workDir('m2w', 'target-js', 'wasm32-unknown-unknown', 'release');
}
const routes = [
  ['/host/', path.join(ROOT, 'host')],
  ['/build/shared/', path.join(smpBuild, 'shared')],
  ['/build/', build],
  ['/guests/', path.join(ROOT, 'tests', 'darwin', 'mac-built')],
  ['/vendor/', workDir('vendor')],
  // the optional AIR -> WGSL translator for ?gpu=1 (gpu/metal2webgpu/airwgsl-js, AGPL: built locally, not committed)
  // (--airwgsl FILE or XNU_AIRWGSL, as tools/xnu-node/run.mjs: its directory; a worktree has no work/m2w of its own)
  ['/gpu/', airwgslDir()],
  ['/THIRD_PARTY_NOTICES.md', path.join(ROOT, 'THIRD_PARTY_NOTICES.md')],
  // disk images for ?disk=/disks/NAME (read on demand with Range requests, web/lazydisk.mjs): only with --disks DIR
  ...(arg('--disks') ? [['/disks/', path.resolve(arg('--disks'))]] : []),
  ['/', path.join(ROOT, 'web')],
];
const TYPES = { '.html': 'text/html; charset=utf-8', '.mjs': 'text/javascript', '.js': 'text/javascript',
  '.wasm': 'application/wasm', '.json': 'application/json', '.css': 'text/css', '.md': 'text/plain; charset=utf-8' };

const server = http.createServer((req, res) => {
  const url = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  const [prefix, dir] = routes.find(([p]) => url.startsWith(p));
  let file = dir.endsWith('.md') ? dir : path.join(dir, url.slice(prefix.length) || 'index.html');
  if (!file.startsWith(dir)) { res.writeHead(403).end(); return; }
  fs.stat(file, (err, st) => {
    if (!err && st.isDirectory()) { file = path.join(file, 'index.html'); }
    fs.stat(file, (err2, st2) => {
      if (err2 || !st2.isFile()) { res.writeHead(404).end('not found'); return; }
      const head = {
        'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream',
        'Cross-Origin-Opener-Policy': 'same-origin',
        'Cross-Origin-Embedder-Policy': 'require-corp',
        'Cache-Control': 'no-cache',
        'Accept-Ranges': 'bytes',
      };
      // one byte range (web/lazydisk.mjs reads disk images this way)
      const m = /^bytes=(\d+)-(\d*)$/.exec(req.headers.range || '');
      if (m) {
        const start = Number(m[1]), end = Math.min(m[2] ? Number(m[2]) : st2.size - 1, st2.size - 1);
        if (start > end) { res.writeHead(416, { 'Content-Range': `bytes */${st2.size}` }).end(); return; }
        res.writeHead(206, { ...head, 'Content-Length': end - start + 1, 'Content-Range': `bytes ${start}-${end}/${st2.size}` });
        if (req.method === 'HEAD') { res.end(); return; }
        fs.createReadStream(file, { start, end }).pipe(res);
        return;
      }
      res.writeHead(200, { ...head, 'Content-Length': st2.size });
      if (req.method === 'HEAD') { res.end(); return; }
      fs.createReadStream(file).pipe(res);
    });
  });
});
server.on('upgrade', (req, socket) => {
  if (new URL(req.url, 'http://x').pathname !== '/wisp/') { socket.destroy(); return; }
  upgradeWebSocket(req, socket, (ws) => wispSession(ws, (m) => console.log(m)));
});
if (!fs.existsSync(path.join(ROOT, 'web', 'index.html'))) console.log('xnu-wasm: web/index.html is missing: build the page first (cd web && npm install && npm run build)');
// --host 127.0.0.1: this machine only (the default listens on every interface)
const host = arg('--host');
server.listen(port, host, () => console.log(`xnu-wasm: http://${host ?? 'localhost'}:${port}/ (build ${build})`));
