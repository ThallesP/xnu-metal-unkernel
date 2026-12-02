/*
 * The wasm machine's IOKit platform drivers, built into the kernel (Apple
 * machines get theirs from closed platform kexts):
 *
 *   XNUWasmPlatform      the platform expert. An IODTPlatformExpert: the
 *                        device tree (port/osfmk-wasm/wasm_dt.c) becomes
 *                        IOPlatformDevice nubs, /cpus included. Matched on
 *                        the root's "compatible" (AppleVirtualPlatformARM,
 *                        port/include/xnu_wasm_profile.h) through
 *                        gIOKernelConfigTables (iokit/KernelConfigTables.cpp).
 *                        IODTPlatformExpert's names come from the device
 *                        tree: hw.target = compatible[0], hw.product/model =
 *                        "model".
 *   XNUWasmInterrupts    the interrupt controller behind XNU's
 *                        PassthruInterruptController (the CPU's IRQ line):
 *                        host devices raise interrupts here.
 *   XNUWasmPMGR          power manager: CPU cores and clusters are always on.
 *
 * With these, XNU's own CPU bring-up (iokit/Kernel/arm/AppleARMSMP.cpp:
 * cpu_boot_thread, ml_processor_register, processor_boot) runs unmodified.
 */
#include "../include/xnu_wasm_halt.h"
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOInterruptController.h>
#include <IOKit/IOPMGR.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSSharedPtr.h>

#if XNU_WASM_SMP
extern "C" {
#include "../smp/xnu_smp.h"
extern void xnu_wasm_cpu_start(uint32_t cpu);
}
#endif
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
#if XNU_WASM_SMP
	(void)entry_pa;
	xnu_wasm_cpu_start(cpu_id);
#else
	panic("xnu-wasm: one CPU; asked to start CPU %u at 0x%llx", cpu_id, entry_pa);
#endif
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
#if XNU_WASM_SMP
	static constexpr int kSources = 32 + 3 * XNU_SMP_MAX_CPUS;      /* the other CPUs' IPI, PMI, deferred IPI from 32 on */
	/* vector of a CPU's pending bit: bits 0-2 are its own IPI, PMI, deferred IPI, the rest (CPU 0 only) the devices */
	static int vectorOf(unsigned int cpu, int bit) { return cpu == 0 ? bit : 32 + 3 * (int)cpu + bit; }
#else
	static constexpr int kSources = 32;
#endif

	bool init(void) APPLE_KEXT_OVERRIDE;
	IOReturn getInterruptType(IOService *nub, int source, int *interruptType) APPLE_KEXT_OVERRIDE;
	IOReturn handleInterrupt(void *refCon, IOService *nub, int source) APPLE_KEXT_OVERRIDE;
	void sendIPI(unsigned int cpu_id, bool deferred) APPLE_KEXT_OVERRIDE;
	void cancelDeferredIPI(unsigned int cpu_id) APPLE_KEXT_OVERRIDE;
	void raise(int source);

	/* sources: the CPU's IPI (0), PMI (1), deferred IPI (2), then devices */
	static constexpr int kIPI = 0, kPMI = 1, kDeferredIPI = 2, kFirstDevice = 3;
	static const OSSymbol *name;

#if XNU_WASM_SMP
	/* under the kernel lock, like everything here; a device's source goes to CPU 0 */
	uint32_t pendingOf[XNU_SMP_MAX_CPUS];
	void raiseOn(unsigned int cpu, int bit, uint32_t irq);
#else
	uint32_t pending;
#endif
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
#if XNU_WASM_SMP
	bzero(pendingOf, sizeof(pendingOf));
#else
	pending = 0;
#endif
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
#if XNU_WASM_SMP
	unsigned int self = xnu_smp_self();
	(void)xnu_smp_take(XNU_SMP_IPI | XNU_SMP_IPI_DEFER | XNU_SMP_DEVICE);
	uint32_t p = pendingOf[self];
	pendingOf[self] = 0;
#else
	uint32_t p = __atomic_exchange_n(&pending, 0, __ATOMIC_ACQ_REL);
	(void)xnu_host_irq_set(0);
