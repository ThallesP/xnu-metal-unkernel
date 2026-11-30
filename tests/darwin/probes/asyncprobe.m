// Which of Metal's asynchronous pipeline-creation forms call back on this device (bounded waits):
//   cc -arch arm64e -fobjc-arc -framework Foundation -framework Metal -o asyncprobe tests/darwin/probes/asyncprobe.m
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#define W(name, expr) do { dispatch_semaphore_t s = dispatch_semaphore_create(0); __block id got = nil; @try { expr; long r = dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC)); printf("async: %-70s %s\n", name, r ? "NEVER CALLED" : got ? "ok" : "called with nil"); } @catch (NSException *x) { printf("async: %-70s EXCEPTION %s\n", name, x.reason.UTF8String); } fflush(stdout); } while (0)
int main(void) { @autoreleasepool {
	setvbuf(stdout, NULL, _IONBF, 0);
	id<MTLDevice> d = MTLCreateSystemDefaultDevice(); if (!d) { printf("async: no device\n"); return 1; }
	printf("async: device %s; supportsFunctionPointers %d FromRender %d RenderDynamicLibraries %d\n", d.name.UTF8String, d.supportsFunctionPointers, d.supportsFunctionPointersFromRender, d.supportsRenderDynamicLibraries);
	NSError *e = nil;
	id<MTLLibrary> l = [d newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nvertex float4 vs(uint i [[vertex_id]]) { return float4(float(i&1)*4-1,float(i>>1)*4-1,0,1); }\nfragment float4 fs() { return float4(1,0,0,1); }\nkernel void k(device uint *a [[buffer(0)]], uint i [[thread_position_in_grid]]) { a[i] = i; }" options:nil error:&e];
	printf("async: library %s\n", l ? "ok" : e.description.UTF8String);
	MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new]; p.vertexFunction = [l newFunctionWithName:@"vs"]; p.fragmentFunction = [l newFunctionWithName:@"fs"]; p.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
	MTLComputePipelineDescriptor *c = [MTLComputePipelineDescriptor new]; c.computeFunction = [l newFunctionWithName:@"k"];
	W("newRenderPipelineStateWithDescriptor:completionHandler:", [d newRenderPipelineStateWithDescriptor:p completionHandler:^(id<MTLRenderPipelineState> x, NSError *er) { got = x; dispatch_semaphore_signal(s); }]);
	W("newRenderPipelineStateWithDescriptor:options:completionHandler:", [d newRenderPipelineStateWithDescriptor:p options:0 completionHandler:^(id<MTLRenderPipelineState> x, MTLRenderPipelineReflection *r, NSError *er) { got = x; dispatch_semaphore_signal(s); }]);
	W("newComputePipelineStateWithFunction:completionHandler:", [d newComputePipelineStateWithFunction:c.computeFunction completionHandler:^(id<MTLComputePipelineState> x, NSError *er) { got = x; dispatch_semaphore_signal(s); }]);
	W("newComputePipelineStateWithDescriptor:options:completionHandler:", [d newComputePipelineStateWithDescriptor:c options:0 completionHandler:^(id<MTLComputePipelineState> x, MTLComputePipelineReflection *r, NSError *er) { got = x; dispatch_semaphore_signal(s); }]);
	MTLFunctionDescriptor *fd = [MTLFunctionDescriptor functionDescriptor]; fd.name = @"fs";
	W("library newFunctionWithDescriptor:completionHandler:", [l newFunctionWithDescriptor:fd completionHandler:^(id<MTLFunction> x, NSError *er) { got = x; dispatch_semaphore_signal(s); }]);
	W("library newFunctionWithName:constantValues:completionHandler:", [l newFunctionWithName:@"fs" constantValues:[MTLFunctionConstantValues new] completionHandler:^(id<MTLFunction> x, NSError *er) { got = x; dispatch_semaphore_signal(s); }]);
	printf("async: newRenderPipelineStateWithDescriptor:error: %s\n", [d newRenderPipelineStateWithDescriptor:p error:&e] ? "ok" : "nil");
	e = nil; id ar = [d newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:&e]; printf("async: newBinaryArchiveWithDescriptor:error: %s%s\n", ar ? "ok" : "nil, error ", ar ? "" : (e ? e.localizedDescription.UTF8String : "NONE"));
	id<MTLCommandBuffer> cb = [[d newCommandQueue] commandBuffer];
	W("command buffer addScheduledHandler:", ([cb addScheduledHandler:^(id<MTLCommandBuffer> b) { got = b; dispatch_semaphore_signal(s); }], [cb commit]));
	id<MTLCommandBuffer> cb2 = [[d newCommandQueue] commandBuffer];
	W("command buffer addCompletedHandler:", ([cb2 addCompletedHandler:^(id<MTLCommandBuffer> b) { got = b; dispatch_semaphore_signal(s); }], [cb2 commit]));
	printf("async: done\n");
} return 0; }
