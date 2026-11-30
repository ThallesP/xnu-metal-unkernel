// Argument buffers as apps write them (tests/gpu/arguments.test.mjs): against the Mac's own Metal
#include <metal_stdlib>
using namespace metal;
struct Inner { texture2d<float> t [[id(0)]]; float k [[id(1)]]; };
struct Plain { float a; texture2d<float> t; sampler s; };
struct All { texture2d<float> t [[id(0)]]; sampler s [[id(1)]]; constant float4 *c [[id(2)]]; device float4 *o [[id(3)]]; float4 inl [[id(4)]]; array<texture2d<float>, 4> ts [[id(5)]]; constant Inner *in [[id(9)]]; };
// every kind of member, constant and run-time indices, through a pointer, passed by value
static float4 both(All a, uint2 p, uint k) { return a.t.sample(a.s, float2(p) / 4) + a.ts[k & 3].read(p & 3); }
kernel void all(constant All &a [[buffer(0)]], constant uint &k [[buffer(1)]], uint2 p [[thread_position_in_grid]]) {
	a.o[p.y * 8 + p.x] = both(a, p, k + p.x) + a.c[p.x & 3] + a.inl + a.ts[2].read(p & 3) * 2 + a.in->t.read(p & 3) * a.in->k;
}
// an array of them, one per thread (tier 2)
struct One { texture2d<float> t; float w; };
kernel void bindless(device One *a [[buffer(0)]], device float4 *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = a[i & 3].t.read(uint2(i & 3, 1)) * a[i & 3].w; }
// and an array in each
struct Two { array<texture2d<float>, 2> t; float w; };
kernel void bindless2(device Two *a [[buffer(0)]], device float4 *o [[buffer(1)]], constant uint &k [[buffer(2)]], uint i [[thread_position_in_grid]]) { o[i] = a[i >> 1 & 1].t[i & k].read(uint2(i & 3, 1)) * a[i >> 1 & 1].w; }
// buffers by index, written and read; structs of arguments in structs
struct Bufs { constant float *in[3]; device float *out[2]; Plain p[2]; };
kernel void buffers(constant Bufs &b [[buffer(2)]], uint i [[thread_position_in_grid]]) { b.out[i & 1][i] = b.in[i % 3][i] + b.p[i & 1].a + b.p[1].t.sample(b.p[0].s, float2(0.3)).y; }
struct Writes { array<texture2d<float, access::write>, 3> t; };
kernel void writes(constant Writes &w [[buffer(0)]], uint3 p [[thread_position_in_grid]]) { w.t[p.z].write(float4(p.x, p.y, p.z, 1) / 8, p.xy); }
// handles the GPU puts there
struct Words { ulong w[2]; };
kernel void copies(device Words *from [[buffer(0)]], device Words *to [[buffer(1)]], uint i [[thread_position_in_grid]]) { to[i] = from[3 - i]; }
// a draw: a vertex stage's buffer, a fragment stage's textures
struct V { float4 p [[position]]; float2 uv; };
struct VArgs { constant float2 *pos; float4 shift; };
vertex V vs(constant VArgs &a [[buffer(0)]], uint i [[vertex_id]]) { V v; v.p = float4(a.pos[i], 0, 1) + a.shift; v.uv = a.pos[i] * 0.5 + 0.5; return v; }
struct FArgs { array<texture2d<float>, 3> t [[id(0)]]; array<sampler, 2> s [[id(10)]]; };
fragment float4 fs(V v [[stage_in]], constant FArgs &a [[buffer(3)]], constant uint &k [[buffer(4)]]) { return a.t[k].sample(a.s[k & 1], v.uv); }
// layouts only
struct L2 { Plain p [[id(0)]]; float3 v [[id(3)]]; float m [[id(4)]] [3]; };
struct L3 { Plain ps[2]; float2 u; constant float *b[2]; float4x4 mat; array<sampler, 2> ss; uchar c; half3 h; };
struct L4 { Plain p [[id(10)]]; float z [[id(20)]]; };
struct Deep { Plain p; float q; };
struct L5 { float x; Deep d[2]; float y; };
#define K(n) kernel void layout##n(constant L##n &a [[buffer(n)]], device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]])
K(2) { o[i] = a.v.x; } K(3) { o[i] = a.u.x; } K(4) { o[i] = a.z; } K(5) { o[i] = a.y; }
// not followed: an address made of an integer
kernel void forged(constant ulong &a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = *reinterpret_cast<device float *>(a + i * 4); }
