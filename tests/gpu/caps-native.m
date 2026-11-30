// For tests/gpu/caps.test.mjs. Built twice: as a program that loads an XnuCpuMetal.bundle and prints what its MTLDevice answers
// (every no-argument BOOL or integer capability that is not 0, the families and feature sets), and with -DINTERPOSE as the
// dylib that plays the XNUWasmGPU user client for it (an arena, batches done at once).
#ifdef INTERPOSE
#include <IOKit/IOKitLib.h>
#include <stdlib.h>
#include <string.h>
#define IP(new, old) __attribute__((used, section("__DATA,__interpose"))) static struct { const void *a, *b; } ip_##old = { (void *)new, (void *)old }
static char *arena; enum { SIZE = 64 << 20 };
static io_service_t my_get(mach_port_t p, CFDictionaryRef d) { CFStringRef c = CFDictionaryGetValue(d, CFSTR("IOProviderClass")); if (c && CFEqual(c, CFSTR("XNUWasmGPU"))) { CFRelease(d); return 0x7777; } return IOServiceGetMatchingService(p, d); }
static kern_return_t my_open(io_service_t s, task_port_t t, uint32_t ty, io_connect_t *c) { if (s == 0x7777) { *c = 0x7778; return 0; } return IOServiceOpen(s, t, ty, c); }
static kern_return_t my_rel(io_object_t o) { return o == 0x7777 ? 0 : IOObjectRelease(o); }
static kern_return_t my_map(io_connect_t c, uint32_t t, task_port_t k, mach_vm_address_t *a, mach_vm_size_t *n, IOOptionBits o) { if (c != 0x7778) return IOConnectMapMemory64(c, t, k, a, n, o); arena = calloc(1, SIZE); *a = (mach_vm_address_t)arena; *n = SIZE; return 0; }
static kern_return_t my_call(io_connect_t c, uint32_t s, const uint64_t *in, uint32_t nin, uint64_t *out, uint32_t *nout) {
	if (c != 0x7778) return IOConnectCallScalarMethod(c, s, in, nin, out, nout);
	if (s == 0) { out[0] = 0x100000; out[1] = SIZE; out[2] = 1; } else if (s == 1) *(volatile uint64_t *)(arena + 16) = in[2];
	return 0;
}
IP(my_get, IOServiceGetMatchingService); IP(my_open, IOServiceOpen); IP(my_rel, IOObjectRelease); IP(my_map, IOConnectMapMemory64); IP(my_call, IOConnectCallScalarMethod);
#else
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
@interface NSObject (Accelerator)
- (instancetype)initWithAcceleratorPort:(unsigned)port;
@end
// each object no query offers: asked for as an app would; what comes back, what the handler gets, or how it ends
static void make(id d, int k) {
	__block const char *name = ""; __block id o = nil; NSError *e = nil; __block int called = -1; dispatch_semaphore_t s = dispatch_semaphore_create(0);
	MTLRenderPipelineReflection *r = nil; NSURL *u = [NSURL fileURLWithPath:@"/nonexistent"];
	void (^done)(id, id, NSError *) = ^(id x, id y, NSError *er) { called = x ? 2 : er ? 1 : 0; dispatch_semaphore_signal(s); };
#define N(i, sel, ...) case i: { name = sel; __VA_ARGS__; } break
#define SEND(sel, x) ((id (*)(id, SEL, id))objc_msgSend)(d, sel_registerName(sel), x)
	switch (k) {
		N(0, "newAccelerationStructureWithSize:", o = [d newAccelerationStructureWithSize:65536]);
		N(1, "newAccelerationStructureWithDescriptor:", o = [d newAccelerationStructureWithDescriptor:[MTLPrimitiveAccelerationStructureDescriptor descriptor]]);
		N(2, "accelerationStructureSizesWithDescriptor:", MTLAccelerationStructureSizes z = [d accelerationStructureSizesWithDescriptor:[MTLPrimitiveAccelerationStructureDescriptor descriptor]]; if (z.accelerationStructureSize) o = @(z.accelerationStructureSize));
		N(3, "newDynamicLibraryWithURL:error:", o = [d newDynamicLibraryWithURL:u error:&e]);
		N(4, "newIndirectCommandBufferWithDescriptor:maxCommandCount:options:", MTLIndirectCommandBufferDescriptor *x = [MTLIndirectCommandBufferDescriptor new]; x.commandTypes = MTLIndirectCommandTypeDraw; x.maxVertexBufferBindCount = 1; o = [d newIndirectCommandBufferWithDescriptor:x maxCommandCount:4 options:0]);
		N(5, "newRasterizationRateMapWithDescriptor:", o = [d newRasterizationRateMapWithDescriptor:[MTLRasterizationRateMapDescriptor rasterizationRateMapDescriptorWithScreenSize:MTLSizeMake(64, 64, 1)]]);
		N(6, "newRenderPipelineStateWithMeshDescriptor:options:reflection:error:", o = [d newRenderPipelineStateWithMeshDescriptor:[MTLMeshRenderPipelineDescriptor new] options:0 reflection:&r error:&e]);
		N(7, "newRenderPipelineStateWithMeshDescriptor:options:completionHandler:", [d newRenderPipelineStateWithMeshDescriptor:[MTLMeshRenderPipelineDescriptor new] options:0 completionHandler:done]; called = -2);
		N(8, "newRenderPipelineStateWithTileDescriptor:options:reflection:error:", o = [d newRenderPipelineStateWithTileDescriptor:[MTLTileRenderPipelineDescriptor new] options:0 reflection:&r error:&e]);
		N(9, "newRenderPipelineStateWithTileDescriptor:options:completionHandler:", [d newRenderPipelineStateWithTileDescriptor:[MTLTileRenderPipelineDescriptor new] options:0 completionHandler:done]; called = -2);
		N(10, "newResidencySetWithDescriptor:error:", o = [d newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&e]);
		N(11, "newCounterSampleBufferWithDescriptor:error:", o = [d newCounterSampleBufferWithDescriptor:[MTLCounterSampleBufferDescriptor new] error:&e]);
		N(12, "newIOCommandQueueWithDescriptor:error:", o = [d newIOCommandQueueWithDescriptor:[MTLIOCommandQueueDescriptor new] error:&e]);
		N(13, "newLogStateWithDescriptor:error:", o = [d newLogStateWithDescriptor:[MTLLogStateDescriptor new] error:&e]);
		N(14, "newMTL4CommandQueue", o = SEND("newMTL4CommandQueue", nil));
		N(15, "newCommandAllocator", o = SEND("newCommandAllocator", nil));
		N(16, "newVisibleFunctionTableWithDescriptor:", MTLVisibleFunctionTableDescriptor *x = [MTLVisibleFunctionTableDescriptor visibleFunctionTableDescriptor]; x.functionCount = 1; o = SEND("newVisibleFunctionTableWithDescriptor:", x));
		N(17, "newIntersectionFunctionTableWithDescriptor:", o = SEND("newIntersectionFunctionTableWithDescriptor:", [MTLIntersectionFunctionTableDescriptor new]));
		N(18, "newHeapWithDescriptor: sparse", MTLHeapDescriptor *x = [MTLHeapDescriptor new]; x.type = MTLHeapTypeSparse; x.size = 1 << 20; x.storageMode = MTLStorageModePrivate; o = [d newHeapWithDescriptor:x]);
		N(19, "sparseTileSizeWithTextureType:pixelFormat:sampleCount:", MTLSize z = [d sparseTileSizeWithTextureType:MTLTextureType2D pixelFormat:70 sampleCount:1]; if (z.width) o = @(z.width));
		N(20, "newBinaryArchiveWithDescriptor:error:", o = [d newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:&e]);
		N(21, "newRenderPipelineStateWithDescriptor: tessellated", MTLRenderPipelineDescriptor *x = [MTLRenderPipelineDescriptor new]; x.maxTessellationFactor = 4; o = [d newRenderPipelineStateWithDescriptor:x error:&e]);
		N(22, "counterSets", o = [[d counterSets] firstObject]);
		case 23: {   // a function table's object, by itself: made, set, read, released
			id p = [NSClassFromString(@"XcmComputePipeline") alloc]; MTLVisibleFunctionTableDescriptor *x = [MTLVisibleFunctionTableDescriptor visibleFunctionTableDescriptor]; x.functionCount = 3;
			id<MTLVisibleFunctionTable> t = [(id<MTLComputePipelineState>)p newVisibleFunctionTableWithDescriptor:x]; [t setFunction:nil atIndex:1]; id<MTLFunctionHandle> none[3] = { nil, nil, nil }; [t setFunctions:none withRange:NSMakeRange(0, 3)]; [t setFunction:nil atIndex:99]; t.label = @"a table";
			printf("table %s %s %lu %s %s\n", class_getName(object_getClass(t)), t.gpuResourceID._impl ? "has an id" : "no id", t.allocatedSize, t.label.UTF8String, [t conformsToProtocol:@protocol(MTLVisibleFunctionTable)] && ![(id<MTLComputePipelineState>)p functionHandleWithFunction:nil] ? "conforms" : "no"); t = nil; return; }
		default: return;
	}
	if (called == -2) { called = -1; dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)); printf("make %s: handler %s\n", name, called < 0 ? "never" : called == 2 ? "object" : called == 1 ? "error" : "nothing"); }
	else printf("make %s: %s\n", name, o ? "object" : e ? "error" : "nil");
}
int main(int argc, char **argv) { @autoreleasepool {
	NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil; if (![b loadAndReturnError:&e]) { printf("%s\n", e.description.UTF8String); return 1; }
	id d = [[b.principalClass alloc] initWithAcceleratorPort:0]; if (!d) { puts("no device"); return 1; }
	if (argc > 2) { @try { make(d, atoi(argv[2])); } @catch (id x) { printf("make %s: raises %s\n", argv[2], [x description].UTF8String); } fflush(stdout); _exit(0); }
	printf("class %s\n", class_getName(object_getClass(d))); NSMutableSet *seen = [NSMutableSet set];
	for (NSString *pn in @[@"MTLDevice", @"MTLDeviceSPI"]) for (int req = 0; req < 2; req++) { unsigned n; struct objc_method_description *m = protocol_copyMethodDescriptionList(objc_getProtocol(pn.UTF8String), req, YES, &n); for (unsigned i = 0; i < n; i++) [seen addObject:NSStringFromSelector(m[i].name)]; }
	for (Class c = object_getClass(d); c && c != [NSObject class]; c = class_getSuperclass(c)) { unsigned n; Method *m = class_copyMethodList(c, &n); for (unsigned i = 0; i < n; i++) [seen addObject:NSStringFromSelector(method_getName(m[i]))]; }
	for (NSString *s in [seen.allObjects sortedArrayUsingSelector:@selector(compare:)]) {
		if (!([s hasPrefix:@"supports"] || [s hasPrefix:@"is"] || [s hasPrefix:@"are"] || [s hasSuffix:@"Supported"] || [s hasSuffix:@"Support"] || [s isEqual:@"maxViewportCount"]) || [s containsString:@":"]) continue;
		Method m = class_getInstanceMethod(object_getClass(d), NSSelectorFromString(s)); char t = m ? method_getTypeEncoding(m)[0] : '?'; if (!strchr("BcQIqis", t)) continue;
		@try { long v = ((long (*)(id, SEL))method_getImplementation(m))(d, NSSelectorFromString(s)); if (t == 'B' || t == 'c') v &= 1; if (t == 'I' || t == 'i') v = (int)v; if (v) printf("%s = %ld\n", s.UTF8String, v); } @catch (id x) { printf("%s raises\n", s.UTF8String); }
	}
	for (int f = 1001; f < 5002; f++) if ([d supportsFamily:f]) printf("family %d\n", f);
	for (int f = 0; f < 40000; f++) if ([d supportsFeatureSet:f]) printf("featureSet %d\n", f);
	for (int c = 1; c < 17; c++) if ([d supportsTextureSampleCount:c]) printf("samples %d\n", c);
	for (int c = 0; c < 5; c++) if ([d supportsCounterSampling:c]) printf("counters %d\n", c);
	for (int c = 1; c < 9; c++) if ([d supportsRasterizationRateMapWithLayerCount:c]) printf("rateMap %d\n", c);
	for (NSString *q in @[@"sparseTileSizeInBytes", @"sparseTexturesSupport", @"maxThreadgroupMemoryLength", @"maxArgumentBufferSamplerCount", @"maxVertexAmplificationCount"]) if ([d respondsToSelector:NSSelectorFromString(q)]) printf("value %s %ld\n", q.UTF8String, ((long (*)(id, SEL))[d methodForSelector:NSSelectorFromString(q)])(d, NSSelectorFromString(q)));
	for (int c = 1; c < 9; c++) if ([d supportsVertexAmplificationCount:c]) printf("amplification %d\n", c);
} }
#endif
