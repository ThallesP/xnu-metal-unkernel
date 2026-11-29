/* What a compositor does each frame: draw a texture (sampled, linear filter)
 * over a 1024x768 BGRA target, N frames; print frame times and sample pixels,
 * so the same binary on the host's real Metal gives the reference values.
 *   cc -arch arm64e -fobjc-arc -framework Foundation -framework Metal -o work/bin/metalbench tests/darwin/probes/metalbench.m
 *   metalbench [frames]
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>

static double now_ms(void) {
	static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb);
	return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6;
}

int main(int argc, char **argv) {
	@autoreleasepool {
		int frames = argc > 1 ? atoi(argv[1]) : 30;
		const NSUInteger W = 1024, H = 768, TW = 256, TH = 256;
		double t0 = now_ms();
		id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
		if (!dev) { printf("metalbench: no device\n"); return 1; }
		printf("metalbench: device %s, open %.1f ms\n", dev.name.UTF8String, now_ms() - t0);
		id<MTLCommandQueue> q = [dev newCommandQueue];

		NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
		    "struct V { float4 pos [[position]]; float2 uv; };\n"
		    "vertex V vs(uint vid [[vertex_id]]) {\n"
		    "  float2 p[4] = { float2(-1,-1), float2(1,-1), float2(-1,1), float2(1,1) };\n"
		    "  V o; o.pos = float4(p[vid], 0, 1); o.uv = float2(p[vid].x * 0.5 + 0.5, 0.5 - p[vid].y * 0.5); return o; }\n"
		    "fragment float4 fs(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]],\n"
		    "                   constant float4 &tint [[buffer(0)]]) { return t.sample(s, in.uv) * tint; }\n";
		NSError *e = nil;
		t0 = now_ms();
		id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e];
		if (!lib) { printf("metalbench: compile: %s\n", e.description.UTF8String); return 1; }
		MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
		pd.vertexFunction = [lib newFunctionWithName:@"vs"];
		pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
		pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
		id<MTLRenderPipelineState> ps = [dev newRenderPipelineStateWithDescriptor:pd error:&e];
		if (!ps) { printf("metalbench: pipeline: %s\n", e.description.UTF8String); return 1; }
		printf("metalbench: compile + pipeline %.1f ms\n", now_ms() - t0);

		MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:TW height:TH mipmapped:NO];
		td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
		id<MTLTexture> tex = [dev newTextureWithDescriptor:td];
		uint8_t *img = malloc(TW * TH * 4);
		for (NSUInteger y = 0; y < TH; y++) for (NSUInteger x = 0; x < TW; x++) {
			uint8_t *p = img + (y * TW + x) * 4; p[0] = (uint8_t)x; p[1] = (uint8_t)y; p[2] = (uint8_t)((x ^ y) & 0xff); p[3] = 255;
		}
		[tex replaceRegion:MTLRegionMake2D(0, 0, TW, TH) mipmapLevel:0 withBytes:img bytesPerRow:TW * 4];
		MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
		sd.minFilter = MTLSamplerMinMagFilterLinear; sd.magFilter = MTLSamplerMinMagFilterLinear;
		id<MTLSamplerState> samp = [dev newSamplerStateWithDescriptor:sd];
		MTLTextureDescriptor *rd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
		rd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; rd.storageMode = MTLStorageModeShared;
		id<MTLTexture> rt = [dev newTextureWithDescriptor:rd];
		float tint[4] = { 1, 1, 1, 1 };

		double sum = 0, best = 1e9, first = 0;
		for (int f = 0; f < frames; f++) {
			tint[0] = 1.0f - (float)f / (frames * 2);
			double t = now_ms();
			id<MTLCommandBuffer> cb = [q commandBuffer];
			MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
			rp.colorAttachments[0].texture = rt;
			rp.colorAttachments[0].loadAction = MTLLoadActionClear;
			rp.colorAttachments[0].storeAction = MTLStoreActionStore;
			rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
			id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
			[re setRenderPipelineState:ps];
			[re setFragmentTexture:tex atIndex:0];
			[re setFragmentSamplerState:samp atIndex:0];
			[re setFragmentBytes:tint length:sizeof tint atIndex:0];
			[re drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
			[re endEncoding];
			[cb commit];
			[cb waitUntilCompleted];
			double dt = now_ms() - t;
			if (cb.status != MTLCommandBufferStatusCompleted) { printf("metalbench: frame %d: status %ld\n", f, (long)cb.status); return 1; }
			if (f == 0) first = dt; else { sum += dt; if (dt < best) best = dt; }
		}
		uint32_t px[3];
		[rt getBytes:&px[0] bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0];
		[rt getBytes:&px[1] bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(512, 384, 1, 1) mipmapLevel:0];
		[rt getBytes:&px[2] bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(1000, 700, 1, 1) mipmapLevel:0];
		printf("metalbench: pixels 0x%08x 0x%08x 0x%08x\n", px[0], px[1], px[2]);
		printf("metalbench: %d frames 1024x768: first %.1f ms, then mean %.2f ms, best %.2f ms\n", frames, first,
		    frames > 1 ? sum / (frames - 1) : 0, frames > 1 ? best : 0);
	}
	return 0;
}
