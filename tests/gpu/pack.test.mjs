// A pack (gpu/metal2webgpu/scan/pretranslate.mjs) made from what one run recorded serves the next run: every translation and
// no miss, whatever order the slots are set in; made for another host's capabilities it serves nothing, and --check says so.
//   node --test tests/gpu/pack.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { nodeShaderCache } from '../../host/gpu.mjs';
import { host, metallib, root, str, u64, done } from './harness.mjs';

const lib = metallib(path.join(root, 'tests/gpu/robust.metal')), d = fs.mkdtempSync(path.join(os.tmpdir(), 'pack-'));
test.after(() => fs.rmSync(d, { recursive: true, force: true }));
fs.writeFileSync(path.join(d, 'l.metallib'), lib); fs.writeFileSync(path.join(d, 'libs'), path.join(d, 'l.metallib') + '\n');
const pre = (args, env = {}) => execFileSync(process.execPath, [path.join(root, 'gpu/metal2webgpu/scan/pretranslate.mjs'), ...args], { encoding: 'utf8', env: { ...process.env, XNU_METALLIBS: path.join(d, 'libs'), ...env } });
async function run(dir, backwards, env = {}) {
  fs.mkdirSync(dir, { recursive: true });
  const H = await host({ cache: nodeShaderCache(fs, dir), env }), P = H.process(), b = H.alloc(256);
  await P.run([9, 1, H.put(lib), lib.length, H.alloc(65536), 65536], [10, 2, 1, str('vs'), 0], [10, 3, 1, str('smp'), 0], [10, 4, 1, str('buf'), 0], P.pipeline(6, 2, 3), P.pipeline(7, 2, 4), [1, 20, 256, b],
    [8, 8, 1, 1, 0, 0, 0, 0, 1, 0, u64(0), u64(0x447a0000), 1], [3, 5, 2, 125, 16, 16, 1, 1, 1, 1, 5, 0, 0], [3, 9, 2, 110, 16, 16, 1, 1, 1, 1, 1, 0, 0], [3, 10, 2, 70, 16, 16, 1, 1, 1, 1, 1, 0, 0]);
  const set = [[24, 1, 0, 9], [24, 1, 3, 10], [25, 1, 0, 8], [25, 1, 2, 8], [22, 1, 3, 20, 0], [22, 1, 1, 20, 0], [22, 0, 2, 20, 0], [22, 0, 0, 20, 0]];
  for (const p of [6, 7]) await P.run(P.begin(5), [21, p], ...(backwards ? [...set].reverse() : set), [28, 3, 0, 3, 1, 0], [30]);
  assert.deepEqual(P.problems(), []);
  return H.g.stats;
}
test('a run, its pack, the next run', async () => {
  const first = path.join(d, 'first'), pack = path.join(d, 'pack'), other = path.join(d, 'other');
  assert.equal((await run(first, false)).cacheMisses, 2);
  const reqs = path.join(d, 'reqs'); fs.copyFileSync(path.join(first, 'requests.jsonl'), reqs);
  fs.mkdirSync(pack); pre([reqs, pack]);
  assert.match(pre(['--check', reqs, pack]), /^2 requests.*\n +2 served$/m);
  for (const backwards of [false, true]) { const s = await run(pack, backwards); assert.equal(s.cacheMisses, 0); assert.equal(s.cacheHits, 2); }
  // made for another host
  const caps = JSON.parse(execFileSync(process.execPath, [path.join(root, 'gpu/metal2webgpu/scan/hostcaps.mjs')], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }));
  caps.limits.maxTextureDimension2D--; fs.writeFileSync(path.join(d, 'caps'), JSON.stringify(caps));
  fs.mkdirSync(other); pre([reqs, other], { XNU_HOSTCAPS: path.join(d, 'caps') });
  assert.match(pre(['--check', reqs, other]), /^ +2 same functions, another state/m);
  assert.equal((await run(other, false)).cacheHits, 0);
});
done(test);
