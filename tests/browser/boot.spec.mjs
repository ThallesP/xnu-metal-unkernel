// The boot cases of tests/guests/cases.json, run in the browser: the guest or
// disk image goes in through the page's file input (as a user's would), the
// kernel runs in the page's Worker, and the console transcript is checked
// like tests/guests/run.py does (expected lines in order, 0x... normalized,
// and a good ending). Transcripts and timings land in test-results/.
import { test, expect } from '@playwright/test';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const MB = path.join(ROOT, 'tests/darwin/mac-built');
const CASES = JSON.parse(fs.readFileSync(path.join(ROOT, 'tests/guests/cases.json'), 'utf8'));
const norm = (l) => l.replace(/0x[0-9a-fA-F]+/g, '0xN').trimEnd();
const TIMEOUT = Number(process.env.XNU_TIMEOUT || 90);

const MAKERS = {
  empty_hfs(file) {
    if (process.platform === 'darwin') {
      fs.rmSync(file, { force: true });
      execFileSync('hdiutil', ['create', '-quiet', '-size', '64m', '-fs', 'HFS+', '-volname', 'testroot',
        '-layout', 'NONE', '-type', 'UDIF', file + '.dmg']);
      fs.renameSync(file + '.dmg', file);
    } else {
      fs.writeFileSync(file, '');
      fs.truncateSync(file, 64 << 20);
      execFileSync('mkfs.hfsplus', ['-s', '-v', 'testroot', file]);
    }
  },
};

async function bootInPage(page, file, testInfo, name) {
  const lines = [];
  page.on('console', (m) => lines.push(`[page ${m.type()}] ${m.text()}`));
  page.on('pageerror', (e) => lines.push(`[page error] ${e.message}`));
  await page.goto(`./?XNU_TIMEOUT=${TIMEOUT}`);
  await page.setInputFiles('#file', file);
  await page.waitForFunction(() => window.xnu.state === 'done' || window.xnu.state === 'error', null,
    { timeout: (TIMEOUT + 60) * 1000, polling: 250 });
  const x = await page.evaluate(() => ({ ...window.xnu }));
  const log = x.output + (x.error ? `\n[worker error] ${x.error}\n` : '') + lines.join('\n');
  fs.writeFileSync(testInfo.outputPath(`${name}.log`), log);
  await testInfo.attach(`${name}.log`, { body: log, contentType: 'text/plain' });
  console.log(`${name}: ${JSON.stringify(x.stats)}`);
  return x;
}

function check(x, want, end) {
  expect(x.error, 'worker error').toBeNull();
  const got = x.output.split('\n').map(norm);
  let i = 0;
  for (const l of got) if (i < want.length && l === want[i]) i++;
  expect(i < want.length ? `missing expected line ${i + 1}: ${want[i]}` : 'all expected lines').toBe('all expected lines');
  expect(end.test(x.output), `good ending (${end})`).toBe(true);
}

for (const [name, c] of Object.entries(CASES.ramdisk)) {
  test(`ramdisk ${name}`, async ({ page }, testInfo) => {
    const want = (c.want || fs.readFileSync(path.join(MB, c.wantFile), 'utf8').split('\n')).filter((l) => l.trim()).map(norm);
    const x = await bootInPage(page, path.join(MB, name), testInfo, name);
    check(x, want, new RegExp(CASES.exitOk));
  });
}

for (const [name, c] of Object.entries(CASES.disk)) {
  test(`disk ${name}`, async ({ page }, testInfo) => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'xnu-disk-'));
    const img = path.join(dir, `${name}.img`);
    MAKERS[c.image](img);
    const x = await bootInPage(page, img, testInfo, name);
    fs.rmSync(dir, { recursive: true, force: true });
    check(x, c.want.map(norm), new RegExp(c.end));
  });
}
