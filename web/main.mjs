// Page side: pick a file, start the kernel Worker, show its console.
// A Mach-O (magic cf fa ed fe) boots as the RAM-disk init; anything else is a
// disk image (copied into OPFS by the Worker, root on wd0).
// Query: ?kernel=URL&kwemu=URL (default build/xnu.wasm, build/kwemu.wasm),
// ?guest=NAME (boot guests/NAME without picking a file), ?disk=opfs (boot the
// image already in OPFS), and any XNU_* knob (XNU_TIMEOUT, XNU_BOOTARGS, ...).
// window.xnu: { state, output, result, stats, error } for tests (tests/browser).
const q = new URLSearchParams(location.search);
const env = Object.fromEntries([...q].filter(([k]) => k.startsWith('XNU_')));
const con = document.getElementById('console');
const status = document.getElementById('status');
const xnu = window.xnu = { state: 'idle', output: '', result: null, stats: null, error: null };
let worker = null;

function boot(msg) {
  worker?.terminate();
  con.textContent = ''; xnu.output = ''; xnu.state = 'running'; xnu.result = xnu.stats = xnu.error = null;
  worker = new Worker(new URL('worker.mjs', import.meta.url), { type: 'module' });
  worker.onmessage = ({ data: m }) => {
    if (m.type === 'out') {
      xnu.output += m.text;
      const stick = con.scrollTop + con.clientHeight >= con.scrollHeight - 4;
      con.append(m.text);
      if (stick) con.scrollTop = con.scrollHeight;
    } else if (m.type === 'status') {
      status.textContent = m.text;
    } else if (m.type === 'done') {
      Object.assign(xnu, { state: 'done', result: m.result, stats: m.stats });
      const s = m.stats;
      status.textContent = `done in ${((s.fetchMs + s.diskMs + s.instantiateMs + s.bootMs) / 1000).toFixed(1)} s (boot ${(s.bootMs / 1000).toFixed(1)} s), wasm memory ${s.wasmMemoryMiB} MiB`;
    } else if (m.type === 'error') {
      Object.assign(xnu, { state: 'error', error: m.message });
      status.textContent = 'error: ' + m.message.split('\n')[0];
      con.append('\n' + m.message + '\n');
    }
  };
  worker.postMessage({
    type: 'boot',
    kernelUrl: new URL(q.get('kernel') || 'build/xnu.wasm', location.href).href,
    kwemuUrl: new URL(q.get('kwemu') || 'build/kwemu.wasm', location.href).href,
    env, ...msg,
  });
}

async function bootFile(file) {
  const head = new Uint8Array(await file.slice(0, 4).arrayBuffer());
  const macho = head[0] === 0xcf && head[1] === 0xfa && head[2] === 0xed && head[3] === 0xfe;
  status.textContent = `${file.name}: ${macho ? 'Mach-O, booting it as init from a RAM disk' : 'disk image'}`;
  if (macho) boot({ ramdisk: await file.arrayBuffer() });
  else boot({ diskFile: file });
}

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
}
