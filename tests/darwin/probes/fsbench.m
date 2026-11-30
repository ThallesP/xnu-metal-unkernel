/*
 * What a fragment shader costs the Metal device the first time it draws (lavapipe: LLVM at the draw; host GPU: the
 * translation and WebGPU), by shader: pipeline creation, first draw, second draw, in milliseconds.
 *   cc -arch arm64e -fobjc-arc -framework Foundation -framework Metal -o fsbench tests/darwin/probes/fsbench.m
 *   fsbench [LABEL]        env GALLIVM_PERF=nopt, MESA_SHADER_CACHE_DISABLE=true...: lavapipe's own knobs
 * The shaders are ours, in the shapes a UI renderer draws with (flat, image, rounded rectangle with a shadow, gradient,
 * blur, one function that switches over many paints); none is RenderBox's.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *const kSrc = @
"#include <metal_stdlib>\nusing namespace metal;\n"
"struct V { float4 p [[position]]; float2 uv; };\n"
"struct U { float4 a, b, c; float2 size; float r, s; int kind, n; };\n"
"vertex V vs(uint i [[vertex_id]]) { V o; o.uv = float2(float(i & 1) * 2, float(i >> 1) * 2); o.p = float4(o.uv * 2 - 1, 0, 1); return o; }\n"
"constexpr sampler smp(filter::linear, address::clamp_to_edge);\n"
"static float rr(float2 p, float2 h, float r) { float2 d = abs(p) - h + r; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r; }\n"
"static float erf7(float x) { x *= M_2_SQRTPI_F; float xx = x * x; x += (0.24295 + (0.03395 + 0.0104 * xx) * xx) * (x * xx); return x * rsqrt(1.0 + x * x); }\n"
"static float3 srgb(float3 c) { return select(1.055 * pow(c, 1.0 / 2.4) - 0.055, c * 12.92, c < 0.0031308); }\n"
"fragment float4 flat1(V in [[stage_in]], constant U &u [[buffer(0)]]) { return u.a; }\n"
"fragment float4 image(V in [[stage_in]], constant U &u [[buffer(0)]], texture2d<float> t [[texture(0)]]) { return t.sample(smp, in.uv) * u.a; }\n"
"fragment float4 shadow(V in [[stage_in]], constant U &u [[buffer(0)]]) { float2 p = (in.uv - 0.5) * u.size; float d = rr(p, u.size * 0.3, u.r); float e = 0;\n"
"  for (int k = 0; k < 4; k++) { float y = (k + 0.5) * u.s * 0.5 - u.s; float cx = u.size.x * 0.3 - u.r + sqrt(max(0.0, u.r * u.r - y * y)); float2 q = 0.5 + 0.5 * float2(erf7((p.x - cx) / u.s), erf7((p.x + cx) / u.s)); e += (q.y - q.x) * exp(-y * y / (u.s * u.s)); }\n"
"  return mix(u.b * e, u.a, smoothstep(0.7, -0.7, d)); }\n"
"fragment float4 grad(V in [[stage_in]], constant U &u [[buffer(0)]], constant float4 *st [[buffer(1)]]) { float2 p = in.uv - 0.5; float t = u.kind == 0 ? in.uv.x : u.kind == 1 ? length(p) * 2 : atan2(p.y, p.x) / (2 * M_PI_F) + 0.5; float4 c = st[0];\n"
"  for (int k = 1; k < u.n; k++) c = mix(c, st[k], smoothstep(float(k - 1) / u.n, float(k) / u.n, t)); return float4(srgb(c.rgb), c.a); }\n"
"fragment float4 blur(V in [[stage_in]], constant U &u [[buffer(0)]], texture2d<float> t [[texture(0)]]) { float4 c = 0; float w = 0; for (int k = -13; k <= 13; k++) { float g = exp(-float(k * k) / (2 * u.s * u.s)); c += g * t.sample(smp, in.uv + float2(k, 0) / u.size); w += g; } return c / w; }\n"
"fragment float4 paints(V in [[stage_in]], constant U &u [[buffer(0)]], constant float4 *st [[buffer(1)]], texture2d<float> t [[texture(0)]], texture2d<float> t2 [[texture(1)]]) { float2 p = (in.uv - 0.5) * u.size; float4 c;\n"
"  switch (u.kind) { case 0: c = u.a; break; case 1: c = t.sample(smp, in.uv); break; case 2: c = mix(u.a, u.b, in.uv.x); break; case 3: c = mix(u.a, u.b, length(in.uv - 0.5)); break; case 4: c = mix(u.a, u.b, atan2(p.y, p.x)); break;\n"
"   case 5: { float4 s = t.sample(smp, in.uv); c = float4(srgb(s.rgb), s.a); break; } case 6: c = t.sample(smp, in.uv) * t2.sample(smp, in.uv.yx); break; case 7: c = u.b * smoothstep(1, -1, rr(p, u.size * 0.4, u.r)); break;\n"
"   case 8: { float4 s = t.sample(smp, in.uv), d = t2.sample(smp, in.uv); c = select(1 - 2 * (1 - s) * (1 - d), 2 * s * d, d < 0.5); break; } case 9: { float4 s = t.sample(smp, in.uv), d = t2.sample(smp, in.uv); c = s.a == 0 ? d : min(d / (1 - s), 1.0); break; }\n"
"   case 10: { float4 s = t.sample(smp, in.uv); c = float4(dot(s, u.a), dot(s, u.b), dot(s, u.c), s.a); break; } case 11: c = fract(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); break; default: { c = st[0]; for (int k = 1; k < u.n; k++) c = mix(c, st[k], smoothstep(float(k - 1) / u.n, float(k) / u.n, in.uv.x)); } }\n"
"  float m = smoothstep(0.7, -0.7, rr(p, u.size * 0.45, u.r)); if (u.s > 0) { float4 k = t2.sample(smp, in.uv); m *= k.a; } if (m <= 0) discard_fragment(); return c * m; }\n";
static double now(void) { return [NSProcessInfo processInfo].systemUptime * 1e3; }
int main(int argc, char **argv) { @autoreleasepool {
	setvbuf(stdout, NULL, _IONBF, 0);
	const char *label = argc > 1 ? argv[1] : "run"; double t0 = now(), total = 0;
	id<MTLDevice> d = MTLCreateSystemDefaultDevice(); if (!d) { printf("fsbench %s: no device\n", label); return 1; }
	printf("fsbench %s: device %s %.0f ms\n", label, d.name.UTF8String, now() - t0); t0 = now();
	NSError *e = nil; id<MTLLibrary> l = [d newLibraryWithSource:kSrc options:nil error:&e];
	if (!l) { printf("fsbench %s: %s\n", label, e.description.UTF8String); return 1; }
	printf("fsbench %s: library %.0f ms\n", label, now() - t0);
	id<MTLCommandQueue> q = [d newCommandQueue];
	MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
	td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
	id<MTLTexture> rt = [d newTextureWithDescriptor:td], t = [d newTextureWithDescriptor:td], t2 = [d newTextureWithDescriptor:td];
	struct { float a[4], b[4], c[4], size[2], r, s; int kind, n; float pad[2]; } u = { {1,.5,.25,1}, {0,.25,.5,1}, {.25,.25,1,0}, {64,64}, 8, 3, 1, 4, {0,0} };
	float st[32]; for (int k = 0; k < 32; k++) st[k] = (k * 37 % 64) / 64.0f;
	for (NSString *f in @[@"flat1", @"image", @"shadow", @"grad", @"blur", @"paints"]) {
		MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new]; p.vertexFunction = [l newFunctionWithName:@"vs"]; p.fragmentFunction = [l newFunctionWithName:f];
		MTLRenderPipelineColorAttachmentDescriptor *ca = p.colorAttachments[0]; ca.pixelFormat = MTLPixelFormatBGRA8Unorm; ca.blendingEnabled = YES; ca.destinationRGBBlendFactor = ca.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
		t0 = now(); id<MTLRenderPipelineState> ps = [d newRenderPipelineStateWithDescriptor:p error:&e]; double tp = now() - t0, td2[2];
		if (!ps) { printf("fsbench %s: %s: %s\n", label, f.UTF8String, e.description.UTF8String); continue; }
		long status = 0;
		for (int k = 0; k < 2; k++) {
			t0 = now(); id<MTLCommandBuffer> cb = [q commandBuffer];
			MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor]; rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
			id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:rp]; [en setRenderPipelineState:ps];
			[en setFragmentBytes:&u length:sizeof u atIndex:0]; [en setFragmentBytes:st length:sizeof st atIndex:1]; [en setFragmentTexture:t atIndex:0]; [en setFragmentTexture:t2 atIndex:1];
			[en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [en endEncoding]; [cb commit]; [cb waitUntilCompleted]; td2[k] = now() - t0; status = cb.status;
		}
		uint32_t px = 0; [rt getBytes:&px bytesPerRow:256 fromRegion:MTLRegionMake2D(32, 32, 1, 1) mipmapLevel:0];
		printf("fsbench %s: %-7s pipeline %7.0f  first draw %7.0f  second %6.1f ms  status %ld  pixel %08x\n", label, f.UTF8String, tp, td2[0], td2[1], status, px);
		total += tp + td2[0];
	}
	printf("fsbench %s: total %.0f ms\n", label, total);
} return 0; }
