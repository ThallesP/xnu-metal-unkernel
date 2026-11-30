// For language/table.mjs: the Mac's own Metal running the corpus's functions.
//   native DIR JOBS OUT    JOBS: a JSON object a line; OUT, each: 1 status byte + 16384 bytes of results + 4096 of the texture written
// Kernels read buffer 0 and write 64 bytes a thread to buffer 30 (it starts as DIR/out.seed), groups of 4 threads ("per"). Fragment functions
// return uint4 (or float4, "float"): drawn over 16x4 pixels of aux.metallib's triangle, the pixels are the results.
// tex: type, format, w, h, d, layers, mips, samples; its levels' and slices' bytes are in DIR/tex.seed in order, or drawn (samples > 1).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
enum { OUT = 16384, TEX = 4096 };
static id<MTLDevice> d; static id<MTLCommandQueue> q; static id<MTLLibrary> aux; static NSData *texels;
static int bpp(int f) { return f == 250 ? 2 : f == 70 ? 4 : f >= 123 && f <= 125 ? 16 : 8; }
static id<MTLSamplerState> sampler(NSString *n) { static NSMutableDictionary *all; if (!all) all = [NSMutableDictionary new]; if (!n) n = @"nearest"; id<MTLSamplerState> s = all[n]; if (s) return s;
	MTLSamplerDescriptor *x = [MTLSamplerDescriptor new]; x.sAddressMode = x.tAddressMode = x.rAddressMode = MTLSamplerAddressModeRepeat; if (![n isEqual:@"nearest"]) { x.minFilter = x.magFilter = MTLSamplerMinMagFilterLinear; x.mipFilter = MTLSamplerMipFilterLinear; } else x.mipFilter = MTLSamplerMipFilterNearest;
	if ([n isEqual:@"compare"]) x.compareFunction = MTLCompareFunctionLess; return all[n] = [d newSamplerStateWithDescriptor:x]; }
