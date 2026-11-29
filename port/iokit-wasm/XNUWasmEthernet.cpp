/*
 * en0 in the IOKit registry, as configd expects every network interface to be.
 *
 * en0 itself is a BSD interface (port/bsd-wasm/wasm_net.c). macOS's network
 * configuration finds interfaces through IOKit: SCNetworkInterfaceCopyAll and
 * configd's InterfaceNamer match class "IONetworkInterface" and read, on the
 * interface, IOInterfaceType / IOInterfaceNamePrefix / IOInterfaceUnit /
 * BSD Name / IOBuiltin / IOPrimaryInterface / IOLocation and, on its parent
 * controller, IOMACAddress (configd SCNetworkInterface.c createInterface:
 * interface -> controller -> bus). Without these en0 is invisible to it: no
 * network service, so no DHCP and no DNS configuration ever.
 *
 * The classes carry IONetworkingFamily's names (that family is not in this
 * kernel) and only the properties; packets do not go through them.
 *
 *   XNUWasmPlatform
 *     IOEthernetController "XNUWasmEthernet"   IOMACAddress, IOVendor, IOModel
 *       IOEthernetInterface "en0"              BSD Name en0, type 6 (ethernet), unit 0
 */
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSBoolean.h>

__attribute__((import_module("xnu_host"), import_name("net_mac")))
extern "C" int xnu_host_net_mac(uint8_t mac[6]);   /* 1: there is a network (port/bsd-wasm/wasm_net.c) */

class IONetworkController : public IOService
{
	OSDeclareDefaultStructors(IONetworkController);
};
OSDefineMetaClassAndStructors(IONetworkController, IOService);

class IOEthernetController : public IONetworkController
{
	OSDeclareDefaultStructors(IOEthernetController);
};
OSDefineMetaClassAndStructors(IOEthernetController, IONetworkController);

class IONetworkInterface : public IOService
{
	OSDeclareDefaultStructors(IONetworkInterface);
};
OSDefineMetaClassAndStructors(IONetworkInterface, IOService);

class IOEthernetInterface : public IONetworkInterface
{
	OSDeclareDefaultStructors(IOEthernetInterface);
};
OSDefineMetaClassAndStructors(IOEthernetInterface, IONetworkInterface);

static void
set_num(IOService *s, const char *key, unsigned long long v, unsigned bits)
{
	OSNumber *n = OSNumber::withNumber(v, bits);
	if (n) {
		s->setProperty(key, n);
		n->release();
	}
}

extern "C" void
xnu_wasm_ethernet_publish(IOService *parent)
{
	uint8_t mac[6];
	if (!xnu_host_net_mac(mac)) {
		return;   /* no network: no en0 (wasm_net.c does not attach one either) */
	}

	IOEthernetController *ctl = new IOEthernetController;
	if (ctl == NULL || !ctl->init() || !ctl->attach(parent)) {
		IOLog("xnu-wasm: ethernet: cannot create the controller\n");
		return;
	}
	ctl->setName("XNUWasmEthernet");
	OSData *m = OSData::withBytes(mac, sizeof(mac));
	ctl->setProperty("IOMACAddress", m);
	m->release();
	ctl->setProperty("IOVendor", "xnu-wasm");
	ctl->setProperty("IOModel", "virtual ethernet");
	set_num(ctl, "IOMaxPacketSize", 1514, 32);
	set_num(ctl, "IOLinkStatus", 3, 32);   /* kIONetworkLinkValid | kIONetworkLinkActive */
	ctl->registerService();

	IOEthernetInterface *ifc = new IOEthernetInterface;
	if (ifc == NULL || !ifc->init() || !ifc->attach(ctl)) {
		IOLog("xnu-wasm: ethernet: cannot create the interface\n");
		return;
	}
	ifc->setName("en0");
	ifc->setProperty("BSD Name", "en0");
	ifc->setProperty("IOInterfaceName", "en0");
	ifc->setProperty("IOInterfaceNamePrefix", "en");
	set_num(ifc, "IOInterfaceUnit", 0, 32);
	set_num(ifc, "IOInterfaceType", 6, 32);   /* IFT_ETHER */
	set_num(ifc, "IOMaxTransferUnit", 1500, 32);
	set_num(ifc, "IOMediaAddressLength", 6, 32);
	set_num(ifc, "IOMediaHeaderLength", 14, 32);
	set_num(ifc, "IOInterfaceFlags", 0x8863, 32);
	ifc->setProperty("IOBuiltin", kOSBooleanTrue);
	ifc->setProperty("IOPrimaryInterface", kOSBooleanTrue);
	ifc->setProperty("IOLocation", "");
	ifc->setProperty("IOInterfaceState", 0x3ULL, 32);
	ifc->registerService();
	IOLog("xnu-wasm: ethernet: en0 published in IOKit (%02x:%02x:%02x:%02x:%02x:%02x)\n",
	    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
