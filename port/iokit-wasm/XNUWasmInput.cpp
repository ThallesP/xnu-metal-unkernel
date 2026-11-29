/*
 * GUI input from the host: keyboard and pointer events from the page (or
 * Node), handed to a guest daemon (tools/guest/xnu-inputd.c) that posts them
 * to WindowServer through Quartz Event Services (CGEventPost). The events
 * themselves are built by Apple's userspace, so no HID event layout has to be
 * guessed in the kernel (IOHIDFamily's IOHIDEvent structs for macOS 26 are
 * not open source).
 *
 * XNUWasmInput (registry name "XNUWasmInput", class match) has a user client
 * (any type) with one method:
 *   selector 0, struct output: up to 64 records of 16 bytes (below); blocks
 *   up to ~1 s until the host has events, then returns what it has (0 bytes
 *   on timeout). The host keeps the queue (host/kernel.mjs input_events).
 *
 * Record (little-endian, web/main.mjs writes them):
 *   u8 type   1 key down, 2 key up (code = macOS virtual key code, flags = modifier bits)
 *             3 pointer at (x, y) (display pixels), 4 button down, 5 button up (code = button),
 *             6 scroll (x, y = wheel deltas in lines * 100)
 *   u8 flags  modifiers: 1 shift, 2 control, 4 option, 8 command, 16 caps lock
 *   u16 code
 *   i32 x, i32 y, i32 reserved
 */
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
__attribute__((import_module("xnu_host"), import_name("input_events")))
extern "C" uint32_t xnu_host_input_events(void *records, uint32_t max);

static constexpr uint32_t kRecordSize = 16, kMaxRecords = 64;

class XNUWasmInput : public IOService
{
	OSDeclareDefaultStructors(XNUWasmInput);
public:
	IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(XNUWasmInput, IOService);

class XNUWasmInputUserClient : public IOUserClient
{
	OSDeclareDefaultStructors(XNUWasmInputUserClient);
public:
	IOReturn clientClose(void) APPLE_KEXT_OVERRIDE { terminate(); return kIOReturnSuccess; }
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
	    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(XNUWasmInputUserClient, IOUserClient);

IOReturn
XNUWasmInput::newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler)
{
	XNUWasmInputUserClient *uc = OSTypeAlloc(XNUWasmInputUserClient);
	if (uc == NULL || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) || !uc->start(this)) {
		if (uc != NULL) {
			uc->detach(this);
			uc->release();
		}
		return kIOReturnNoMemory;
	}
	*handler = uc;
	return kIOReturnSuccess;
}

IOReturn
XNUWasmInputUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *a,
    IOExternalMethodDispatch *, OSObject *, void *)
{
	if (selector != 0) {
		return kIOReturnUnsupported;
	}
	uint32_t max = a->structureOutputSize / kRecordSize;
	if (max > kMaxRecords) {
		max = kMaxRecords;
	}
	if (max == 0 || a->structureOutput == NULL) {
		return kIOReturnBadArgument;
	}
	/* the host has no way to interrupt us: poll it while the daemon waits (8 ms, ~1 s at most) */
	uint32_t n = 0;
	for (int i = 0; i < 125; i++) {
		n = xnu_host_input_events(a->structureOutput, max);
		if (n > 0) {
			break;
		}
		IOSleep(8);
	}
	a->structureOutputSize = n * kRecordSize;
	return kIOReturnSuccess;
}

extern "C" void
xnu_wasm_input_publish(IOService *parent)
{
	XNUWasmInput *in = OSTypeAlloc(XNUWasmInput);
	if (in == NULL || !in->init() || !in->attach(parent)) {
		panic("xnu-wasm: cannot create XNUWasmInput");
	}
	in->setName("XNUWasmInput");
	in->registerService();
}