static id<MTLTexture> texture(NSDictionary *t) {
	MTLTextureDescriptor *x = [MTLTextureDescriptor new]; x.textureType = [t[@"type"] intValue]; x.pixelFormat = [t[@"format"] intValue]; x.width = [t[@"w"] intValue]; x.height = [t[@"h"] intValue]; x.depth = [t[@"d"] intValue]; x.arrayLength = [t[@"layers"] intValue]; x.mipmapLevelCount = [t[@"mips"] intValue]; x.sampleCount = [t[@"samples"] intValue];
	x.usage = [t[@"usage"] intValue]; x.storageMode = x.sampleCount > 1 ? MTLStorageModePrivate : MTLStorageModeShared; id<MTLTexture> r = [d newTextureWithDescriptor:x];
	if (x.sampleCount > 1) {
		MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor]; MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new]; pd.rasterSampleCount = x.sampleCount; pd.vertexFunction = [aux newFunctionWithName:@"full"];
		if (x.pixelFormat == 250) { p.depthAttachment.texture = r; p.depthAttachment.loadAction = MTLLoadActionClear; p.depthAttachment.storeAction = MTLStoreActionStore; pd.depthAttachmentPixelFormat = 250; pd.vertexFunction = [aux newFunctionWithName:@"slope"]; }
		else { p.colorAttachments[0].texture = r; p.colorAttachments[0].loadAction = MTLLoadActionClear; p.colorAttachments[0].storeAction = MTLStoreActionStore; pd.colorAttachments[0].pixelFormat = x.pixelFormat; int f = x.pixelFormat; pd.fragmentFunction = [aux newFunctionWithName:f == 123 || f == 113 ? @"fillu" : f == 124 || f == 114 ? @"filli" : @"fillf"]; }
		MTLDepthStencilDescriptor *ds = [MTLDepthStencilDescriptor new]; ds.depthCompareFunction = MTLCompareFunctionAlways; ds.depthWriteEnabled = x.pixelFormat == 250;
		id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:p]; [e setRenderPipelineState:[d newRenderPipelineStateWithDescriptor:pd error:nil]]; [e setDepthStencilState:[d newDepthStencilStateWithDescriptor:ds]]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
		return r;
	}
	int cube = x.textureType == MTLTextureTypeCube || x.textureType == MTLTextureTypeCubeArray ? 6 : 1; const uint8_t *s = texels.bytes; int b = bpp(x.pixelFormat);
	for (int l = 0; l < x.mipmapLevelCount; l++) for (int k = 0; k < x.arrayLength * cube; k++) { int w = MAX(1, (int)x.width >> l), h = MAX(1, (int)x.height >> l), z = MAX(1, (int)x.depth >> l);
		[r replaceRegion:MTLRegionMake3D(0, 0, 0, w, h, z) mipmapLevel:l slice:k withBytes:s bytesPerRow:w * b bytesPerImage:x.textureType == MTLTextureType3D ? w * h * b : 0]; s += w * h * z * b; }
	return r;
}
int main(int argc, char **argv) { @autoreleasepool {
	d = MTLCreateSystemDefaultDevice(); q = [d newCommandQueue]; (void)argc;
	NSString *dir = @(argv[1]); FILE *o = fopen(argv[3], "w"); NSMutableDictionary *libs = [NSMutableDictionary new], *ins = [NSMutableDictionary new];
	NSData *seed = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"out.seed"]]; texels = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"tex.seed"]];
	aux = [d newLibraryWithURL:[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:@"aux.metallib"]] error:nil];
	for (NSString *line in [[NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"]) { @autoreleasepool {
		if (!line.length) continue; NSError *e = nil; NSDictionary *j = [NSJSONSerialization JSONObjectWithData:[line dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
		id<MTLLibrary> l = libs[j[@"lib"]]; if (!l) { [libs removeAllObjects]; l = [d newLibraryWithURL:[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:j[@"lib"]]] error:&e]; if (l) libs[j[@"lib"]] = l; }
		id<MTLBuffer> in = ins[j[@"input"]]; if (!in) { NSData *b = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:j[@"input"]]]; in = [d newBufferWithBytes:b.bytes length:b.length options:0]; ins[j[@"input"]] = in; }
		static uint8_t r[1 + OUT + TEX]; memset(r, 0, sizeof r); id<MTLFunction> f = [l newFunctionWithName:j[@"fn"]]; id<MTLTexture> t = f && j[@"tex"] ? texture(j[@"tex"]) : nil;
		if (f && f.functionType == MTLFunctionTypeKernel) {
			id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:f error:&e];
			if (p) {
				id<MTLBuffer> out = [d newBufferWithBytes:seed.bytes length:OUT options:0]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
				[enc setComputePipelineState:p]; [enc setBuffer:in offset:0 atIndex:0]; [enc setBuffer:out offset:0 atIndex:30]; if (t) { [enc setTexture:t atIndex:0]; [enc setSamplerState:sampler(j[@"sampler"]) atIndex:0]; }
				[enc dispatchThreadgroups:MTLSizeMake([j[@"groups"] intValue], 1, 1) threadsPerThreadgroup:MTLSizeMake([j[@"per"] intValue] ?: 4, 1, 1)]; [enc endEncoding]; [cb commit]; [cb waitUntilCompleted];
				r[0] = cb.error ? 2 : 1; memcpy(r + 1, out.contents, OUT);
			}
		} else if (f && f.functionType == MTLFunctionTypeFragment) {
			MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new]; pd.fragmentFunction = f; id<MTLLibrary> vl = j[@"vs"] ? l : aux; pd.vertexFunction = [vl newFunctionWithName:j[@"vs"] ?: @"full"];
			MTLPixelFormat fmt = j[@"float"] ? MTLPixelFormatRGBA32Float : MTLPixelFormatRGBA32Uint; pd.colorAttachments[0].pixelFormat = fmt; int n = [j[@"samples"] intValue] ?: 1; pd.rasterSampleCount = n;
			id<MTLRenderPipelineState> p = [d newRenderPipelineStateWithDescriptor:pd error:&e];
			if (p) {
				MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:16 height:4 mipmapped:NO]; td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModeShared; id<MTLTexture> c = [d newTextureWithDescriptor:td];
				MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor]; rp.colorAttachments[0].texture = c; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0); rp.colorAttachments[0].storeAction = MTLStoreActionStore;
				id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp]; [enc setRenderPipelineState:p]; [enc setFragmentBuffer:in offset:0 atIndex:0]; if (t) { [enc setFragmentTexture:t atIndex:0]; [enc setFragmentSamplerState:sampler(j[@"sampler"]) atIndex:0]; }
				[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [enc endEncoding]; [cb commit]; [cb waitUntilCompleted];
				r[0] = cb.error ? 2 : 1; [c getBytes:r + 1 bytesPerRow:256 fromRegion:MTLRegionMake2D(0, 0, 16, 4) mipmapLevel:0];
			}
		}
		if (t && [j[@"written"] boolValue]) { uint8_t *to = r + 1 + OUT; int b = bpp((int)t.pixelFormat), slices = MIN(2, (int)(t.textureType == MTLTextureType3D ? t.depth : t.arrayLength * (t.textureType == MTLTextureTypeCube || t.textureType == MTLTextureTypeCubeArray ? 6 : 1)));
			for (int lv = 0; lv < t.mipmapLevelCount; lv++) for (int k = 0; k < slices; k++) { int w = MAX(1, (int)t.width >> lv), h = MAX(1, (int)t.height >> lv); BOOL is3 = t.textureType == MTLTextureType3D;
				[t getBytes:to bytesPerRow:w * b bytesPerImage:is3 ? w * h * b : 0 fromRegion:MTLRegionMake3D(0, 0, is3 ? k : 0, w, h, 1) mipmapLevel:lv slice:is3 ? 0 : k]; to += w * h * b; } }
		fwrite(r, 1, sizeof r, o); fflush(o);
	} }
	fclose(o);
} return 0; }
