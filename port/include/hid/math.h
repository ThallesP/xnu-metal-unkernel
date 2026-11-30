/*
 * IOHIDFamily includes <math.h> but calls none of it; the SDK Kernel.framework
 * copy declares _Float16 functions the wasm target rejects.
 */
#pragma once
#define NAN      __builtin_nan("")
#define INFINITY __builtin_inf()
#define isnan(x) __builtin_isnan(x)
