// The host GPU's WebGPU capabilities as AirWgsl's HostCaps (features, limits, WGSL language features), from Dawn
// under Node (the same device host/gpu.mjs creates): the coverage scan translates against them.
//   node gpu/metal2webgpu/scan/hostcaps.mjs [WEBGPU_PKG_DIR] > work/m2w/hostcaps.json
import fs from 'node:fs';
import { createRequire } from 'node:module';
import { createGpu } from '../../../host/gpu.mjs';
const pkg = process.argv[2] ?? new URL('../../../work/gpu-node/node_modules/', import.meta.url).pathname;
const { create, globals } = createRequire(pkg.replace(/\/?$/, '/'))('webgpu');
Object.assign(globalThis, globals);
const gpu = create([]);
const adapter = await gpu.requestAdapter();
const want = ['shader-f16', 'float32-filterable', 'bgra8unorm-storage', 'depth32float-stencil8'];
const limits = {};
for (const k in adapter.limits) if (typeof adapter.limits[k] === 'number') limits[k] = adapter.limits[k];
// the device as host/gpu.mjs creates it: its features include implied ones (core-features-and-limits)
const device = await adapter.requestDevice({ requiredFeatures: want.filter((f) => adapter.features.has(f)), requiredLimits: limits });
const features = [...device.features].sort();
// what the self-test says of this host's f32 arithmetic (host/gpu.mjs): the requests carry it
let math = null;
const aw = process.env.XNU_AIRWGSL ?? new URL('../../../work/m2w/target-js/wasm32-unknown-unknown/release/airwgsl_js.wasm', import.meta.url).pathname;
if (fs.existsSync(aw)) math = (await createGpu({ gpu, memory: () => new ArrayBuffer(1 << 16), airwgsl: fs.readFileSync(aw) })).math;
const wgsl = [...(gpu.wgslLanguageFeatures ?? [])].sort();
process.stdout.write(JSON.stringify({ features, limits, wgsl_language_features: wgsl, math, adapter: adapter.info?.description ?? '' }, null, 1) + '\n');
process.exit(0);
