// planeprobe: the display's cursor plane from user space, without WindowServer (GUEST ONLY: it swaps the display):
//   clang -arch arm64e -O1 -Wall -o planeprobe planeprobe.c -framework IOKit -framework IOSurface -framework CoreFoundation
//   planeprobe        what decides (IsVirtualDevice, CursorPlane, IOMFBNumLayers), then: a grey scanout, a 128x128 cursor
//                     surface with a hot spot in layer 1 from a second client (as CoreAnimation's cursor thread), 200 moves,
//                     60 pictures, VSyncs to both clients, off. With XNU_FB=x.png the last frame has the plane at 300,200 (it
//                     is put there again before the exit; the close then takes it off: "planes" in run.mjs's last line).
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOSurface/IOSurface.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static IOSurfaceRef make(int w, int h) {
  int four = 4;
  uint32_t fmt = 'BGRA';
  CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFDictionarySetValue(d, kIOSurfaceWidth, CFNumberCreate(NULL, kCFNumberIntType, &w));
  CFDictionarySetValue(d, kIOSurfaceHeight, CFNumberCreate(NULL, kCFNumberIntType, &h));
  CFDictionarySetValue(d, kIOSurfaceBytesPerElement, CFNumberCreate(NULL, kCFNumberIntType, &four));
  CFDictionarySetValue(d, kIOSurfacePixelFormat, CFNumberCreate(NULL, kCFNumberSInt32Type, &fmt));
  return IOSurfaceCreate(d);
}
static void paint(IOSurfaceRef s, int kind) {   // 0 grey; else a disc whose colour turns with kind, half transparent
  IOSurfaceLock(s, 0, NULL);
  int w = (int)IOSurfaceGetWidth(s), h = (int)IOSurfaceGetHeight(s);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint8_t *q = (uint8_t *)IOSurfaceGetBaseAddress(s) + y * IOSurfaceGetBytesPerRow(s) + x * 4;
      int dx = x - 16, dy = y - 16, in = kind && dx * dx + dy * dy < 256;
      uint8_t a = kind ? (in ? 128 : 0) : 255;
      q[0] = kind ? (in ? (kind * 8) & 127 : 0) : 0x60; q[1] = kind ? (in ? 127 - ((kind * 8) & 127) : 0) : 0x60; q[2] = kind ? (in ? 64 : 0) : 0x60; q[3] = a;
    }
  IOSurfaceUnlock(s, 0, NULL);
}
static kern_return_t swap(io_connect_t c, int layer, IOSurfaceRef s, int x, int y) {
  static uint8_t rec[0x588];
  uint64_t id = 0;
  uint32_t n = 1;
  kern_return_t kr = IOConnectCallScalarMethod(c, 0x04, NULL, 0, &id, &n);
  if (kr) return kr;
  memset(rec, 0, sizeof(rec));
  *(uint32_t *)(rec + 0x98) = (uint32_t)id;
  *(uint32_t *)(rec + 0x14c) = 1u << layer;
  if (!s) *(uint32_t *)(rec + 0x150) = 1u << layer;
  else {
    int32_t w = (int32_t)IOSurfaceGetWidth(s), h = (int32_t)IOSurfaceGetHeight(s), src[4] = {0, 0, w, h}, dst[4] = {x, y, w, h};
    *(uint32_t *)(rec + 0x9c + 4 * layer) = IOSurfaceGetID(s);
    memcpy(rec + 0xac + 16 * layer, src, 16);
    memcpy(rec + 0x10c + 16 * layer, dst, 16);
  }
  return IOConnectCallStructMethod(c, 0x05, rec, sizeof(rec), NULL, NULL);
}
static int vsyncs[2];
static void vsync(void *ref, IOReturn r, void **args, uint32_t n) { (*(int *)ref)++; }
static double ms(uint64_t t) { mach_timebase_info_data_t tb; mach_timebase_info(&tb); return t * (double)tb.numer / tb.denom / 1e6; }

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  void *mg = dlopen("/usr/lib/libMobileGestalt.dylib", RTLD_NOW);
  bool (*answer)(CFStringRef) = mg ? (bool (*)(CFStringRef))dlsym(mg, "MGGetBoolAnswer") : NULL;
  printf("planeprobe: IsVirtualDevice %d\n", answer ? answer(CFSTR("IsVirtualDevice")) : -1);
  io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleParavirtDisplay"));
  if (!svc) { printf("planeprobe: no AppleParavirtDisplay\n"); return 1; }
  CFTypeRef plane = IORegistryEntryCreateCFProperty(svc, CFSTR("CursorPlane"), NULL, 0), layers = IORegistryEntryCreateCFProperty(svc, CFSTR("IOMFBNumLayers"), NULL, 0);
  int8_t pl = -1;
  int max = -1;
  if (plane) CFNumberGetValue(plane, kCFNumberSInt8Type, &pl);
  if (layers) CFNumberGetValue(CFDictionaryGetValue(layers, CFSTR("MaxNumLayers")), kCFNumberIntType, &max);
  printf("planeprobe: CursorPlane %d MaxNumLayers %d\n", pl, max);
  io_connect_t c[2];
  IONotificationPortRef port = IONotificationPortCreate(kIOMainPortDefault);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), IONotificationPortGetRunLoopSource(port), kCFRunLoopDefaultMode);
  for (int i = 0; i < 2; i++) {
    if (IOServiceOpen(svc, mach_task_self(), 0, &c[i])) { printf("planeprobe: open failed\n"); return 1; }
    IOConnectSetNotificationPort(c[i], 5, IONotificationPortGetMachPort(port), 0);
    uint64_t in[4] = {(uint64_t)vsync, (uint64_t)&vsyncs[i], 5, 0};
    IOConnectCallScalarMethod(c[i], 0x48, in, 4, NULL, NULL);
  }
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, false);
  printf("planeprobe: VSyncs in 1 s: %d and %d\n", vsyncs[0], vsyncs[1]);
  IOSurfaceRef back = make(1024, 768), cur = make(128, 128);
  paint(back, 0);
  paint(cur, 1);
  void (*origin)(IOSurfaceRef, int, int, int, int, int, int) = (void (*)(IOSurfaceRef, int, int, int, int, int, int))dlsym(RTLD_DEFAULT, "IOSurfaceSetImageOriginAndExtents");
  if (origin) origin(cur, 0, 0, 32, 32, 16, 16);
  printf("planeprobe: scanout %x, plane %x\n", swap(c[0], 0, back, 0, 0), swap(c[1], 1, cur, 100, 100));
  uint64_t t = mach_absolute_time();
  for (int i = 0; i < 200; i++) swap(c[1], 1, cur, 100 + i, 100 + i / 2);
  printf("planeprobe: 200 moves %.2f ms\n", ms(mach_absolute_time() - t));
  t = mach_absolute_time();
  for (int i = 2; i < 62; i++) { paint(cur, i); swap(c[1], 1, cur, 300, 200); }
  printf("planeprobe: 60 pictures %.2f ms (with painting them)\n", ms(mach_absolute_time() - t));
  printf("planeprobe: off %x on %x\n", swap(c[1], 1, NULL, 0, 0), swap(c[1], 1, cur, 300, 200));
  sleep(2);
  return 0;
}
