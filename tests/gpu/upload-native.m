// For tests/gpu/upload.test.mjs: a list of operations (JSON) on the Mac's own Metal: upload-native upload.metal OPS.json OUT
// OUT: at every "check", the memory (262144 bytes) and the target's pixels (16384)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(int argc, char **argv) { @autoreleasepool {
	id<MTLDevice> d = MTLCreateSystemDefaultDevice(); NSError *e = nil; (void)argc; id<MTLCommandQueue> q[2] = { [d newCommandQueue], [d newCommandQueue] };
	id<MTLLibrary> lib = [d newLibraryWithSource:[NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] options:nil error:&e]; if (!lib) { NSLog(@"%@", e); return 1; }
	uint8_t *M; posix_memalign((void **)&M, 16384, 262144); memset(M, 0, 262144);
	NSDictionary *j = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:@(argv[2])] options:0 error:nil]; FILE *o = fopen(argv[3], "w");
	id<MTLBuffer> b[8]; int n = 0; for (NSArray *x in j[@"buffers"]) b[n++] = [d newBufferWithBytesNoCopy:M + [x[0] intValue] length:[x[1] intValue] options:0 deallocator:nil];
	MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:70 width:64 height:64 mipmapped:NO]; td.usage = 5; td.storageMode = MTLStorageModeShared; id<MTLTexture> t0 = [d newTextureWithDescriptor:td], t1 = [d newTextureWithDescriptor:td];
	{ uint8_t z[16384] = {0}; [t0 replaceRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0 withBytes:z bytesPerRow:256]; [t1 replaceRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0 withBytes:z bytesPerRow:256]; }
	id<MTLComputePipelineState> comp = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"comp"] error:&e]; id<MTLRenderPipelineState> rp[2];
	for (int i = 0; i < 2; i++) { MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new]; p.vertexFunction = [lib newFunctionWithName:i ? @"vsIn" : @"vs"]; p.fragmentFunction = [lib newFunctionWithName:@"fs"]; p.colorAttachments[0].pixelFormat = 70;
		if (i) { MTLVertexDescriptor *v = [MTLVertexDescriptor new]; v.attributes[0].format = v.attributes[1].format = MTLVertexFormatUInt; v.attributes[1].offset = 4; v.attributes[0].bufferIndex = v.attributes[1].bufferIndex = 5; v.layouts[5].stride = 8; p.vertexDescriptor = v; }
		rp[i] = [d newRenderPipelineStateWithDescriptor:p error:&e]; if (!rp[i]) { NSLog(@"%@", e); return 1; } }
#define I(k) [x[k] intValue]
	for (NSArray *group in j[@"groups"]) { @autoreleasepool {
		NSString *kind = group[0]; NSArray *x = group[1];
		if ([kind isEqual:@"cpu"]) { for (int i = 0; i < I(1); i++) M[I(0) + i] = (uint8_t)(I(2) * 31 + i * 17 + (i >> 3) * I(2)); continue; }
		if ([kind isEqual:@"idx"]) { for (int i = 0; i < I(1); i++) ((uint16_t *)(M + I(0)))[i] = (uint16_t)((I(2) * 31 + i * 17) & 2047); continue; }
		if ([kind isEqual:@"tex"]) { [t0 replaceRegion:MTLRegionMake2D(I(0), I(1), I(2), I(3)) mipmapLevel:0 withBytes:M + I(4) bytesPerRow:256]; continue; }
		if ([kind isEqual:@"check"]) { uint8_t px[16384]; [t1 getBytes:px bytesPerRow:256 fromRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0]; fwrite(M, 1, 262144, o); fwrite(px, 1, 16384, o); continue; }
		// (an operation at a time: Metal does not order two buffers over one memory within a command buffer; the host does)
		for (NSArray *op in x) { NSString *k = op[0]; NSArray *x = op; id<MTLCommandBuffer> cb = [q[[group[2] intValue]] commandBuffer];
			if ([k isEqual:@"fill"]) { id<MTLBlitCommandEncoder> c = [cb blitCommandEncoder]; [c fillBuffer:b[I(1)] range:NSMakeRange(I(2), I(3)) value:I(4)]; [c endEncoding]; }
			if ([k isEqual:@"copy"]) { id<MTLBlitCommandEncoder> c = [cb blitCommandEncoder]; [c copyFromBuffer:b[I(1)] sourceOffset:I(2) toBuffer:b[I(3)] destinationOffset:I(4) size:I(5)]; [c endEncoding]; }
			if ([k isEqual:@"b2t"]) { id<MTLBlitCommandEncoder> c = [cb blitCommandEncoder]; [c copyFromBuffer:b[I(1)] sourceOffset:I(2) sourceBytesPerRow:256 sourceBytesPerImage:16384 sourceSize:MTLSizeMake(I(5), I(6), 1) toTexture:t0 destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(I(3), I(4), 0)]; [c endEncoding]; }
			if ([k isEqual:@"t2b"]) { id<MTLBlitCommandEncoder> c = [cb blitCommandEncoder]; [c copyFromTexture:t1 sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(64, I(3), 1) toBuffer:b[I(1)] destinationOffset:I(2) destinationBytesPerRow:256 destinationBytesPerImage:16384]; [c endEncoding]; }
			if ([k isEqual:@"t2t"]) { id<MTLBlitCommandEncoder> c = [cb blitCommandEncoder]; [c copyFromTexture:t1 sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(I(1), I(2), 1) toTexture:t0 destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)]; [c endEncoding]; }
			if ([k isEqual:@"comp"]) { uint32_t kk[2] = { (uint32_t)I(5), (uint32_t)I(7) }; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder]; [c setComputePipelineState:comp]; [c setBuffer:b[I(1)] offset:I(2) atIndex:0]; [c setBuffer:b[I(3)] offset:I(4) atIndex:1]; [c setBytes:kk length:8 atIndex:2]; [c dispatchThreadgroups:MTLSizeMake(I(6), 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)]; [c endEncoding]; }
			if ([k isEqual:@"draw"]) {   // which, vertex buffer, offset, index buffer (-1), offset, count, uniform buffer, offset, k, base vertex
				MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor]; p.colorAttachments[0].texture = t1; p.colorAttachments[0].loadAction = MTLLoadActionLoad; p.colorAttachments[0].storeAction = MTLStoreActionStore;
				id<MTLRenderCommandEncoder> c = [cb renderCommandEncoderWithDescriptor:p]; [c setRenderPipelineState:rp[I(1)]]; [c setVertexBuffer:b[I(2)] offset:I(3) atIndex:I(1) ? 5 : 0]; [c setFragmentBuffer:b[I(7)] offset:I(8) atIndex:0]; uint32_t kk = I(9); [c setFragmentBytes:&kk length:4 atIndex:1]; [c setFragmentTexture:t0 atIndex:0];
				if (I(4) < 0) [c drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:I(10) vertexCount:I(6)]; else [c drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:I(6) indexType:MTLIndexTypeUInt16 indexBuffer:b[I(4)] indexBufferOffset:I(5) instanceCount:1 baseVertex:I(10) baseInstance:0];
				[c endEncoding]; }
			[cb commit]; [cb waitUntilCompleted]; if (cb.error) { NSLog(@"%@", cb.error); return 1; }
		}
	} }
	fclose(o);
} return 0; }
