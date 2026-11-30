// For tests/gpu/filter.test.mjs: the Mac's own Metal sampling a texture of each format, 16x16 RGBA32Float per stdin line
//   "format width height bytesPerRow offset min mag"      args: robust.metal, the texels' file
#import <Metal/Metal.h>
int main(int argc, char **argv) { @autoreleasepool {
	id<MTLDevice> d = MTLCreateSystemDefaultDevice(); NSError *e = nil; (void)argc;
	id<MTLLibrary> l = [d newLibraryWithSource:[NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] options:nil error:&e];
	NSData *data = [NSData dataWithContentsOfFile:@(argv[2])];
	MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new]; p.vertexFunction = [l newFunctionWithName:@"vs"]; p.fragmentFunction = [l newFunctionWithName:@"flt"]; p.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA32Float;
	id<MTLRenderPipelineState> s = [d newRenderPipelineStateWithDescriptor:p error:&e]; id<MTLCommandQueue> q = [d newCommandQueue];
	int f, w, h, bpr, off, mn, mg;
	while (scanf("%d %d %d %d %d %d %d", &f, &w, &h, &bpr, &off, &mn, &mg) == 7) { @autoreleasepool {
		MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:(MTLPixelFormat)f width:w height:h mipmapped:NO]; td.usage = MTLTextureUsageShaderRead;
		id<MTLTexture> t = [d newTextureWithDescriptor:td]; [t replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:(const char *)data.bytes + off bytesPerRow:bpr];
		td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:16 height:16 mipmapped:NO]; td.usage = MTLTextureUsageRenderTarget;
		id<MTLTexture> o = [d newTextureWithDescriptor:td]; MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new]; sd.minFilter = mn; sd.magFilter = mg;
		MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor new]; rp.colorAttachments[0].texture = o; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
		id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
		[re setRenderPipelineState:s]; [re setFragmentTexture:t atIndex:0]; [re setFragmentSamplerState:[d newSamplerStateWithDescriptor:sd] atIndex:0]; [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [re endEncoding];
		id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder]; [b synchronizeResource:o]; [b endEncoding]; [cb commit]; [cb waitUntilCompleted];
		float px[1024]; [o getBytes:px bytesPerRow:256 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0]; fwrite(px, 1, sizeof px, stdout);
	} }
} }
