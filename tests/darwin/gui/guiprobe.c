// guiprobe: checks the GUI kernel services from user space (port/iokit-wasm
// XNUWasmIOSurface.cpp, XNUWasmDisplay.cpp), built on the Mac:
//   clang -arch arm64e -O1 -o guiprobe guiprobe.c -framework IOKit -framework IOSurface -framework CoreFoundation
//   guiprobe            surfaces, then a swap of a test picture to the display
//   guiprobe child ID   (run by the first) reads surface ID by its id
//   guiprobe fw         the same swap through IOMobileFramebuffer.framework
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOSurface/IOSurface.h>
#include <dlfcn.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static IOSurfaceRef make_surface(int w, int h) {
  int bpe = 4;
  CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  uint32_t fmt = 'BGRA';
  CFNumberRef nw = CFNumberCreate(NULL, kCFNumberIntType, &w), nh = CFNumberCreate(NULL, kCFNumberIntType, &h);
  CFNumberRef nb = CFNumberCreate(NULL, kCFNumberIntType, &bpe), nf = CFNumberCreate(NULL, kCFNumberSInt32Type, &fmt);
  CFDictionarySetValue(d, kIOSurfaceWidth, nw);
  CFDictionarySetValue(d, kIOSurfaceHeight, nh);
  CFDictionarySetValue(d, kIOSurfaceBytesPerElement, nb);
  CFDictionarySetValue(d, kIOSurfacePixelFormat, nf);
  CFDictionarySetValue(d, kIOSurfaceIsGlobal, kCFBooleanTrue);
  IOSurfaceRef s = IOSurfaceCreate(d);
  CFRelease(d);
  return s;
}

static void draw(IOSurfaceRef s) {
  int w = (int)IOSurfaceGetWidth(s), h = (int)IOSurfaceGetHeight(s);
  size_t bpr = IOSurfaceGetBytesPerRow(s);
  uint8_t *p = IOSurfaceGetBaseAddress(s);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint8_t *q = p + y * bpr + x * 4;
      int cx = x - w / 2, cy = y - h / 2;
      int in = cx * cx + cy * cy < (h / 3) * (h / 3);
      q[0] = in ? 0x30 : (uint8_t)(x * 255 / w);     // B
      q[1] = in ? 0xa0 : (uint8_t)(y * 255 / h);     // G
      q[2] = in ? 0xff : 0x40;                       // R
      q[3] = 0xff;
    }
}

static int child(uint32_t id) {
  IOSurfaceRef s = IOSurfaceLookup(id);
  if (!s) { printf("guiprobe child: IOSurfaceLookup(%u) failed\n", id); return 1; }
  IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
  uint8_t *p = IOSurfaceGetBaseAddress(s);
  printf("guiprobe child: surface %u %zux%zu, first pixel %02x%02x%02x%02x, seed %u\n", id, IOSurfaceGetWidth(s),
         IOSurfaceGetHeight(s), p[0], p[1], p[2], p[3], IOSurfaceGetSeed(s));
  IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
  return 0;
}

// the display through its user client, as the framework calls it (docs/gui-plan.md section 3)
static int raw_swap(IOSurfaceRef s) {
  io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOMobileFramebuffer"));
  if (!svc) { printf("guiprobe: no IOMobileFramebuffer service\n"); return 1; }
  CFTypeRef ws = IORegistryEntryCreateCFProperty(svc, CFSTR("DisplayWidth"), NULL, 0);
  int dw = 0;
  if (ws) CFNumberGetValue(ws, kCFNumberIntType, &dw);
  io_connect_t c;
  kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &c);
  if (kr) { printf("guiprobe: IOServiceOpen(IOMobileFramebuffer) = %x\n", kr); return 1; }
  uint64_t out[2] = {0};
  uint32_t n = 2;
  kr = IOConnectCallScalarMethod(c, 0x08, NULL, 0, out, &n);
  printf("guiprobe: IOMobileFramebuffer opened, DisplayWidth %d, GetDisplaySize %x: %llux%llu\n", dw, kr, out[0], out[1]);
  n = 1;
  IOConnectCallScalarMethod(c, 0x19, NULL, 0, out, &n);
  printf("guiprobe: digital out state %llu\n", out[0]);
  n = 1;
  kr = IOConnectCallScalarMethod(c, 0x04, NULL, 0, out, &n);
  uint32_t swap = (uint32_t)out[0];
  static uint8_t rec[0x588];
  memset(rec, 0, sizeof(rec));
  *(uint32_t *)(rec + 0x98) = swap;
  *(uint32_t *)(rec + 0x9c) = IOSurfaceGetID(s);
  kern_return_t kr2 = IOConnectCallStructMethod(c, 0x05, rec, sizeof(rec), NULL, NULL);
  uint64_t wait[3] = {swap, 0, 0};
  kern_return_t kr3 = IOConnectCallScalarMethod(c, 0x06, wait, 3, NULL, NULL);
  printf("guiprobe: swap %u of surface %u: begin %x end %x wait %x\n", swap, IOSurfaceGetID(s), kr, kr2, kr3);
  IOServiceClose(c);
  return kr || kr2 || kr3;
}

