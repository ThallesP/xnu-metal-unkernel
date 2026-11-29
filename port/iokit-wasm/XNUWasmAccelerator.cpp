/*
 * The Metal device's registry entry. Metal.framework finds GPUs by watching
 * IOServiceMatching("IOAccelerator"), loads the plugin bundle named by the
 * service's MetalPluginName from /Library/GPUBundles and takes
 * MetalPluginClassName (an IOGPUMetalDevice subclass) as the device class.
 * WindowServer aborts after 30 s without one (docs/gui-plan.md, row 6).
 *
 * The plugin is xnulinux's XnuCpuMetal (gpu/xnu-cpu-metal: Metal ->
 * metal2vulkan -> a Vulkan driver, lavapipe on the CPU by default), which runs
 * its work in the calling process: the service is only a registry entry, as
 * xnulinux's kexts/XnuCpuMetal (APSL-2.0) publishes it. Same properties here.
 */
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOKitKeys.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);

/* IOGraphicsFamily's abstract accelerator class (not in this kernel): Metal matches the class name */
class IOAccelerator : public IOService
{
	OSDeclareAbstractStructors(IOAccelerator);
};
OSDefineMetaClassAndAbstractStructors(IOAccelerator, IOService);

class XNUWasmAccelerator : public IOAccelerator
{
	OSDeclareDefaultStructors(XNUWasmAccelerator);
};
OSDefineMetaClassAndStructors(XNUWasmAccelerator, IOAccelerator);

extern "C" void
xnu_wasm_accelerator_publish(IOService *parent)
{
	XNUWasmAccelerator *acc = OSTypeAlloc(XNUWasmAccelerator);
	if (acc == NULL || !acc->init() || !acc->attach(parent)) {
		panic("xnu-wasm: cannot create the Metal accelerator");
	}
	acc->setProperty("MetalPluginName", "XnuCpuMetal");
	acc->setProperty("MetalPluginClassName", "XnuCpuMetalDevice");
	acc->setProperty("model", "xnu-wasm Metal (XnuCpuMetal)");
	acc->setProperty(kIOMatchCategoryKey, "IOAccelerator");
	/*
	 * No "Removable" / "SafeEjectRequested": Metal
	 * (-[MTLIOAccelService initWithAcceleratorPort:deviceClass:]) skips a
	 * service on which either is present at all, whatever the value.
	 */
	acc->setProperty("IOUserClientClass", "AGXDeviceUserClient");
	acc->registerService();
	xnu_wasm_log("xnu-wasm: Metal accelerator published (plugin XnuCpuMetal)\n");
}
