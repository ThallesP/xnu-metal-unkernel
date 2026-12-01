/*
 * XNUWasmGPU: the host GPU for the guest's Metal (gpu/metal2webgpu). A
 * process opens it (gpu/metal2webgpu/guest/m2w_guest.c, the XnuCpuMetal
 * plugin's host backend), maps its arena (memory type 0: wired kernel memory,
 * whose kernel address is its host linear address), encodes Metal commands
 * there (gpu/metal2webgpu/guest/m2w_proto.h) and rings the doorbell: the
 * host (host/gpu.mjs) replays them on WebGPU and reports completion in the
 * arena's header. No copies: the host reads and writes guest memory directly,
 * but only wired memory with one kernel address for its life: arenas and
 * IOSurfaces. It is told of each (xnu_wasm_gpu_range) and told again before it
 * goes. A user page's host address is good for nothing but the moment: a page
 * mapped into the kernel moves (wasm_pmap.c), and pageout gives it away.
 *
 * Selectors: 0 info -> (arena host address, size, protocol version);
 * 1 submit (host address, length, seq); 2 translate (user address, length)
 * -> the host address of a user range if it lies in a live IOSurface, else 0.
 * 3 grow (bytes) -> memory type, host address, size of a new segment: wired kernel memory like the arena, at its own
 * address, of at least that size; the client maps it as that memory type. 4 release (memory type): for a segment nothing
 * in which is in use by the host; the host is told it goes before it is freed. A grow that does not fit is kIOReturnNoMemory,
 * as if the arena were full. A segment lives until it is released or the client goes (with its process); a submit may lie
 * in the arena or in one segment. At most kMaxSegments, and 64 MiB of arena and segments together (wasm_gpu_max_mb) but
 * for WindowServer (wasm_gpu_ws_max_mb, 256). kern.wasm_wired counts them.
 * Boot-args: wasm_gpu_arena_mb (default 64; less, down to 8, where that does not fit) for WindowServer, which
 * composes what everyone draws; wasm_gpu_client_arena_mb (default 16) for the others, most of which open the device
 * and never draw (boot 12: 23 of 24). wasm_gpu_trace=1.
 */
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOKitKeys.h>
#include <pexpert/pexpert.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern "C" void *xnu_wasm_user_ptr(pmap_t pmap, vm_map_offset_t va, bool write);
extern "C" pmap_t get_task_pmap(task_t task);
extern "C" int proc_selfpid(void);
extern "C" void proc_selfname(char *buf, int size);

__attribute__((import_module("xnu_host"), import_name("gpu_submit")))
extern "C" void xnu_host_gpu_submit(uint64_t haddr, uint64_t len, uint64_t arena, uint64_t seq);
__attribute__((import_module("xnu_host"), import_name("gpu_present")))
extern "C" uint32_t xnu_host_gpu_present(void);
extern "C" bool xnu_wasm_surface_contains(uint64_t haddr, uint64_t len);

/*
 * What the host GPU may touch: kind 2 an arena, 1 an IOSurface's memory, 0 the range is about to go (a call with arena 0,
 * answered at once: from its return on the host neither reads nor writes there, whatever it has under way).
 */
extern "C" void
xnu_wasm_gpu_range(const void *base, uint64_t len, uint32_t kind)
{
	if (xnu_host_gpu_present()) {
		xnu_host_gpu_submit((uint64_t)(uintptr_t)base, len, 0, kind);
	}
}

/* a segment of the arena at arenaH */
static void
segment_range(const void *base, uint64_t len, uint64_t arenaH)
{
	if (xnu_host_gpu_present()) {
		xnu_host_gpu_submit((uint64_t)(uintptr_t)base, len, 0, 3 | (arenaH << 8));
	}
}

static uint32_t gArenaMB = 64, gClientArenaMB = 16, gMaxMB = 64, gWSMaxMB = 256, gTrace;
static SInt32 gSegments;                /* kern.wasm_wired */
static SInt64 gSegmentBytes;
static SInt32 gArenas;                  /* kern.wasm_wired */
static SInt64 gArenaBytes, gArenaPeak;
static constexpr uint32_t kMagic = 0x4757324du, kVersion = 1;
static constexpr uint32_t kInfoVersion = 3;   /* 2: translate answers for IOSurface memory only; 3: grow and release (3, 4) */
static constexpr uint32_t kMaxSegments = 32;
static constexpr uint64_t kMinArena = 8ull << 20;

