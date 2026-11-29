// The guest's Metal on the page's GPU (?gpu=1): host/gpu.mjs replays the
// command batches of the guest's XnuCpuMetal host backend
// (gpu/metal2webgpu/guest) on navigator.gpu in the kernel's Worker, AirWgsl
// (served at /gpu/airwgsl_js.wasm) translating the guest's metallibs to WGSL.
// The image is used in place (?direct=1: no OPFS copy), single-user,
// read-only; metalprobe (fill, clear, compute: each checked by the probe
// against its expected value) and metalbench (a textured quad, 30 frames,
// pixels compared with the Mac's own Metal) run from /usr/local/bin.
//   XNU_GPU_IMG: an image staged by gpu/metal2webgpu/tools/stage-host-backend.sh
//     IMG work/bin/metalprobe work/bin/metalbench (default work/gfx.img; skipped without it)
//   XNU_BUILD (playwright.config.mjs): a kernel with XNUWasmGPU (port/iokit-wasm)
import { test, expect, chromium } from '@playwright/test';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const IMG = process.env.XNU_GPU_IMG || path.join(ROOT, 'work/gfx.img');
const AW = path.join(ROOT, 'work/m2w/target-js/wasm32-unknown-unknown/release/airwgsl_js.wasm');
const PROMPT = /(?:root|I have no name!)# /g;

test('guest Metal on the page\'s WebGPU', async ({ baseURL }, testInfo) => {
  test.skip(!fs.existsSync(IMG), `no ${IMG} (gpu/metal2webgpu/tools/stage-host-backend.sh)`);
  test.skip(!fs.existsSync(AW), 'no AirWgsl wasm (docs/metal2webgpu.md)');
  test.setTimeout(10 * 60_000);
  // headless Chrome: WebGPU on the Mac's Metal (headless has no GPU process by default without these)
  const browser = await chromium.launch({ args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-angle=metal', '--enable-gpu'] });
  const page = await browser.newPage({ baseURL });
  const lines = [];
  page.on('console', (m) => lines.push(`[page ${m.type()}] ${m.text()}`));
  const t0 = Date.now();
  try {
    await page.goto('./?gpu=1&direct=1&XNU_DISK_RO=1&XNU_DRAM_MIB=2048&XNU_BOOTARGS=-s');
    expect(await page.evaluate(() => self.crossOriginIsolated)).toBe(true);
    const adapter = await page.evaluate(async () => {
      const a = await navigator.gpu?.requestAdapter();
      return a ? `${a.info?.vendor} ${a.info?.architecture} ${a.info?.description}` : null;
    });
    console.log(`WebGPU adapter: ${adapter}`);
    expect(adapter).not.toBeNull();
    await page.setInputFiles('#file', IMG);
    const prompts = () => page.evaluate(() => (window.xnu.output.match(/(?:root|I have no name!)# /g) || []).length);
    const wait = (n, ms) => page.waitForFunction((n) => (window.xnu.output.match(/(?:root|I have no name!)# /g) || []).length >= n
      || window.xnu.state !== 'running', n, { timeout: ms, polling: 200 });
    await wait(1, 5 * 60_000);
    const tPrompt = Date.now();
    const st = [];
    for (const c of ['/usr/local/bin/metalprobe', '/usr/local/bin/metalbench']) {
      const n = await prompts();
      await page.evaluate((c) => window.xnu.type(c + '\n'), c);
      await wait(n + 1, 4 * 60_000);
      st.push(await page.evaluate(() => window.xnu.gpuStats()));
    }
    // the host's side of metalbench's batches: replay (decode + encode + submit + readbacks) and the GPU wait
    const d = Object.fromEntries(Object.keys(st[1]).map((k) => [k, st[1][k] - st[0][k]]));
    console.log(`host GPU, metalbench: ${d.batches} batches, ${d.commands} commands, ${d.draws} draws, ${d.compiles} compiles; ` +
      `replay ${(d.ms / d.batches).toFixed(2)} ms/batch (of it waiting on the GPU ${(d.waitMs / d.batches).toFixed(2)}), ` +
      `up ${(d.upBytes / 1024).toFixed(0)} KiB, down ${(d.downBytes / 1024).toFixed(0)} KiB; totals ${JSON.stringify(st[1])}`);
    const x = await page.evaluate(() => ({ output: window.xnu.output, error: window.xnu.error, state: window.xnu.state }));
    fs.writeFileSync(testInfo.outputPath('gpu.log'), `${x.output}\n${x.error || ''}\n${lines.join('\n')}`);
    console.log(`prompt after ${((tPrompt - t0) / 1000).toFixed(1)} s, probes ${((Date.now() - tPrompt) / 1000).toFixed(1)} s`);
    for (const l of x.output.split(/\r?\n/)) if (/^(metalprobe|metalbench|\[gpu\])/.test(l)) console.log(l);
    expect(x.error).toBeNull();
    expect(x.output).toContain('[gpu] host GPU:');
    expect(x.output).toContain('device xnu-wasm host GPU (WebGPU)');
    expect(x.output).toContain('fill -> 0x01010101 (want 0x01010101)');
    expect(x.output).toMatch(/clear -> 0xffff80(?:00|01|ff) /);
    expect(x.output).toContain('compute a[5]=0x01010106 a[1000]=0x010104e9 (want');
    expect(x.output).toContain('metalprobe: done');
    // the same pixels as the Mac's own Metal (and the Node/Dawn run)
    expect(x.output).toContain('metalbench: pixels 0xff000000 0xff428075 0xff81e912');
    expect(x.output).not.toContain('[gpu] op ');
    expect(x.output).not.toContain('[gpu] WebGPU error');
    expect(x.output).not.toContain('[gpu] batch failed');
  } finally {
    await browser.close();
  }
});
