// For tests/gpu/tables.test.mjs: tables.metal on the Mac's own Metal (tables-native tables.metal OUT_DIR)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static id<MTLDevice> d; static id<MTLLibrary> lib; static id<MTLCommandQueue> q; static NSString *out;
static id<MTLFunction> fn(NSString *n) { float k = 0.5; MTLFunctionConstantValues *v = [MTLFunctionConstantValues new]; [v setConstantValue:&k type:MTLDataTypeFloat atIndex:0]; return [lib newFunctionWithName:n constantValues:v error:nil]; }
static void run(NSString *name, NSArray *linked, NSArray *tables, BOOL args) {   // tables: [index, functions (@"" none)]
	NSError *e = nil; NSMutableArray *fs = [NSMutableArray array]; for (NSString *l in linked) [fs addObject:fn(l)];
	MTLComputePipelineDescriptor *pd = [MTLComputePipelineDescriptor new]; pd.computeFunction = fn(name); MTLLinkedFunctions *lf = [MTLLinkedFunctions new]; lf.functions = fs; pd.linkedFunctions = lf;
	id<MTLComputePipelineState> p = [d newComputePipelineStateWithDescriptor:pd options:0 reflection:nil error:&e]; if (!p) { NSLog(@"%@ %@", name, e); exit(1); }
	id<MTLBuffer> b = [d newBufferWithLength:64 options:0]; for (int i = 0; i < 16; i++) ((float *)b.contents)[i] = i + 0.25;
	id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder]; [c setComputePipelineState:p]; [c setBuffer:b offset:0 atIndex:1];
	for (NSArray *t in tables) {
		NSArray *f = t[1]; MTLVisibleFunctionTableDescriptor *td = [MTLVisibleFunctionTableDescriptor new]; td.functionCount = f.count; id<MTLVisibleFunctionTable> vt = [p newVisibleFunctionTableWithDescriptor:td];
		for (NSUInteger i = 0; i < f.count; i++) if ([f[i] length]) [vt setFunction:[p functionHandleWithFunction:fs[[linked indexOfObject:f[i]]]] atIndex:i];
		if (args) { struct { MTLResourceID r; float k, pad; } a = { vt.gpuResourceID, 100, 0 }; [c setBytes:&a length:16 atIndex:0]; [c useResource:vt usage:MTLResourceUsageRead]; } else [c setVisibleFunctionTable:vt atBufferIndex:[t[0] intValue]];
	}
	[c dispatchThreads:MTLSizeMake(16, 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)]; [c endEncoding]; [cb commit]; [cb waitUntilCompleted];
	[[NSData dataWithBytes:b.contents length:64] writeToFile:[out stringByAppendingPathComponent:name] atomically:NO];
}
int main(int argc, char **argv) { @autoreleasepool {
	d = MTLCreateSystemDefaultDevice(); NSError *e = nil; (void)argc; out = @(argv[2]); q = [d newCommandQueue];
	lib = [d newLibraryWithSource:[NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] options:nil error:&e]; if (!lib) { NSLog(@"%@", e); return 1; }
	NSArray *fl = @[@"twice", @"plus", @"scaled"];
	run(@"direct", fl, @[@[@0, @[@"plus", @"scaled", @"twice", @""]]], NO);
	run(@"inArguments", fl, @[@[@0, @[@"scaled", @"plus"]]], YES);
	run(@"mixed", @[@"twice", @"store", @"two"], @[@[@0, @[@"store"]], @[@2, @[@"two", @"two"]]], NO);
	run(@"nested", @[@"through", @"twice", @"plus"], @[@[@0, @[@"twice", @"plus"]], @[@2, @[@"through"]]], NO);
} return 0; }
