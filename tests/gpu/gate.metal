// For tests/gpu/gate.test.mjs: own shaders, one or more per class of what an app's shaders need; drawn by the Mac's Metal too.
#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; };
vertex V vs(uint i [[vertex_id]]) { V o; o.p = float4(float(i % 3 & 1) * 4 - 1, float(i % 3 >> 1) * 4 - 1, 0, 1); return o; }
// a triangle of a fan over a star: stencil-then-cover fills
vertex V star(uint i [[vertex_id]], constant float *k [[buffer(0)]]) { float a = float(i % 3 == 0 ? 0 : (i / 3 + i % 3 - 1) * 2) * 6.2831853 / 5 + k[0]; V o; o.p = float4(i % 3 == 0 ? float2(0) : float2(sin(a), cos(a)) * 0.9, 0, 1); return o; }
fragment float4 solid(V in [[stage_in]], constant float4 *c [[buffer(0)]]) { return c[0]; }
// visible functions: called by name (as RenderBox calls an app's shaders), linked into the pipeline
[[visible]] half4 custom_fn(float2 p, half4 c, constant float *k, texture2d<half> t);
[[visible]] float twice_of(float x);
fragment half4 linkf(V in [[stage_in]], constant float *k [[buffer(0)]], texture2d<half> t [[texture(0)]]) { return custom_fn(in.p.xy, half4(0.25h), k, t); }
constexpr sampler near_(filter::nearest, address::repeat);   // a constant sampler of the linked function
[[visible]] half4 gradient(float2 p, half4 c, constant float *k, texture2d<half> t) { return c + half4(half(k[0]), half(k[1] * p.x / 16), t.sample(near_, p / 4 / 4, level(0)).r, 0.5h); }
constant bool flip [[function_constant(0)]];
constant float scale = flip ? -0.5 : 0.5;
[[visible]] half4 checks(float2 p, half4 c, constant float *k, texture2d<half> t) { return (uint(p.x) ^ uint(p.y)) & 1 ? c : half4(half(scale + 0.5), half(k[2]), 0, 1); }
[[visible]] float doubled(float x) { return x * 2; }
[[visible]] half4 nested(float2 p, half4 c, constant float *k, texture2d<half> t) { return half4(half(twice_of(p.y / 32)), c.gba); }
kernel void linkk(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = twice_of(float(i)) + 1; }
// a pointer (a texture) in a struct in memory
struct Inner { texture2d<float> t; };
struct Holder { Inner in; float4 get(sampler s, float2 p) thread; };
__attribute__((noinline)) float4 Holder::get(sampler s, float2 p) thread { return in.t.sample(s, p); }
kernel void holder(texture2d<float, access::write> o [[texture(0)]], texture2d<float> t [[texture(1)]], sampler s [[sampler(0)]], uint2 p [[thread_position_in_grid]]) {
	Holder h; h.in.t = t; float2 q = (float2(p) + 0.5) / 16; o.write(h.get(s, q) * 0.5 + h.get(s, q.yx) * 0.25, p); }
struct Pair { texture2d<float> t; sampler s; float2 at; };
static float4 look(Pair p) { return p.t.sample(p.s, p.at); }
kernel void pairs(texture2d<float, access::write> o [[texture(0)]], texture2d<float> t [[texture(1)]], sampler s [[sampler(0)]], uint2 p [[thread_position_in_grid]]) {
	Pair a = { t, s, (float2(p) + 0.5) / 16 }, b = a; b.at = b.at.yx; o.write(p.x & 1 ? look(a) : look(b), p); }
// a float write to half floats, the native rounding
kernel void rounds(texture2d<float, access::write> o [[texture(0)]], uint2 p [[thread_position_in_grid]]) { uint n = p.y * 16 + p.x; float x = as_type<float>(0x3e800000u + n * 0x0000b5a3u); o.write(float4(x, -x, x * 1e-6, x * 4000), p); }
// attributes a kernel declares and does not read
kernel void unusedSimd(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]], ushort a [[thread_index_in_simdgroup]], ushort b [[threads_per_simdgroup]], ushort c [[simdgroup_index_in_threadgroup]]) { o[i] = i * 3; }
// the bits of other formats
fragment uint4 bits(V in [[stage_in]], texture2d<uint> t [[texture(0)]]) { return t.read(uint2(in.p.xy)); }
kernel void setBits(texture2d<uint, access::write> o [[texture(0)]], uint2 p [[thread_position_in_grid]]) { o.write(uint4(0x3c003800u + p.x * 0x00100001u + p.y), p); }
