// For tests/gpu/arguments.test.mjs: arguments.metal on the Mac's own Metal (arguments-native arguments.metal OUT_DIR), the
// layouts its encoders use, and gpu/metal2webgpu/guest/m2w_args.h's reading of the host's words (arguments-native -words FILE)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "../../gpu/metal2webgpu/guest/m2w_args.h"
static id<MTLDevice> d; static id<MTLLibrary> lib; static id<MTLCommandQueue> q; static NSString *out;
static void save(NSString *name, const void *p, size_t n) { [[NSData dataWithBytes:p length:n] writeToFile:[out stringByAppendingPathComponent:name] atomically:NO]; }
static id<MTLTexture> tex(MTLPixelFormat f, int w, MTLTextureUsage u, int seed) { MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:w mipmapped:NO]; t.usage = u; t.storageMode = MTLStorageModeShared; id<MTLTexture> x = [d newTextureWithDescriptor:t];
	if (seed >= 0) { float v[64]; for (int i = 0; i < 64; i++) v[i] = (i * 37 % 64) / 64.0f + seed; [x replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:v bytesPerRow:64]; } return x; }
static id<MTLBuffer> buf(size_t n, int seed) { id<MTLBuffer> b = [d newBufferWithLength:n options:0]; if (seed >= 0) for (size_t i = 0; i < n / 4; i++) ((float *)b.contents)[i] = (float)i / 8 + seed; return b; }
static void offsets(NSMutableString *s, NSString *name, id<MTLArgumentEncoder> e) {
	id<MTLBuffer> b = [d newBufferWithLength:e.encodedLength + 4096 options:0]; [e setArgumentBuffer:b offset:0];
	[s appendFormat:@"%@ %lu %lu", name, e.encodedLength, e.alignment];
	for (int i = 0; i < 24; i++) { char *p = [e constantDataAtIndex:i]; long o = p ? p - (char *)b.contents : 0; if (o) [s appendFormat:@" %d@%ld", i, o]; }
	[s appendString:@"\n"];
}
static void ours(const char *name, const struct m2w_args *a, uint32_t table) {
	printf("%s %u %u", name, a->t[table].size, a->t[table].align);
	for (uint32_t i = 0; i < 24; i++) { uint64_t o; if (m2w_args_find(a, table, i, &o) && o) printf(" %u@%llu", i, o); }
	puts("");
}
static struct m2w_arg_desc kDescs[][8] = {
	{ { 58, 0, 0, 0 }, { 59, 1, 0, 0 }, { 3, 2, 0, 0 }, { 60, 3, 2, 0 }, { 6, 5, 0, 0 } },
	{ { 15, 4, 0, 0 }, { 45, 0, 3, 0 }, { 18, 3, 0, 0 }, { 60, 9, 0, 0 } },
	{ { 3, 0, 0, 64 }, { 5, 1, 2, 0 }, { 8, 3, 0, 0 }, { 53, 4, 0, 0 }, { 25, 5, 0, 0 }, { 58, 6, 5, 0 } },
	{ { 7, 0, 0, 0 }, { 20, 1, 0, 0 }, { 11, 2, 2, 0 }, { 22, 4, 0, 0 }, { 37, 5, 3, 0 }, { 82, 8, 0, 0 } },
};
int main(int argc, char **argv) { @autoreleasepool {
	if (!strcmp(argv[1], "-words")) {
		NSData *w = [NSData dataWithContentsOfFile:@(argv[2])]; struct m2w_args *a = m2w_args_parse(w.bytes, w.length / 4); if (!a) { puts("bad"); return 1; }
		for (uint32_t t = 0; t < a->ntables; t++) { char n[32]; snprintf(n, sizeof n, "%d", (int)a->t[t].index); ours(n, a, t); }
		return 0;
	}
	if (!strcmp(argv[1], "-descs")) { for (int i = 0; i < 4; i++) { uint32_t n = 0; while (n < 8 && kDescs[i][n].type) n++; char s[8]; snprintf(s, 8, "d%d", i); ours(s, m2w_args_describe(kDescs[i], n), 0); } return 0; }
	d = MTLCreateSystemDefaultDevice(); NSError *e = nil; (void)argc; out = @(argv[2]); q = [d newCommandQueue];
	lib = [d newLibraryWithSource:[NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] options:nil error:&e]; if (!lib) { NSLog(@"%@", e); return 1; }
	NSMutableString *s = [NSMutableString string];
	id<MTLArgumentEncoder> ea = [[lib newFunctionWithName:@"all"] newArgumentEncoderWithBufferIndex:0], en = [ea newArgumentEncoderForBufferAtIndex:9];
	offsets(s, @"all", ea); offsets(s, @"all.in", en);
	id<MTLArgumentEncoder> eb = [[lib newFunctionWithName:@"buffers"] newArgumentEncoderWithBufferIndex:2]; offsets(s, @"buffers", eb);
	for (int i = 2; i <= 5; i++) offsets(s, [NSString stringWithFormat:@"layout%d", i], [[lib newFunctionWithName:[NSString stringWithFormat:@"layout%d", i]] newArgumentEncoderWithBufferIndex:i]);
	for (int i = 0; i < 4; i++) { NSMutableArray *l = [NSMutableArray array]; for (int k = 0; k < 8 && kDescs[i][k].type; k++) { MTLArgumentDescriptor *x = [MTLArgumentDescriptor argumentDescriptor]; x.dataType = kDescs[i][k].type; x.index = kDescs[i][k].index; x.arrayLength = kDescs[i][k].length; x.constantBlockAlignment = kDescs[i][k].block_align; x.textureType = MTLTextureType2D; [l addObject:x]; }
		offsets(s, [NSString stringWithFormat:@"d%d", i], [d newArgumentEncoderWithArguments:l]); }
	save(@"layouts", s.UTF8String, s.length);
	id<MTLTexture> T[6]; for (int i = 0; i < 6; i++) T[i] = tex(MTLPixelFormatRGBA32Float, 4, MTLTextureUsageShaderRead, i);
	MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new]; sd.supportArgumentBuffers = YES; id<MTLSamplerState> S0 = [d newSamplerStateWithDescriptor:sd]; sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat; sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear; id<MTLSamplerState> S1 = [d newSamplerStateWithDescriptor:sd];
#define RUN(name, w, h, dep, tw, th) id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder]; [c setComputePipelineState:[d newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&e]]; for (int i = 0; i < 6; i++) [c useResource:T[i] usage:MTLResourceUsageRead];
#define GO(w, h, dep, tw, th) [c dispatchThreads:MTLSizeMake(w, h, dep) threadsPerThreadgroup:MTLSizeMake(tw, th, 1)]; [c endEncoding]; [cb commit]; [cb waitUntilCompleted];
	{	id<MTLBuffer> A = buf(ea.encodedLength, -1), N = buf(en.encodedLength, -1), C = buf(64, 3), O = buf(8 * 8 * 16, -1);
		[ea setArgumentBuffer:A offset:0]; [ea setTexture:T[0] atIndex:0]; [ea setSamplerState:S1 atIndex:1]; [ea setBuffer:C offset:0 atIndex:2]; [ea setBuffer:O offset:0 atIndex:3]; float inl[4] = { 1, 2, 3, 4 }; memcpy([ea constantDataAtIndex:4], inl, 16); for (int i = 0; i < 4; i++) [ea setTexture:T[i + 1] atIndex:5 + i]; [ea setBuffer:N offset:0 atIndex:9];
		[en setArgumentBuffer:N offset:0]; [en setTexture:T[5] atIndex:0]; float k = 0.25; memcpy([en constantDataAtIndex:1], &k, 4);
		RUN(@"all", 8, 8, 1, 8, 8) [c setBuffer:A offset:0 atIndex:0]; uint32_t kk = 1; [c setBytes:&kk length:4 atIndex:1]; for (id<MTLBuffer> b in @[C, N]) [c useResource:b usage:MTLResourceUsageRead]; [c useResource:O usage:MTLResourceUsageWrite]; GO(8, 8, 1, 8, 8) save(@"all", O.contents, O.length); }
	{	struct { MTLResourceID t; float w, pad; } one[4]; id<MTLBuffer> A = buf(64, -1), O = buf(256, -1); for (int i = 0; i < 4; i++) { one[i].t = T[i + 1].gpuResourceID; one[i].w = i + 1; } memcpy(A.contents, one, 64);
		RUN(@"bindless", 16, 1, 1, 16, 1) [c setBuffer:A offset:0 atIndex:0]; [c setBuffer:O offset:0 atIndex:1]; GO(16, 1, 1, 16, 1) save(@"bindless", O.contents, 256); }
	{	struct { MTLResourceID t[2]; float w, pad; } two[2]; id<MTLBuffer> A = buf(48, -1), O = buf(256, -1); for (int i = 0; i < 4; i++) { two[i / 2].t[i % 2] = T[i + 1].gpuResourceID; two[i / 2].w = i + 1; } memcpy(A.contents, two, 48);
		RUN(@"bindless2", 16, 1, 1, 16, 1) uint32_t k = 1; [c setBuffer:A offset:0 atIndex:0]; [c setBuffer:O offset:0 atIndex:1]; [c setBytes:&k length:4 atIndex:2]; GO(16, 1, 1, 16, 1) save(@"bindless2", O.contents, 256); }
	{	id<MTLBuffer> A = buf(eb.encodedLength, -1), I[3], O[2]; [eb setArgumentBuffer:A offset:0]; RUN(@"buffers", 12, 1, 1, 12, 1)
		for (int i = 0; i < 3; i++) { I[i] = buf(128, i); [eb setBuffer:I[i] offset:16 * i atIndex:i]; [c useResource:I[i] usage:MTLResourceUsageRead]; } for (int i = 0; i < 2; i++) { O[i] = buf(64, -1); [eb setBuffer:O[i] offset:0 atIndex:3 + i]; [c useResource:O[i] usage:MTLResourceUsageWrite]; }
		for (int i = 0; i < 2; i++) { float a = 100 * i; memcpy([eb constantDataAtIndex:5 + 3 * i], &a, 4); [eb setTexture:T[i] atIndex:6 + 3 * i]; [eb setSamplerState:S0 atIndex:7 + 3 * i]; }
		[c setBuffer:A offset:0 atIndex:2]; GO(12, 1, 1, 12, 1) char r[128]; memcpy(r, O[0].contents, 64); memcpy(r + 64, O[1].contents, 64); save(@"buffers", r, 128); }
	{	id<MTLTexture> W[3]; struct { MTLResourceID t[3]; } w; RUN(@"writes", 8, 8, 3, 8, 8) for (int i = 0; i < 3; i++) { W[i] = tex(MTLPixelFormatRGBA32Float, 8, MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead, -1); w.t[i] = W[i].gpuResourceID; [c useResource:W[i] usage:MTLResourceUsageWrite]; }
		[c setBytes:&w length:sizeof w atIndex:0]; GO(8, 8, 3, 8, 8) char r[8 * 8 * 16]; for (int i = 0; i < 3; i++) { [W[i] getBytes:r bytesPerRow:128 fromRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0]; save([NSString stringWithFormat:@"writes%d", i], r, sizeof r); } }
	{	struct { MTLResourceID t; float w, pad; } one[4]; id<MTLBuffer> A = buf(64, -1), B = buf(64, -1), O = buf(256, -1); for (int i = 0; i < 4; i++) { one[i].t = T[i + 1].gpuResourceID; one[i].w = i + 1; } memcpy(A.contents, one, 64);
		RUN(@"copies", 4, 1, 1, 4, 1) [c setBuffer:A offset:0 atIndex:0]; [c setBuffer:B offset:0 atIndex:1]; [c dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
		[c setComputePipelineState:[d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bindless"] error:&e]]; [c setBuffer:B offset:0 atIndex:0]; [c setBuffer:O offset:0 atIndex:1]; GO(16, 1, 1, 16, 1) save(@"copies", O.contents, 256); }
	{	id<MTLBuffer> P = buf(64, -1), VA = buf(64, -1); float pos[6] = { -1, -1, 3, -1, -1, 3 }; memcpy(P.contents, pos, 24);
		id<MTLTexture> o = tex(MTLPixelFormatRGBA16Float, 16, MTLTextureUsageRenderTarget, -1); MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new]; pd.vertexFunction = [lib newFunctionWithName:@"vs"]; pd.fragmentFunction = [lib newFunctionWithName:@"fs"]; pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
		id<MTLArgumentEncoder> ev = [pd.vertexFunction newArgumentEncoderWithBufferIndex:0], ef = [pd.fragmentFunction newArgumentEncoderWithBufferIndex:3]; id<MTLBuffer> FA = buf(ef.encodedLength + 256, -1);
		[ev setArgumentBuffer:VA offset:0]; [ev setBuffer:P offset:0 atIndex:0]; float sh[4] = { 0.25, 0, 0, 0 }; memcpy([ev constantDataAtIndex:1], sh, 16);
		[ef setArgumentBuffer:FA offset:256]; for (int i = 0; i < 3; i++) [ef setTexture:T[i] atIndex:i]; [ef setSamplerState:S0 atIndex:10]; [ef setSamplerState:S1 atIndex:11];
		MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor]; rp.colorAttachments[0].texture = o; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
		id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> r = [cb renderCommandEncoderWithDescriptor:rp]; [r setRenderPipelineState:[d newRenderPipelineStateWithDescriptor:pd error:&e]];
		for (int i = 0; i < 6; i++) [r useResource:T[i] usage:MTLResourceUsageRead stages:MTLRenderStageFragment]; [r useResource:P usage:MTLResourceUsageRead stages:MTLRenderStageVertex]; [r setVertexBuffer:VA offset:0 atIndex:0]; [r setFragmentBuffer:FA offset:256 atIndex:3];
		for (uint32_t k = 0; k < 3; k++) { [r setScissorRect:(MTLScissorRect){ k * 5, 0, 5, 16 }]; [r setFragmentBytes:&k length:4 atIndex:4]; [r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }
		[r endEncoding]; [cb commit]; [cb waitUntilCompleted]; char px[16 * 16 * 8]; [o getBytes:px bytesPerRow:128 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0]; save(@"draw", px, sizeof px); }
} return 0; }
