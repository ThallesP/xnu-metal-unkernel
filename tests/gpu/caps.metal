// What each capability of the guest's MTLDevice (M2W_CAPS, gpu/metal2webgpu/guest/m2w_proto.h) lets a shader do, one function
// or more each; tests/gpu/caps.test.mjs translates them. Own shaders.
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
struct V { float4 p [[position]]; };
vertex V vs(uint i [[vertex_id]]) { V o; o.p = float4(float(i % 3 & 1) * 4 - 1, float(i % 3 >> 1) * 4 - 1, 0, 1); return o; }
fragment float4 fs(V in [[stage_in]]) { return 1; }
// function tables
kernel void fnTable(visible_function_table<float(float)> t [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = t[i & 1](o[i]); }
fragment float4 fnTableFragment(V in [[stage_in]], visible_function_table<float(float)> t [[buffer(0)]]) { return t[uint(in.p.x) & 1](in.p.y); }
// ray tracing
kernel void rays(raytracing::primitive_acceleration_structure a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { raytracing::ray r; r.origin = 0; r.direction = float3(0, 0, 1); r.min_distance = 0; r.max_distance = 1; raytracing::intersector<> x; o[i] = x.intersect(r, a).distance; }
fragment float4 raysFragment(V in [[stage_in]], raytracing::primitive_acceleration_structure a [[buffer(0)]]) { raytracing::ray r; r.origin = 0; r.direction = float3(0, 0, 1); r.min_distance = 0; r.max_distance = 1; raytracing::intersector<> x; return x.intersect(r, a).distance; }
// fragment inputs
fragment float4 bary(V in [[stage_in]], float3 b [[barycentric_coord]]) { return float4(b, 1); }
fragment float4 fetch(V in [[stage_in]], float4 c [[color(0)]]) { return c * 0.5; }
fragment float4 rog(V in [[stage_in]], texture2d<float, access::read_write> t [[texture(0), raster_order_group(0)]]) { uint2 p = uint2(in.p.xy); t.write(t.read(p) + 0.1, p); return 0; }
struct SF { float4 c [[color(0)]]; uint m [[sample_mask]]; };
fragment float4 sampleId(V in [[stage_in]], uint s [[sample_id]]) { return float(s); }
fragment float4 primitiveId(V in [[stage_in]], uint s [[primitive_id]]) { return float(s); }
// textures
kernel void rwR32f(texture2d<float, access::read_write> t [[texture(0)]], uint2 p [[thread_position_in_grid]]) { t.write(t.read(p) + 1, p); }
kernel void rwR32u(texture2d<uint, access::read_write> t [[texture(0)]], uint2 p [[thread_position_in_grid]]) { t.write(t.read(p) + 1, p); }
fragment float4 cubeArray(V in [[stage_in]], texturecube_array<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, float3(1, 0, 0), 1); }
fragment float4 lodQuery(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.calculate_clamped_lod(s, in.p.xy / 16); }
fragment float4 minLod(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.p.xy / 16, min_lod_clamp(1.0)); }
fragment float4 msArray(V in [[stage_in]], texture2d_ms_array<float> t [[texture(0)]]) { return t.read(uint2(in.p.xy), 0, 0); }
// argument buffers
struct A1 { texture2d<float> t [[id(0)]]; sampler s [[id(1)]]; constant float4 *c [[id(2)]]; };
fragment float4 arg1(V in [[stage_in]], constant A1 &a [[buffer(0)]]) { return a.t.sample(a.s, in.p.xy / 16) + a.c[0]; }
struct A2 { array<texture2d<float>, 8> t; };
fragment float4 arg2(V in [[stage_in]], device A2 *a [[buffer(0)]], constant uint &k [[buffer(1)]]) { return a[k].t[uint(in.p.x) & 7].read(uint2(in.p.xy)); }
// vertex outputs
struct VL { float4 p [[position]]; uint l [[render_target_array_index]]; };
vertex VL layered(uint i [[vertex_id]]) { VL o; o.p = float4(float(i % 3 & 1) * 4 - 1, float(i % 3 >> 1) * 4 - 1, 0, 1); o.l = i & 1; return o; }
struct VP { float4 p [[position]]; uint l [[viewport_array_index]]; };
vertex VP viewport(uint i [[vertex_id]]) { VP o; o.p = float4(float(i % 3 & 1) * 4 - 1, float(i % 3 >> 1) * 4 - 1, 0, 1); o.l = i & 1; return o; }
struct VC { float4 p [[position]]; float c [[clip_distance]] [2]; };
vertex VC clipDistance(uint i [[vertex_id]]) { VC o; o.p = float4(float(i % 3 & 1) * 4 - 1, float(i % 3 >> 1) * 4 - 1, 0, 1); o.c[0] = o.c[1] = 1; return o; }
vertex V baseVertex(uint i [[vertex_id]], uint n [[instance_id]], uint bv [[base_vertex]], uint bi [[base_instance]]) { V o; o.p = float4(float((i - bv) % 3 & 1) * 4 - 1, float((i - bv) % 3 >> 1) * 4 - 1, float(n - bi), 1); return o; }
// arithmetic and groups
kernel void int64(device ulong *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = o[i] * 3 + (o[i] >> 5); }
kernel void atomicFloat(device atomic_float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { atomic_fetch_add_explicit(o, 1.0, memory_order_relaxed); }
kernel void simdSum(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = simd_sum(o[i]); }
kernel void quadSum(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = quad_sum(o[i]); }
kernel void nonUniform(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]], uint n [[threads_per_threadgroup]], uint g [[threads_per_grid]]) { o[i] = n + g; }
kernel void bfloats(device bfloat *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = o[i] * 2.0bf; }
kernel void buffers31(device float *a [[buffer(0)]], device float *b [[buffer(1)]], device float *c [[buffer(2)]], device float *d [[buffer(3)]], device float *e [[buffer(4)]], device float *f [[buffer(5)]], device float *g [[buffer(6)]], device float *h [[buffer(7)]], device float *j [[buffer(8)]], device float *k [[buffer(9)]], device float *l [[buffer(10)]], device float *m [[buffer(30)]], uint i [[thread_position_in_grid]]) { a[i] = b[i] + c[i] + d[i] + e[i] + f[i] + g[i] + h[i] + j[i] + k[i] + l[i]; m[i] = a[i]; }
// not expressible in WebGPU: unoffered, and refused
struct IB { half4 a [[color(0)]]; };
struct IE { half4 a [[raster_order_group(0)]]; };
fragment float4 imageBlock(V in [[stage_in]], IE ib [[imageblock_data]]) { return float4(ib.a); }
kernel void tile(imageblock<IB, imageblock_layout_implicit> ib, ushort2 p [[thread_position_in_threadgroup]], device float *o [[buffer(1)]]) { o[p.x] = ib.read(p).a.x; }
fragment float4 sparse(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { auto c = t.sparse_sample(s, in.p.xy / 16); return c.resident() ? c.value() : 0; }
kernel void atomic64(device atomic_ulong *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { atomic_max_explicit(o, ulong(i), memory_order_relaxed); }
struct AV { float4 p [[position]]; float k [[shared]]; };
vertex AV amplify(uint i [[vertex_id]], uint a [[amplification_id]]) { AV o; o.p = float4(float(i % 3 & 1) * 4 - 1 + a, float(i % 3 >> 1) * 4 - 1, 0, 1); o.k = 1; return o; }
