/*
 * IOSurfaceRoot: shared pixel buffers between processes (WindowServer,
 * CoreAnimation, every app's backing stores) and the display. On a Mac it is
 * the closed IOSurface kext; this is a reimplementation of the user-client
 * surface IOSurface.framework (macOS 26.6) talks to, from its own code
 * (docs/gui-plan.md section 4):
 *
 *   IOServiceNameMatching("IOSurfaceRoot"), IOServiceOpen(type 0), then
 *   IOConnectCallMethod / IOConnectTrapN on the IOSurfaceRootUserClient.
 *
 * A surface is wired kernel memory (an IOBufferMemoryDescriptor) mapped into
 * every task that creates or looks it up, plus one page of shared state
 * (the seed at +0xc that IOSurfaceGetSeed reads, the "allows pixel size
 * casting" byte at +0x2c). Create and lookup answer with the framework's
 * 0xc68-byte "lock result", which it copies to its client object at +0x70;
 * the offsets below are those of the IOSurfaceClientGet* accessors.
 *
 * Shared events (Metal/IOMFB fences, listeners) below.
 * Not here yet: purgeability, tiling/compression, surface notifications, memory pools.
 *
 * The display (XNUWasmDisplay.cpp) finds a swap's pixels with
 * xnu_wasm_surface_pixels().
 */
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOKitKeys.h>
#include <libkern/c++/OSUnserialize.h>
#include <libkern/c++/OSSerialize.h>
#include <libkern/c++/OSSharedPtr.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);

/*
 * CPU access to a surface the host GPU may hold newer (host/gpu.mjs: a texture
 * the display shows from the GPU is not copied back after each draw). At a
 * lock, op 0 (read-only) or 3 (read-write): 1 while the host makes the memory
 * current (a read-back), op 2 asks whether it still is; op 1 at a write unlock:
 * the CPU may have written (the host merges what changed into the GPU's copy).
 * 0 without a host GPU.
 */
__attribute__((import_module("xnu_host"), import_name("surface_cpu")))
extern "C" uint32_t xnu_host_surface_cpu(const void *base, uint64_t len, uint32_t op);

static int gSurfaceTrace;   /* boot-arg wasm_iosurface_trace=1: log every call */
#define STRACE(...) do { if (gSurfaceTrace) xnu_wasm_log(__VA_ARGS__); } while (0)

/* ---- the lock result (IOSurface.framework _ioSurfaceClientCreateWithLockResult) ---- */
static constexpr size_t kLockResultSize = 0xc68;
static constexpr size_t kMaxPlanes = 20;
struct LockResultPlane {         /* 0x98 bytes, at +0x88 + 0x98 * i */
	uint64_t width;              /* +0x00 */
	uint64_t height;             /* +0x08 */
	uint64_t _r10;
	uint64_t offset;             /* +0x18 */
	uint64_t bytesPerRow;        /* +0x20 */
	uint64_t size;               /* +0x28 [?] */
	uint16_t bytesPerElement;    /* +0x30 */
	uint8_t elementWidth;        /* +0x32 */
	uint8_t elementHeight;       /* +0x33 */
	uint8_t _r34[0x6c - 0x34];
	uint8_t compressed;          /* +0x6c: 1 = no linear base address (must be 0) */
	uint8_t _r6d[0x98 - 0x6d];
};
static_assert(sizeof(LockResultPlane) == 0x98, "plane");
struct LockResult {
	uint64_t address;            /* +0x00 user address of the mapping */
	uint64_t shared;             /* +0x08 user address of the shared-state page */
	uint64_t timestamps;         /* +0x10 user address of 5 timestamps and the detach mode code (client +0x80) */
	uint32_t id;                 /* +0x18 */
	uint32_t _r1c;
	uint64_t allocSize;          /* +0x20 */
	uint64_t width;              /* +0x28 */
	uint64_t height;             /* +0x30 */
	uint64_t bytesPerRow;        /* +0x38 */
	uint64_t baseOffset;         /* +0x40 */
	uint32_t pixelFormat;        /* +0x48 */
	uint32_t _r4c;
	uint64_t _r50;
	uint32_t planeCount;         /* +0x58 */
	uint32_t _r5c;
	uint16_t bytesPerElement;    /* +0x60 */
	uint8_t elementWidth;        /* +0x62 */
	uint8_t elementHeight;       /* +0x63 */
	uint32_t _r64;
	uint32_t seed;               /* +0x68 (client +0xd8: lock/unlock store the seed there) */
	uint8_t _r6c[0x88 - 0x6c];
	LockResultPlane planes[kMaxPlanes];
};
static_assert(sizeof(LockResult) == kLockResultSize, "lock result");

/* kern.wasm_wired: surfaces' memory is wired for their life */
static SInt32 gLiveSurfaces;
static SInt64 gSurfaceBytes, gSurfacePeak;

