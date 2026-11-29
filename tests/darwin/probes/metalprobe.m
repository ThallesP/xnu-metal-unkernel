/*
 * Metal device probe for the guest (and the host, loading the bundle directly).
 *   cc -arch arm64e -fobjc-arc -framework Foundation -framework Metal -o work/bin/metalprobe tests/darwin/probes/metalprobe.m
 *   metalprobe                      MTLCreateSystemDefaultDevice() (the guest: IOAccelerator -> /Library/GPUBundles)
 *   metalprobe BUNDLE               load BUNDLE, init its principal class (host test of the plugin itself)
 * Steps, each timed: device, queue, blit fill, render-pass clear + readback, compute from source.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>

@interface NSObject (XnuCpuMetalDevice)
- (id)initWithAcceleratorPort:(unsigned)port;   /* init family: ARC passes ownership */
@end

static double now_ms(void) {
	static mach_timebase_info_data_t tb;
	if (!tb.denom) mach_timebase_info(&tb);
	return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6;
}
#define STEP(name) do { printf("metalprobe: %-16s %8.1f ms\n", name, now_ms() - t0); fflush(stdout); t0 = now_ms(); } while (0)

int main(int argc, char **argv) {
	@autoreleasepool {
		double t0 = now_ms();
		id<MTLDevice> dev = nil;
		if (argc > 1) {
			NSBundle *b = [NSBundle bundleWithPath:[NSString stringWithUTF8String:argv[1]]];
			NSError *e = nil;
			if (![b loadAndReturnError:&e]) { printf("metalprobe: bundle load failed: %s\n", e.description.UTF8String); return 1; }
			dev = (id<MTLDevice>)[[b.principalClass alloc] initWithAcceleratorPort:0];
		} else {
			NSArray *all = MTLCopyAllDevices();
			printf("metalprobe: MTLCopyAllDevices: %lu\n", (unsigned long)all.count);
			dev = MTLCreateSystemDefaultDevice();
		}
		if (!dev) { printf("metalprobe: no device\n"); return 1; }
		printf("metalprobe: device %s (%s)\n", dev.name.UTF8String, NSStringFromClass([(id)dev class]).UTF8String);
		STEP("device");

		id<MTLCommandQueue> q = [dev newCommandQueue];
		if (!q) { printf("metalprobe: no queue\n"); return 1; }
		STEP("queue");

		const NSUInteger n = 1024;
		id<MTLBuffer> buf = [dev newBufferWithLength:n * 4 options:MTLResourceStorageModeShared];
		id<MTLCommandBuffer> cb = [q commandBuffer];
		id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
		[bl fillBuffer:buf range:NSMakeRange(0, n * 4) value:0x01];
		[bl endEncoding];
		[cb commit];
		[cb waitUntilCompleted];
		printf("metalprobe: fill -> 0x%08x (want 0x01010101) status %ld\n", ((uint32_t *)buf.contents)[n - 1], (long)cb.status);
		STEP("blit fill");

		MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
		td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		td.storageMode = MTLStorageModeShared;
		id<MTLTexture> tex = [dev newTextureWithDescriptor:td];
		MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
		rp.colorAttachments[0].texture = tex;
		rp.colorAttachments[0].loadAction = MTLLoadActionClear;
		rp.colorAttachments[0].storeAction = MTLStoreActionStore;
		rp.colorAttachments[0].clearColor = MTLClearColorMake(1.0, 0.5, 0.0, 1.0);
		cb = [q commandBuffer];
		[[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
		[cb commit];
		[cb waitUntilCompleted];
		uint32_t px = 0;
		[tex getBytes:&px bytesPerRow:64 * 4 fromRegion:MTLRegionMake2D(10, 10, 1, 1) mipmapLevel:0];
		printf("metalprobe: clear -> 0x%08x (want ~0xffff8000 BGRA: a r g b) status %ld\n", px, (long)cb.status);
		STEP("render clear");

		NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
		    "kernel void add1(device uint *a [[buffer(0)]], uint i [[thread_position_in_grid]]) { a[i] = a[i] + i; }\n";
		NSError *e = nil;
		id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e];
		if (!lib) { printf("metalprobe: newLibraryWithSource failed: %s\n", e.description.UTF8String); return 1; }
		STEP("compile");
		id<MTLComputePipelineState> ps = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"add1"] error:&e];
		if (!ps) { printf("metalprobe: pipeline failed: %s\n", e.description.UTF8String); return 1; }
		STEP("pipeline");
		cb = [q commandBuffer];
		id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
		[ce setComputePipelineState:ps];
		[ce setBuffer:buf offset:0 atIndex:0];
		[ce dispatchThreads:MTLSizeMake(n, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
		[ce endEncoding];
		[cb commit];
		[cb waitUntilCompleted];
		uint32_t *a = buf.contents;
		printf("metalprobe: compute a[5]=0x%08x a[1000]=0x%08x (want 0x01010106 0x010104e9) status %ld\n", a[5], a[1000], (long)cb.status);
		STEP("compute");
		printf("metalprobe: done\n");
	}
	return 0;
}
