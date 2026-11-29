/*
 * The host network interface: en0, an Ethernet ifnet whose frames go to the
 * host and come back from it (xnu_host.net_*). The host terminates them with
 * a user-mode stack (unkernel's slirp-lite, host/net.mjs: ARP, DHCP, DNS,
 * TCP/UDP to real sockets in Node or to a Wisp proxy in the browser), on the
 * 10.0.2.0/24 subnet: gateway 10.0.2.2, DNS 10.0.2.3, this machine 10.0.2.15.
 *
 * Modelled on bsd/net/if_fake.c (feth) in BSD mode: legacy output model, the
 * ether_* demux/framer. Received frames are polled by a kernel thread (every
 * millisecond of virtual time; the host has no interrupt for them yet).
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/mbuf.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <net/if.h>
#include <net/if_var.h>
#include <net/if_types.h>
#include <net/if_dl.h>
#include <net/if_ether.h>
#include <net/ethernet.h>
#include <net/kpi_interface.h>
#include <net/bpf.h>
#include <net/if_media.h>
#include <sys/kern_event.h>
#include <kern/thread.h>
#include <kern/startup.h>
#include <kern/clock.h>
#include <sys/proc.h>
#include <pexpert/pexpert.h>

#define HOST(name) __attribute__((import_module("xnu_host"), import_name(#name)))
HOST(net_mac) extern int xnu_host_net_mac(uint8_t mac[6]);                 /* 1: there is a network */
HOST(net_send) extern void xnu_host_net_send(const void *frame, size_t len);
HOST(net_recv) extern size_t xnu_host_net_recv(void *frame, size_t max);    /* 0: none waiting */

extern errno_t ether_demux(ifnet_t, mbuf_t, char *, protocol_family_t *);
extern errno_t ether_add_proto(ifnet_t, protocol_family_t, const struct ifnet_demux_desc *, u_int32_t);
extern errno_t ether_del_proto(ifnet_t, protocol_family_t);
extern errno_t ether_check_multi(ifnet_t, const struct sockaddr *);
extern errno_t ether_frameout_extended(ifnet_t, mbuf_t *, const struct sockaddr *, IFNET_LLADDR_T, IFNET_FRAME_TYPE_T, u_int32_t *, u_int32_t *);
extern struct ifnet *lo_ifp;

#define WASM_NET_MTU 1500
static ifnet_t wasm_ifp;
static uint8_t wasm_net_tx[ETHER_HDR_LEN + WASM_NET_MTU + 64];
static uint8_t wasm_net_rx[ETHER_HDR_LEN + WASM_NET_MTU + 64];
static uint64_t wasm_net_rx_count, wasm_net_tx_count;
static uint64_t wasm_net_poll_abs;
static int wasm_net_trace;   /* boot-arg wasm_net_trace=1 */   /* the poll interval in absolute time */

static errno_t
wasm_net_output(ifnet_t ifp, mbuf_t m)
{
	while (m != NULL) {
		mbuf_t next = mbuf_nextpkt(m);
		mbuf_setnextpkt(m, NULL);
		size_t len = mbuf_pkthdr_len(m);
		if (wasm_net_trace) {
			printf("xnu-wasm: en0: output %zu bytes (copy %d)\n", len, len <= sizeof(wasm_net_tx) ? mbuf_copydata(m, 0, len, wasm_net_tx) : -1);
		}
		if (len <= sizeof(wasm_net_tx) && mbuf_copydata(m, 0, len, wasm_net_tx) == 0) {
			xnu_host_net_send(wasm_net_tx, len);
			ifnet_stat_increment_out(ifp, 1, (u_int32_t)len, 0);
			wasm_net_tx_count++;
		} else {
			ifnet_stat_increment_out(ifp, 0, 0, 1);
		}
		mbuf_freem(m);
		m = next;
	}
	return 0;
}

/*
 * The link is always up (the host is the other end). configd's
 * KernelEventMonitor and IPConfiguration read it with SIOCGIFMEDIA and wait for
 * KEV_DL_LINK_ON: without them multi-user's DHCP stopped at "status = 'media
 * inactive'" (as bsd/net/if_fake.c does it).
 */
