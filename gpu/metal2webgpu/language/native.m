// For language/table.mjs: the Mac's own Metal running the corpus's kernels.
//   native DIR JOBS OUT    JOBS: lines "metallib<TAB>function<TAB>input file"; OUT: 1 status byte + 1024 bytes each
// A kernel reads buffer 0 and writes 64 bytes a thread to buffer 30; 16 threads.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(int argc, char **argv) { @autoreleasepool {
	id<MTLDevice> d = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> q = [d newCommandQueue]; (void)argc;
	NSString *dir = @(argv[1]); FILE *o = fopen(argv[3], "w"); NSMutableDictionary *libs = [NSMutableDictionary new], *ins = [NSMutableDictionary new];
	for (NSString *line in [[NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"]) { @autoreleasepool {
		NSArray *c = [line componentsSeparatedByString:@"\t"]; if (c.count < 3) continue; NSError *e = nil;
		id<MTLLibrary> l = libs[c[0]]; if (!l) { [libs removeAllObjects]; l = [d newLibraryWithURL:[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:c[0]]] error:&e]; if (l) libs[c[0]] = l; }
		id<MTLBuffer> in = ins[c[2]]; if (!in) { NSData *b = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:c[2]]]; in = [d newBufferWithBytes:b.bytes length:b.length options:0]; ins[c[2]] = in; }
		uint8_t r[1025] = {0}; id<MTLFunction> f = [l newFunctionWithName:c[1]]; id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
		if (p) {
			id<MTLBuffer> out = [d newBufferWithLength:1024 options:0]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
			[enc setComputePipelineState:p]; [enc setBuffer:in offset:0 atIndex:0]; [enc setBuffer:out offset:0 atIndex:30]; [enc dispatchThreadgroups:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)]; [enc endEncoding]; [cb commit]; [cb waitUntilCompleted];
			r[0] = cb.error ? 2 : 1; memcpy(r + 1, out.contents, 1024);
		}
		fwrite(r, 1, 1025, o); fflush(o);
	} }
	fclose(o);
} return 0; }
