/*
 * A Metal texture over an IOSurface, used while the CPU is half way through a write: what the texture holds after
 * the unlock must be the whole write. (The surface's seed advances when the write lock is taken, so a copy keyed on
 * the seed alone misses the second half.)
 *   cc -fobjc-arc -framework Foundation -framework Metal -framework IOSurface -o surfcopy tests/darwin/probes/surfcopy.m
 *   surfcopy [XnuCpuMetal.bundle]      a bundle: loaded here (the host); else the system's device (the guest)
 */
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#import <Metal/Metal.h>
@interface NSObject (Accelerator)
- (instancetype)initWithAcceleratorPort:(unsigned)port;
@end
enum { W = 32, H = 32 };
static int bad;
static void fill(IOSurfaceRef s, int y0, int y1, uint32_t v) {
	uint8_t *b = IOSurfaceGetBaseAddress(s); size_t n = IOSurfaceGetBytesPerRow(s);
	for (int y = y0; y < y1; y++) for (int x = 0; x < W; x++) ((uint32_t *)(b + y * n))[x] = v;
}
static void expect(const char *what, id<MTLTexture> t, uint32_t top, uint32_t bottom) {
	uint32_t px[W * H]; memset(px, 0xee, sizeof px);
	[t getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
	BOOL ok = px[0] == top && px[W * H - 1] == bottom;
	bad += !ok; printf("surfcopy: %-46s %s (top %08x want %08x, bottom %08x want %08x)\n", what, ok ? "ok" : "WRONG", px[0], top, px[W * H - 1], bottom);
}
int main(int argc, char **argv) { @autoreleasepool {
	setvbuf(stdout, NULL, _IONBF, 0);
	id<MTLDevice> d;
	if (argc > 1) {
		NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
		if (![b loadAndReturnError:&e]) { printf("surfcopy: %s\n", e.description.UTF8String); return 1; }
		d = (id<MTLDevice>)[[b.principalClass alloc] initWithAcceleratorPort:0];
	} else d = MTLCreateSystemDefaultDevice();
	if (!d) { printf("surfcopy: no device\n"); return 1; }
	printf("surfcopy: device %s\n", d.name.UTF8String);
	IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)@{ (id)kIOSurfaceWidth: @(W), (id)kIOSurfaceHeight: @(H), (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA') });
	MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
	td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModeShared;
	IOSurfaceLock(s, 0, NULL); fill(s, 0, H, 0xff111111); IOSurfaceUnlock(s, 0, NULL);
	id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
	if (!t) { printf("surfcopy: no texture\n"); return 1; }
	expect("a whole write", t, 0xff111111, 0xff111111);
	IOSurfaceLock(s, 0, NULL);
	fill(s, 0, H / 2, 0xff222222);
	[t getBytes:(uint32_t[W]){0} bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, 1) mipmapLevel:0];   // a copy during the write
	fill(s, H / 2, H, 0xff333333);
	IOSurfaceUnlock(s, 0, NULL);
	expect("a write around a copy, after its unlock", t, 0xff222222, 0xff333333);
	IOSurfaceLock(s, 0, NULL);                       // twice: the first copy after the lock, the second after half
	[t getBytes:(uint32_t[W]){0} bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, 1) mipmapLevel:0];
	fill(s, 0, H / 2, 0xff444444);
	[t getBytes:(uint32_t[W]){0} bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, 1) mipmapLevel:0];
	fill(s, H / 2, H, 0xff555555);
	IOSurfaceUnlock(s, 0, NULL);
	expect("a write around two copies", t, 0xff444444, 0xff555555);
	// the GPU writes while a CPU writer holds the lock
	IOSurfaceLock(s, 0, NULL);
	fill(s, 0, H / 2, 0xff666666);
	id<MTLCommandBuffer> cb = [[d newCommandQueue] commandBuffer]; MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
	rp.colorAttachments[0].texture = t; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
	rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 1, 1);
	[[cb renderCommandEncoderWithDescriptor:rp] endEncoding]; [cb commit]; [cb waitUntilCompleted];
	fill(s, H / 2, H, 0xff777777);
	IOSurfaceUnlock(s, 0, NULL);
	expect("a write around the GPU's, after its unlock", t, 0xff0000ff, 0xff777777);
	printf("surfcopy: %d wrong\n", bad);
	return bad != 0;
} }