#define WASM_NET_MEDIA (IFM_ETHER | IFM_1000_T | IFM_FDX)
static int wasm_net_media_list[] = { WASM_NET_MEDIA };

static errno_t
wasm_net_ioctl(ifnet_t ifp, u_long cmd, void *data)
{
	switch (cmd) {
	case SIOCSIFADDR:
		ifnet_set_flags(ifp, IFF_UP | IFF_RUNNING, IFF_UP | IFF_RUNNING);
		return 0;
	case SIOCSIFFLAGS:
	case SIOCADDMULTI:
	case SIOCDELMULTI:
		return 0;
	case SIOCGIFMEDIA32:
	case SIOCGIFMEDIA64: {
		struct ifmediareq32 *ifmr = (struct ifmediareq32 *)data;
		user_addr_t ulist = (cmd == SIOCGIFMEDIA64) ? ((struct ifmediareq64 *)data)->ifmu_ulist :
		    CAST_USER_ADDR_T(((struct ifmediareq32 *)data)->ifmu_ulist);
		int count = ifmr->ifm_count;
		ifmr->ifm_current = WASM_NET_MEDIA;
		ifmr->ifm_active = WASM_NET_MEDIA;
		ifmr->ifm_mask = 0;
		ifmr->ifm_status = IFM_AVALID | IFM_ACTIVE;
		ifmr->ifm_count = 1;
		if (ulist != USER_ADDR_NULL && count > 0) {
			return copyout(wasm_net_media_list, ulist, sizeof(wasm_net_media_list));
		}
		return 0;
	}
	case SIOCGIFDEVMTU: {
		struct ifreq *ifr = (struct ifreq *)data;
		ifr->ifr_devmtu.ifdm_current = ifnet_mtu(ifp);
		ifr->ifr_devmtu.ifdm_max = WASM_NET_MTU;
		ifr->ifr_devmtu.ifdm_min = IF_MINMTU;
		return 0;
	}
	default:
		return EOPNOTSUPP;
	}
}

static void
wasm_net_link_event(ifnet_t ifp, u_int32_t code)
{
	struct event {
		u_int32_t ifnet_family;
		u_int32_t unit;
		char if_name[IFNAMSIZ];
	};
	_Alignas(struct kern_event_msg) char message[sizeof(struct kern_event_msg) + sizeof(struct event)] = { 0 };
	struct kern_event_msg *header = (struct kern_event_msg *)message;
	struct event *ev = (struct event *)(message + offsetof(struct kern_event_msg, event_data));
	header->total_size = sizeof(message);
	header->vendor_code = KEV_VENDOR_APPLE;
	header->kev_class = KEV_NETWORK_CLASS;
	header->kev_subclass = KEV_DL_SUBCLASS;
	header->event_code = code;
	ev->ifnet_family = ifnet_family(ifp);
	ev->unit = (u_int32_t)ifnet_unit(ifp);
	strlcpy(ev->if_name, ifnet_name(ifp), IFNAMSIZ);
	ifnet_event(ifp, header);
}

static void
wasm_net_rx_poll(void)
{
	size_t n;
	while ((n = xnu_host_net_recv(wasm_net_rx, sizeof(wasm_net_rx))) > 0) {
		if (n < ETHER_HDR_LEN) {
			continue;
		}
		mbuf_t m = NULL;
		unsigned int one = 1;   /* one buffer: the header split below works on the first mbuf */
		if (mbuf_allocpacket(MBUF_WAITOK, n, &one, &m) != 0) {
			ifnet_stat_increment_in(wasm_ifp, 0, 0, 1);
			continue;
		}
		mbuf_copyback(m, 0, n, wasm_net_rx, MBUF_WAITOK);
		mbuf_pkthdr_setrcvif(m, wasm_ifp);
		/* the Ethernet header is the frame header, the payload follows (ifnet_input's contract) */
		mbuf_pkthdr_setheader(m, mbuf_data(m));
		mbuf_setdata(m, (char *)mbuf_data(m) + ETHER_HDR_LEN, mbuf_len(m) - ETHER_HDR_LEN);
		mbuf_pkthdr_setlen(m, n - ETHER_HDR_LEN);
		struct ifnet_stat_increment_param st = { .packets_in = 1, .bytes_in = (u_int32_t)n };
		ifnet_input(wasm_ifp, m, &st);
		wasm_net_rx_count++;
	}
}

