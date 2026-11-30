// The Mac's own Metal, the reference of tests/gpu/shaders.test.mjs:
//   shaders-native SRC.metal TEXTURE.raw < cases > pixels
// cases: one a line, "function min mag mip address normalized"; 16x16 RGBA32Float pixels each. TEXTURE.raw: RGBA8
// levels 8x8, 4x4, 2x2, 1x1 (the fourth).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(int argc, char **argv) { @autoreleasepool {
	id<MTLDevice> d = MTLCreateSystemDefaultDevice(); NSError *e = nil;
	id<MTLLibrary> l = [d newLibraryWithSource:[NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] options:nil error:&e];
	if (!l) { fprintf(stderr, "%s\n", e.description.UTF8String); return 1; }
	fprintf(stderr, "%s\n", d.name.UTF8String);
	NSData *raw = [NSData dataWithContentsOfFile:@(argv[2])]; const uint8_t *px = raw.bytes;
	MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:YES];
	id<MTLTexture> t = [d newTextureWithDescriptor:td];
	for (int k = 0, w = 8; k < 4; k++, w /= 2) { [t replaceRegion:MTLRegionMake2D(0, 0, w, w) mipmapLevel:k withBytes:px bytesPerRow:w * 4]; px += w * w * 4; }
	id<MTLCommandQueue> q = [d newCommandQueue];
	char fn[64]; int mn, mg, mp, ad, nc;
	while (scanf("%63s %d %d %d %d %d", fn, &mn, &mg, &mp, &ad, &nc) == 6) {
		MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
		pd.vertexFunction = [l newFunctionWithName:@"vs"]; pd.fragmentFunction = [l newFunctionWithName:@(fn)];
		pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA32Float;
		id<MTLRenderPipelineState> ps = [d newRenderPipelineStateWithDescriptor:pd error:&e];
		if (!ps) { fprintf(stderr, "%s: %s\n", fn, e.description.UTF8String); return 1; }
		MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new]; sd.minFilter = mn; sd.magFilter = mg; sd.mipFilter = mp;
		sd.sAddressMode = sd.tAddressMode = sd.rAddressMode = ad; sd.normalizedCoordinates = nc;
		MTLTextureDescriptor *rd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:16 height:16 mipmapped:NO];
		rd.usage = MTLTextureUsageRenderTarget; rd.storageMode = MTLStorageModeShared;
		id<MTLTexture> rt = [d newTextureWithDescriptor:rd];
		MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
		rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
		id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:rp];
		[en setRenderPipelineState:ps]; [en setFragmentTexture:t atIndex:0]; [en setFragmentSamplerState:[d newSamplerStateWithDescriptor:sd] atIndex:0];
		[en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [en endEncoding]; [cb commit]; [cb waitUntilCompleted];
		if (cb.status != MTLCommandBufferStatusCompleted) return 2;
		static float out[16 * 16 * 4]; [rt getBytes:out bytesPerRow:256 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
		fwrite(out, 1, sizeof out, stdout);
	}
} return 0; }
