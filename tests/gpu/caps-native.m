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
@interface NSObject (Accelerator)
- (instancetype)initWithAcceleratorPort:(unsigned)port;
@end
int main(int argc, char **argv) { @autoreleasepool {
	NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil; if (![b loadAndReturnError:&e]) { printf("%s\n", e.description.UTF8String); return 1; }
	id d = [[b.principalClass alloc] initWithAcceleratorPort:0]; if (!d) { puts("no device"); return 1; }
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
	for (int c = 1; c < 9; c++) if ([d supportsVertexAmplificationCount:c]) printf("amplification %d\n", c);
} }
#endif