static void
wasm_net_thread(void *arg __unused, wait_result_t wr __unused)
{
	uint8_t mac[ETHER_ADDR_LEN];
	if (!xnu_host_net_mac(mac)) {
		return;   /* no network: thread_terminate by returning */
	}
	while (lo_ifp == NULL) {   /* the network stack is up once loopback is */
		delay(10000);
	}
	struct ifnet_init_eparams init;
	bzero(&init, sizeof(init));
	init.ver = IFNET_INIT_CURRENT_VERSION;
	init.len = sizeof(init);
	init.flags = IFNET_INIT_LEGACY | IFNET_INIT_NX_NOAUTO;
	init.output = wasm_net_output;
	init.uniqueid = "xnu-wasm-en0";
	init.uniqueid_len = sizeof("xnu-wasm-en0") - 1;
	init.name = "en";
	init.unit = 0;
	init.family = IFNET_FAMILY_ETHERNET;
	init.type = IFT_ETHER;
	init.demux = ether_demux;
	init.add_proto = ether_add_proto;
	init.del_proto = ether_del_proto;
	init.check_multi = ether_check_multi;
	init.framer_extended = ether_frameout_extended;
	init.ioctl = wasm_net_ioctl;
	init.broadcast_addr = etherbroadcastaddr;
	init.broadcast_len = ETHER_ADDR_LEN;
	errno_t error = ifnet_allocate_extended(&init, &wasm_ifp);
	if (error == 0) {
		ifnet_set_mtu(wasm_ifp, WASM_NET_MTU);
		ifnet_set_flags(wasm_ifp, IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST | IFF_RUNNING, 0xffff);
		/* the link address sets if_addrlen (dlil's ifnet_attach), which ifnet_set_lladdr checks */
		struct sockaddr_dl sdl;
		bzero(&sdl, sizeof(sdl));
		sdl.sdl_len = sizeof(sdl);
		sdl.sdl_family = AF_LINK;
		sdl.sdl_type = IFT_ETHER;
		sdl.sdl_alen = ETHER_ADDR_LEN;
		bcopy(mac, LLADDR(&sdl), ETHER_ADDR_LEN);
		error = ifnet_attach(wasm_ifp, &sdl);
	}
	if (error != 0) {
		printf("xnu-wasm: en0: attach failed (%d)\n", error);
		return;
	}
	error = ifnet_set_lladdr(wasm_ifp, mac, sizeof(mac));
	if (error != 0) {
		printf("xnu-wasm: en0: ifnet_set_lladdr failed (%d)\n", error);
	}
	bpfattach(wasm_ifp, DLT_EN10MB, sizeof(struct ether_header));
	wasm_net_link_event(wasm_ifp, KEV_DL_LINK_ON);
	nanoseconds_to_absolutetime(NSEC_PER_MSEC, &wasm_net_poll_abs);
	PE_parse_boot_argn("wasm_net_trace", &wasm_net_trace, sizeof(wasm_net_trace));
	printf("xnu-wasm: en0: host network, %02x:%02x:%02x:%02x:%02x:%02x\n",
	    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	for (;;) {
		wasm_net_rx_poll();
		(void)msleep1(&wasm_net_rx_count, NULL, PZERO, "wasm_net", mach_absolute_time() + wasm_net_poll_abs);   /* deadline */
	}
}

static void
wasm_net_start(void)
{
	thread_t th;
	if (kernel_thread_start(wasm_net_thread, NULL, &th) == KERN_SUCCESS) {
		thread_deallocate(th);
	}
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_net_start);
