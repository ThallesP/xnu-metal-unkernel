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
