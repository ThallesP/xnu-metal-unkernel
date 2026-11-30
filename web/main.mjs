// Page side: pick a file, start the kernel Worker, show its console.
// A Mach-O (magic cf fa ed fe) boots as the RAM-disk init; anything else is a
// disk image (copied into OPFS by the Worker, root on wd0).
// Query: ?kernel=URL&kwemu=URL (default build/xnu.wasm, build/kwemu.wasm),
// ?guest=NAME (boot guests/NAME without picking a file), ?disk=opfs (boot the
// image already in OPFS), ?net=1 (a network through the dev server's Wisp
// proxy; ?wisp=wss://... names another), and any XNU_* knob (XNU_TIMEOUT, XNU_BOOTARGS, ...).
// The guest's display (worker 'fb' frames, RGBA) is drawn on #screen; with
// #screen focused (click it), keys, the pointer, buttons and the wheel go to
// the guest as 16-byte records in a SharedArrayBuffer ring (the kernel's HID
// keyboard and pointer, port/hid-wasm/XNUWasmHIDDevice.cpp -> Apple's HID stack).
// window.xnu: { state, output, result, stats, error, type(text), frames, screenStats() } for tests
// (tests/browser). Keyboard: click the console and type (a SharedArrayBuffer
// ring to the Worker; needs cross-origin isolation, web/serve.mjs).
import { HID, modifiers } from './keymap.mjs';
import { probePage, plan, probeInWorker } from './compat.mjs';
const q = new URLSearchParams(location.search);
const env = { XNU_TIMEOUT: '0', ...Object.fromEntries([...q].filter(([k]) => k.startsWith('XNU_'))) };   // interactive: no time limit
// a disk boots single-user (a root shell) unless ?multiuser=1: multi-user needs
// the image prepared with stand-ins (tools/xnu-node/multiuser-standins.sh)
// Boot mode of a disk: ?single=1 (a root shell, no daemons), ?multiuser=1, or
// by default whatever the image is ready for: an image from the current
// make-disk.sh boots multi-user (launchd, daemons, a console shell "xnu-wasm# ");
// an older one single-user. ?multiuser=1 on an older image: boot single-user,
// type web/multiuser-prep.sh, exit -> launchd goes on to multi-user.
const mode = q.has('multiuser') ? 'multi' : q.has('single') ? 'single' : 'auto';
let prepPending = false, prepLines = [], prepSince = 0;
// one line per prompt (bash's line editor drops input typed far ahead)
function prepNext() {
  const tail = xnu.output.slice(prepSince);
  if (!prepLines.length || !/(?:(?:root|I have no name!)# |\n> )$/.test(tail)) return;
  prepSince = xnu.output.length;
  xnu.type(prepLines.shift() + '\n');
}
const con = document.getElementById('console');
const status = document.getElementById('status');
const xnu = window.xnu = { state: 'idle', output: '', result: null, stats: null, error: null, frames: 0 };
const screen = document.getElementById('screen');
const screenCtx = screen.getContext('2d', { alpha: false });
function drawFrame(m) {
  if (screen.width !== m.width || screen.height !== m.height) { screen.width = m.width; screen.height = m.height; }
  screenCtx.putImageData(new ImageData(new Uint8ClampedArray(m.rgba), m.width, m.height), 0, 0);
  screen.hidden = false;
  xnu.frames++;
}
// tests: how much of the screen is not black, and how many distinct colours (sampled)
xnu.screenStats = () => {
  if (!screen.width) return { width: 0, height: 0, lit: 0, colors: 0 };
  const d = screenCtx.getImageData(0, 0, screen.width, screen.height).data;
  let lit = 0, n = 0;
  const colors = new Set();
  for (let i = 0; i < d.length; i += 4 * 97) { n++; if (d[i] | d[i + 1] | d[i + 2]) lit++; colors.add((d[i] << 16) | (d[i + 1] << 8) | d[i + 2]); }
  return { width: screen.width, height: screen.height, lit: lit / n, colors: colors.size };
};
let worker = null;
let gpuScreen = null;   // ?gpu=1: #gpuscreen (boot())

// keyboard ring: Int32 [0] write index, [1] read index, then the bytes
const RING = 1 << 16;
const ring = self.crossOriginIsolated ? new SharedArrayBuffer(8 + RING) : null;
const ringIdx = ring && new Int32Array(ring, 0, 2), ringBytes = ring && new Uint8Array(ring, 8);
function send(bytes) {
  if (!ring) return;
  for (const b of bytes) {
    const w = Atomics.load(ringIdx, 0);
    if (w - Atomics.load(ringIdx, 1) >= RING) return;   // full: drop
    ringBytes[w % RING] = b;
    Atomics.store(ringIdx, 0, w + 1);
  }
  Atomics.notify(ringIdx, 0);   // wake an idle kernel (worker.mjs sleep)
}
xnu.type = (text) => send(new TextEncoder().encode(text));
// the host GPU's counters (?gpu=1; host/gpu.mjs stats: batches, commands, draws, ms, waitMs, ...), or null
const gpuWaiters = [];
// the disk's counters when read on demand (web/lazydisk.mjs; the Worker updates them when the kernel idles)
const diskStats = self.crossOriginIsolated ? new SharedArrayBuffer(64) : null;
xnu.diskStats = () => {
  if (!diskStats) return null;
  const v = new Float64Array(diskStats);
  return Object.fromEntries(['reads', 'inflates', 'inflatedBytes', 'cacheHits', 'overlayBlocks', 'fetchedBytes'].map((k, i) => [k, v[i]]));
};
xnu.gpuStats = () => new Promise((res) => { if (!worker) return res(null); gpuWaiters.push(res); worker.postMessage({ type: 'gpuStats' }); });

// GUI events ring: Int32 [0] write index, [1] read index (records), then records of
// u8 type, u8 modifiers, u16 code, i32 x, i32 y, i32 0 (port/iokit-wasm/XNUWasmInput.cpp)
const EV_CAP = 4096;
const evRing = self.crossOriginIsolated ? new SharedArrayBuffer(8 + 16 * EV_CAP) : null;
const evIdx = evRing && new Int32Array(evRing, 0, 2), evView = evRing && new DataView(evRing, 8);
function sendEvent(type, mods, code, x = 0, y = 0) {
  if (!evRing) return;
  const w = Atomics.load(evIdx, 0);
  if (w - Atomics.load(evIdx, 1) >= EV_CAP) return;   // full: drop
  const o = (w % EV_CAP) * 16;
  evView.setUint8(o, type); evView.setUint8(o + 1, mods); evView.setUint16(o + 2, code, true);
  evView.setInt32(o + 4, x | 0, true); evView.setInt32(o + 8, y | 0, true); evView.setInt32(o + 12, 0, true);
  Atomics.store(evIdx, 0, w + 1);
  if (ringIdx) Atomics.notify(ringIdx, 0);   // wake an idle kernel (it sleeps on the keyboard ring)
}
// tests: the records not yet taken by the guest, decoded
xnu.pendingEvents = () => {
  if (!evRing) return [];
  const out = [];
  for (let i = Atomics.load(evIdx, 1); i < Atomics.load(evIdx, 0); i++) {
    const o = (i % EV_CAP) * 16;
    out.push([evView.getUint8(o), evView.getUint8(o + 1), evView.getUint16(o + 2, true), evView.getInt32(o + 4, true), evView.getInt32(o + 8, true)]);
  }
  return out;
};
const KEYS = { Enter: '\r', Backspace: '\x7f', Tab: '\t', Escape: '\x1b', ArrowUp: '\x1b[A', ArrowDown: '\x1b[B',
  ArrowRight: '\x1b[C', ArrowLeft: '\x1b[D', Home: '\x1b[H', End: '\x1b[F', Delete: '\x1b[3~' };
// xterm.js when installed (web/package.json: npm install): ANSI colours,
// full-screen programs; else the plain <pre> with its own key mapping.
let term = null;
if (self.Terminal) {
  term = new self.Terminal({ convertEol: true, scrollback: 10000, fontSize: 13, cursorBlink: true,
    fontFamily: 'ui-monospace, Menlo, monospace', theme: { background: '#000000' } });
  const el = document.getElementById('term');
  el.hidden = false; con.hidden = true;
  term.open(el);
  term.onData((d) => xnu.type(d));
  xnu.term = term;
}
con.tabIndex = 0;
con.addEventListener('keydown', (e) => {
  if (e.metaKey) return;   // Cmd-C/V stay the browser's
  let t = KEYS[e.key];
  if (!t && e.ctrlKey && e.key.length === 1) t = String.fromCharCode(e.key.toUpperCase().charCodeAt(0) & 0x1f);
  if (!t && e.key.length === 1) t = e.key;
  if (t) { e.preventDefault(); xnu.type(t); }
});
con.addEventListener('paste', (e) => { xnu.type(e.clipboardData.getData('text')); e.preventDefault(); });

// pointer position in display pixels (the canvas is scaled to the page)
const screenPoint = (e) => {
  const r = screen.getBoundingClientRect();
  return [Math.round((e.clientX - r.left) * screen.width / r.width), Math.round((e.clientY - r.top) * screen.height / r.height)];
};
screen.addEventListener('keydown', (e) => {
  const usage = HID[e.code];
  if (usage === undefined) return;
  e.preventDefault();
  if (!e.repeat) sendEvent(1, modifiers(e), usage);   // the guest's HID stack repeats held keys itself
});
screen.addEventListener('keyup', (e) => {
  const usage = HID[e.code];
  if (usage === undefined) return;
  e.preventDefault();
  sendEvent(2, modifiers(e), usage);
});
screen.addEventListener('pointermove', (e) => { const [x, y] = screenPoint(e); sendEvent(3, modifiers(e), 0, x, y); });
// JS buttons 0 left, 1 middle, 2 right -> 0 left, 1 right, 2 middle (HID buttons 1, 2, 3)
const BTN = [0, 2, 1, 3, 4];
screen.addEventListener('pointerdown', (e) => {
  screen.focus({ preventScroll: true }); screen.setPointerCapture?.(e.pointerId);
  const [x, y] = screenPoint(e); sendEvent(3, modifiers(e), 0, x, y); sendEvent(4, modifiers(e), BTN[e.button] ?? e.button);
  e.preventDefault();
});
screen.addEventListener('pointerup', (e) => { sendEvent(5, modifiers(e), BTN[e.button] ?? e.button); e.preventDefault(); });
screen.addEventListener('contextmenu', (e) => e.preventDefault());
screen.addEventListener('wheel', (e) => {
  const k = e.deltaMode === 1 ? 100 : e.deltaMode === 2 ? 3000 : 100 / 16;   // lines * 100 (a line ~ 16 px)
  sendEvent(6, modifiers(e), 0, e.deltaX * k, e.deltaY * k);
  e.preventDefault();
}, { passive: false });

// what this browser can do (web/compat.mjs): the kernel build (w64, or w32
// where memory64 is missing), blockers, and the Worker-side probe (once)
const page = probePage();
let capsProbe = null;
xnu.compat = { page };
async function boot(msg) {
  const pl = plan(q, env, page);
  if (pl.env.XNU_JIT !== undefined) env.XNU_JIT = pl.env.XNU_JIT;
  xnu.compat.plan = pl;
  if (pl.blockers.length && !q.has('force')) {
    Object.assign(xnu, { state: 'error', error: pl.blockers.join('; ') });
    status.textContent = `This browser cannot run xnu-wasm: ${pl.blockers.join('; ')}.`;
    return;
  }
  status.textContent = 'checking this browser';
  // ?probe=0: skip the Worker probe; ?probe=memory: also measure how far memory64 grows (slow in WebKit)
  xnu.compat.caps = q.get('probe') === '0' ? {} : await (capsProbe ??= probeInWorker({ memory: q.get('probe') === 'memory' }));
  if (diskStats) new Float64Array(diskStats).fill(0);
  msg = { ...msg, diskStats, compat: page, caps: xnu.compat.caps, jitFromPlan: env.XNU_JIT === '0' && q.get('XNU_JIT') === null,
    fallback: pl.fallback && { ...pl.fallback, kernelUrl: new URL(pl.fallback.kernelUrl, location.href).href, kwemuUrl: new URL(pl.fallback.kwemuUrl, location.href).href } };
  worker?.terminate();
  prepPending = false;
  con.textContent = ''; term?.reset(); xnu.output = ''; xnu.state = 'running'; xnu.result = xnu.stats = xnu.error = null; xnu.frames = 0;
  worker = new Worker(new URL('worker.mjs', import.meta.url), { type: 'module' });
  // ?gpu=1: a canvas the Worker's WebGPU presents the guest's GPU-rendered frames on (one per Worker: a transfer is final)
  gpuScreen?.remove(); gpuScreen = null; xnu.gpuFrames = 0;
  let gpuCanvas = null;
  if (q.get('gpu') === '1' && HTMLCanvasElement.prototype.transferControlToOffscreen) {
    gpuScreen = document.createElement('canvas'); gpuScreen.id = 'gpuscreen'; gpuScreen.hidden = true;
    gpuScreen.width = 1024; gpuScreen.height = 768;
    screen.after(gpuScreen);
    gpuCanvas = gpuScreen.transferControlToOffscreen();
  }
  worker.onmessage = ({ data: m }) => {
    if (m.type === 'out') {
      xnu.output += m.text;
      if (prepPending && /(?:root|I have no name!)# /.test(xnu.output)) {
        prepPending = false;
        status.textContent = 'single-user: preparing the multi-user boot';
        fetch('multiuser-prep.sh').then((r) => r.text()).then((t) => {
          prepLines = [...t.split('\n').filter((l) => l.length), 'exit']; prepSince = 0; prepNext();
        });
      }
      prepNext();
      if (term) { term.write(m.text); return; }
      const stick = con.scrollTop + con.clientHeight >= con.scrollHeight - 4;
      con.append(m.text);
      if (stick) con.scrollTop = con.scrollHeight;
    } else if (m.type === 'fb') {
      drawFrame(m);
    } else if (m.type === 'mode') {   // the worker's choice (web/worker.mjs)
      prepPending = m.prep;
      xnu.mode = m.mode;
    } else if (m.type === 'gpuFrame') {   // a frame on #gpuscreen (the Worker's WebGPU canvas)
      if (gpuScreen) { gpuScreen.hidden = false; screen.hidden = false; }
      if (!screen.width || screen.width !== m.width) { screen.width = m.width; screen.height = m.height; }   // #screen sizes the display
      xnu.gpuFrames++;
    } else if (m.type === 'gpuStats') {
      for (const f of gpuWaiters.splice(0)) f(m.stats);
    } else if (m.type === 'build') {   // the Worker fell back to another kernel build (web/compat.mjs plan)
      xnu.compat.plan = { ...xnu.compat.plan, build: m.build };
    } else if (m.type === 'status') {
      status.textContent = m.text;
    } else if (m.type === 'done') {
      Object.assign(xnu, { state: 'done', result: m.result, stats: m.stats });
      const s = m.stats;
      status.textContent = `done in ${((s.fetchMs + s.diskMs + s.instantiateMs + s.bootMs) / 1000).toFixed(1)} s (boot ${(s.bootMs / 1000).toFixed(1)} s), wasm memory ${s.wasmMemoryMiB} MiB`;
    } else if (m.type === 'error') {
      Object.assign(xnu, { state: 'error', error: m.message });
      status.textContent = 'error: ' + m.message.split('\n')[0];
      if (term) term.write('\r\n' + m.message.replace(/\n/g, '\r\n') + '\r\n');
      else con.append('\n' + m.message + '\n');
    }
  };
  worker.postMessage({
    type: 'boot',
    kernelUrl: new URL(pl.kernelUrl, location.href).href,
    kwemuUrl: new URL(pl.kwemuUrl, location.href).href,
    env, mode, input: ring, events: evRing, gpu: q.get('gpu') === '1' ? { airwgslUrl: q.get('airwgsl') || '/gpu/airwgsl_js.wasm', canvas: gpuCanvas, cacheUrl: q.get('gpucache') } : null, wisp: q.get('net') === '1' ? new URL(q.get('wisp') || '/wisp/', location.href).href.replace(/^http/, 'ws') : (q.get('wisp') || null), ...msg,
  }, gpuCanvas ? [gpuCanvas] : []);
}

async function bootFile(file) {
  const head = new Uint8Array(await file.slice(0, 4).arrayBuffer());
  const macho = head[0] === 0xcf && head[1] === 0xfa && head[2] === 0xed && head[3] === 0xfe;
  // A disk image is read where it is, on demand (web/lazydisk.mjs: a .dmg by its
  // block table, a raw image as is; changes in an OPFS overlay), so nothing is
  // imported first. ?import=1: copy it into OPFS instead (inflated; a raw image
  // byte for byte, refused over 8 GB unless ?raw=1). ?direct=1: the older
  // in-place reader for raw images (web/worker.mjs fileDisk; changes in memory).
  const lazy = !macho && q.get('import') !== '1' && q.get('direct') !== '1';
  const direct = !macho && !/\.dmg$/i.test(file.name) && q.get('direct') === '1';
  if (!macho && !lazy && !direct && !/\.dmg$/i.test(file.name) && file.size > 8 * 2 ** 30 && !q.has('raw')) {
    status.textContent = `${file.name} is a raw ${(file.size / 2 ** 30).toFixed(0)} GB image: drop the .dmg that make-disk.sh made instead (it is compressed; ?raw=1 to force).`;
    return;
  }
  status.textContent = `${file.name}: ${macho ? 'Mach-O, booting it as init from a RAM disk' : 'disk image'}`;
  if (macho) boot({ ramdisk: await file.arrayBuffer() });
  else boot({ diskFile: file, direct, lazy });
}

// delete whatever this site keeps in OPFS (the imported disk)
document.getElementById('clear').addEventListener('click', async () => {
  worker?.terminate(); worker = null; xnu.state = 'idle';
  try {
    const dir = await navigator.storage.getDirectory();
    const names = [];
    for await (const [name] of dir.entries()) names.push(name);
    for (const name of names) await dir.removeEntry(name, { recursive: true });
    const est = await navigator.storage.estimate?.();
    status.textContent = `cleared ${names.length} stored file(s)` + (est ? `; this site now uses ${(est.usage / 2 ** 20).toFixed(0)} MiB` : '');
  } catch (e) { status.textContent = 'could not clear storage: ' + e.message; }
});
document.getElementById('file').addEventListener('change', (e) => { const f = e.target.files[0]; if (f) bootFile(f); });
const drop = document.getElementById('drop');
for (const t of ['dragenter', 'dragover']) drop.addEventListener(t, (e) => { e.preventDefault(); drop.classList.add('over'); });
for (const t of ['dragleave', 'drop']) drop.addEventListener(t, () => drop.classList.remove('over'));
drop.addEventListener('drop', (e) => { e.preventDefault(); const f = e.dataTransfer.files[0]; if (f) bootFile(f); });
// Dropping a file anywhere else would navigate away from the page.
window.addEventListener('dragover', (e) => e.preventDefault());
window.addEventListener('drop', (e) => e.preventDefault());

if (q.get('guest')) {
  const name = q.get('guest');
  fetch(`guests/${encodeURIComponent(name)}`).then((r) => r.blob()).then((b) => bootFile(new File([b], name)));
} else if (q.get('disk') === 'opfs') {
  boot({ diskName: 'disk.img' });
} else if (q.get('disk')) {   // ?disk=URL: an image (raw or .dmg) on a server that answers Range requests, read on demand
  boot({ diskUrl: new URL(q.get('disk'), location.href).href });
}
