// For language/table.mjs: what draws the corpus's fragment functions and fills multisampled textures
#include <metal_stdlib>
using namespace metal;
struct O { float4 pos [[position]]; };
vertex O full(uint i [[vertex_id]]) { O o; o.pos = float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1); return o; }
vertex O slope(uint i [[vertex_id]]) { O o; o.pos = float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, i == 1 ? 1.0 : 0.25, 1); return o; }
fragment float4 fillf(O in [[stage_in]], uint s [[sample_id]]) { return float4(uint(in.pos.x) * 16 + s, uint(in.pos.y) * 16 + s, s * 50, 255) / 255; }
fragment int4 filli(O in [[stage_in]], uint s [[sample_id]]) { return int4(in.pos.x, -in.pos.y, s, -7); }
fragment uint4 fillu(O in [[stage_in]], uint s [[sample_id]]) { return uint4(in.pos.x, in.pos.y, s, 7); }
