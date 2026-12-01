#include <metal_stdlib>
using namespace metal;
// Forms the generated corpus lacks, in its shape (gpu/metal2webgpu/language/table.mjs, chapter "extra")
template <typename X> static inline void sink(device uchar *r, X v) { *(device X *)r = v; }
template <typename X> static inline float4 fold(X v)
{
    return float4(0);
}
struct FragIn { float4 pos [[position]]; };
// S(n, sampler state): a fragment function vn that samples a 2D texture with it (written out by the tool)
// variant 1: {"sampler": "linear, anisotropy 8, mip none", "component": "float"}
S(1, filter::linear, max_anisotropy(8))
// variant 2: {"sampler": "linear, anisotropy 8, mip linear", "component": "float"}
S(2, filter::linear, mip_filter::linear, max_anisotropy(8))
// variant 3: {"sampler": "linear, anisotropy 8, mip nearest", "component": "float"}
S(3, filter::linear, mip_filter::nearest, max_anisotropy(8))
// variant 4: {"sampler": "min linear, mag nearest, mip linear", "component": "float"}
S(4, min_filter::linear, mag_filter::nearest, mip_filter::linear, address::repeat)
// variant 5: {"sampler": "min nearest, mag linear, mip none", "component": "float"}
S(5, min_filter::nearest, mag_filter::linear, address::repeat)
// variant 6: {"sampler": "lod clamp 0.5 to 1", "component": "float"}
S(6, filter::linear, mip_filter::linear, lod_clamp(0.5f, 1.0f), address::repeat)
// variant 7: {"sampler": "border white", "component": "float"}
S(7, filter::linear, address::clamp_to_border, border_color::opaque_white)
// variant 8: {"sampler": "clamp to zero", "component": "float"}
S(8, filter::linear, address::clamp_to_zero)
// variant 9: {"offset": "run time, nearest", "component": "float"}
fragment float4 v9(FragIn in [[stage_in]], constant uchar *in_bytes [[buffer(0)]], texture2d<float> tex [[texture(0)]])
{ uint i = uint(in.pos.x); float4 acc = float4(0.0f); constexpr sampler s(address::repeat); int2 d = int2(i % 7, i % 5) - 3; acc += fold(tex.sample(s, float2(i * 2 + 1, 5) / 16, d)); return acc; }
// variant 10: {"offset": "run time, linear, clamp", "component": "float"}
fragment float4 v10(FragIn in [[stage_in]], constant uchar *in_bytes [[buffer(0)]], texture2d<float> tex [[texture(0)]])
{ uint i = uint(in.pos.x); float4 acc = float4(0.0f); constexpr sampler s(filter::linear); int2 d = int2(i % 7, i % 5) - 3; acc += fold(tex.sample(s, float2(i, 3) / 16 + 0.03, d)); return acc; }
// variant 11: {"offset": "run time, level 0, pixel", "component": "float"}
fragment float4 v11(FragIn in [[stage_in]], constant uchar *in_bytes [[buffer(0)]], texture2d<float> tex [[texture(0)]])
{ uint i = uint(in.pos.x); float4 acc = float4(0.0f); constexpr sampler s(coord::pixel, filter::linear); int2 d = int2(i % 7, i % 5) - 3; acc += fold(tex.sample(s, float2(i % 8, 3.5), level(0), d)); return acc; }
// variant 12: {"offset": "run time, gather", "component": "float"}
fragment float4 v12(FragIn in [[stage_in]], constant uchar *in_bytes [[buffer(0)]], texture2d<float> tex [[texture(0)]])
{ uint i = uint(in.pos.x); float4 acc = float4(0.0f); constexpr sampler s(address::repeat); int2 d = int2(i % 7, i % 5) - 3; acc += fold(tex.gather(s, float2(i, 5) / 16 + 0.02, d)); return acc; }
// variant 13: {"offset": "run time, clamp to zero", "component": "float"}
fragment float4 v13(FragIn in [[stage_in]], constant uchar *in_bytes [[buffer(0)]], texture2d<float> tex [[texture(0)]])
{ uint i = uint(in.pos.x); float4 acc = float4(0.0f); constexpr sampler s(address::clamp_to_zero); int2 d = int2(i % 7, i % 5) - 3; acc += fold(tex.sample(s, float2(i, 5) / 16 + 0.02, d)); return acc; }
