/*
 * The wasm machine's IOKit platform drivers, built into the kernel (Apple
 * machines get theirs from closed platform kexts):
 *
 *   XNUWasmPlatform      the platform expert. An IODTPlatformExpert: the
 *                        device tree (port/osfmk-wasm/wasm_dt.c) becomes
 *                        IOPlatformDevice nubs, /cpus included. Matched on
 *                        the root's "compatible" = "xnu-wasm" through
 *                        gIOKernelConfigTables (iokit/KernelConfigTables.cpp).
 *   XNUWasmInterrupts    the interrupt controller behind XNU's
 *                        PassthruInterruptController (the CPU's IRQ line):
 *                        host devices raise interrupts here.
 *   XNUWasmPMGR          power manager: CPU cores and clusters are always on.
 *
 * With these, XNU's own CPU bring-up (iokit/Kernel/arm/AppleARMSMP.cpp:
 * cpu_boot_thread, ml_processor_register, processor_boot) runs unmodified.
 */
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOInterruptController.h>
#include <IOKit/IOPMGR.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSSharedPtr.h>

extern "C" void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern "C" void xnu_wasm_interrupt_check(void);
extern "C" void xnu_wasm_call_handler4(void *fn, void *a, void *b, void *c, int d);
__attribute__((import_module("xnu_host"), import_name("irq_set")))
extern "C" int xnu_host_irq_set(int level);

/* ---- power manager ---- */

class XNUWasmPMGR : public IOPMGR
{
	OSDeclareDefaultStructors(XNUWasmPMGR);
public:
	void enableCPUCore(unsigned int cpu_id, uint64_t entry_pa) APPLE_KEXT_OVERRIDE;
	void enableCPUCore(unsigned int cpu_id) APPLE_KEXT_OVERRIDE;
	void disableCPUCore(unsigned int cpu_id) APPLE_KEXT_OVERRIDE {}
	void enableCPUCluster(unsigned int cluster_id) APPLE_KEXT_OVERRIDE {}
	void disableCPUCluster(unsigned int cluster_id) APPLE_KEXT_OVERRIDE {}
	void initCPUIdle(ml_processor_info_t *info) APPLE_KEXT_OVERRIDE {}
	void enterCPUIdle(UInt64 *newIdleTimeoutTicks) APPLE_KEXT_OVERRIDE {}
	void exitCPUIdle(UInt64 *newIdleTimeoutTicks) APPLE_KEXT_OVERRIDE {}
	void updateCPUIdle(UInt64 *newIdleTimeoutTicks) APPLE_KEXT_OVERRIDE {}
};

OSDefineMetaClassAndStructors(XNUWasmPMGR, IOPMGR);

void
XNUWasmPMGR::enableCPUCore(unsigned int cpu_id, uint64_t entry_pa)
{
	panic("xnu-wasm: one CPU; asked to start CPU %u at 0x%llx", cpu_id, entry_pa);
}

void
XNUWasmPMGR::enableCPUCore(unsigned int cpu_id)
{
	enableCPUCore(cpu_id, 0);
}

/* ---- interrupt controller ---- */

class XNUWasmInterrupts : public IOInterruptController
{
	OSDeclareDefaultStructors(XNUWasmInterrupts);
public:
	static constexpr int kSources = 32;

	bool init(void) APPLE_KEXT_OVERRIDE;
	IOReturn getInterruptType(IOService *nub, int source, int *interruptType) APPLE_KEXT_OVERRIDE;
	IOReturn handleInterrupt(void *refCon, IOService *nub, int source) APPLE_KEXT_OVERRIDE;
	void sendIPI(unsigned int cpu_id, bool deferred) APPLE_KEXT_OVERRIDE;
	void cancelDeferredIPI(unsigned int cpu_id) APPLE_KEXT_OVERRIDE;
	void raise(int source);

	/* sources: the CPU's IPI (0), PMI (1), deferred IPI (2), then devices */
	static constexpr int kIPI = 0, kPMI = 1, kDeferredIPI = 2, kFirstDevice = 3;
	static const OSSymbol *name;

	uint32_t pending;
};

OSDefineMetaClassAndStructors(XNUWasmInterrupts, IOInterruptController);

const OSSymbol *XNUWasmInterrupts::name;

static XNUWasmInterrupts *gWasmInterrupts;

/* PassthruInterruptController::externalInterrupt() -> here, for every IRQ */
static void
wasm_irq_handler(void *target, void *refCon, IOService *nub, int source)
{
	((XNUWasmInterrupts *)target)->handleInterrupt(refCon, nub, source);
}

/* AppleARMSMP's cpu_boot_thread creates the passthru controller, then waits
 * for its child: register with it once it exists. */
static void
wasm_irq_attach(void *arg, wait_result_t wr __unused)
{
	XNUWasmInterrupts *ic = (XNUWasmInterrupts *)arg;
	IOInterruptController *cpu_ic = IOPlatformExpert::getPlatform()->lookUpInterruptController(
		gPlatformInterruptControllerName);
	cpu_ic->registerInterrupt(ic, 0, ic, (IOInterruptHandler)wasm_irq_handler, NULL);
	xnu_wasm_log("xnu-wasm: interrupt controller attached to the CPU's IRQ line\n");
}

bool
XNUWasmInterrupts::init(void)
{
	if (!IOInterruptController::init()) {
		return false;
	}
	vectors = IONew(IOInterruptVector, kSources);
	if (vectors == NULL) {
		return false;
	}
	bzero(vectors, sizeof(IOInterruptVector) * kSources);
	for (int i = 0; i < kSources; i++) {
		vectors[i].interruptLock = IOLockAlloc();
	}
	pending = 0;
	return true;
}