/* ---- a surface ---- */
class XNUWasmSurface : public OSObject
{
	OSDeclareDefaultStructors(XNUWasmSurface);
public:
	uint32_t id;
	IOBufferMemoryDescriptor *buffer;
	IOBufferMemoryDescriptor *sharedPage;
	OSDictionary *values;
	bool counted;
	bool hasOrigin;              /* selector 0x2e came: */
	int32_t imageExtents[4], imageOrigin[2];   /* the image's x, y, width, height in the surface; a cursor's hot spot */
	LockResult info;             /* address/shared left 0: per task */
	bool init() APPLE_KEXT_OVERRIDE { return OSObject::init(); }
	/*
	 * The page every client maps read-only (macOS 26.6, measured: tests/darwin/probes/surfref.c):
	 * +0x0c the seed: 0, one more at each lock for writing; +0x10 the same at the unlocks;
	 * +0x18, +0x1c how many clients use the surface, by category (IOSurfaceIsInUse reads both as one
	 * word, and CVPixelBufferPool gives a buffer out again when it is 0); +0x20 the generation of the
	 * values (1, then 2 more at each change: a client whose copy has another asks again, selector 0xa);
	 * +0x28 the size it asks with first; +0x2c 1; +0x34 (0x84 bytes) the bulk attachments: colour
	 * primaries, transfer function, matrix (+0x6e) and others, by field (kBulkFields). Beyond: not known, 0.
	 */
	volatile uint32_t *shared() { return (volatile uint32_t *)sharedPage->getBytesNoCopy(); }
	enum { kSeed = 3, kUnlocks = 4, kUses = 6, kGeneration = 8, kValuesSize = 10, kValuesShared = 11, kBulk = 0x34, kMatrix = 0x6e,
		kTimestamps = 0x800 };   /* ours, in the same page: u64 [5] (IOSurfaceClientGetIndexedTimestamp), +0x28 the detach mode code */
	volatile uint64_t *timestamps() { return (volatile uint64_t *)((uint8_t *)sharedPage->getBytesNoCopy() + kTimestamps); }
	uint64_t cpuLen() { return info.allocSize > info.baseOffset ? info.allocSize - info.baseOffset : 0; }   /* from baseOffset to the end */
	void free() APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(XNUWasmSurface, OSObject);

/*
 * IOSurfaceSharedEvent (IOSurface.framework, macOS 26.6): a u64 value in a
 * page every task that has the event maps read-only (-signaledValue reads it
 * directly), named by a Mach port. Selector 0x24 creates one (options ->
 * port name, value address), 0x26 looks one up by port (-> port, value
 * address, trace id, options); trap 6 waits (port, value, timeout ms; 0 =
 * signaled), trap 7 signals (port, value). Metal command buffers signal them
 * (encodeSignalEvent: on a device's newSharedEventWithMachPort:), the display
 * waits on and signals them in swaps (IOMFB swap fences, XNUWasmDisplay.cpp).
 */
class XNUWasmSharedEvent : public OSObject
{
	OSDeclareDefaultStructors(XNUWasmSharedEvent);
public:
	IOBufferMemoryDescriptor *page;
	uint64_t options, traceID;
	struct Notify *notifies;     /* listeners waiting for a value (0x27), under gEventLock */
	volatile uint64_t *valuep() { return (volatile uint64_t *)page->getBytesNoCopy(); }
	bool init() APPLE_KEXT_OVERRIDE { return OSObject::init(); }
	void free() APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(XNUWasmSharedEvent, OSObject);
/* a listener's request (IOSurfaceSharedEventNotifyEventListener): at `value`, an async result {block, event, value}
 * to the listener's notification port (registered with 0x28) */
struct Notify {
	struct Notify *next;
	uint64_t value;
	OSAsyncReference64 ref;
	uint32_t refCount;
	io_user_reference_t args[3];
};
void
XNUWasmSharedEvent::free()
{
	while (notifies) {
		Notify *n = notifies;
		notifies = n->next;
		IODelete(n, Notify, 1);
	}
	OSSafeReleaseNULL(page);
	OSObject::free();
}
static uint64_t gEventTraceIDs;

static XNUWasmSharedEvent *
shared_event_from_port(task_t task, mach_port_name_t name)
{
	OSObject *o = NULL;
	if (!name || IOUserClient::copyObjectForPortNameInTask(task, name, &o) != kIOReturnSuccess) {
		return NULL;
	}
	XNUWasmSharedEvent *e = OSDynamicCast(XNUWasmSharedEvent, o);
	if (e == NULL) {
		OSSafeReleaseNULL(o);
	}
	return e;
}

static IOLock *gEventLock;      /* waiters sleep on their event under it */
/* IOUserClient::sendAsyncResult64 is protected: reached through a subclass that is never instantiated */
struct AsyncSender : public IOUserClient {
	static IOReturn send(OSAsyncReference64 ref, io_user_reference_t *args, uint32_t n)
	{
		return sendAsyncResult64(ref, kIOReturnSuccess, args, n);
	}
};
static void
notify_send(Notify *n, uint64_t value)
{
	n->args[2] = value;
	AsyncSender::send(n->ref, n->args, 3);
	IODelete(n, Notify, 1);
}
static void
shared_event_signal(XNUWasmSharedEvent *e, uint64_t value)
{
	Notify *due = NULL;
	IOLockLock(gEventLock);
	*e->valuep() = value;
	for (Notify **pp = &e->notifies; *pp;) {
		Notify *n = *pp;
		if (n->value <= value) {
			*pp = n->next;
			n->next = due;
			due = n;
		} else {
			pp = &n->next;
		}
	}
	IOLockWakeup(gEventLock, (event_t)e, false);
	IOLockUnlock(gEventLock);
	while (due) {
		Notify *n = due;
		due = n->next;
		notify_send(n, value);
	}
}

/* wait until the event's value is at least `value`: 0, or kIOReturnTimeout after timeoutMS (0: no limit) */
static IOReturn
shared_event_wait(XNUWasmSharedEvent *e, uint64_t value, uint64_t timeoutMS)
{
	uint64_t deadline = 0;
	if (timeoutMS) {
		clock_interval_to_deadline((uint32_t)(timeoutMS > 0xffffffffull ? 0xffffffffu : timeoutMS), kMillisecondScale, &deadline);
	}
	IOReturn r = kIOReturnSuccess;
	IOLockLock(gEventLock);
	while (*e->valuep() < value) {
		int w = deadline ? IOLockSleepDeadline(gEventLock, (event_t)e, deadline, THREAD_ABORTSAFE)
		    : IOLockSleep(gEventLock, (event_t)e, THREAD_ABORTSAFE);
		if (w == THREAD_TIMED_OUT) {
			r = *e->valuep() >= value ? kIOReturnSuccess : kIOReturnTimeout;
			break;
		}
		if (w == THREAD_INTERRUPTED) {
			r = kIOReturnAborted;
			break;
		}
	}
	IOLockUnlock(gEventLock);
	return r;
}

/* the display's swap fences (XNUWasmDisplay.cpp): port names in `task` */
extern "C" bool
xnu_wasm_shared_event_wait(task_t task, uint32_t port, uint64_t value, uint32_t timeoutMS)
{
	XNUWasmSharedEvent *e = shared_event_from_port(task, port);
	if (e == NULL) {
		return false;
	}
	IOReturn r = shared_event_wait(e, value, timeoutMS);
	e->release();
	return r == kIOReturnSuccess;
}
extern "C" bool
xnu_wasm_shared_event_signal(task_t task, uint32_t port, uint64_t value)
{
	XNUWasmSharedEvent *e = shared_event_from_port(task, port);
	if (e == NULL) {
		return false;
	}
	shared_event_signal(e, value);
	e->release();
	return true;
}

extern "C" void xnu_wasm_gpu_range(const void *base, uint64_t len, uint32_t kind);   /* XNUWasmGPU.cpp: what the host GPU may touch */

void
XNUWasmSurface::free()
{
	if (buffer && info.allocSize) {
		xnu_wasm_gpu_range(buffer->getBytesNoCopy(), info.allocSize, 0);
	}
	if (counted) {
		OSDecrementAtomic(&gLiveSurfaces);
		OSAddAtomic64(-(SInt64)info.allocSize, &gSurfaceBytes);
	}
	OSSafeReleaseNULL(buffer);
	OSSafeReleaseNULL(sharedPage);
	OSSafeReleaseNULL(values);
	OSObject::free();
}

/* the bulk attachments' fields: the bits of selector 0x1b's mask (offsets in the area) */
static const struct { uint8_t offset, size; } kBulkFields[] = {
	{ 0x00, 0x20 }, { 0x20, 0x10 }, { 0x30, 8 }, { 0x38, 1 }, { 0x39, 1 }, { 0x3a, 1 }, { 0x3b, 1 }, { 0x3c, 1 }, { 0x3d, 1 }, { 0x3e, 1 },
	{ 0x3f, 1 }, { 0x40, 0x18 }, { 0x58, 4 }, { 0x5c, 8 }, { 0x64, 1 }, { 0x68, 8 }, { 0x70, 4 }, { 0x65, 1 }, { 0x66, 1 }, { 0x74, 0xc },
	{ 0x80, 2 }, { 0x82, 2 },
};

static IOLock *gValuesLock;           /* the surfaces' values and their generations */
static IOLock *gSurfaceLock;
static XNUWasmSurface **gSurfaces;    /* by id; id 0 unused */
static uint32_t gSurfaceCap, gSurfaceNext = 1, gSurfaceCount;

static XNUWasmSurface *
surface_lookup(uint32_t id)            /* retained, or NULL */
{
	XNUWasmSurface *s = NULL;
	IOLockLock(gSurfaceLock);
	if (id < gSurfaceCap && gSurfaces[id]) {
		s = gSurfaces[id];
		s->retain();
	}
	IOLockUnlock(gSurfaceLock);
	return s;
}

static uint32_t
surface_insert(XNUWasmSurface *s)
{
	IOLockLock(gSurfaceLock);
	if (gSurfaceNext >= gSurfaceCap) {
		uint32_t ncap = gSurfaceCap ? gSurfaceCap * 2 : 1024;
		XNUWasmSurface **n = IONew(XNUWasmSurface *, ncap);
		bzero(n, sizeof(*n) * ncap);
		if (gSurfaces) {
			bcopy(gSurfaces, n, sizeof(*n) * gSurfaceCap);
			IODelete(gSurfaces, XNUWasmSurface *, gSurfaceCap);
		}
		gSurfaces = n;
		gSurfaceCap = ncap;
	}
	uint32_t id = gSurfaceNext++;
	gSurfaces[id] = s;           /* the table's reference */
	gSurfaceCount++;
	IOLockUnlock(gSurfaceLock);
	return id;
}

static void
surface_remove(XNUWasmSurface *s)
{
	IOLockLock(gSurfaceLock);
	if (s->id < gSurfaceCap && gSurfaces[s->id] == s) {
		gSurfaces[s->id] = NULL;
		gSurfaceCount--;
		IOLockUnlock(gSurfaceLock);
		s->release();
		return;
	}
	IOLockUnlock(gSurfaceLock);
}

/* whether the range lies in one live surface's memory (XNUWasmGPU.cpp) */
extern "C" bool
xnu_wasm_surface_contains(uint64_t h, uint64_t len)
{
	bool in = false;
	if (gSurfaceLock == NULL) {
		return false;
	}
	IOLockLock(gSurfaceLock);
	for (uint32_t i = 1; i < gSurfaceNext && i < gSurfaceCap && !in; i++) {
		if (gSurfaces[i] && gSurfaces[i]->buffer) {
			uint64_t base = (uint64_t)(uintptr_t)gSurfaces[i]->buffer->getBytesNoCopy();
			in = h >= base && len <= gSurfaces[i]->info.allocSize && h - base <= gSurfaces[i]->info.allocSize - len;
		}
	}
	IOLockUnlock(gSurfaceLock);
	return in;
}

/* the display's view of a surface (XNUWasmDisplay.cpp) */
extern "C" bool
xnu_wasm_surface_pixels(uint32_t id, const void **base, uint32_t *width, uint32_t *height,
    uint32_t *bytesPerRow, uint32_t *pixelFormat)
{
	XNUWasmSurface *s = surface_lookup(id);
	if (s == NULL) {
		return false;
	}
	*base = (const uint8_t *)s->buffer->getBytesNoCopy() + s->info.baseOffset;
	*width = (uint32_t)s->info.width;
	*height = (uint32_t)s->info.height;
	*bytesPerRow = (uint32_t)s->info.bytesPerRow;
	*pixelFormat = s->info.pixelFormat;
	s->release();                /* the table keeps it; the display copies at once */
	return true;
}

/*
 * What the display asks of a plane's surface besides its pixels: the seed (one more at each lock for writing), and
 * whether the client said where the image's origin is (a cursor's hot spot: QuartzCore IOMFBDisplay::set_cursor_surface
 * calls IOSurfaceSetImageOriginAndExtents on a virtual machine). A buffer used as a plane is read at once, so its use
 * count is not touched.
 */
extern "C" bool
xnu_wasm_surface_origin(uint32_t id, uint32_t *seed, int32_t origin[2])
{
	XNUWasmSurface *s = surface_lookup(id);
	if (s == NULL) {
		*seed = 0;
		return false;
	}
	*seed = s->shared()[XNUWasmSurface::kSeed];
	bool has = s->hasOrigin;
	origin[0] = s->imageOrigin[0];
	origin[1] = s->imageOrigin[1];
	s->release();
	return has;
}

static uint64_t
num(OSDictionary *d, const char *key, uint64_t dflt)
{
	OSNumber *n = d ? OSDynamicCast(OSNumber, d->getObject(key)) : NULL;
	return n ? n->unsigned64BitValue() : dflt;
}

static uint64_t
align_up(uint64_t v, uint64_t a)
{
	return (v + a - 1) & ~(a - 1);
}

extern "C" void
xnu_wasm_surface_counts(uint64_t out[3])
{
	out[0] = (uint64_t)gLiveSurfaces;
	out[1] = (uint64_t)gSurfaceBytes;
	out[2] = (uint64_t)gSurfacePeak;
}

static XNUWasmSurface *
surface_create(OSDictionary *props)
{
	XNUWasmSurface *s = OSTypeAlloc(XNUWasmSurface);
	if (s == NULL || !s->init()) {
		OSSafeReleaseNULL(s);
		return NULL;
	}
	LockResult *r = &s->info;
	bzero(r, sizeof(*r));
	r->width = num(props, "IOSurfaceWidth", 0);
	r->height = num(props, "IOSurfaceHeight", 0);
	r->bytesPerElement = (uint16_t)num(props, "IOSurfaceBytesPerElement", 1);
	r->elementWidth = (uint8_t)num(props, "IOSurfaceElementWidth", 1);
	r->elementHeight = (uint8_t)num(props, "IOSurfaceElementHeight", 1);
	r->pixelFormat = (uint32_t)num(props, "IOSurfacePixelFormat", 0);
	r->baseOffset = num(props, "IOSurfaceOffset", 0);
	if (!r->elementWidth) {
		r->elementWidth = 1;
	}
	if (!r->elementHeight) {
		r->elementHeight = 1;
	}
	uint64_t rowElems = (r->width + r->elementWidth - 1) / r->elementWidth;
	r->bytesPerRow = num(props, "IOSurfaceBytesPerRow", align_up(rowElems * r->bytesPerElement, 64));
	uint64_t rows = (r->height + r->elementHeight - 1) / r->elementHeight;
	uint64_t size = r->baseOffset + r->bytesPerRow * rows;

	OSArray *planes = props ? OSDynamicCast(OSArray, props->getObject("IOSurfacePlaneInfo")) : NULL;
	if (planes && planes->getCount()) {
		uint32_t n = planes->getCount() < kMaxPlanes ? planes->getCount() : (uint32_t)kMaxPlanes;
		uint64_t off = 0;
		for (uint32_t i = 0; i < n; i++) {
			OSDictionary *p = OSDynamicCast(OSDictionary, planes->getObject(i));
			LockResultPlane *lp = &r->planes[i];
			lp->width = num(p, "IOSurfacePlaneWidth", r->width);
			lp->height = num(p, "IOSurfacePlaneHeight", r->height);
			lp->bytesPerElement = (uint16_t)num(p, "IOSurfacePlaneBytesPerElement", 1);
			lp->elementWidth = (uint8_t)num(p, "IOSurfacePlaneElementWidth", 1);
			lp->elementHeight = (uint8_t)num(p, "IOSurfacePlaneElementHeight", 1);
			if (!lp->elementWidth) {
				lp->elementWidth = 1;
			}
			if (!lp->elementHeight) {
				lp->elementHeight = 1;
			}
			uint64_t pe = (lp->width + lp->elementWidth - 1) / lp->elementWidth;
			lp->bytesPerRow = num(p, "IOSurfacePlaneBytesPerRow", align_up(pe * lp->bytesPerElement, 64));
			uint64_t prow = (lp->height + lp->elementHeight - 1) / lp->elementHeight;
			lp->offset = num(p, "IOSurfacePlaneOffset", align_up(off, 64));
			lp->size = num(p, "IOSurfacePlaneSize", lp->bytesPerRow * prow);
			if (lp->offset + lp->size > off) {
				off = lp->offset + lp->size;
			}
		}
		r->planeCount = n;
		if (off > size) {
			size = off;
		}
	}
	size = num(props, "IOSurfaceAllocSize", size);
	if (size == 0) {
		size = 1;
	}
	r->allocSize = round_page(size);

	s->buffer = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
	    kIODirectionInOut | kIOMemoryKernelUserShared, r->allocSize, page_size);
	s->sharedPage = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
	    kIODirectionInOut | kIOMemoryKernelUserShared, page_size, page_size);
	if (s->buffer == NULL || s->sharedPage == NULL) {
		xnu_wasm_log("xnu-wasm: IOSurface: no memory for %llu bytes\n", r->allocSize);
		s->release();
		return NULL;
	}
	bzero(s->buffer->getBytesNoCopy(), r->allocSize);
	bzero(s->sharedPage->getBytesNoCopy(), page_size);
	xnu_wasm_gpu_range(s->buffer->getBytesNoCopy(), r->allocSize, 1);
	OSIncrementAtomic(&gLiveSurfaces);
	SInt64 total = OSAddAtomic64((SInt64)r->allocSize, &gSurfaceBytes) + (SInt64)r->allocSize;
	if (total > gSurfacePeak) {
		gSurfacePeak = total;
	}
	s->counted = true;
	s->shared()[XNUWasmSurface::kGeneration] = 1;
	s->shared()[XNUWasmSurface::kValuesSize] = 0x1000;
	s->shared()[XNUWasmSurface::kValuesShared] = 1;
	s->values = OSDictionary::withCapacity(4);
	s->id = surface_insert(s);
	r->id = s->id;
	return s;
}

