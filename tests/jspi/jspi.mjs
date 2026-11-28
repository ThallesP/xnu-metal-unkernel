import { readFile } from 'node:fs/promises';
const sleep = new WebAssembly.Suspending(async x => { await new Promise(r => setTimeout(r, 10)); return x * 2; });
const { instance } = await WebAssembly.instantiate(await readFile(new URL('t.wasm', import.meta.url)), { env: { sleep } });
const run = WebAssembly.promising(instance.exports.run);
console.log(await run(3));