class XNUWasmGPU : public IOService
{
	OSDeclareDefaultStructors(XNUWasmGPU);
public:
	IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(XNUWasmGPU, IOService);

class XNUWasmGPUUserClient : public IOUserClient
{
	OSDeclareDefaultStructors(XNUWasmGPUUserClient);
public:
	task_t task;
	IOService *owner;
	IOBufferMemoryDescriptor *arena;
	uint64_t arenaH, arenaSize, maxBytes, segBytes;
	IOLock *segLock;
	struct { IOBufferMemoryDescriptor *mem; uint64_t h, size; } seg[kMaxSegments];   /* memory type i + 1 */

	IOReturn grow(uint64_t bytes, uint64_t *type, uint64_t *h, uint64_t *size);
	IOReturn releaseSegment(uint64_t type);
	bool inMemory(uint64_t h, uint64_t len);
	void dropSegment(uint32_t i);           /* under segLock */

	bool initWithTask(task_t owningTask, void *securityID, UInt32 type) APPLE_KEXT_OVERRIDE;
	IOReturn clientClose(void) APPLE_KEXT_OVERRIDE;
	void free() APPLE_KEXT_OVERRIDE;
	IOService *getService(void) APPLE_KEXT_OVERRIDE { return owner; }
	IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) APPLE_KEXT_OVERRIDE;
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
	    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(XNUWasmGPUUserClient, IOUserClient);

extern "C" void
xnu_wasm_gpu_counts(uint64_t out[5])
{
	out[0] = (uint64_t)gArenas;
	out[1] = (uint64_t)gArenaBytes;
	out[2] = (uint64_t)gArenaPeak;
	out[3] = (uint64_t)gSegments;
	out[4] = (uint64_t)gSegmentBytes;
}

IOReturn
XNUWasmGPU::newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler)
{
	XNUWasmGPUUserClient *uc = OSTypeAlloc(XNUWasmGPUUserClient);
	if (uc == NULL || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) || !uc->start(this)) {
		if (uc) {
			uc->detach(this);
			uc->release();
		}
		return kIOReturnNoMemory;
	}
	uc->owner = this;
	*handler = uc;
	return kIOReturnSuccess;
}

bool
XNUWasmGPUUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type)
{
	if (!IOUserClient::initWithTask(owningTask, securityID, type)) {
		return false;
	}
	setProperty(kIOUserClientEntitlementsKey, kOSBooleanFalse);
	task = owningTask;
	/* wired memory at one kernel address; half of it as often as it takes (the guest asks for the size) */
	char name[32] = "";
	proc_selfname(name, sizeof(name));
	const bool ws = strncmp(name, "WindowServer", sizeof(name)) == 0;
	const uint32_t wantMB = ws ? gArenaMB : gClientArenaMB;
	maxBytes = (uint64_t)(ws ? gWSMaxMB : gMaxMB) << 20;
	segLock = IOLockAlloc();
	if (segLock == NULL) {
		return false;
	}
	for (arenaSize = (uint64_t)wantMB << 20; arena == NULL && arenaSize >= kMinArena; ) {
		arena = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
		    kIODirectionInOut | kIOMemoryKernelUserShared, arenaSize, page_size);
		if (arena == NULL) {
			arenaSize >>= 1;
		}
	}
	if (arena == NULL) {
		xnu_wasm_log("xnu-wasm: gpu: no memory for an arena for pid %d (%u MiB or less)\n", proc_selfpid(), wantMB);
		return false;
	}
	if (arenaSize != (uint64_t)wantMB << 20) {
		xnu_wasm_log("xnu-wasm: gpu: arena of %llu MiB, not %u, for pid %d\n", arenaSize >> 20, wantMB, proc_selfpid());
	}
	OSIncrementAtomic(&gArenas);
	SInt64 total = OSAddAtomic64((SInt64)arenaSize, &gArenaBytes) + (SInt64)arenaSize;
	if (total > gArenaPeak) {
		gArenaPeak = total;
	}
	uint8_t *p = (uint8_t *)arena->getBytesNoCopy();
	bzero(p, 4096);
	arenaH = (uint64_t)(uintptr_t)p;
	/* struct m2w_header: magic, version, submit_seq, done_seq, errors, arena_haddr, arena_size */
	*(uint32_t *)(p + 0) = kMagic;
	*(uint32_t *)(p + 4) = kVersion;
	*(uint64_t *)(p + 32) = arenaH;
	*(uint64_t *)(p + 40) = arenaSize;
	xnu_wasm_gpu_range(p, arenaSize, 2);
	if (gTrace) {
		xnu_wasm_log("xnu-wasm: gpu: arena %llu MiB at 0x%llx for pid %d\n", arenaSize >> 20, arenaH, proc_selfpid());
	}
	return true;
}

