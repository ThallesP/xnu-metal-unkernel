// For tests/gpu/caps.test.mjs. Built twice: as a program that loads an XnuCpuMetal.bundle and prints what its MTLDevice answers
// (every no-argument BOOL or integer capability that is not 0, the families and feature sets), and with -DINTERPOSE as the
// dylib that plays the XNUWasmGPU user client for it (an arena, batches done at once).
#ifdef INTERPOSE
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IP(new, old) __attribute__((used, section("__DATA,__interpose"))) static struct { const void *a, *b; } ip_##old = { (void *)new, (void *)old }
static char *arena; static uint64_t gSize = 64 << 20;
static io_service_t my_get(mach_port_t p, CFDictionaryRef d) { CFStringRef c = CFDictionaryGetValue(d, CFSTR("IOProviderClass")); if (c && CFEqual(c, CFSTR("XNUWasmGPU"))) { CFRelease(d); return 0x7777; } return IOServiceGetMatchingService(p, d); }
static kern_return_t my_open(io_service_t s, task_port_t t, uint32_t ty, io_connect_t *c) { if (s == 0x7777) { *c = 0x7778; return 0; } return IOServiceOpen(s, t, ty, c); }
static kern_return_t my_rel(io_object_t o) { return o == 0x7777 ? 0 : IOObjectRelease(o); }
static uint64_t gTotal, gSegN[32]; static int gSegs; static void *gSegP[32];
static kern_return_t my_map(io_connect_t c, uint32_t t, task_port_t k, mach_vm_address_t *a, mach_vm_size_t *n, IOOptionBits o) { if (c == 0x7778 && t) { *a = (mach_vm_address_t)gSegP[t]; *n = gSegN[t]; return 0; } if (getenv("ARENA")) gSize = (uint64_t)atoi(getenv("ARENA")) << 20; if (c != 0x7778) return IOConnectMapMemory64(c, t, k, a, n, o); arena = calloc(1, gSize); *a = (mach_vm_address_t)arena; *n = gSize; return 0; }
// the host's part of a texture's copies, for a texture of its own: what is written is kept, what is read comes from it. COPIES in the environment:
// how many commands it took goes to stderr. TRANSLATE: 1: memory that is no arena's has an address the second time it is asked; ARENA: MiB
static uint8_t *gTex; static uint64_t gW, gH, gCopies, gDirect;
static void copies(const uint8_t *b, uint64_t len) {
	for (uint64_t p = 0; p + 8 <= len;) {
		uint32_t op = *(uint32_t *)(b + p), n = *(uint32_t *)(b + p + 4); const uint64_t *f = (const uint64_t *)(b + p + 8);
		if (n < 8) return;
		if (op == 3 && f[2] == 30) { gW = f[3]; gH = f[4]; free(gTex); gTex = calloc(gW * gH, 2); }
		if ((op == 6 || op == 7) && gTex) {
			uint8_t *m = f[11] >= 0x100000 && f[11] < 0x100000 + gSize ? (uint8_t *)arena + (f[11] - 0x100000) : (uint8_t *)(uintptr_t)f[11]; gCopies++; if (m == (uint8_t *)(uintptr_t)f[11]) gDirect++;
			for (uint64_t y = 0; y < f[5]; y++) { uint8_t *t = gTex + ((f[2] + y) * gW + f[1]) * 2; if (op == 6) memcpy(t, m + y * f[9], f[4] * 2); else memcpy(m + y * f[9], t, f[4] * 2); }
			if (getenv("COPIES")) fprintf(stderr, "copies %llu direct %llu\n", gCopies, gDirect);
		}
		p += n;
	}
}
static kern_return_t my_unmap(io_connect_t c, uint32_t t, task_port_t k, mach_vm_address_t a) { if (c != 0x7778) return IOConnectUnmapMemory64(c, t, k, a); free(gSegP[t]); gSegP[t] = NULL; return 0; }
static kern_return_t my_call(io_connect_t c, uint32_t s, const uint64_t *in, uint32_t nin, uint64_t *out, uint32_t *nout) {
	if (c != 0x7778) return IOConnectCallScalarMethod(c, s, in, nin, out, nout);
	if (s == 0) { out[0] = 0x100000; out[1] = gSize; out[2] = getenv("GROW") ? 3 : getenv("TRANSLATE") ? 2 : 1; }
	else if (s == 1) { if (in[0] >= 0x100000) copies((uint8_t *)arena + (in[0] - 0x100000), in[1]); *(volatile uint64_t *)(arena + 16) = in[2]; }
	else if (s == 3) { const char *g = getenv("GROW"); if (!g || (gTotal += in[0]) > (uint64_t)atoi(g) << 20) { gTotal -= g ? in[0] : 0; return 0xe00002bd; } gSegs++; gSegP[gSegs] = calloc(1, in[0]); gSegN[gSegs] = in[0]; out[0] = gSegs; out[1] = 0x40000000ull * gSegs; out[2] = in[0]; fprintf(stderr, "grow %llu\n", in[0]); }
	else if (s == 4) { gTotal -= gSegN[in[0]]; fprintf(stderr, "release %llu of %llu%s\n", in[0], gSegN[in[0]], gSegP[in[0]] ? " still mapped" : ""); }
	else if (s == 2) { static uint64_t last; out[0] = last == in[0] ? in[0] : 0; last = in[0]; }
	return 0;
}
IP(my_get, IOServiceGetMatchingService); IP(my_open, IOServiceOpen); IP(my_rel, IOObjectRelease); IP(my_map, IOConnectMapMemory64); IP(my_unmap, IOConnectUnmapMemory64); IP(my_call, IOConnectCallScalarMethod);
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
		case 24: {   // a plane of a 4K image, rows padded, up and down: the same bytes and nothing around them, whatever the arena's size
			MTLTextureDescriptor *x = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG8Unorm width:3840 height:2160 mipmapped:NO]; x.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; id<MTLTexture> t = [d newTextureWithDescriptor:x];
			size_t bpr = 8192, n = bpr * 2159 + 7680; uint8_t *a = malloc(n), *b = malloc(n + 64); for (size_t i = 0; i < n; i++) a[i] = (uint8_t)(i * 7 + (i >> 9)); memset(b, 0xee, n + 64);
			[t replaceRegion:MTLRegionMake2D(0, 0, 3840, 2160) mipmapLevel:0 withBytes:a bytesPerRow:bpr]; [t getBytes:b bytesPerRow:bpr fromRegion:MTLRegionMake2D(0, 0, 3840, 2160) mipmapLevel:0];
			size_t bad = 0; for (size_t i = 0; i < n + 64; i++) bad += b[i] != (i < n && i % bpr < 7680 ? a[i] : 0xee); printf("plane %zu wrong\n", bad); return; }
		case 25: {   // more memory than the arena has: written to its end, given back when it goes, and nil past the kernel's cap
			__weak id<MTLBuffer> w; printf("max %lu;", (unsigned long)[(id<MTLDevice>)d maxBufferLength]);
			for (int k = 0; k < 3; k++) @autoreleasepool { id<MTLBuffer> b = [d newBufferWithLength:20 << 20 options:0]; w = b; if (!b) { printf(" nil"); continue; } memset(b.contents, 0x5a, 20 << 20); uint8_t *p = b.contents; printf(" %s", p[0] == 0x5a && p[(20 << 20) - 1] == 0x5a ? "ok" : "bad"); }
			@autoreleasepool { id<MTLCommandQueue> q = [d newCommandQueue]; for (int k = 0; k < 4; k++) { id<MTLCommandBuffer> cb = [q commandBuffer]; [cb commit]; [cb waitUntilCompleted]; } usleep(300000); }
			id<MTLBuffer> a = [d newBufferWithLength:30 << 20 options:0], b = [d newBufferWithLength:30 << 20 options:0]; printf(" %s %s\n", a ? "ok" : "nil", b ? "ok" : "nil"); return; }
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
