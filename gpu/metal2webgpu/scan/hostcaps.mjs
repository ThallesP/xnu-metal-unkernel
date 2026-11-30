// The host GPU's WebGPU capabilities as AirWgsl's HostCaps (features, limits, WGSL language features), from Dawn
// under Node (the same device host/gpu.mjs creates): the coverage scan translates against them.
//   node gpu/metal2webgpu/scan/hostcaps.mjs [WEBGPU_PKG_DIR] > work/m2w/hostcaps.json
import { createRequire } from 'node:module';
const pkg = process.argv[2] ?? new URL('../../../work/gpu-node/node_modules/', import.meta.url).pathname;
const { create, globals } = createRequire(pkg.replace(/\/?$/, '/'))('webgpu');
Object.assign(globalThis, globals);
const gpu = create([]);
const adapter = await gpu.requestAdapter();
const want = ['shader-f16', 'float32-filterable', 'bgra8unorm-storage', 'depth32float-stencil8'];
const features = want.filter((f) => adapter.features.has(f)).sort();
const limits = {};
for (const k in adapter.limits) if (typeof adapter.limits[k] === 'number') limits[k] = adapter.limits[k];
const wgsl = [...(gpu.wgslLanguageFeatures ?? [])].sort();
process.stdout.write(JSON.stringify({ features, limits, wgsl_language_features: wgsl, adapter: adapter.info?.description ?? '' }, null, 1) + '\n');
process.exit(0);
