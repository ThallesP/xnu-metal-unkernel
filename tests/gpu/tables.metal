// Calls through visible function tables (tests/gpu/tables.test.mjs), against the Mac's own Metal
#include <metal_stdlib>
using namespace metal;
[[visible]] float twice(float x) { return x * 2; }
[[visible]] float plus(float x) { return x + 10; }
constant float kK [[function_constant(0)]];
[[visible]] float scaled(float x) { return x * kK; }
[[visible]] void store(device float *o, uint i) { o[i] = i * 3; }
[[visible]] float4 two(float4 a, thread float &b) { b += 1; return a.wzyx; }
[[visible]] float through(visible_function_table<float(float)> t, float x) { return t[0](x) + t[1](x); }
kernel void direct(visible_function_table<float(float)> t [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = i < 12 ? t[i % 3](o[i]) : float(t.size()); }
struct A { visible_function_table<float(float)> t; float k; };
kernel void inArguments(constant A &a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = a.t[i & 1](o[i]) + a.k; }
kernel void mixed(visible_function_table<void(device float *, uint)> s [[buffer(0)]], visible_function_table<float4(float4, thread float &)> v [[buffer(2)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {
	if (i & 1) s[0](o, i); else { float b = i; float4 r = v[i >> 1 & 1](float4(1, 2, 3, i), b); o[i] = r.x + b; } }
kernel void nested(visible_function_table<float(float)> t [[buffer(0)]], visible_function_table<float(visible_function_table<float(float)>, float)> n [[buffer(2)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = n[0](t, o[i]); }
