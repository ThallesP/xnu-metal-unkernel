// The GPU's copy of memory, whoever wrote it (tests/gpu/upload.test.mjs): integers only, so that real Metal and ours agree to the bit
#include <metal_stdlib>
using namespace metal;
struct Vtx { uint w; uint color; };
struct V { float4 p [[position]]; uint color [[flat]]; };
vertex V vs(uint i [[vertex_id]], constant Vtx *v [[buffer(0)]]) { V o; uint w = v[i].w; o.p = float4(float(w & 255) / 127 - 1, float(w >> 8 & 255) / 127 - 1, 0, 1); o.color = v[i].color; return o; }
struct VIn { uint w [[attribute(0)]]; uint color [[attribute(1)]]; };
vertex V vsIn(VIn v [[stage_in]]) { V o; o.p = float4(float(v.w & 255) / 127 - 1, float(v.w >> 8 & 255) / 127 - 1, 0, 1); o.color = v.color; return o; }
struct U { uint mask; uint4 add; };
fragment float4 fs(V in [[stage_in]], constant U &u [[buffer(0)]], constant uint &k [[buffer(1)]], texture2d<float> t [[texture(0)]]) {
	uint4 c = uint4(t.read(uint2(in.p.xy)) * 255 + 0.5); c = ((c ^ uint4(in.color & 255, in.color >> 8 & 255, u.mask & 255, k & 255)) + u.add) & 255; return float4(c) / 255; }
kernel void comp(constant uint *a [[buffer(0)]], device uint *o [[buffer(1)]], constant uint2 &k [[buffer(2)]], uint i [[thread_position_in_grid]]) { o[i] = a[i + k.y] * 3 + k.x + i; }