/* ---- the root and its user client ---- */
class IOSurfaceRoot : public IOService
{
	OSDeclareDefaultStructors(IOSurfaceRoot);
public:
	IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(IOSurfaceRoot, IOService);

/*
 * What a client holds of a surface: its mappings in the client's task, and where
 * IOSurface.framework is with it. The framework counts its references itself:
 * the kernel gives a surface once ("visible"), a lookup by port while it is
 * visible answers the address -1 (the framework takes the object it has), a
 * lookup by id fails. The last release makes two traps, with the framework's
 * cache lock held only for the first: 4 (no longer visible: a lookup from now on
 * is answered anew, and counts as a holder of its own) and 5 (the memory may
 * go). So the mappings go when every 4 has had its 5 and nothing is visible.
 * Measured on macOS 26.6 (25G83) with tests/darwin/probes/surfref.c.
 */
struct SurfaceRef {
	XNUWasmSurface *surface;
	IOMemoryMap *map, *sharedMap;
	bool visible;
	uint32_t releasing;          /* trap 4s that wait for their trap 5 */
	uint32_t uses[2];            /* IOSurfaceIncrementUseCount, by category: the client counts once in the shared page */
};

class IOSurfaceRootUserClient : public IOUserClient
{
	OSDeclareDefaultStructors(IOSurfaceRootUserClient);
public:
	task_t task;
	IOLock *lock;                /* the surfaces: the client's threads call at once, and mapping can block */
	SurfaceRef *refs;
	uint32_t nrefs, caprefs;
	OSArray *eventMaps;          /* shared events' value pages mapped into the task */
	struct Listener { uint64_t refcon; OSAsyncReference64 ref; uint32_t refCount; } listeners[16];   /* 0x28 */
	uint32_t nlisteners;