IOReturn
XNUWasmGPUUserClient::clientClose(void)
{
	terminate();
	return kIOReturnSuccess;
}

/* the host may be using the arena or a segment until it is told the range goes; then neither reads nor writes there */
void
XNUWasmGPUUserClient::dropSegment(uint32_t i)
{
	xnu_wasm_gpu_range(seg[i].mem->getBytesNoCopy(), seg[i].size, 0);
	OSDecrementAtomic(&gSegments);
	OSAddAtomic64(-(SInt64)seg[i].size, &gSegmentBytes);
	segBytes -= seg[i].size;
	seg[i].mem->release();
	seg[i].mem = NULL;
}

IOReturn
XNUWasmGPUUserClient::grow(uint64_t bytes, uint64_t *type, uint64_t *h, uint64_t *size)
{
	if (bytes == 0 || bytes > maxBytes) {
		return kIOReturnNoMemory;
	}
	bytes = round_page_64(bytes);
	IOLockLock(segLock);
	uint32_t i = 0;
	while (i < kMaxSegments && seg[i].mem) {
		i++;
	}
	if (i == kMaxSegments || arenaSize + segBytes + bytes > maxBytes) {
		IOLockUnlock(segLock);
		return kIOReturnNoMemory;
	}
	IOBufferMemoryDescriptor *m = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
	    kIODirectionInOut | kIOMemoryKernelUserShared, bytes, page_size);
	if (m == NULL) {
		IOLockUnlock(segLock);
		return kIOReturnNoMemory;
	}
	bzero(m->getBytesNoCopy(), bytes);      /* user space maps it */
	seg[i].mem = m;
	seg[i].h = (uint64_t)(uintptr_t)m->getBytesNoCopy();
	seg[i].size = bytes;
	segBytes += bytes;
	OSIncrementAtomic(&gSegments);
	OSAddAtomic64((SInt64)bytes, &gSegmentBytes);
	*type = i + 1;
	*h = seg[i].h;
	*size = bytes;
	segment_range(m->getBytesNoCopy(), bytes, arenaH);
	IOLockUnlock(segLock);
	if (gTrace) {
		xnu_wasm_log("xnu-wasm: gpu: segment %u, %llu KiB at 0x%llx, for pid %d\n", i + 1, bytes >> 10, *h, proc_selfpid());
	}
	return kIOReturnSuccess;
}

IOReturn
XNUWasmGPUUserClient::releaseSegment(uint64_t type)
{
	IOReturn r = kIOReturnBadArgument;
	IOLockLock(segLock);
	if (type >= 1 && type <= kMaxSegments && seg[type - 1].mem) {
		dropSegment((uint32_t)type - 1);
		r = kIOReturnSuccess;
	}
	IOLockUnlock(segLock);
	return r;
}

/* a batch lies whole in the arena (after its header) or in one segment */
bool
XNUWasmGPUUserClient::inMemory(uint64_t h, uint64_t len)
{
	if (h + len < h) {
		return false;
	}
	if (h >= arenaH + 4096 && h + len <= arenaH + arenaSize) {
		return true;
	}
	bool in = false;
	IOLockLock(segLock);
	for (uint32_t i = 0; i < kMaxSegments && !in; i++) {
		in = seg[i].mem && h >= seg[i].h && h + len <= seg[i].h + seg[i].size;
	}
	IOLockUnlock(segLock);
	return in;
}

void
XNUWasmGPUUserClient::free()
{
	for (uint32_t i = 0; segLock && i < kMaxSegments; i++) {
		if (seg[i].mem) {
			dropSegment(i);
		}
	}
	if (segLock) {
		IOLockFree(segLock);
		segLock = NULL;
	}
	/* the host may still be replaying a batch from this arena, or reading results back for it */
	if (arena) {
		*(uint32_t *)arena->getBytesNoCopy() = 0;
		xnu_wasm_gpu_range(arena->getBytesNoCopy(), arenaSize, 0);
		arena->release();
		OSDecrementAtomic(&gArenas);
		OSAddAtomic64(-(SInt64)arenaSize, &gArenaBytes);
	}
	IOUserClient::free();
}

IOReturn
XNUWasmGPUUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory)
{
	IOBufferMemoryDescriptor *m = NULL;
	if (type == 0) {
		m = arena;
		if (m) {
			m->retain();
		}
	} else if (type <= kMaxSegments) {
		IOLockLock(segLock);
		m = seg[type - 1].mem;
		if (m) {
			m->retain();
		}
		IOLockUnlock(segLock);
	}
	if (m == NULL) {
		return kIOReturnBadArgument;
	}
	*memory = m;
	*options = 0;
	return kIOReturnSuccess;
}