IOReturn
XNUWasmInterrupts::getInterruptType(IOService *nub __unused, int source __unused, int *interruptType)
{
	if (interruptType == NULL) {
		return kIOReturnBadArgument;
	}
	*interruptType = kIOInterruptTypeLevel;
	return kIOReturnSuccess;
}

IOReturn
XNUWasmInterrupts::handleInterrupt(void *refCon __unused, IOService *nub __unused, int source __unused)
{
	uint32_t p = __atomic_exchange_n(&pending, 0, __ATOMIC_ACQ_REL);
	(void)xnu_host_irq_set(0);
	for (int i = 0; i < kSources && p; i++, p >>= 1) {
		IOInterruptVector *v = &vectors[i];
		if ((p & 1) && v->interruptRegistered && !v->interruptDisabledSoft) {
			xnu_wasm_call_handler4((void *)v->handler, v->target, v->refCon, v->nub, v->source);
		}
	}
	return kIOReturnSuccess;
}

void
XNUWasmInterrupts::raise(int source)
{
	__atomic_fetch_or(&pending, 1u << source, __ATOMIC_ACQ_REL);
	if (xnu_host_irq_set(1)) {
		xnu_wasm_interrupt_check();     /* unmasked: taken now, as on hardware */
	}
}

/* AppleARMSMP (aic_ipis): one CPU, so every IPI is to self */
void
XNUWasmInterrupts::sendIPI(unsigned int cpu_id __unused, bool deferred)
{
	raise(deferred ? kDeferredIPI : kIPI);
}

void
XNUWasmInterrupts::cancelDeferredIPI(unsigned int cpu_id __unused)
{
	__atomic_fetch_and(&pending, ~(1u << kDeferredIPI), __ATOMIC_ACQ_REL);
	if (pending == 0) {
		(void)xnu_host_irq_set(0);
	}
}

/* ---- platform expert ---- */

class XNUWasmPlatform : public IODTPlatformExpert
{
	OSDeclareDefaultStructors(XNUWasmPlatform);
public:
	bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
	IOService *createNub(IORegistryEntry *from) APPLE_KEXT_OVERRIDE;
	bool getMachineName(char *name, int maxLength) APPLE_KEXT_OVERRIDE;
	bool getModelName(char *name, int maxLength) APPLE_KEXT_OVERRIDE;
	int haltRestart(unsigned int type) APPLE_KEXT_OVERRIDE;
	/* device-tree nodes to drop / not to publish as top-level nubs */
	const char *deleteList(void) APPLE_KEXT_OVERRIDE { return "('packages')"; }
	const char *excludeList(void) APPLE_KEXT_OVERRIDE { return "('chosen', 'memory', 'options', 'aliases', 'cpus')"; }
};

OSDefineMetaClassAndStructors(XNUWasmPlatform, IODTPlatformExpert);

template <class T>
static T *
make_child(IOService *parent)
{
	T *s = new T;
	if (s == NULL || !s->init() || !s->attach(parent)) {
		panic("xnu-wasm: platform: cannot create %s", T::metaClass->getClassName());
	}
	s->registerService();
	return s;
}

bool
XNUWasmPlatform::start(IOService *provider)
{
	if (!IODTPlatformExpert::start(provider)) {
		return false;
	}
	make_child<XNUWasmPMGR>(this);
	gWasmInterrupts = make_child<XNUWasmInterrupts>(this);
	XNUWasmInterrupts::name = OSSymbol::withCStringNoCopy("XNUWasmInterrupts");
	registerInterruptController((OSSymbol *)XNUWasmInterrupts::name, gWasmInterrupts);

	thread_t t;
	kernel_thread_start(&wasm_irq_attach, gWasmInterrupts, &t);
	thread_deallocate(t);

	registerService();
	xnu_wasm_log("xnu-wasm: platform expert started\n");
	return true;
}

IOService *
XNUWasmPlatform::createNub(IORegistryEntry *from)
{
	IOService *nub = IODTPlatformExpert::createNub(from);
	OSData *type = OSDynamicCast(OSData, from->getProperty("device_type"));
	if (nub && type && type->isEqualTo("cpu", sizeof("cpu"))) {
		/* AppleARMSMP takes the CPU's IPI, PMI and deferred IPI from three
		 * interrupt sources (the "AIC IPI" configuration): ours */
		OSArray *specs = OSArray::withCapacity(3), *ctrls = OSArray::withCapacity(3);
		for (uint32_t src = 0; src < 3; src++) {
			OSData *d = OSData::withBytes(&src, sizeof(src));
			specs->setObject(d);
			ctrls->setObject(OSSymbol::withCStringNoCopy("XNUWasmInterrupts"));
			OSSafeReleaseNULL(d);
		}
		nub->setProperty(gIOInterruptSpecifiersKey, specs);
		nub->setProperty(gIOInterruptControllersKey, ctrls);
		OSSafeReleaseNULL(specs);
		OSSafeReleaseNULL(ctrls);
	}
	return nub;
}

bool
XNUWasmPlatform::getMachineName(char *name, int maxLength)
{
	strlcpy(name, "xnu-wasm", maxLength);
	return true;
}

bool
XNUWasmPlatform::getModelName(char *name, int maxLength)
{
	strlcpy(name, "xnu-wasm", maxLength);
	return true;
}

int
XNUWasmPlatform::haltRestart(unsigned int type)
{
	panic("xnu-wasm: halt/restart (type %u)", type);
}

/* host device interrupts: xnu_host -> here (later: console, disk) */
extern "C" void
xnu_wasm_raise_irq(int source)
{
	if (gWasmInterrupts != NULL) {
		gWasmInterrupts->raise(source);
	}
}