	bool initWithTask(task_t owningTask, void *securityID, UInt32 type) APPLE_KEXT_OVERRIDE;
	IOReturn clientClose(void) APPLE_KEXT_OVERRIDE;
	void free() APPLE_KEXT_OVERRIDE;
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
	    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) APPLE_KEXT_OVERRIDE;
	IOExternalTrap *getTargetAndTrapForIndex(IOService **targetP, UInt32 index) APPLE_KEXT_OVERRIDE;
	/* IOConnectGetService (IOUserClient's default is NULL) */
	IOService *getService(void) APPLE_KEXT_OVERRIDE { return getProvider(); }

	SurfaceRef *find(uint32_t id);
	/* *held: the task has it already (then nothing changed) */
	IOReturn attachSurface(XNUWasmSurface *s, LockResult *out, bool *held);
	void drop(SurfaceRef *r);

	/* traps (IOConnectTrapN): one uniform signature */
	IOReturn trapUseInc(void *, void *, void *, void *, void *, void *);
	IOReturn trapUseDec(void *, void *, void *, void *, void *, void *);
	IOReturn trapLock(void *, void *, void *, void *, void *, void *);
	IOReturn trapUnlock(void *, void *, void *, void *, void *, void *);
	IOReturn trapHide(void *, void *, void *, void *, void *, void *);
	IOReturn trapRelease(void *, void *, void *, void *, void *, void *);
	IOReturn trapSuccess(void *, void *, void *, void *, void *, void *);
	IOReturn trapRemoveBulk(void *, void *, void *, void *, void *, void *);
	IOReturn trapEventWait(void *, void *, void *, void *, void *, void *);
	IOReturn trapEventSignal(void *, void *, void *, void *, void *, void *);
	mach_vm_address_t mapEvent(XNUWasmSharedEvent *e);
};
OSDefineMetaClassAndStructors(IOSurfaceRootUserClient, IOUserClient);

IOReturn
IOSurfaceRoot::newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler)
{
	IOSurfaceRootUserClient *uc = OSTypeAlloc(IOSurfaceRootUserClient);
	if (uc == NULL || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) || !uc->start(this)) {
		if (uc) {
			uc->detach(this);
			uc->release();
		}
		return kIOReturnNoMemory;
	}
	*handler = uc;
	return kIOReturnSuccess;
}

bool
IOSurfaceRootUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type)
{
	if (!IOUserClient::initWithTask(owningTask, securityID, type)) {
		return false;
	}
	task = owningTask;
	lock = IOLockAlloc();
	if (lock == NULL) {
		return false;
	}
	refs = NULL;
	nrefs = caprefs = 0;
	setProperty(kIOUserClientEntitlementsKey, kOSBooleanFalse);
	return true;
}

SurfaceRef *
IOSurfaceRootUserClient::find(uint32_t id)
{
	for (uint32_t i = 0; i < nrefs; i++) {
		if (refs[i].surface->id == id) {
			return &refs[i];
		}
	}
	return NULL;
}

/* map s into this client's task (once) and fill the lock result */
IOReturn
IOSurfaceRootUserClient::attachSurface(XNUWasmSurface *s, LockResult *out, bool *held)
{
	*held = false;
	IOLockLock(lock);
	SurfaceRef *r = find(s->id);
	if (r && r->visible) {
		*held = true;
	} else if (r == NULL) {
		if (nrefs == caprefs) {
			uint32_t ncap = caprefs ? caprefs * 2 : 64;
			SurfaceRef *n = IONew(SurfaceRef, ncap);
			if (n == NULL) {
				IOLockUnlock(lock);
				return kIOReturnNoMemory;
			}
			if (refs) {
				bcopy(refs, n, sizeof(*n) * nrefs);
				IODelete(refs, SurfaceRef, caprefs);
			}
			refs = n;
			caprefs = ncap;
		}
		IOMemoryMap *m = s->buffer->createMappingInTask(task, 0, kIOMapAnywhere);
		IOMemoryMap *sm = s->sharedPage->createMappingInTask(task, 0, kIOMapAnywhere | kIOMapReadOnly);
		if (m == NULL || sm == NULL) {
			xnu_wasm_log("xnu-wasm: IOSurface: cannot map surface %u (%llu bytes) into the task\n", s->id, s->info.allocSize);
			OSSafeReleaseNULL(m);
			OSSafeReleaseNULL(sm);
			IOLockUnlock(lock);
			return kIOReturnNoMemory;
		}
		s->retain();
		r = &refs[nrefs++];
		r->surface = s;
		r->map = m;
		r->sharedMap = sm;
		r->releasing = 0;
		r->uses[0] = r->uses[1] = 0;
	}
	r->visible = true;
	*out = s->info;
	out->address = r->map->getAddress();
	out->shared = r->sharedMap->getAddress();
	out->timestamps = out->shared + XNUWasmSurface::kTimestamps;
	out->seed = s->shared()[XNUWasmSurface::kSeed];
	IOLockUnlock(lock);
	return kIOReturnSuccess;
}