#endif
	for (int i = 0; i < kSources && p; i++, p >>= 1) {
#if XNU_WASM_SMP
		IOInterruptVector *v = &vectors[vectorOf(self, i)];
#else
		IOInterruptVector *v = &vectors[i];
#endif
		if ((p & 1) && v->interruptRegistered && !v->interruptDisabledSoft) {
			xnu_wasm_call_handler4((void *)v->handler, v->target, v->refCon, v->nub, v->source);
		}
	}
	return kIOReturnSuccess;
}

#if XNU_WASM_SMP
void
XNUWasmInterrupts::raiseOn(unsigned int cpu, int bit, uint32_t irq)
{
	pendingOf[cpu] |= 1u << bit;
	xnu_smp_raise(cpu, irq);
	if (cpu == xnu_smp_self()) {
		xnu_wasm_interrupt_check();     /* unmasked: taken now, as on hardware */
	}
}

void
XNUWasmInterrupts::raise(int source)
{
	raiseOn(0, source, XNU_SMP_DEVICE);
}

void
XNUWasmInterrupts::sendIPI(unsigned int cpu_id, bool deferred)
{
	raiseOn(cpu_id, deferred ? kDeferredIPI : kIPI, deferred ? XNU_SMP_IPI_DEFER : XNU_SMP_IPI);
}

void
XNUWasmInterrupts::cancelDeferredIPI(unsigned int cpu_id)
{
	pendingOf[cpu_id] &= ~(1u << kDeferredIPI);
	/* its word keeps the bit: a spurious interrupt finds nothing pending */
}
#else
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
#endif /* XNU_WASM_SMP */

/* ---- platform expert ---- */

class XNUWasmPlatform : public IODTPlatformExpert
{
	OSDeclareDefaultStructors(XNUWasmPlatform);
public:
	bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
	IOService *createNub(IORegistryEntry *from) APPLE_KEXT_OVERRIDE;
	int haltRestart(unsigned int type) APPLE_KEXT_OVERRIDE;
	/* the real-time clock: the host's time of day */
	void getUTCTimeOfDay(clock_sec_t *secs, clock_nsec_t *nsecs) APPLE_KEXT_OVERRIDE;
	void setUTCTimeOfDay(clock_sec_t secs, clock_nsec_t nsecs) APPLE_KEXT_OVERRIDE;
	long getGMTTimeOfDay(void) APPLE_KEXT_OVERRIDE;
	void setGMTTimeOfDay(long secs) APPLE_KEXT_OVERRIDE;
	/* device-tree nodes to drop / not to publish as top-level nubs */
	const char *deleteList(void) APPLE_KEXT_OVERRIDE { return "('packages')"; }
	const char *excludeList(void) APPLE_KEXT_OVERRIDE { return "('chosen', 'memory', 'options', 'aliases', 'cpus')"; }
};

OSDefineMetaClassAndStructors(XNUWasmPlatform, IODTPlatformExpert);

/* ---- network stack ----
 * configd's InterfaceNamer waits for an IOKit service of class
 * "IONetworkStack" (IONetworkingFamily, not in this kernel) and opens it to
 * name interfaces (IOConnectSetCFProperties: register this IONetworkInterface
 * with a unit). Until it has a connection it never reports the registry
 * quiet, and configd's KernelEventMonitor, IPMonitor and IPConfiguration
 * wait on that: no interface state, no DHCP, no DNS. en0 is a BSD interface
 * already named (port/bsd-wasm/wasm_net.c) with no IOKit object to name, so
 * the commands are accepted and nothing is done. */
