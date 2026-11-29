/*
 * IOHIDSystem: the stand-in WindowServer opens first (WSInitialize:
 * IOServiceMatching("IOHIDSystem"), IOServiceOpen(type 0),
 * IOHIDCreateSharedMemory(connect, 4) = selector 0, IOConnectMapMemory(type 0);
 * without it "Cannot open the HID and display/cursor system." and exit).
 *
 * On a Mac this is IOHIDFamily's IOHIDSystem (open source,
 * apple-oss-distributions/IOHIDFamily); keyboard and mouse events reach
 * WindowServer through IOHIDEventService user clients instead, so this one
 * only has to hand out the legacy event shared memory: EvOffsets, then
 * EvGlobals (IOKit/hidsystem/IOHIDShared.h; sizes from the SDK header for
 * arm64: EvGlobals 23264 bytes, version at 44, structSize at 48).
 *
 * Input: XNUWasmInput.cpp (host events -> tools/guest/xnu-inputd.c ->
 * CGEventPost), not IOHIDFamily's event services.
 */
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOKitKeys.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern "C" void xnu_wasm_input_publish(IOService *parent);

static constexpr uint32_t kEvGlobalsSize = 23264, kEvOffsetsSize = 8, kShmemVersion = 4;

class IOHIDSystem : public IOService
{
	OSDeclareDefaultStructors(IOHIDSystem);
public:
	IOBufferMemoryDescriptor *shmem;
	IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler) APPLE_KEXT_OVERRIDE;
	IOReturn createShmem(uint32_t version);
};
OSDefineMetaClassAndStructors(IOHIDSystem, IOService);

class IOHIDUserClient : public IOUserClient
{
	OSDeclareDefaultStructors(IOHIDUserClient);
public:
	IOHIDSystem *owner;
	bool initWithTask(task_t owningTask, void *securityID, UInt32 type) APPLE_KEXT_OVERRIDE;
	IOReturn clientClose(void) APPLE_KEXT_OVERRIDE { terminate(); return kIOReturnSuccess; }
	IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) APPLE_KEXT_OVERRIDE;
	IOReturn registerNotificationPort(mach_port_t port, UInt32 type, UInt32 refCon) APPLE_KEXT_OVERRIDE { return kIOReturnSuccess; }
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
	    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) APPLE_KEXT_OVERRIDE;
	IOReturn setProperties(OSObject *properties) APPLE_KEXT_OVERRIDE { return kIOReturnSuccess; }
};
OSDefineMetaClassAndStructors(IOHIDUserClient, IOUserClient);

IOReturn
IOHIDSystem::createShmem(uint32_t version)
{
	if (shmem == NULL) {
		shmem = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
		    kIODirectionInOut | kIOMemoryKernelUserShared, round_page(kEvOffsetsSize + kEvGlobalsSize), page_size);
		if (shmem == NULL) {
			return kIOReturnNoMemory;
		}
	}
	uint8_t *p = (uint8_t *)shmem->getBytesNoCopy();
	bzero(p, shmem->getLength());
	int32_t *off = (int32_t *)p;
	off[0] = kEvOffsetsSize;                     /* evGlobalsOffset */
	off[1] = kEvOffsetsSize + kEvGlobalsSize;    /* evShmemOffset */
	uint8_t *g = p + kEvOffsetsSize;
	*(int32_t *)(g + 44) = (int32_t)kShmemVersion;
	*(int32_t *)(g + 48) = (int32_t)kEvGlobalsSize;
	xnu_wasm_log("xnu-wasm: IOHIDSystem: event shared memory (version %u asked)\n", version);
	return kIOReturnSuccess;
}

IOReturn
IOHIDSystem::newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler)
{
	IOHIDUserClient *uc = OSTypeAlloc(IOHIDUserClient);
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
IOHIDUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type)
{
	if (!IOUserClient::initWithTask(owningTask, securityID, type)) {
		return false;
	}
	setProperty(kIOUserClientEntitlementsKey, kOSBooleanFalse);
	return true;
}

IOReturn
IOHIDUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory)
{
	if (type != 0 || owner->shmem == NULL) {
		return kIOReturnBadArgument;
	}
	owner->shmem->retain();
	*memory = owner->shmem;
	*options = 0;
	return kIOReturnSuccess;
}

IOReturn
IOHIDUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *a,
    IOExternalMethodDispatch *, OSObject *, void *)
{
	for (uint32_t i = 0; i < a->scalarOutputCount; i++) {
		a->scalarOutput[i] = 0;
	}
	switch (selector) {
	case 0:                      /* IOHIDCreateSharedMemory(version) */
		return owner->createShmem(a->scalarInputCount ? (uint32_t)a->scalarInput[0] : kShmemVersion);
	default:                     /* events enable, cursor, post event, ...: accepted */
		return kIOReturnSuccess;
	}
}

/* XNUWasmPlatform::start -> here */
extern "C" void
xnu_wasm_hid_publish(IOService *parent)
{
	IOHIDSystem *hid = OSTypeAlloc(IOHIDSystem);
	if (hid == NULL || !hid->init() || !hid->attach(parent)) {
		panic("xnu-wasm: cannot create IOHIDSystem");
	}
	hid->registerService();
	xnu_wasm_input_publish(parent);   /* XNUWasmInput.cpp: GUI input for xnu-inputd */
}
