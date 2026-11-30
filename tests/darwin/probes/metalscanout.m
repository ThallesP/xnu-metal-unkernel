/*
 * What WindowServer does for every frame, minus the compositing: render with
 * Metal into an IOSurface-backed texture (two surfaces, alternating, as CA's
 * IOMFB backend rotates its framebuffers) and swap the surface onto the
 * display through IOMobileFramebuffer.framework (port/iokit-wasm
 * XNUWasmDisplay.cpp). With the host GPU (gpu/metal2webgpu) the display shows
 * the texture straight from the host GPU (host/gpu.mjs present): a page canvas
 * or Node's XNU_FB=*.png.
 *   cc -arch arm64e -fobjc-arc -framework Foundation -framework Metal -framework IOSurface -framework IOKit \
 *     -o work/bin/metalscanout tests/darwin/probes/metalscanout.m
 *   metalscanout [FRAMES [half]]    (default 30; half: RGhA half-float surfaces instead of BGRA)
 * The last frame: background 0x204080 (RGB), a 0xff8000 rectangle over the
 * display's centre that moved right by one step per frame; then the CPU reads
 * it under a lock (the GPU's pixels must be there) and draws a white square at
 * 64..128 under a write lock, swapped again (the display must show it). It
 * ends with "metalscanout: expect" lines (x y RGB) for the host's picture.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#include <CoreGraphics/CGGeometry.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <mach/mach_time.h>

@interface NSObject (SharedEvents)
- (id)initWithOptions:(uint64_t)o;
- (BOOL)waitUntilSignaledValue:(uint64_t)v timeoutMS:(uint64_t)ms;
- (uint64_t)signaledValue;
- (id<MTLSharedEvent>)newSharedEventWithMachPort:(uint32_t)port;
- (id)initWithDispatchQueue:(dispatch_queue_t)q;
- (void)notifyListener:(id)l atValue:(uint64_t)v block:(void (^)(id, uint64_t))b;
@end

static double now_ms(void) {
	static mach_timebase_info_data_t tb;
	if (!tb.denom) mach_timebase_info(&tb);
	return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6;
}

static NSString *const kSrc = @
	"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	"struct V { float4 p [[position]]; };\n"
	"vertex V vs(uint vid [[vertex_id]], constant float4 &r [[buffer(0)]]) {\n"
	"  V o; o.p = float4((vid & 1) ? r.z : r.x, (vid & 2) ? r.w : r.y, 0, 1); return o; }\n"
	"fragment float4 fs(V in [[stage_in]], constant float4 &c [[buffer(0)]]) { return c; }\n";

typedef int (*fn_open)(io_service_t, task_port_t, uint32_t, void **);
typedef int (*fn_begin)(void *, int *);
typedef int (*fn_setlayer)(void *, int, IOSurfaceRef, CGRect, CGRect, int);
typedef int (*fn_end)(void *);
typedef int (*fn_size)(void *, CGSize *);

static bool gHalf;   /* RGhA surfaces (half floats: CoreAnimation's extended-range framebuffers) instead of BGRA */
static IOSurfaceRef make_surface(int w, int h) {
	NSDictionary *d = @{ (id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: gHalf ? @8 : @4,
		(id)kIOSurfacePixelFormat: @(gHalf ? (uint32_t)'RGhA' : (uint32_t)'BGRA'), (id)kIOSurfaceIsGlobal: @YES };
	return IOSurfaceCreate((__bridge CFDictionaryRef)d);
}
/* a locked surface's pixel, as 0xAARRGGBB */
static uint32_t px_get(IOSurfaceRef s, int x, int y) {
	const uint8_t *row = (const uint8_t *)IOSurfaceGetBaseAddress(s) + y * IOSurfaceGetBytesPerRow(s);
	if (!gHalf) return ((const uint32_t *)row)[x];
	const __fp16 *c = (const __fp16 *)row + x * 4;
	return (uint32_t)(c[3] * 255 + 0.5f) << 24 | (uint32_t)(c[0] * 255 + 0.5f) << 16 | (uint32_t)(c[1] * 255 + 0.5f) << 8 | (uint32_t)(c[2] * 255 + 0.5f);
}
static void px_put(IOSurfaceRef s, int x, int y, uint32_t v) {
	uint8_t *row = (uint8_t *)IOSurfaceGetBaseAddress(s) + y * IOSurfaceGetBytesPerRow(s);
	if (!gHalf) { ((uint32_t *)row)[x] = v; return; }
	__fp16 *c = (__fp16 *)row + x * 4;
	c[0] = (v >> 16 & 255) / 255.0f; c[1] = (v >> 8 & 255) / 255.0f; c[2] = (v & 255) / 255.0f; c[3] = (v >> 24) / 255.0f;
}

int main(int argc, char **argv) {
	@autoreleasepool {
		setvbuf(stdout, NULL, _IONBF, 0);
		int frames = argc > 1 ? atoi(argv[1]) : 30;
		gHalf = argc > 2 && !strcmp(argv[2], "half");
		MTLPixelFormat format = gHalf ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
		void *lib = dlopen("/System/Library/PrivateFrameworks/IOMobileFramebuffer.framework/IOMobileFramebuffer", RTLD_NOW);
		if (!lib) { printf("metalscanout: %s\n", dlerror()); return 1; }
		fn_open op = (fn_open)dlsym(lib, "IOMobileFramebufferOpen");
		fn_begin begin = (fn_begin)dlsym(lib, "IOMobileFramebufferSwapBegin");
		fn_setlayer setl = (fn_setlayer)dlsym(lib, "IOMobileFramebufferSwapSetLayer");
		fn_end end = (fn_end)dlsym(lib, "IOMobileFramebufferSwapEnd");
		fn_size size = (fn_size)dlsym(lib, "IOMobileFramebufferGetDisplaySize");
		io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOMobileFramebuffer"));
		void *fb = NULL;
		int r = op(svc, mach_task_self(), 0, &fb);
		CGSize sz = {0, 0};
		if (!fb || size(fb, &sz)) { printf("metalscanout: no display (open %x)\n", r); return 1; }
		int W = (int)sz.width, H = (int)sz.height;
		printf("metalscanout: display %dx%d\n", W, H);

		double t0 = now_ms();
		id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
		if (!dev) { printf("metalscanout: no Metal device\n"); return 1; }
		id<MTLCommandQueue> q = [dev newCommandQueue];
		NSError *e = nil;
		id<MTLLibrary> ml = [dev newLibraryWithSource:kSrc options:nil error:&e];
		if (!ml) { printf("metalscanout: compile: %s\n", e.description.UTF8String); return 1; }
		MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
		pd.vertexFunction = [ml newFunctionWithName:@"vs"];
		pd.fragmentFunction = [ml newFunctionWithName:@"fs"];
		pd.colorAttachments[0].pixelFormat = format;
		id<MTLRenderPipelineState> ps = [dev newRenderPipelineStateWithDescriptor:pd error:&e];
		if (!ps) { printf("metalscanout: pipeline: %s\n", e.description.UTF8String); return 1; }
		printf("metalscanout: device %s, pipeline %.1f ms\n", dev.name.UTF8String, now_ms() - t0);
		printf("metalscanout: families Apple1 %d Apple4 %d Mac2 %d Common3 %d\n", [dev supportsFamily:MTLGPUFamilyApple1],
		    [dev supportsFamily:MTLGPUFamilyApple4], [dev supportsFamily:MTLGPUFamilyMac2], [dev supportsFamily:MTLGPUFamilyCommon3]);
		{   /* a Metal method the plugin lacks: a logged no-op (m2w_guest.c), not an exception */
			id<MTLCommandBuffer> cb0 = [q commandBuffer];
			id<MTLComputeCommandEncoder> ce = [cb0 computeCommandEncoder];
			[(id)ce performSelector:NSSelectorFromString(@"setImageblockWidth:height:") withObject:nil withObject:nil];
			[ce endEncoding];
			printf("metalscanout: unimplemented selector survived\n");
		}

		IOSurfaceRef surf[2];
		id<MTLTexture> tex[2];
		MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:W height:H mipmapped:NO];
		td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		td.storageMode = MTLStorageModeShared;
		for (int i = 0; i < 2; i++) {
			surf[i] = make_surface(W, H);
			tex[i] = surf[i] ? [dev newTextureWithDescriptor:td iosurface:surf[i] plane:0] : nil;
			if (!tex[i]) { printf("metalscanout: surface/texture %d failed\n", i); return 1; }
		}
		printf("metalscanout: surfaces %u %u (%zu bytes per row)\n", IOSurfaceGetID(surf[0]), IOSurfaceGetID(surf[1]), IOSurfaceGetBytesPerRow(surf[0]));

		float clear[4] = { 0x20 / 255.0f, 0x40 / 255.0f, 0x80 / 255.0f, 1 }, color[4] = { 1, 0x80 / 255.0f, 0, 1 };
		double sumR = 0, sumS = 0, first = 0;
		for (int f = 0; f < frames; f++) {
			int i = f & 1;
			double ta = now_ms();
			id<MTLCommandBuffer> cb = [q commandBuffer];
			MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
			rp.colorAttachments[0].texture = tex[i];
			rp.colorAttachments[0].loadAction = MTLLoadActionClear;
			rp.colorAttachments[0].storeAction = MTLStoreActionStore;
			rp.colorAttachments[0].clearColor = MTLClearColorMake(clear[0], clear[1], clear[2], 1);
			id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
			float x0 = -0.5f + 0.01f * f, rect[4] = { x0, -0.5f, x0 + 0.5f, 0.5f };
			[re setRenderPipelineState:ps];
			[re setVertexBytes:rect length:sizeof rect atIndex:0];
			[re setFragmentBytes:color length:sizeof color atIndex:0];
			[re drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
			[re endEncoding];
			[cb commit];
			[cb waitUntilCompleted];
			if (cb.status != MTLCommandBufferStatusCompleted) { printf("metalscanout: frame %d: status %ld\n", f, (long)cb.status); return 1; }
			if (f == 0) {   /* the first frame is also in the surface's memory (later ones stay on the host GPU) */
				IOSurfaceLock(surf[0], kIOSurfaceLockReadOnly, NULL);
				printf("metalscanout: frame 0 in memory: %08x %08x (want ff204080 ffff8000)\n", px_get(surf[0], 10, 10), px_get(surf[0], W / 2 - W / 8, H / 2));
				IOSurfaceUnlock(surf[0], kIOSurfaceLockReadOnly, NULL);
			}
			double tb = now_ms();
			int token = 0;
			CGRect all = {{0, 0}, {W, H}};
			int rb = begin(fb, &token), rl = setl(fb, 0, surf[i], all, all, 0), rs = end(fb);
			if (rb || rl || rs) { printf("metalscanout: swap %d: begin %x layer %x end %x\n", f, rb, rl, rs); return 1; }
			double tc = now_ms();
			if (f == 0) first = tc - ta; else { sumR += tb - ta; sumS += tc - tb; }
		}
		printf("metalscanout: %d frames %dx%d: first %.1f ms, then render %.2f ms + swap %.2f ms per frame\n", frames, W, H, first,
		    frames > 1 ? sumR / (frames - 1) : 0, frames > 1 ? sumS / (frames - 1) : 0);
		/* the last frame's rectangle: NDC x0 = -0.5 + 0.01 (frames - 1) .. x0 + 0.5, y -0.5 .. 0.5 */
		float x0 = -0.5f + 0.01f * (frames - 1);
		int px0 = (int)((x0 + 1) / 2 * W), px1 = (int)((x0 + 1.5f) / 2 * W);
		/* the CPU after the GPU (as a CA software layer or a screenshot would): a read lock sees the last GPU
		 * frame, a white square written under a write lock reaches the display at the next swap */
		IOSurfaceRef last = surf[(frames - 1) & 1];
		IOSurfaceLock(last, kIOSurfaceLockReadOnly, NULL);
		printf("metalscanout: cpu read after the GPU: %08x (want ffff8000)\n", px_get(last, (px0 + px1) / 2, H / 2));
		IOSurfaceUnlock(last, kIOSurfaceLockReadOnly, NULL);
		IOSurfaceLock(last, 0, NULL);
		for (int y = 64; y < 128; y++) for (int x = 64; x < 128; x++) px_put(last, x, y, 0xffffffff);
		IOSurfaceUnlock(last, 0, NULL);
		int token = 0;
		CGRect all = {{0, 0}, {W, H}};
		begin(fb, &token); setl(fb, 0, last, all, all, 0); end(fb);
		printf("metalscanout: expect 96 96 ffffff\n");
		/* one more GPU frame over it (load, not clear: the white square must have reached the GPU), then a CPU
		 * write without a read lock first (the host merges the changed texels over the GPU's newer pixels) */
		{
			id<MTLCommandBuffer> cb = [q commandBuffer];
			MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
			rp.colorAttachments[0].texture = tex[(frames - 1) & 1];
			rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
			rp.colorAttachments[0].storeAction = MTLStoreActionStore;
			id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
			float rect[4] = { x0, -0.5f, x0 + 0.5f, 0.5f };
			[re setRenderPipelineState:ps];
			[re setVertexBytes:rect length:sizeof rect atIndex:0];
			[re setFragmentBytes:color length:sizeof color atIndex:0];
			[re drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
			[re endEncoding];
			[cb commit];
			[cb waitUntilCompleted];
		}
		IOSurfaceLock(last, 0, NULL);
		for (int y = 576; y < 640 && y < H; y++) for (int x = 896; x < 960 && x < W; x++) px_put(last, x, y, 0xff00ff00);
		IOSurfaceUnlock(last, 0, NULL);
		begin(fb, &token); setl(fb, 0, last, all, all, 0); end(fb);
		printf("metalscanout: expect 928 608 00ff00\n");
		/* fences as WindowServer uses them (CompositorMetal::SubmitSharedEvent, IOMFB swap events): an IOSurface
		 * shared event signaled by a command buffer through newSharedEventWithMachPort:, waited on by a swap,
		 * which signals a second one when the frame is shown */
		{
			Class K = NSClassFromString(@"IOSurfaceSharedEvent");
			id gpuDone = [[K alloc] initWithOptions:0], shown = [[K alloc] initWithOptions:0];
			uint32_t port = (uint32_t)[[gpuDone valueForKey:@"eventPort"] unsignedIntValue];
			id<MTLSharedEvent> me = [dev respondsToSelector:@selector(newSharedEventWithMachPort:)]
			    ? [(id)dev newSharedEventWithMachPort:port] : nil;
			id<MTLCommandBuffer> cb = [q commandBuffer];
			if (me) [cb encodeSignalEvent:me value:5];
			[cb commit];
			BOOL sig = [gpuDone waitUntilSignaledValue:5 timeoutMS:2000];
			typedef int (*fn_ev)(void *, int, id, uint64_t);
			fn_ev setWait = (fn_ev)dlsym(lib, "IOMobileFramebufferSwapSetEventWait"), setSignal = (fn_ev)dlsym(lib, "IOMobileFramebufferSwapSetEventSignal");
			/* a listener on the shown event (CA's way of waiting for a swap) */
			id lis = [[NSClassFromString(@"IOSurfaceSharedEventListener") alloc] initWithDispatchQueue:dispatch_get_global_queue(0, 0)];
			dispatch_semaphore_t heard = dispatch_semaphore_create(0);
			__block uint64_t heardValue = 0;
			[shown notifyListener:lis atValue:7 block:^(id ev, uint64_t v) { (void)ev; heardValue = v; dispatch_semaphore_signal(heard); }];
			int tok = 0;
			begin(fb, &tok); setl(fb, 0, last, all, all, 0);
			int rw = setWait(fb, 0, gpuDone, 5), rs2 = setSignal(fb, 0, shown, 7);
			end(fb);
			BOOL shownSig = [shown waitUntilSignaledValue:7 timeoutMS:2000];
			long lr = dispatch_semaphore_wait(heard, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
			printf("metalscanout: listener: %s (value %llu)\n", lr ? "timeout" : "called", (unsigned long long)heardValue);
			printf("metalscanout: fences: port 0x%x, Metal event %s, gpu signal %s (value %llu), swap set %x %x, shown %s (value %llu)\n",
			    port, me ? "yes" : "no", sig ? "ok" : "timeout", (unsigned long long)[gpuDone signaledValue], rw, rs2,
			    shownSig ? "ok" : "timeout", (unsigned long long)[shown signaledValue]);
		}
		printf("metalscanout: expect 40 40 204080\n");
		printf("metalscanout: expect %d %d ff8000\n", (px0 + px1) / 2, H / 2);
		printf("metalscanout: expect %d %d 204080\n", px1 + 20 < W ? px1 + 20 : W - 1, H / 2);
		printf("metalscanout: expect %d %d 204080\n", (px0 + px1) / 2, H / 8);
		printf("metalscanout: done\n");
	}
	return 0;
}