// the same through IOMobileFramebuffer.framework (private: dlsym)
typedef int (*fn_open)(io_service_t, task_port_t, uint32_t, void **);
typedef int (*fn_begin)(void *, int *);
typedef int (*fn_setlayer)(void *, int, IOSurfaceRef, CGRect, CGRect, int);
typedef int (*fn_end)(void *);
typedef int (*fn_size)(void *, CGSize *);
static int fw_swap(IOSurfaceRef s) {
  void *h = dlopen("/System/Library/PrivateFrameworks/IOMobileFramebuffer.framework/IOMobileFramebuffer", RTLD_NOW);
  if (!h) { printf("guiprobe fw: %s\n", dlerror()); return 1; }
  fn_open op = (fn_open)dlsym(h, "IOMobileFramebufferOpen");
  fn_begin begin = (fn_begin)dlsym(h, "IOMobileFramebufferSwapBegin");
  fn_setlayer setl = (fn_setlayer)dlsym(h, "IOMobileFramebufferSwapSetLayer");
  fn_end end = (fn_end)dlsym(h, "IOMobileFramebufferSwapEnd");
  fn_size size = (fn_size)dlsym(h, "IOMobileFramebufferGetDisplaySize");
  io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOMobileFramebuffer"));
  void *fb = NULL;
  int r = op(svc, mach_task_self(), 0, &fb);
  CGSize sz = {0, 0};
  int rs = fb ? size(fb, &sz) : -1;
  printf("guiprobe fw: open %x, display size %x: %.0fx%.0f\n", r, rs, sz.width, sz.height);
  if (!fb) return 1;
  int token = 0;
  int rb = begin(fb, &token);
  CGRect rect = {{0, 0}, {IOSurfaceGetWidth(s), IOSurfaceGetHeight(s)}};
  int rl = setl(fb, 0, s, rect, rect, 0);
  int re = end(fb);
  printf("guiprobe fw: swap %d: begin %x layer %x end %x\n", token, rb, rl, re);
  return rb || rl || re;
}

int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IONBF, 0);
  if (argc > 2 && !strcmp(argv[1], "child")) return child((uint32_t)strtoul(argv[2], NULL, 0));
  int w = 1024, h = 768;
  IOSurfaceRef s = make_surface(w, h);
  if (!s) { printf("guiprobe: IOSurfaceCreate failed\n"); return 1; }
  printf("guiprobe: surface %u: %zux%zu bpr %zu alloc %zu base %p\n", IOSurfaceGetID(s), IOSurfaceGetWidth(s),
         IOSurfaceGetHeight(s), IOSurfaceGetBytesPerRow(s), IOSurfaceGetAllocSize(s), IOSurfaceGetBaseAddress(s));
  uint32_t seed0 = IOSurfaceGetSeed(s);
  IOSurfaceLock(s, 0, NULL);
  draw(s);
  IOSurfaceUnlock(s, 0, NULL);
  uint32_t seed1 = IOSurfaceGetSeed(s);
  printf("guiprobe: seed %u -> %u after a write lock\n", seed0, seed1);
  if (argc > 1 && !strcmp(argv[1], "fw")) return fw_swap(s);
  char ids[16];
  snprintf(ids, sizeof(ids), "%u", IOSurfaceGetID(s));
  char *cargv[] = {argv[0], "child", ids, NULL};
  pid_t pid;
  if (posix_spawn(&pid, argv[0], NULL, NULL, cargv, environ) == 0) {
    int st;
    waitpid(pid, &st, 0);
  }
  mach_port_t port = IOSurfaceCreateMachPort(s);
  IOSurfaceRef s2 = IOSurfaceLookupFromMachPort(port);
  printf("guiprobe: mach port 0x%x -> surface %u\n", port, s2 ? IOSurfaceGetID(s2) : 0);
  return raw_swap(s);
}