/* the client's hold on a surface ends (lock held) */
void
IOSurfaceRootUserClient::drop(SurfaceRef *r)
{
	XNUWasmSurface *s = r->surface;
	for (int i = 0; i < 2; i++) {
		if (r->uses[i]) {
			OSDecrementAtomic((volatile SInt32 *)&s->shared()[XNUWasmSurface::kUses + i]);
		}
	}
	OSSafeReleaseNULL(r->map);
	OSSafeReleaseNULL(r->sharedMap);
	*r = refs[--nrefs];
	/* the last client reference anywhere: the surface goes (the table holds one, each client one) */
	if (s->getRetainCount() == 2) {
		surface_remove(s);
	}
	s->release();
}

IOReturn
IOSurfaceRootUserClient::clientClose(void)
{
	IOLockLock(lock);
	while (nrefs) {
		drop(&refs[0]);
	}
	IOLockUnlock(lock);
	terminate();
	return kIOReturnSuccess;
}

mach_vm_address_t
IOSurfaceRootUserClient::mapEvent(XNUWasmSharedEvent *e)
{
	IOMemoryMap *m = e->page->createMappingInTask(task, 0, kIOMapAnywhere | kIOMapReadOnly);
	if (m == NULL) {
		return 0;
	}
	if (eventMaps == NULL) {
		eventMaps = OSArray::withCapacity(16);
	}
	if (eventMaps) {
		eventMaps->setObject(m);
	}
	mach_vm_address_t a = m->getAddress();
	m->release();
	return a;
}

void
IOSurfaceRootUserClient::free()
{
	OSSafeReleaseNULL(eventMaps);
	if (refs) {
		IODelete(refs, SurfaceRef, caprefs);
	}
	if (lock) {
		IOLockFree(lock);
	}
	IOUserClient::free();
}

/* the struct input, inband or by descriptor (large property lists) */
static OSData *
struct_in(IOExternalMethodArguments *a)
{
	if (a->structureInputDescriptor) {
		IOMemoryDescriptor *md = a->structureInputDescriptor;
		IOByteCount len = md->getLength();
		void *buf = IOMalloc(len);
		if (buf == NULL) {
			return NULL;
		}
		md->prepare();
		md->readBytes(0, buf, len);
		md->complete();
		OSData *d = OSData::withBytes(buf, (unsigned)len);
		IOFree(buf, len);
		return d;
	}
	return OSData::withBytes(a->structureInput, a->structureInputSize);
}

static OSObject *
unserialize(const void *p, size_t len)
{
	if (len == 0) {
		return NULL;
	}
	OSString *err = NULL;
	OSObject *o = OSUnserializeBinary((const char *)p, len, &err);
	if (o == NULL) {
		o = OSUnserializeXML((const char *)p, len, &err);
	}
	if (o == NULL) {
		xnu_wasm_log("xnu-wasm: IOSurface: cannot read properties (%s)\n", err ? err->getCStringNoCopy() : "?");
	}
	OSSafeReleaseNULL(err);
	return o;
}

/* the struct output of a call, which the caller's size makes a descriptor (more than 4096 bytes) */
static IOReturn
out_descriptor(IOExternalMethodArguments *a, const void *p, size_t n, const void *p2, size_t n2)
{
	IOMemoryDescriptor *md = a->structureOutputDescriptor;
	IOReturn ret = md->prepare();
	if (ret != kIOReturnSuccess) {
		return ret;
	}
	md->writeBytes(0, p, n);
	if (n2) {
		md->writeBytes(n, p2, n2);
	}
	md->complete();
	a->structureOutputDescriptorSize = (uint32_t)(n + n2);
	return kIOReturnSuccess;
}

static IOReturn
out_lock_result(IOExternalMethodArguments *a, const LockResult *r)
{
	size_t n = 0x88 + (r->planeCount ? r->planeCount : 1) * sizeof(LockResultPlane);
	if (a->structureOutputDescriptor) {
		return out_descriptor(a, r, n, NULL, 0);
	}
	if (a->structureOutputSize < n) {
		n = a->structureOutputSize;
	}
	bcopy(r, a->structureOutput, n);
	a->structureOutputSize = (uint32_t)n;
	return kIOReturnSuccess;
}

