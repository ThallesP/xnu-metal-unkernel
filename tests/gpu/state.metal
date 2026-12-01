// For tests/gpu/state.test.mjs
#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; float2 uv; };
vertex V vs(uint i [[vertex_id]], constant float4 &k [[buffer(0)]]) { V o; float2 c = float2(i & 1, i >> 1) * 2; o.uv = c; o.p = float4(c * 2 - 1, k.x + c.x * k.y, 1); return o; }
fragment float4 grad(V in [[stage_in]], constant float4 &k [[buffer(0)]]) { return fract(float4(in.uv * 3, in.uv.x * in.uv.y * 7, 1) + k.z); }
fragment float4 smp(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv * 1.3); }
fragment float4 lvl(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant float4 &k [[buffer(0)]]) { return t.sample(s, in.uv, level(k.w)); }
kernel void inc(device uint *a [[buffer(0)]], uint i [[thread_position_in_grid]]) { a[i] = a[i] * 3 + i; }
