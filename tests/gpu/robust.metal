// For tests/gpu/robust.test.mjs
#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; };
vertex V vs(uint i [[vertex_id]]) { V o; o.p = float4(float(i % 3 & 1) * 4 - 1, float(i % 3 >> 1) * 4 - 1, 0, 1); return o; }
fragment float4 rd(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.read(uint2(in.p.xy) % uint2(t.get_width(), t.get_height())); }
// what it reads of t, plus a quarter (t may be the target)
fragment float4 more(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.read(uint2(in.p.xy)) + 0.25; }
fragment float4 smp(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.p.xy / 16, level(0)) + float4(0.125); }
fragment float4 buf(V in [[stage_in]], constant float4 *c [[buffer(3)]]) { return c[0] + 0.5; }
fragment float4 lvl(V in [[stage_in]], texture2d<float> t [[texture(0)]], constant uint &l [[buffer(0)]]) { return t.read(uint2(in.p.xy) % uint2(t.get_width(l), t.get_height(l)), l); }
fragment float4 cube(V in [[stage_in]], texturecube<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, float3(-1, 0, 0), level(0)); }
fragment float4 arr(V in [[stage_in]], texture2d_array<float> t [[texture(0)]]) { return t.read(uint2(0), 2); }
fragment float4 count(V in [[stage_in]], device uint *n [[buffer(0)]]) { n[uint(in.p.y) * 16 + uint(in.p.x)] = 7; return 0; }
fragment float4 seen(V in [[stage_in]], const device uint *n [[buffer(0)]]) { return float(n[uint(in.p.y) * 16 + uint(in.p.x)]); }
kernel void fill(device uint *a [[buffer(0)]], constant uint &v [[buffer(1)]], uint i [[thread_position_in_grid]]) { a[i] = v + i; }
kernel void inc(device uint *a [[buffer(0)]], const device uint *b [[buffer(1)]], uint i [[thread_position_in_grid]]) { a[i] = b[i] + 1; }
kernel void tinc(texture2d<float, access::write> o [[texture(0)]], texture2d<float> t [[texture(1)]], uint2 p [[thread_position_in_grid]]) { o.write(t.read(p) + float4(0.25), p); }
fragment float4 crd(V in [[stage_in]], texturecube<float> t [[texture(0)]]) { return t.read(uint2(0), 4); }
fragment float4 one(V in [[stage_in]], texture1d<float> t [[texture(0)]]) { return t.read(uint(in.p.x)); }
fragment float4 vol(V in [[stage_in]], texture3d<float> t [[texture(0)]]) { return t.read(uint3(0, 0, 2)); }
fragment float4 flt(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.p.xy / 16 * 1.2 - 0.1, level(0)); }
fragment float4 flt3(V in [[stage_in]], texture3d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, float3(0.5), level(0)); }
fragment float4 msr(V in [[stage_in]], texture2d_ms<float> t [[texture(0)]]) { return t.read(uint2(in.p.xy), 1); }
fragment float4 smp3(V in [[stage_in]], texture2d<half> t [[texture(3)]], sampler s [[sampler(0)]]) { return float4(t.sample(s, in.p.xy / 16)); }
fragment float4 solid(V in [[stage_in]]) { return float4(0.5); }
kernel void nothing(uint i [[thread_position_in_grid]]) {}