class IONetworkStack : public IOService
{
	OSDeclareDefaultStructors(IONetworkStack);
public:
	IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(IONetworkStack, IOService);

class XNUWasmNetworkStackUserClient : public IOUserClient
{
	OSDeclareDefaultStructors(XNUWasmNetworkStackUserClient);
public:
	IOReturn setProperties(OSObject *properties) APPLE_KEXT_OVERRIDE { return kIOReturnSuccess; }
	IOReturn clientClose(void) APPLE_KEXT_OVERRIDE { terminate(); return kIOReturnSuccess; }
};
OSDefineMetaClassAndStructors(XNUWasmNetworkStackUserClient, IOUserClient);

IOReturn
IONetworkStack::newUserClient(task_t owningTask, void *securityID, UInt32 type, IOUserClient **handler)
{
	XNUWasmNetworkStackUserClient *uc = new XNUWasmNetworkStackUserClient;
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

/* the GUI's services (WindowServer, CoreAnimation) */
extern "C" void xnu_wasm_iosurface_publish(IOService *parent);
extern "C" void xnu_wasm_display_publish(IOService *parent);
extern "C" void xnu_wasm_hid_publish(IOService *parent);
extern "C" void xnu_wasm_gpu_publish(IOService *parent);
extern "C" void xnu_wasm_ethernet_publish(IOService *parent);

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
	make_child<IONetworkStack>(this);
	xnu_wasm_ethernet_publish(this);     /* XNUWasmEthernet.cpp: en0 for configd */
	xnu_wasm_iosurface_publish(this);     /* XNUWasmIOSurface.cpp */
	xnu_wasm_display_publish(this);       /* XNUWasmDisplay.cpp */
	xnu_wasm_hid_publish(this);           /* port/hid-wasm/XNUWasmHID.cpp: IOHIDFamily personalities, the host keyboard and pointer */
	xnu_wasm_gpu_publish(this);           /* XNUWasmGPU.cpp: the host GPU, when the host has one */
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
#if XNU_WASM_SMP
			OSData *reg = OSDynamicCast(OSData, from->getProperty("reg"));
			uint32_t cpu = reg ? *(const uint32_t *)reg->getBytesNoCopy() : 0;
			uint32_t source = (uint32_t)XNUWasmInterrupts::vectorOf(cpu, (int)src);
			OSData *d = OSData::withBytes(&source, sizeof(source));
#else
			OSData *d = OSData::withBytes(&src, sizeof(src));
#endif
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

__attribute__((import_module("xnu_host"), import_name("utc_ns")))
extern "C" uint64_t xnu_host_utc_ns(void);   /* nanoseconds since 1970 */
static int64_t gWasmUTCOffsetNs;              /* settimeofday: kept as an offset from the host */

void
XNUWasmPlatform::getUTCTimeOfDay(clock_sec_t *secs, clock_nsec_t *nsecs)
{
	uint64_t ns = xnu_host_utc_ns() + gWasmUTCOffsetNs;
	*secs = (clock_sec_t)(ns / NSEC_PER_SEC);
	*nsecs = (clock_nsec_t)(ns % NSEC_PER_SEC);
}

void
XNUWasmPlatform::setUTCTimeOfDay(clock_sec_t secs, clock_nsec_t nsecs)
{
	gWasmUTCOffsetNs = (int64_t)((uint64_t)secs * NSEC_PER_SEC + nsecs) - (int64_t)xnu_host_utc_ns();
}

long
XNUWasmPlatform::getGMTTimeOfDay(void)
{
	clock_sec_t secs;
	clock_nsec_t nsecs;
	getUTCTimeOfDay(&secs, &nsecs);
	return (long)secs;
}

void
XNUWasmPlatform::setGMTTimeOfDay(long secs)
{
	setUTCTimeOfDay((clock_sec_t)secs, 0);
}

int
XNUWasmPlatform::haltRestart(unsigned int type)
{
	switch (type) {
	case kPEHaltCPU:
	case kPEUPSDelayHaltCPU:
		xnu_wasm_halt(XNU_WASM_HALT_POWEROFF);
	case kPERestartCPU:
		xnu_wasm_halt(XNU_WASM_HALT_RESTART);
	default:
		/* the panic callouts (kPEPanic*): nothing to do here; the host reports the trap */
		return 0;
	}
}

/* host device interrupts: xnu_host -> here (later: console, disk) */
extern "C" void
xnu_wasm_raise_irq(int source)
{
	if (gWasmInterrupts != NULL) {
		gWasmInterrupts->raise(source);
	}
}