IOReturn
IOSurfaceRootUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *a,
    IOExternalMethodDispatch *, OSObject *, void *)
{
	const uint64_t *in = a->scalarInput;
	uint32_t nin = a->scalarInputCount;
	STRACE("IOSurface: sel 0x%x scalars %u struct %u%s\n", selector, nin, a->structureInputSize,
	    a->structureInputDescriptor ? " (descriptor)" : "");
	switch (selector) {
	case 0x0: {                  /* create: parent id; serialized properties -> lock result */
		OSData *d = struct_in(a);
		OSObject *o = d ? unserialize(d->getBytesNoCopy(), d->getLength()) : NULL;
		OSSafeReleaseNULL(d);
		OSDictionary *props = OSDynamicCast(OSDictionary, o);
		XNUWasmSurface *s = surface_create(props);
		if (s && props) {
			/* what a creator passes comes back from IOSurfaceCopyValue; its name is a value of its own */
			s->values->setObject("CreationProperties", props);
			if (OSObject *name = props->getObject("IOSurfaceName")) {
				s->values->setObject("IOSurfaceName", name);
			}
		}
		OSSafeReleaseNULL(o);
		if (s == NULL) {
			return kIOReturnNoMemory;
		}
		LockResult r;
		bool held;
		IOReturn ret = attachSurface(s, &r, &held);
		/* the alloc reference is the table's; the client took its own */
		STRACE("IOSurface: create %u: %llux%llu bpe %u bpr %llu fmt %08x size %llu planes %u -> %x\n", r.id,
		    s->info.width, s->info.height, s->info.bytesPerElement, s->info.bytesPerRow, s->info.pixelFormat,
		    s->info.allocSize, s->info.planeCount, ret);
		return ret ? ret : out_lock_result(a, &r);
	}
	case 0x4:                    /* lookup by id */
	case 0x22: {                 /* lookup from a Mach port */
		XNUWasmSurface *s = NULL;
		if (nin < 1) {
			return kIOReturnBadArgument;
		}
		if (selector == 0x4) {
			s = surface_lookup((uint32_t)in[0]);
		} else {
			OSObject *o = NULL;
			if (copyObjectForPortNameInTask(task, (mach_port_name_t)in[0], &o) == kIOReturnSuccess) {
				s = OSDynamicCast(XNUWasmSurface, o);
				if (s == NULL) {
					OSSafeReleaseNULL(o);
				}
			}
		}
		if (s == NULL) {
			return selector == 0x4 ? kIOReturnBadArgument : kIOReturnIPCError;
		}
		LockResult r;
		bool held;
		IOReturn ret = attachSurface(s, &r, &held);
		s->release();
		if (ret == kIOReturnSuccess && held) {   /* IOSurfaceClientLookup looks in its cache first */
			if (selector == 0x4) {
				return kIOReturnBadArgument;
			}
			r.address = ~0ULL;   /* IOSurfaceClientLookupFromMachPort: use the object you have for this id */
		}
		return ret ? ret : out_lock_result(a, &r);
	}
	case 0x23: {                 /* a Mach port for a surface: id, options -> port name */
		XNUWasmSurface *s = nin ? surface_lookup((uint32_t)in[0]) : NULL;
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		mach_port_name_t name = 0;
		IOReturn ret = copyPortNameForObjectInTask(task, s, &name);
		s->release();
		if (ret == kIOReturnSuccess && a->scalarOutputCount >= 1) {
			a->scalarOutput[0] = name;
			a->scalarOutputCount = 1;
		}
		return ret;
	}
	case 0x24: {                 /* shared event create: options -> port name, value address */
		XNUWasmSharedEvent *e = OSTypeAlloc(XNUWasmSharedEvent);
		if (e == NULL || !e->init()) {
			OSSafeReleaseNULL(e);
			return kIOReturnNoMemory;
		}
		e->page = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut | kIOMemoryKernelUserShared,
		    page_size, page_size);
		if (e->page == NULL) {
			e->release();
			return kIOReturnNoMemory;
		}
		bzero(e->page->getBytesNoCopy(), page_size);
		e->options = nin ? in[0] : 0;
		e->traceID = ++gEventTraceIDs;
		mach_port_name_t name = 0;
		IOReturn ret = copyPortNameForObjectInTask(task, e, &name);
		mach_vm_address_t va = ret ? 0 : mapEvent(e);
		e->release();            /* the port keeps it */
		if (ret || !va) {
			return ret ? ret : kIOReturnNoMemory;
		}
		STRACE("IOSurface: shared event %llu: port 0x%x, value at 0x%llx\n", e->traceID, name, va);
		if (a->scalarOutputCount >= 2) {
			a->scalarOutput[0] = name;
			a->scalarOutput[1] = va;
			a->scalarOutputCount = 2;
		}
		return kIOReturnSuccess;
	}
	case 0x28: {                 /* add an event listener (async): its notification port and refcon (the listener) */
		if (!a->asyncWakePort || a->asyncReferenceCount < kIOAsyncCalloutRefconIndex + 1) {
			return kIOReturnBadArgument;
		}
		uint64_t refcon = a->asyncReference[kIOAsyncCalloutRefconIndex];
		uint32_t i = 0;
		while (i < nlisteners && listeners[i].refcon != refcon) {
			i++;
		}
		if (i == nlisteners) {
			if (nlisteners == sizeof(listeners) / sizeof(listeners[0])) {
				i = 0;   /* full: reuse the oldest */
			} else {
				nlisteners++;
			}
		}
		listeners[i].refcon = refcon;
		listeners[i].refCount = a->asyncReferenceCount < kOSAsyncRef64Count ? a->asyncReferenceCount : kOSAsyncRef64Count;
		bzero(listeners[i].ref, sizeof(listeners[i].ref));
		bcopy(a->asyncReference, listeners[i].ref, listeners[i].refCount * sizeof(io_user_reference_t));
		return kIOReturnSuccess;
	}
	case 0x27: {                 /* notify a listener: event port, listener, event object, block, value */
		if (nin < 5) {
			return kIOReturnBadArgument;
		}
		uint32_t i = 0;
		while (i < nlisteners && listeners[i].refcon != in[1]) {
			i++;
		}
		XNUWasmSharedEvent *e = i < nlisteners ? shared_event_from_port(task, (mach_port_name_t)in[0]) : NULL;
		if (e == NULL) {
			return kIOReturnNotFound;
		}
		Notify *n = IONew(Notify, 1);
		if (n == NULL) {
			e->release();
			return kIOReturnNoMemory;
		}
		bzero(n, sizeof(*n));
		bcopy(listeners[i].ref, n->ref, sizeof(n->ref));
		n->refCount = listeners[i].refCount;
		n->value = in[4];
		n->args[0] = in[3];      /* the block */
		n->args[1] = in[2];      /* the event object */
		IOLockLock(gEventLock);
		uint64_t now = *e->valuep();
		if (now < n->value) {
			n->next = e->notifies;
			e->notifies = n;
			n = NULL;
		}
		IOLockUnlock(gEventLock);
		if (n) {
			notify_send(n, now);
		}
		e->release();
		return kIOReturnSuccess;
	}
	case 0x26: {                 /* shared event lookup: port -> port, value address, trace id, options */
		XNUWasmSharedEvent *e = nin ? shared_event_from_port(task, (mach_port_name_t)in[0]) : NULL;
		if (e == NULL) {
			return kIOReturnNotFound;
		}
		mach_vm_address_t va = mapEvent(e);
		uint64_t tid = e->traceID, opts = e->options;
		e->release();
		if (!va) {
			return kIOReturnNoMemory;
		}
		if (a->scalarOutputCount >= 4) {
			a->scalarOutput[0] = in[0];
			a->scalarOutput[1] = va;
			a->scalarOutput[2] = tid;
			a->scalarOutput[3] = opts;
			a->scalarOutputCount = 4;
		}
		return kIOReturnSuccess;
	}
	case 0x9: {                  /* set values: id, at +0xc a serialized array: [value, key] or [dictionary] -> generation */
		OSData *d = struct_in(a);
		if (d == NULL || d->getLength() < 0xc) {
			OSSafeReleaseNULL(d);
			return kIOReturnBadArgument;
		}
		const uint8_t *p = (const uint8_t *)d->getBytesNoCopy();
		XNUWasmSurface *s = surface_lookup(*(const uint32_t *)p);
		OSObject *o = unserialize(p + 0xc, d->getLength() - 0xc);
		OSArray *arr = OSDynamicCast(OSArray, o);
		OSDictionary *dict = arr && arr->getCount() == 1 ? OSDynamicCast(OSDictionary, arr->getObject(0)) : OSDynamicCast(OSDictionary, o);
		OSString *key = arr && arr->getCount() == 2 ? OSDynamicCast(OSString, arr->getObject(1)) : NULL;
		IOReturn ret = kIOReturnBadArgument;
		uint32_t gen = 0;
		if (s && (dict || key)) {
			IOLockLock(gValuesLock);
			if (dict) {
				s->values->merge(dict);
			} else {
				s->values->setObject(key, arr->getObject(0));
			}
			gen = s->shared()[XNUWasmSurface::kGeneration] += 2;
			IOLockUnlock(gValuesLock);
			ret = kIOReturnSuccess;
		}
		OSSafeReleaseNULL(o);
		OSSafeReleaseNULL(d);
		OSSafeReleaseNULL(s);
		if (ret == kIOReturnSuccess && a->structureOutput && a->structureOutputSize >= sizeof(gen)) {
			bcopy(&gen, a->structureOutput, sizeof(gen));
			a->structureOutputSize = sizeof(gen);
		}
		return ret;
	}
	case 0xb: {                  /* remove a value: id, at +0xc the key ("": all but the name and creation properties) -> generation */
		const uint8_t *p = (const uint8_t *)a->structureInput;
		if (a->structureInputSize < 0xd || p == NULL || strnlen((const char *)p + 0xc, a->structureInputSize - 0xc) == a->structureInputSize - 0xc) {
			return kIOReturnBadArgument;
		}
		XNUWasmSurface *s = surface_lookup(*(const uint32_t *)p);
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		IOLockLock(gValuesLock);
		if (p[0xc] != 0) {
			s->values->removeObject((const char *)p + 0xc);
		} else {
			OSDictionary *kept = OSDictionary::withCapacity(4);
			static const char *const keep[] = { "CreationProperties", "IOSurfaceName" };
			for (const char *k : keep) {
				if (OSObject *v = s->values->getObject(k)) {
					kept->setObject(k, v);
				}
			}
			OSSafeReleaseNULL(s->values);
			s->values = kept;
		}
		uint32_t gen = s->shared()[XNUWasmSurface::kGeneration] += 2;
		IOLockUnlock(gValuesLock);
		s->release();
		if (a->structureOutput && a->structureOutputSize >= sizeof(gen)) {
			bcopy(&gen, a->structureOutput, sizeof(gen));
			a->structureOutputSize = sizeof(gen);
		}
		return kIOReturnSuccess;
	}
	case 0xa: {                  /* all values: id -> {u32 0, generation, 0} and the serialized dictionary; kIOReturnNoSpace: ask with more */
		if (a->structureInputSize < 4) {
			return kIOReturnBadArgument;
		}
		XNUWasmSurface *s = surface_lookup(*(const uint32_t *)a->structureInput);
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		OSSerialize *ser = OSSerialize::binaryWithCapacity(4096);
		IOLockLock(gValuesLock);
		bool ok = ser && s->values->serialize(ser);
		uint32_t head[3] = { 0, s->shared()[XNUWasmSurface::kGeneration], 0 };
		IOLockUnlock(gValuesLock);
		s->release();
		size_t len = ok ? ser->getLength() : 0, n = sizeof(head) + len;
		size_t room = a->structureOutputDescriptor ? (size_t)a->structureOutputDescriptor->getLength() : a->structureOutputSize;
		IOReturn ret = !ok ? kIOReturnNoMemory : n > room ? kIOReturnNoSpace : kIOReturnSuccess;
		if (ret == kIOReturnSuccess && a->structureOutputDescriptor) {
			ret = out_descriptor(a, head, sizeof(head), ser->text(), len);
		} else if (ret == kIOReturnSuccess) {
			bcopy(head, a->structureOutput, sizeof(head));
			bcopy(ser->text(), (uint8_t *)a->structureOutput + sizeof(head), len);
			a->structureOutputSize = (uint32_t)n;
		}
		OSSafeReleaseNULL(ser);
		return ret;
	}
	case 0x5: {                  /* YCbCr matrix: id, matrix */
		XNUWasmSurface *s = nin >= 2 ? surface_lookup((uint32_t)in[0]) : NULL;
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		((volatile uint8_t *)s->shared())[XNUWasmSurface::kMatrix] = (uint8_t)in[1];
		s->release();
		return kIOReturnSuccess;
	}
	case 0x21: {                 /* set an indexed timestamp: id, index (0-4), value (each client's GetIndexedTimestamp reads the page) */
		XNUWasmSurface *s = nin >= 3 && in[1] <= 4 ? surface_lookup((uint32_t)in[0]) : NULL;
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		s->timestamps()[in[1]] = in[2];
		s->release();
		return kIOReturnSuccess;
	}
	case 0x2d: {                 /* set the detach mode code: id, code, mask, time (InitDetachModeCode: of timestamp 2; Set: 0) */
		XNUWasmSurface *s = nin >= 4 ? surface_lookup((uint32_t)in[0]) : NULL;
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		s->timestamps()[5] = (s->timestamps()[5] & ~in[2]) | (in[1] & in[2]);
		if (in[3]) {
			s->timestamps()[2] = in[3];
		}
		s->release();
		return kIOReturnSuccess;
	}
	case 0x1a:                   /* IOSurfaceClientCopyDataValueBytes: not implemented (this used to answer as "get bulk attachments") */
		return kIOReturnUnsupported;
	case 0x1b: {                 /* set bulk attachments, 0xa0 bytes: the area (0x84), its length (+0x88), a mask of fields (+0x90), id (+0x98) */
		const uint8_t *p = (const uint8_t *)a->structureInput;
		XNUWasmSurface *s = a->structureInputSize >= 0xa0 ? surface_lookup(*(const uint32_t *)(p + 0x98)) : NULL;
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		uint64_t mask = *(const uint64_t *)(p + 0x90);
		for (size_t i = 0; i < sizeof(kBulkFields) / sizeof(kBulkFields[0]); i++) {
			if (mask >> i & 1) {
				bcopy(p + kBulkFields[i].offset, (uint8_t *)s->shared() + XNUWasmSurface::kBulk + kBulkFields[i].offset, kBulkFields[i].size);
			}
		}
		s->release();
		return kIOReturnSuccess;
	}
	case 0x2e: {                 /* image origin and extents, 7 x 32 bits: id, the image's x, y, width, height, the origin's x, y */
		const int32_t *p = (const int32_t *)a->structureInput;
		XNUWasmSurface *s = a->structureInputSize >= 28 ? surface_lookup((uint32_t)p[0]) : NULL;
		if (s == NULL) {
			return kIOReturnBadArgument;
		}
		bcopy(p + 1, s->imageExtents, sizeof(s->imageExtents));
		bcopy(p + 5, s->imageOrigin, sizeof(s->imageOrigin));
		s->hasOrigin = true;
		s->release();
		return kIOReturnSuccess;
	}
	case 0xd: {                  /* connect: the root's limits, 0x28 bytes the framework keeps
		                      * (_ioSurfaceConnectInternal; IOSurfaceClientAlignProperty,
		                      * IOSurfaceClientGetPropertyMaximum read it) */
		struct {
			uint32_t alignMaskA, alignMaskB;   /* alignment - 1 */
			uint64_t maxA, maxB, maxC;         /* property maxima */
			uint8_t indexedTimestamps, _r21;
			uint16_t version;                  /* must be 1 */
			uint32_t _r24;
		} info = { 63, 63, 65536, 65536, 1ULL << 32, 0, 0, 1, 0 };
		static_assert(sizeof(info) == 0x28, "root info");
		if (a->structureOutput && a->structureOutputSize >= sizeof(info)) {
			bcopy(&info, a->structureOutput, sizeof(info));
			a->structureOutputSize = sizeof(info);
		}
		return kIOReturnSuccess;
	}
	default: {
		/*
		 * Accepted without doing anything, scalar outputs zero: connect's second half (0x2b, 0x2c), surface
		 * notifications (0x11, 0x12: never sent), log, purgeable, ownership (and identity), tiled, compressed
		 * tile use, shared event listener removal, CoreVideo's bridged keys, and 0x3d: query the transaction list
		 * (surface id, buffer, count, 2 more in; written, actual and selected length out: zero, no transactions).
		 * IOSurfaceQueryTransactionList logs a fault with a backtrace for every failure, and QuartzCore asks per
		 * frame: unsupported, it was most of WindowServer's work while anything moved (2026-12-02 profile).
		 * Any other call answers unsupported: one answered with success and nothing written made WindowServer read NULL.
		 */
		static const uint8_t accepted[] = { 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x1f, 0x29, 0x2b, 0x2c, 0x2f, 0x39, 0x3d };
		bool ok = false;
		for (size_t i = 0; i < sizeof(accepted); i++) {
			ok |= accepted[i] == selector;
		}
		for (uint32_t i = 0; i < a->scalarOutputCount; i++) {
			a->scalarOutput[i] = 0;
		}
		static uint32_t seen[0x40];       /* calls by selector: logged at 1, 2, 4, 8... */
		uint32_t n = selector < 0x40 ? OSIncrementAtomic((volatile SInt32 *)&seen[selector]) + 1 : 1;
		if (selector != 0x2b && selector != 0x2c && (n & (n - 1)) == 0) {
			xnu_wasm_log("xnu-wasm: IOSurface: selector 0x%x (%u scalars, struct %u -> %u) answered %s, call %u\n",
			    selector, nin, a->structureInputSize, a->structureOutputSize, ok ? "with success" : "unsupported", n);
		}
		if (!ok) {
			return kIOReturnUnsupported;
		}
		return kIOReturnSuccess;
	}
	}
}

