// The language table: Metal Shading Language's builtins, over every value type, each compiled by this Mac's runtime compiler, translated,
// and (kernels over buffers) run on real Metal and on ours, the results compared.
//   node gpu/metal2webgpu/language/table.mjs [--only REGEX] [--no-values] [--update]   (AW_NAMES=FILE: every air.* name met)
// Sources: third_party/AirWgsl/upstream/corpus/generate.py (AGPL-3.0-only, run, not included). Work in a temporary directory.
// Table: language/table.tsv: chapter, builtin, then how many of its typed forms are: not MSL (the compiler refuses), exact (bytes
// equal), close (floats within the tolerance below), differ, translated (not run), refused (and for what). Gate: none of the good
// counts may shrink (exit 1).
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url)), root = path.join(here, '../../..'), args = process.argv.slice(2), opt = (n) => { const i = args.indexOf(n); return i < 0 ? null : args[i + 1]; };
const only = opt('--only') && new RegExp(opt('--only')), T = process.env.LANG_DIR ?? fs.mkdtempSync(path.join(os.tmpdir(), 'lang-'));
const cc = (src, out, ...more) => execFileSync('clang', ['-fobjc-arc', '-O1', '-w', '-framework', 'Foundation', ...more, '-o', path.join(T, out), src], { stdio: ['ignore', 'ignore', 'inherit'] });
fs.mkdirSync(T, { recursive: true });
cc(path.join(root, 'gpu/metal2webgpu/tools/msl2metallib.m'), 'msl'); cc(path.join(here, 'native.m'), 'native', '-framework', 'Metal');
execFileSync('python3', ['-I', '-B', path.join(root, 'third_party/AirWgsl/upstream/corpus/generate.py'), path.join(T, 'corpus')], { stdio: 'ignore' });
const groups = JSON.parse(fs.readFileSync(path.join(T, 'corpus/manifest.json'))).groups.filter((g) => !only || only.test(g.name));
// ---- compile each group, dropping the forms the compiler refuses
const forms = [];   // { group, chapter, name, builtin, fn, msl, run, input }
const scalar = (p) => { const t = [].concat(p.args ?? [], p.type ?? [], p.from ?? [], p.src ?? [])[0]; return typeof t === 'string' ? t.replace(/\d.*$/, '') : 'float'; };
const inputOf = (p) => ({ bool: 'bool', half: 'half', bfloat: 'bfloat', float: 'float' }[scalar(p)] ?? 'int');
let compiled = 0;
const builtinOf = (g, p) => p.fn ?? p.builtin ?? p.op ?? p.method ?? g.name;
const pending = groups.slice();
function build(g) {
  const src = fs.readFileSync(path.join(T, 'corpus', g.file), 'utf8'), parts = src.split(/^\/\/ variant (\d+):.*$/m), head = parts[0], vs = new Map();
  for (let i = 1; i < parts.length; i += 2) vs.set(+parts[i], parts[i + 1]);
  const dead = new Map(), lib = path.join(T, g.name + '.metallib'), tmp = path.join(T, g.name + '.metal');
  for (let round = 0; round < 12; round++) {
    let text = head, line = head.split('\n').length; const at = [];
    for (const [k, v] of vs) if (!dead.has(k)) { const s = `// variant ${k}${v}`; at.push([line, k]); text += s; line += s.split('\n').length - 1; }
    fs.writeFileSync(tmp, text);
    const r = spawnSync(path.join(T, 'msl'), [tmp, lib, '-std=metal3.1'], { encoding: 'utf8', maxBuffer: 1 << 28 });
    if (r.status === 0) return { lib, vs, dead };
    let n = 0;
    for (const m of r.stderr.matchAll(/program_source:(\d+):\d+: (?:fatal )?error: (.*)/g)) { const L = +m[1]; let k = null; for (const [l, v] of at) { if (l > L) break; k = v; } if (k !== null && !dead.has(k)) { dead.set(k, m[2]); n++; } }
    if (!n) return { lib: null, vs, dead, error: r.stderr.slice(0, 200) };
  }
  return { lib: null, vs, dead, error: 'rounds' };
}
for (const g of groups) {
  const b = build(g); compiled++;
  for (const [k, v] of b.vs) {
    if (k === 0) continue;
    const p = g.variants[k]?.params ?? {};
    forms.push({ group: g.name, chapter: g.chapter, builtin: String(builtinOf(g, p)), fn: `v${k}`, msl: b.lib && !b.dead.has(k), error: b.dead.get(k) ?? b.error, lib: g.name + '.metallib', input: inputOf(p) + '.in',
      run: /^\s*kernel void v\d+\(device const uchar \*in_bytes \[\[buffer\(0\)\]\], device uchar \*r \[\[buffer\(30\)\]\], uint i \[\[thread_position_in_grid\]\]\)/m.test(v) && !/thread_index|simd|quad/.test(v) });
  }
  fs.rmSync(path.join(T, g.name + '.metal'), { force: true });
}
console.error(`${groups.length} groups, ${forms.length} forms, ${forms.filter((f) => f.msl).length} compile`);
// ---- inputs, a file a scalar type: 4 arguments of 4096 bytes
{
  let s = 7; const rnd = () => ((s = (Math.imul(s, 1103515245) + 12345) >>> 0) >>> 8) / 16777216;
  const F = [0, 1, -1, 0.5, 2, -0.25, 3.75, 1e-3, 100.5, -7.125, 0.1, 0.9], half = (x) => { const f = new Float32Array([x]), u = new Uint32Array(f.buffer)[0], e = (u >>> 23 & 255) - 112; return e <= 0 ? (u >>> 16 & 0x8000) : (u >>> 16 & 0x8000) | e << 10 | (u >>> 13 & 1023); };
  const make = (name, n, w) => { const b = Buffer.alloc(16384); for (let i = 0; i < 16384 / n; i++) w(b, i, i % 4096 < F.length ? F[(i + (i >> 8)) % F.length] : (rnd() * 8 - 4)); fs.writeFileSync(path.join(T, name + '.in'), b); };
  make('float', 4, (b, i, x) => b.writeFloatLE(x, i * 4)); make('half', 2, (b, i, x) => b.writeUInt16LE(half(x), i * 2));
  make('bfloat', 2, (b, i, x) => b.writeUInt16LE(new Uint32Array(new Float32Array([x]).buffer)[0] >>> 16, i * 2)); make('bool', 1, (b, i) => { b[i] = rnd() > 0.5 ? 1 : 0; }); make('int', 1, (b, i) => { b[i] = i % 7 === 0 ? 0 : i % 11 === 0 ? 255 : rnd() * 256; });
}
// ---- translation of every form (the scan, natively)
const tree = path.join(T, 'tree');
execFileSync(path.join(root, 'gpu/metal2webgpu/airwgsl-js/source.sh'), [tree], { stdio: 'ignore' });
const A = path.join(tree, 'third_party/AirWgsl'); fs.copyFileSync(path.join(root, 'gpu/metal2webgpu/scan/scan.rs'), path.join(A, 'patched/examples/scan.rs'));
const target = process.env.CARGO_TARGET_DIR ?? path.join(T, 'target');
execFileSync('cargo', ['build', '-q', '--release', '--example', 'scan'], { cwd: path.join(A, 'patched'), env: { ...process.env, CARGO_TARGET_DIR: target, AIRWGSL_INTRINSICS: path.join(A, 'intrinsics.toml') }, stdio: ['ignore', 'ignore', 'inherit'] });
fs.writeFileSync(path.join(T, 'libs.txt'), [...new Set(forms.filter((f) => f.msl).map((f) => path.join(T, f.lib)))].join('\n'));
const caps = JSON.parse(execFileSync(process.execPath, [path.join(root, 'gpu/metal2webgpu/scan/hostcaps.mjs')], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }));
execFileSync(path.join(target, 'release/examples/scan'), [path.join(T, 'libs.txt'), path.join(T, 'scan.tsv'), process.env.JOBS ?? '4', path.join(T, 'fns.tsv')], { env: { ...process.env, AW_FEATURES: caps.features.join(',') }, stdio: 'inherit' });
const result = new Map(fs.readFileSync(path.join(T, 'fns.tsv'), 'utf8').split('\n').filter(Boolean).map((l) => { const c = l.split('\t'); return [`${c[0]}\t${c[1]}`, c[3]]; }));
for (const f of forms) f.state = !f.msl ? 'not MSL' : (result.get(`${f.lib}\t${f.fn}`) ?? 'same as another') === 'ok' ? 'translated' : result.get(`${f.lib}\t${f.fn}`) ?? 'translated';
// ---- values: real Metal and ours
if (!args.includes('--no-values')) {
  const jobs = forms.filter((f) => f.msl && f.run);
  // (a kernel Metal aborts on ends the program: noted, and the rest goes on)
  const all = path.join(T, 'native.out'); fs.writeFileSync(all, '');
  for (let at = 0; at < jobs.length;) {
    fs.writeFileSync(path.join(T, 'part.tsv'), jobs.slice(at).map((f) => `${f.lib}\t${f.fn}\t${f.input}`).join('\n') + '\n');
    spawnSync(path.join(T, 'native'), [T, path.join(T, 'part.tsv'), path.join(T, 'part.out')], { stdio: 'ignore', env: { ...process.env, MTL_DEBUG_LAYER: '0' } });
    const b = fs.readFileSync(path.join(T, 'part.out')), n = Math.floor(b.length / 1025); fs.appendFileSync(all, b.subarray(0, n * 1025)); at += n;
    if (at < jobs.length) { fs.appendFileSync(all, Buffer.alloc(1025)); at++; }
  }
  const want = fs.readFileSync(path.join(T, 'native.out')); console.error(`${jobs.length} run on Metal`);
  const { host, str } = await import('../../../tests/gpu/harness.mjs'); let H = null, P, done2 = 0;
  const close = (a, b, size) => { for (let i = 0; i < 1024; i += size) { let x, y; if (size === 4) { x = a.readFloatLE(i); y = b.readFloatLE(i); } else { const h = (u) => { const e = u >> 10 & 31, m = u & 1023, s = u & 0x8000 ? -1 : 1; return e === 31 ? (m ? NaN : s * Infinity) : s * (e ? 2 ** (e - 15) * (1 + m / 1024) : m * 2 ** -24); }; x = h(a.readUInt16LE(i)); y = h(b.readUInt16LE(i)); } if (!(Object.is(x, y) || x === y || (Number.isNaN(x) && Number.isNaN(y)) || Math.abs(x - y) <= (size === 4 ? 3e-5 : 4e-3) * Math.max(1e-2, Math.abs(y)))) return false; } return true; };
  for (let k = 0; k < jobs.length; k += 64) {
    if (k % 1024 === 0) { H = await host(); P = H.process(); }
    const part = jobs.slice(k, k + 64), libs = new Map(), cmds = []; let id = 1000 + k * 8;
    const ins = new Map(), out = [];
    for (const f of part) {
      if (!libs.has(f.lib)) { const b = fs.readFileSync(path.join(T, f.lib)); libs.set(f.lib, ++id); cmds.push([9, id, H.put(b), b.length, H.alloc(1 << 16), 1 << 16]); }
      if (!ins.has(f.input)) { const b = fs.readFileSync(path.join(T, f.input)); ins.set(f.input, ++id); cmds.push([1, id, b.length, H.put(b)]); }
      const at = H.alloc(1024); H.u8.fill(0, at, at + 1024); const fid = ++id, pid = ++id, bid = ++id; out.push([at, pid, bid, ins.get(f.input)]);
      cmds.push([10, fid, libs.get(f.lib), str(f.fn), 0], [11, pid, fid], [1, bid, 1024, at]);
    }
    await P.run(...cmds); P.problems();
    for (const [i, f] of part.entries()) {
      const [at, pid, bid, inb] = out[i], d0 = JSON.stringify(H.drops()); await P.run([40], [41, pid], [22, 2, 0, inb, 0], [22, 2, 30, bid, 0], [43, 4, 1, 1, 4, 1, 1], [44]);
      const lines = P.problems(), said = JSON.stringify(H.drops()) !== d0 ? [...lines, 'dropped'] : lines, o = (k + i) * 1025, w = want.subarray(o + 1, o + 1025), h = Buffer.from(H.u8.subarray(at, at + 1024));
      f.state = want[o] !== 1 ? 'Metal refuses' : said.length ? (f.state !== 'translated' ? f.state : /(?:family|compiler|refusal):([\w-]+)/.exec(said.join())?.[0] ?? 'host: ' + (said.find((x) => !/constants/.test(x)) ?? said[0]).replace(/^.*?op \d+: /, '').slice(0, 50)) : h.equals(w) ? 'exact' : close(h, w, 4) || close(h, w, 2) ? 'close' : 'differ';
      if (f.state === 'differ' && process.env.LANG_SHOW) console.error(f.group, f.fn, JSON.stringify(groups.find((g) => g.name === f.group).variants[+f.fn.slice(1)].params), w.subarray(0, 16).toString('hex'), h.subarray(0, 16).toString('hex'));
    }
    done2 += part.length; if (done2 % 2048 < 64) console.error(`${done2} of ${jobs.length} run here`);
  }
}
// ---- the table
const rows = new Map();
for (const f of forms) { const key = `${f.chapter}\t${f.builtin}`, r = rows.get(key) ?? new Map(); r.set(f.state, (r.get(f.state) ?? 0) + 1); rows.set(key, r); }
const GOOD = ['exact', 'close', 'translated'], total = new Map();
for (const r of rows.values()) for (const [s, n] of r) total.set(s, (total.get(s) ?? 0) + n);
let tsv = `# ${execFileSync('sw_vers', ['-buildVersion'], { encoding: 'utf8' }).trim()}; chapter, builtin, forms by state\n`;
for (const [k, r] of [...rows].sort()) tsv += `${k}\t${[...r].sort().map(([s, n]) => `${s}=${n}`).join('\t')}\n`;
const file = path.join(here, 'table.tsv'), good = (text) => new Map(text.split('\n').filter((l) => l && l[0] !== '#').map((l) => { const [c, b, ...s] = l.split('\t'); return [`${c}\t${b}`, Object.fromEntries(s.map((x) => { const i = x.lastIndexOf('='); return [x.slice(0, i), +x.slice(i + 1)]; }))]; }));
let bad = 0;
if (args.includes('--update')) fs.writeFileSync(file, tsv);
else if (fs.existsSync(file)) { const a = good(fs.readFileSync(file, 'utf8')), b = good(tsv); for (const [k, x] of b) { const y = a.get(k); if (!y) continue; const g = (o) => GOOD.reduce((n, s) => n + (o[s] ?? 0), 0); if (g(x) < g(y) || (x.exact ?? 0) + (x.close ?? 0) < (y.exact ?? 0) + (y.close ?? 0) || (x.differ ?? 0) > (y.differ ?? 0)) { bad++; console.log('WORSE', k, JSON.stringify(y), JSON.stringify(x)); } } }
for (const [s, n] of [...total].sort((a, b) => b[1] - a[1])) console.log(String(n).padStart(7), s);
if (!process.env.LANG_DIR) fs.rmSync(T, { recursive: true, force: true });
process.exit(bad ? 1 : 0);
