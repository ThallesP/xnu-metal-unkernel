// Fragment functions for tests/gpu/shaders.test.mjs: drawn by the Mac's own Metal and by host/gpu.mjs (AirWgsl -> WGSL)
#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; float2 uv; };
vertex V vs(uint i [[vertex_id]]) { V o; o.p = float4(float(i & 1) * 4 - 1, float(i >> 1) * 4 - 1, 0, 1); o.uv = float2(float(i & 1) * 2, float(i >> 1) * 2); return o; }
// [[point_coord]] in a triangle has no value (Metal's differs from shader to shader): selected away, as in QuartzCore's
// generic fragment function.
fragment float4 pc(V in [[stage_in]], float2 c [[point_coord]], texture2d<float> t [[texture(0)]]) { return float4(t.get_width() == 8 ? in.uv : c, in.uv.x, 1); }
fragment float4 pch(V in [[stage_in]], float2 c [[point_coord]], texture2d<half> t [[texture(0)]]) { half2 h = t.get_width() == 8 ? half2(in.uv) : half2(c); return float4(float2(h), 0, 1); }
// uv * 1.5 - 0.25: both outside the texture and inside it
fragment float4 norm(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv * 1.5 - 0.25); }
fragment float4 pixel(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, (in.uv * 1.5 - 0.25) * 8); }
fragment float4 lvl0(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv * 1.5 - 0.25, level(0)); }
fragment float4 lvl1(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv * 1.5 - 0.25, level(1)); }
fragment float4 lvlh(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv * 1.5 - 0.25, level(0.5)); }
// 8 texels over 2 pixels: an implicit level of 2
fragment float4 mini(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv * 8); }
fragment float4 rd(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.read(uint2(in.p.xy) % 8); }
fragment float4 half4t(V in [[stage_in]], texture2d<half> t [[texture(0)]], sampler s [[sampler(0)]]) { return float4(t.sample(s, in.uv * 1.5 - 0.25)); }
constexpr sampler cpix(coord::pixel, filter::linear, address::clamp_to_edge);
constexpr sampler crep(filter::linear, address::repeat);
fragment float4 cpixel(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.sample(cpix, (in.uv * 1.5 - 0.25) * 8); }
fragment float4 crepeat(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.sample(crep, in.uv * 1.5 - 0.25); }