static IOExternalTrap gSurfaceTraps[] = {
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapUseInc },     /* 0 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapUseDec },     /* 1 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapLock },       /* 2 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapUnlock },     /* 3 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapHide },       /* 4 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapRelease },    /* 5 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapEventWait },  /* 6 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapEventSignal }, /* 7 */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapSuccess },    /* 8: remove CoreVideo's bridged values: accepted [?] */
	{ NULL, (IOTrap) & IOSurfaceRootUserClient::trapRemoveBulk },  /* 9 */
};

/* shared events: wait (port, value, timeout ms), signal (port, value) */
IOReturn
IOSurfaceRootUserClient::trapEventWait(void *port, void *value, void *timeoutMS, void *, void *, void *)
{
	XNUWasmSharedEvent *e = shared_event_from_port(task, (mach_port_name_t)(uintptr_t)port);
	if (e == NULL) {
		return kIOReturnNotFound;
	}
	IOReturn r = shared_event_wait(e, (uint64_t)(uintptr_t)value, (uint64_t)(uintptr_t)timeoutMS);
	e->release();
	return r;
}

IOReturn
IOSurfaceRootUserClient::trapEventSignal(void *port, void *value, void *, void *, void *, void *)
{
	XNUWasmSharedEvent *e = shared_event_from_port(task, (mach_port_name_t)(uintptr_t)port);
	if (e == NULL) {
		return kIOReturnNotFound;
	}
	shared_event_signal(e, (uint64_t)(uintptr_t)value);
	e->release();
	return kIOReturnSuccess;
}