IOReturn
XNUWasmGPUUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *a,
    IOExternalMethodDispatch *, OSObject *, void *)
{
	switch (selector) {
	case 0:   /* info */
		if (a->scalarOutputCount < 3) {
			return kIOReturnBadArgument;
		}
		a->scalarOutput[0] = arenaH;
		a->scalarOutput[1] = arenaSize;
		a->scalarOutput[2] = kInfoVersion;
		return kIOReturnSuccess;
	case 1: { /* submit */
		if (a->scalarInputCount < 3) {
			return kIOReturnBadArgument;
		}
		uint64_t h = a->scalarInput[0], len = a->scalarInput[1], seq = a->scalarInput[2];
		if (len && !inMemory(h, len)) {
			return kIOReturnBadArgument;
		}
		if (gTrace) {
			xnu_wasm_log("xnu-wasm: gpu: pid %d batch %llu: %llu bytes\n", proc_selfpid(), seq, len);
		}
		xnu_host_gpu_submit(h, len, arenaH, seq);
		return kIOReturnSuccess;
	}
	case 2: { /* translate */
		if (a->scalarInputCount < 2 || a->scalarOutputCount < 1) {
			return kIOReturnBadArgument;
		}
		uint64_t va = a->scalarInput[0], len = a->scalarInput[1], base = 0;
		pmap_t pm = get_task_pmap(task);
		a->scalarOutput[0] = 0;
		/* 4 KiB granules (xnu_wasm_user_ptr's): each must follow the previous one in host memory */
		uint64_t end = va + (len ? len : 1);
		if (end < va) {
			return kIOReturnSuccess;
		}
		for (uint64_t g = va & ~0xfffULL; g < end; g += 0x1000) {
			uint64_t at = g < va ? va : g;
			void *p = xnu_wasm_user_ptr(pm, at, false);
			if (p == NULL) {
				return kIOReturnSuccess;
			}
			if (at == va) {
				base = (uint64_t)(uintptr_t)p;
			} else if ((uint64_t)(uintptr_t)p != base + (at - va)) {
				return kIOReturnSuccess;
			}
		}
		/* only memory that stays where it is: the range is read here, the host uses it later */
		a->scalarOutput[0] = xnu_wasm_surface_contains(base, end - va) ? base : 0;
		return kIOReturnSuccess;
	}
	case 3:   /* grow */
		if (a->scalarInputCount < 1 || a->scalarOutputCount < 3) {
			return kIOReturnBadArgument;
		}
		return grow(a->scalarInput[0], &a->scalarOutput[0], &a->scalarOutput[1], &a->scalarOutput[2]);
	case 4:   /* release */
		return a->scalarInputCount < 1 ? kIOReturnBadArgument : releaseSegment(a->scalarInput[0]);
	default:
		return kIOReturnUnsupported;
	}
}

extern "C" void
xnu_wasm_gpu_publish(IOService *parent)
{
	PE_parse_boot_argn("wasm_gpu_arena_mb", &gArenaMB, sizeof(gArenaMB));
	PE_parse_boot_argn("wasm_gpu_client_arena_mb", &gClientArenaMB, sizeof(gClientArenaMB));
	if (gArenaMB < (kMinArena >> 20)) {
		gArenaMB = kMinArena >> 20;
	}
	if (gClientArenaMB < (kMinArena >> 20)) {
		gClientArenaMB = kMinArena >> 20;
	}
	PE_parse_boot_argn("wasm_gpu_max_mb", &gMaxMB, sizeof(gMaxMB));
	PE_parse_boot_argn("wasm_gpu_ws_max_mb", &gWSMaxMB, sizeof(gWSMaxMB));
	PE_parse_boot_argn("wasm_gpu_trace", &gTrace, sizeof(gTrace));
	if (!xnu_host_gpu_present()) {
		return;   /* no host GPU: Metal stays on the guest's own device (lavapipe) */
	}
	XNUWasmGPU *g = OSTypeAlloc(XNUWasmGPU);
	if (g == NULL || !g->init() || !g->attach(parent)) {
		panic("xnu-wasm: cannot create XNUWasmGPU");
	}
	g->registerService();
	xnu_wasm_log("xnu-wasm: host GPU service (XNUWasmGPU, arena %u MiB, %u for WindowServer)\n", gClientArenaMB, gArenaMB);
}
