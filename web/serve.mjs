// Dev server for the browser host, with COOP/COEP (cross-origin isolation:
// SharedArrayBuffer, precise timers, measureUserAgentSpecificMemory).
//   node web/serve.mjs [--port 8080] [--build DIR]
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
const build = path.resolve(arg('--build', process.env.XNU_BUILD || path.join(ROOT, 'work', 'bi')));
const routes = [
  ['/host/', path.join(ROOT, 'host')],
  ['/build/', build],
  ['/guests/', path.join(ROOT, 'tests', 'darwin', 'mac-built')],
  ['/vendor/', path.join(ROOT, 'work', 'vendor')],
  // the optional AIR -> WGSL translator for ?gpu=1 (gpu/metal2webgpu/airwgsl-js, AGPL: built locally, not committed)
  ['/gpu/', path.join(ROOT, 'work', 'm2w', 'target-js', 'wasm32-unknown-unknown', 'release')],
  ['/THIRD_PARTY_NOTICES.md', path.join(ROOT, 'THIRD_PARTY_NOTICES.md')],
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
      res.writeHead(200, {
        'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream',
        'Content-Length': st2.size,
        'Cross-Origin-Opener-Policy': 'same-origin',
        'Cross-Origin-Embedder-Policy': 'require-corp',
        'Cache-Control': 'no-cache',
      });
      fs.createReadStream(file).pipe(res);
    });
  });
});
server.on('upgrade', (req, socket) => {
  if (new URL(req.url, 'http://x').pathname !== '/wisp/') { socket.destroy(); return; }
  upgradeWebSocket(req, socket, (ws) => wispSession(ws, (m) => console.log(m)));
});
server.listen(port, () => console.log(`xnu-wasm: http://localhost:${port}/ (build ${build})`));