IOExternalTrap *
IOSurfaceRootUserClient::getTargetAndTrapForIndex(IOService **targetP, UInt32 index)
{
	static IOExternalTrap success = { NULL, (IOTrap) & IOSurfaceRootUserClient::trapSuccess };
	*targetP = this;
	STRACE("IOSurface: trap %u\n", index);
	if (index < sizeof(gSurfaceTraps) / sizeof(gSurfaceTraps[0])) {
		return &gSurfaceTraps[index];
	}
	return &success;             /* events, transactions: accepted */
}

/* use counts (id, category 0 or 1): the framework calls at its own 0 -> 1 and 1 -> 0 */
IOReturn
IOSurfaceRootUserClient::trapUseInc(void *id, void *category, void *, void *, void *, void *)
{
	uintptr_t c = (uintptr_t)category;
	IOReturn ret = kIOReturnBadArgument;
	IOLockLock(lock);
	SurfaceRef *r = find((uint32_t)(uintptr_t)id);
	if (r && c < 2) {
		if (r->uses[c]++ == 0) {
			OSIncrementAtomic((volatile SInt32 *)&r->surface->shared()[XNUWasmSurface::kUses + c]);
		}
		ret = kIOReturnSuccess;
	}
	IOLockUnlock(lock);
	return ret;
}

IOReturn
IOSurfaceRootUserClient::trapUseDec(void *id, void *category, void *, void *, void *, void *)
{
	uintptr_t c = (uintptr_t)category;
	IOReturn ret = kIOReturnBadArgument;
	IOLockLock(lock);
	SurfaceRef *r = find((uint32_t)(uintptr_t)id);
	if (r && c < 2) {
		if (r->uses[c] && --r->uses[c] == 0) {
			OSDecrementAtomic((volatile SInt32 *)&r->surface->shared()[XNUWasmSurface::kUses + c]);
		}
		ret = kIOReturnSuccess;
	}
	IOLockUnlock(lock);
	return ret;
}

/* lock/unlock (id, options, &seed): locking a surface for writing changes its seed */
IOReturn
IOSurfaceRootUserClient::trapLock(void *id, void *options, void *seedp, void *, void *, void *)
{
	XNUWasmSurface *s = surface_lookup((uint32_t)(uintptr_t)id);
	if (s == NULL) {
		return kIOReturnNotFound;
	}
	uint32_t seed = s->shared()[XNUWasmSurface::kSeed];
	if (!((uintptr_t)options & 1)) {   /* kIOSurfaceLockReadOnly */
		seed = OSIncrementAtomic((volatile SInt32 *)&s->shared()[XNUWasmSurface::kSeed]) + 1;
	}
	const void *base = (const uint8_t *)s->buffer->getBytesNoCopy() + s->info.baseOffset;
	uint64_t len = s->cpuLen();
	if (xnu_host_surface_cpu(base, len, ((uintptr_t)options & 1) ? 0 : 3)) {   /* kIOSurfaceLockReadOnly */
		while (xnu_host_surface_cpu(base, len, 2)) {
			IOSleep(1);      /* the host reads the GPU's copy back (an async GPU read) */
		}
	}
	s->release();
	if (seedp) {
		copyout(&seed, (user_addr_t)seedp, sizeof(seed));
	}
	return kIOReturnSuccess;
}

IOReturn
IOSurfaceRootUserClient::trapUnlock(void *id, void *options, void *seedp, void *, void *, void *)
{
	XNUWasmSurface *s = surface_lookup((uint32_t)(uintptr_t)id);
	if (s == NULL) {
		return kIOReturnNotFound;
	}
	if (!((uintptr_t)options & 1)) {   /* kIOSurfaceLockReadOnly */
		OSIncrementAtomic((volatile SInt32 *)&s->shared()[XNUWasmSurface::kUnlocks]);
		xnu_host_surface_cpu((const uint8_t *)s->buffer->getBytesNoCopy() + s->info.baseOffset, s->cpuLen(), 1);
	}
	uint32_t seed = s->shared()[XNUWasmSurface::kSeed];
	s->release();
	if (seedp) {
		copyout(&seed, (user_addr_t)seedp, sizeof(seed));
	}
	return kIOReturnSuccess;
}

/* the two halves of a client's last release (see SurfaceRef) */
IOReturn
IOSurfaceRootUserClient::trapHide(void *id, void *, void *, void *, void *, void *)
{
	IOReturn ret = kIOReturnBadArgument;
	IOLockLock(lock);
	SurfaceRef *r = find((uint32_t)(uintptr_t)id);
	if (r && r->visible) {
		r->visible = false;
		r->releasing++;
		ret = kIOReturnSuccess;
	}
	IOLockUnlock(lock);
	return ret;
}

IOReturn
IOSurfaceRootUserClient::trapRelease(void *id, void *, void *, void *, void *, void *)
{
	IOReturn ret = kIOReturnBadArgument;
	IOLockLock(lock);
	SurfaceRef *r = find((uint32_t)(uintptr_t)id);
	if (r && r->releasing) {
		if (--r->releasing == 0 && !r->visible) {
			drop(r);
		}
		ret = kIOReturnSuccess;
	}
	IOLockUnlock(lock);
	return ret;
}

IOReturn
IOSurfaceRootUserClient::trapSuccess(void *, void *, void *, void *, void *, void *)
{
	return kIOReturnSuccess;
}

/* bulk attachments' fields (id, mask) go back to 0 */
IOReturn
IOSurfaceRootUserClient::trapRemoveBulk(void *id, void *mask, void *, void *, void *, void *)
{
	XNUWasmSurface *s = surface_lookup((uint32_t)(uintptr_t)id);
	if (s == NULL) {
		return kIOReturnBadArgument;
	}
	for (size_t i = 0; i < sizeof(kBulkFields) / sizeof(kBulkFields[0]); i++) {
		if ((uintptr_t)mask >> i & 1) {
			bzero((uint8_t *)s->shared() + XNUWasmSurface::kBulk + kBulkFields[i].offset, kBulkFields[i].size);
		}
	}
	s->release();
	return kIOReturnSuccess;
}

/* XNUWasmPlatform::start -> here */
extern "C" void
xnu_wasm_iosurface_publish(IOService *parent)
{
	uint32_t trace = 0;
	if (PE_parse_boot_argn("wasm_iosurface_trace", &trace, sizeof(trace))) {
		gSurfaceTrace = (int)trace;
	}
	gSurfaceLock = IOLockAlloc();
	gValuesLock = IOLockAlloc();
	gEventLock = IOLockAlloc();
	IOSurfaceRoot *root = OSTypeAlloc(IOSurfaceRoot);
	if (root == NULL || !root->init() || !root->attach(parent)) {
		panic("xnu-wasm: cannot create IOSurfaceRoot");
	}
	root->setProperty("IOUserClientClass", "IOSurfaceRootUserClient");
	root->registerService();
}
