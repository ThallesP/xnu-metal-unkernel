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
#include <libkern/c++/OSUnserialize.h>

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
	/* IOConnectGetService: IOHIDGetParameter reads HIDParameters from it (IOUserClient's default is NULL) */
	IOService *getService(void) APPLE_KEXT_OVERRIDE { return owner; }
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
	/*
	 * On IOResources, as IOHIDFamily's IOHIDSystem is: NXOpenEventStatus
	 * opens it by path ("IOService:/IOResources/IOHIDSystem"); elsewhere its
	 * handle was 0 and every IOHIDGetParameter (NXClickTime) went to the HID
	 * event system, which WindowServer has not created yet at that point.
	 */
	IOService *resources = IOService::getResourceService();
	if (hid == NULL || !hid->init() || !hid->attach(resources ? resources : parent)) {
		panic("xnu-wasm: cannot create IOHIDSystem");
	}
	/*
	 * HIDParameters: IOHIDGetParameter (IOKit's IOHIDCopyCFTypeParameter)
	 * reads a parameter from this dictionary, then from a property of that
	 * name, and only then asks the HID event system. WindowServer creates
	 * its HID event system after its first session, and that session's
	 * CGSMouseStateCreate asks for HIDClickTime: without these it waited on
	 * its own not-yet-checked-in com.apple.iohideventsystem forever. Values
	 * are a Mac's defaults (ioreg -c IOHIDSystem).
	 */
	static const char kParams[] =
	    "<dict>"
	    "<key>HIDClickTime</key><integer size=\"64\">500000000</integer>"
	    "<key>HIDClickSpace</key><array><integer size=\"32\">0</integer><integer size=\"32\">0</integer></array>"
	    "<key>HIDInitialKeyRepeat</key><integer size=\"64\">500000000</integer>"
	    "<key>HIDKeyRepeat</key><integer size=\"64\">83333333</integer>"
	    "<key>HIDPointerAcceleration</key><integer size=\"32\">45056</integer>"
	    "<key>HIDScrollAcceleration</key><integer size=\"32\">20480</integer>"
	    "<key>HIDPointerButtonMode</key><integer size=\"32\">2</integer>"
	    "<key>HIDFKeyMode</key><integer size=\"32\">0</integer>"
	    "<key>HIDF12EjectDelay</key><integer size=\"32\">250</integer>"
	    "<key>HIDSlowKeysDelay</key><integer size=\"32\">0</integer>"
	    "<key>HIDStickyKeysDisabled</key><integer size=\"32\">0</integer>"
	    "<key>HIDStickyKeysOn</key><integer size=\"32\">0</integer>"
	    "<key>HIDStickyKeysShiftToggles</key><integer size=\"32\">0</integer>"
	    "<key>HIDMouseKeysOptionToggles</key><integer size=\"32\">0</integer>"
	    "<key>HIDScrollZoomModifierMask</key><integer size=\"32\">0</integer>"
	    "<key>HIDUseLinearScalingMouseAcceleration</key><integer size=\"32\">0</integer>"
	    "<key>HIDKeyboardModifierMappingPairs</key><array></array>"
	    "<key>HIDDefaultParameters</key><true/>"
	    "<key>EjectDelay</key><integer size=\"32\">0</integer>"
	    "<key>MouseButtonMode</key><string>OneButton</string>"
	    "<key>MouseHorizontalScroll</key><true/>"
	    "<key>MouseVerticalScroll</key><true/>"
	    "<key>MouseMomentumScroll</key><true/>"
	    "</dict>";
	OSObject *o = OSUnserializeXML(kParams);
	OSDictionary *params = OSDynamicCast(OSDictionary, o);
	if (params != NULL) {
		hid->setProperty("HIDParameters", params);
	} else {
		xnu_wasm_log("xnu-wasm: IOHIDSystem: HIDParameters did not parse\n");
	}
	OSSafeReleaseNULL(o);
	hid->registerService();
	xnu_wasm_input_publish(parent);   /* XNUWasmInput.cpp: GUI input for xnu-inputd */
}
