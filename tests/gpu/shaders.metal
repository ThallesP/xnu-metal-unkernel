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
// memory-backed (linear, IOSurface) textures: 1:1 reads into the target, a compute write
fragment float4 rd1(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.read(uint2(in.p.xy)); }
kernel void wr(texture2d<float, access::write> t [[texture(0)]], uint2 p [[thread_position_in_grid]]) { t.write(float4(float(p.x) / 255, float(p.y) / 255, 1, 1), p); }
// framebuffer fetch: every fragment sees what the primitives before it left, its own draw's included
vertex V vs3(uint n [[vertex_id]]) { uint i = n % 3; V o; o.p = float4(float(i & 1) * 4 - 1, float(i >> 1) * 4 - 1, 0, 1); o.uv = 0; return o; }
vertex V vsq(uint i [[vertex_id]], constant float2 *v [[buffer(0)]]) { V o; o.p = float4(v[i], 0, 1); o.uv = 0; return o; }
fragment float4 fetch(V in [[stage_in]], float4 c [[color(0)]]) { return c * 0.5 + float4(0.5, 0.25, 0.125, 0.5); }
// arithmetic, as the host does it (host/gpu.mjs's self-test admits its f32) against Metal's: u, v run over 0.25 to 2.5
#define UV float u = in.uv.x * 3 + 0.25, v = in.uv.y * 3 + 0.25
fragment float4 ma(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { UV; return float4(u * v + 0.5, (u - v) / (u + v), fract(u * 3.7) , fma(u, v, 0.25)) * (t.get_width() ? 1 : 0); }
fragment float4 mp(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { UV; return float4(powr(u, v), sqrt(u), exp2(u - v), log2(v)) * (t.get_width() ? 1 : 0); }
fragment float4 mn(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { UV; return float4(pow(-u, 2.0), pow(-u, 3.0), pow(u, v), exp(-u)) * (t.get_width() ? 1 : 0); }
fragment float4 mt(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { UV; return float4(sin(u * 5), cos(v * 5), atan2(u - 1, v - 1), rsqrt(u)) * (t.get_width() ? 1 : 0); }
fragment float4 mh(V in [[stage_in]], texture2d<half> t [[texture(0)]]) { UV; half a = half(u), b = half(v); half4 r = half4(a * b + 0.5h, sqrt(a), a / b, powr(a, b)); r.xy = t.read(uint2(in.p.xy) % 8).xy * r.xy + r.zw; return float4(r); }
fragment float4 mc(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { UV; return float4(u < v, u >= 1, half(u) > half(v), select(u, v, u != v)) * (t.get_width() ? 1 : 0); }
fragment float4 md(V in [[stage_in]], texture2d<float> t [[texture(0)]]) { UV; float3 n = normalize(float3(u, v, 1)); return float4(dot(n, float3(0.3, 0.6, 0.1)), length(float2(u, v)), smoothstep(0.5, 2, u), mix(u, v, 0.3)) * (t.get_width() ? 1 : 0); }
// refused by AirWgsl (raster order groups)
fragment float4 rog(V in [[stage_in]], float4 c [[color(0), raster_order_group(0)]]) { return c; }
