/*
 * xnu-wasm machine layer: the device tree iBoot would hand the kernel.
 *
 * XNU's arm code finds CPUs, memory, timeouts and the serial port in Apple's
 * flattened device tree (pexpert/pexpert/device_tree.h). There is no
 * bootloader here, so xnu_wasm_dt_build() writes a small one: a node is
 * { nProperties, nChildren }, then its properties (32-byte name, length,
 * value padded to 4 bytes), then its children.
 */
#include <kern/debug.h>
#include "../include/xnu_wasm_profile.h"   /* the machine identity */
#include <pexpert/device_tree.h>
#include <string.h>

#define DT_MAX_BYTES  (96 * 1024)     /* the NVRAM image (64 KiB) rides in /chosen */
#define DT_MAX_DEPTH  8

static uint8_t dt_buf[DT_MAX_BYTES] __attribute__((aligned(16)));
static uint32_t dt_len;
static uint32_t dt_stack[DT_MAX_DEPTH];   /* offsets of open nodes' headers */
static int dt_depth;

static void dt_prop(const char *name, const void *value, uint32_t len);

/* entropy from the host (crypto.getRandomValues in a browser) */
__attribute__((import_module("xnu_host"), import_name("random_bytes")))
extern void xnu_host_random_bytes(void *buf, unsigned long len);

static void *
dt_reserve(uint32_t n)
{
	if (dt_len + n > DT_MAX_BYTES) {
		panic("xnu-wasm: device tree larger than %d bytes", DT_MAX_BYTES);
	}
	void *p = &dt_buf[dt_len];
	dt_len += n;
	return p;
}

static DeviceTreeNode *
dt_node_at(uint32_t off)
{
	return (DeviceTreeNode *)(void *)&dt_buf[off];
}

static void
dt_begin(const char *name)
{
	if (dt_depth > 0) {
		dt_node_at(dt_stack[dt_depth - 1])->nChildren++;
	}
	if (dt_depth == DT_MAX_DEPTH) {
		panic("xnu-wasm: device tree too deep");
	}
	dt_stack[dt_depth++] = dt_len;
	DeviceTreeNode *n = dt_reserve(sizeof(*n));
	n->nProperties = 0;
	n->nChildren = 0;
	dt_prop("name", name, (uint32_t)strlen(name) + 1);
}

static void
dt_end(void)
{
	dt_depth--;
}

static void
dt_prop(const char *name, const void *value, uint32_t len)
{
	DeviceTreeNode *node = dt_node_at(dt_stack[dt_depth - 1]);
	if (node->nChildren != 0) {
		panic("xnu-wasm: device tree property %s after a child node", name);
	}
	node->nProperties++;
	DeviceTreeNodeProperty *p = dt_reserve(sizeof(*p));
	memset(p->name, 0, sizeof(p->name));
	strlcpy(p->name, name, sizeof(p->name));
	p->length = len;
	uint8_t *v = dt_reserve((len + 3) & ~3u);
	memset(v, 0, (len + 3) & ~3u);
	memcpy(v, value, len);
}

static void
dt_str(const char *name, const char *s)
{
	dt_prop(name, s, (uint32_t)strlen(s) + 1);
}

static void
dt_u32(const char *name, uint32_t v)
{
	dt_prop(name, &v, sizeof(v));
}

static void
dt_u64(const char *name, uint64_t v)
{
	dt_prop(name, &v, sizeof(v));
}

/*
 * An empty Apple CHRP NVRAM image (iokit/Kernel/IONVRAMCHRPHandler.cpp):
 * the "nvram" bank header (with generation and adler32), then a "common"
 * and a "system" partition with no variables.
 */
#define NVRAM_SIZE 0x10000

struct chrp_hdr {
	uint8_t sig, cksum;
	uint16_t len;           /* in 16-byte blocks, header included */
	char name[12];
};

static void
chrp_part(uint8_t *at, uint8_t sig, const char *name, uint32_t bytes)
{
	struct chrp_hdr *h = (struct chrp_hdr *)(void *)at;
	h->sig = sig;
	h->len = (uint16_t)(bytes / 16);
	strlcpy(h->name, name, sizeof(h->name));
	uint16_t sum = h->sig;
	for (const uint8_t *p = (const uint8_t *)&h->len; p < (const uint8_t *)(h + 1); p++) {
		sum += *p;
	}
	while (sum > 0xff) {
		sum = (sum & 0xff) + (sum >> 8);
	}
	h->cksum = (uint8_t)sum;
}

static const uint8_t *
nvram_image(void)
{
	static uint8_t img[NVRAM_SIZE] __attribute__((aligned(16)));
	memset(img, 0, sizeof(img));
	chrp_part(img, 0x5a, "nvram", 32);                     /* + adler, generation, padding */
	chrp_part(img + 32, 0x70, "common", 0x8000 - 32);
	chrp_part(img + 0x8000, 0x70, "system", 0x8000);
	*(uint32_t *)(void *)(img + 20) = 1;                    /* generation */
	uint32_t lo = 1, hi = 0;                                /* adler32 from the generation on */
	for (uint32_t i = 20; i < NVRAM_SIZE; i++) {
		lo = (lo + img[i]) % 65521;
		hi = (hi + lo) % 65521;
	}
	*(uint32_t *)(void *)(img + 16) = (hi << 16) | lo;
	return img;
}

/*
 * Build the tree for a machine with one CPU and `dram_size` bytes of DRAM at
 * `dram_base`. Returns the blob (valid for the kernel's lifetime).
 */
void *
xnu_wasm_dt_build(uint64_t dram_base, uint64_t dram_size, uint64_t rd_base, uint64_t rd_size,
    uint32_t *len_out)
{
	static const char compatible[] = XNU_WASM_COMPATIBLE;   /* sizeof: the last NUL included */

	dt_len = 0;
	dt_depth = 0;

	dt_begin("device-tree");
	dt_prop("compatible", compatible, sizeof(compatible));
	dt_str("model", XNU_WASM_MODEL);
	dt_str("target-type", XNU_WASM_TARGET_TYPE);
	dt_str("manufacturer", XNU_WASM_MANUFACTURER);
	{
		/* IOPlatformSerialNumber: a 32-byte NUL-padded string, as iBoot gives it */
		char serial[32] = XNU_WASM_SERIAL;
		dt_prop("serial-number", serial, sizeof(serial));
	}
	dt_u32("#address-cells", 2);
	dt_u32("#size-cells", 2);

	dt_begin("chosen");
	dt_u64("dram-base", dram_base);
	dt_u64("dram-size", dram_size);
	dt_u32("debug-enabled", 1);
	dt_str("firmware-version", "xnu-wasm");
	dt_str("system-firmware-version", "xnu-wasm");
	/*
	 * The boot volume group (kern.bootuuid, kern.apfsprebootuuid,
	 * kern.bootobjectspath; IOKitBSDInit.cpp reads these): the profile's
	 * synthetic UUID; there is no APFS Preboot volume behind it.
	 */
	dt_str("boot-uuid", XNU_WASM_BOOT_UUID);
	dt_str("apfs-preboot-uuid", XNU_WASM_BOOT_UUID);
	dt_str("associated-volume-group", XNU_WASM_BOOT_UUID);
	dt_str("boot-objects-path", "/" XNU_WASM_BOOT_UUID "/boot/" XNU_WASM_BOOT_MANIFEST_HASH);
	/* IOMFB_bics_daemon takes CFDataGetLength() of it unchecked */
	static const uint8_t osenvironment[XNU_WASM_OSENVIRONMENT_LEN];
	dt_prop("osenvironment", osenvironment, sizeof(osenvironment));
	/* kern_mib.c's device-tree sysctls */
	dt_u32("ephemeral-storage", XNU_WASM_EPHEMERAL);
	dt_u32("use-recovery-securityd", 0);
	/* the platform UUID (IOPlatformExpertDevice::generatePlatformUUID hashes
	 * these two): without it the IOPlatformUUID resource is never published
	 * and gethostuuid(2) with no timeout waits forever (configd did) */
	dt_u64("unique-chip-id", XNU_WASM_ECID);
	dt_u32("chip-id", XNU_WASM_CHIP_ID);
	/*
	 * Boot security facts libimage4 (kmutil, softwareupdate, installers)
	 * reads from here: a hash method it knows, else it panics ("non-sensical
	 * crypto hash method"). Values describe a development, non-secure boot.
	 */
	dt_str("crypto-hash-method", "sha2-384");
	dt_u32("board-id", XNU_WASM_BOARD_ID);
	dt_u32("security-domain", 0);
	dt_u32("certificate-production-status", 0);
	dt_u32("effective-production-status-ap", 0);
	dt_u32("effective-security-mode-ap", 0);
	dt_u32("secure-boot", 0);
	/* NVRAM: one 64 KiB bank, handed over like iBoot's proxy data */
	dt_u32("nvram-bank-size", NVRAM_SIZE);
	dt_u32("nvram-bank-count", 1);
	dt_u32("nvram-current-bank", 0);
	dt_prop("nvram-proxy-data", nvram_image(), NVRAM_SIZE);
	{
		uint8_t seed[256];  /* PE_get_random_seed(): early_random takes 4 * SEED_SIZE (xnu-12377.121; 12377.1.9 read 64) */
		xnu_host_random_bytes(seed, sizeof(seed));
		dt_prop("random-seed", seed, sizeof(seed));
	}
	/*
	 * Local boot policy, which csr_bootstrap() assumes iBoot always provides
	 * (it reads lp-sip1 through an entry only set when /chosen/asmb exists).
	 * lp-sip0: the SIP configuration, here 0x67 = what `csrutil disable`
	 * writes (untrusted kexts, unrestricted FS, task_for_pid, DTrace, NVRAM):
	 * a user-supplied system disk is an unsealed copy whose files lost SIP's
	 * restricted flag (the shared cache must otherwise be SF_RESTRICTED,
	 * vm_unix.c), and xnulinux's Metal stack needs CSR_ALLOW_UNRESTRICTED_FS
	 * for /Library/GPUBundles. lp-sip1: allow an unauthenticated (unsealed)
	 * root volume.
	 */
	if (rd_size) {
		/* IOFindBSDRoot() turns /chosen/memory-map RAMDisk into /dev/md0 */
		uint64_t rd[2] = { rd_base, rd_size };
		dt_begin("memory-map");
		dt_prop("RAMDisk", rd, sizeof(rd));
		dt_end();
	}
	dt_begin("asmb");
	dt_u64("lp-sip0", 0x67);
	dt_u32("lp-sip1", 1);
	dt_end();
	/*
	 * libimage4's dylib initializer (_darwin_el0_init) panics without
	 * IODeviceTree:/chosen/manifest-properties and IODeviceTree:/product
	 * (kmutil, warmd and others that link it brk'd at start). On a Mac this
	 * node holds the boot manifest's properties, here placeholders.
	 */
	dt_begin("manifest-properties");
	dt_u64("esdm", 0);
	dt_end();
	dt_end();

	/* the product description System Information / MobileGestalt read; libimage4 needs the node */
	dt_begin("product");
	dt_str("product-name", XNU_WASM_PRODUCT_NAME);
	dt_str("product-description", XNU_WASM_PRODUCT_NAME);
	dt_str("product-soc-name", "Apple Virtual Machine");
	dt_str("unique-model", XNU_WASM_MODEL);
	/* MobileGestalt ProductTypeDescForAnalytics: apsd puts it in a dictionary unchecked */
	dt_str("sub-product-type", XNU_WASM_MODEL);
	dt_str("compatible-device-fallback", XNU_WASM_MODEL);
	dt_end();

	/*
	 * IODTGetDefault() and PE_get_default() read /defaults: kern.hv_vmm_present
	 * (hvg_sysctl.c), and sleep-disabled, which IOPMrootDomain takes as "no idle
	 * or demand system sleep" (checkSystemSleepAllowed; test_sleep_in_vm undoes it)
	 */
	dt_begin("defaults");
	dt_u32("vmm-present", XNU_WASM_VMM_PRESENT);
	dt_u32("sleep-disabled", XNU_WASM_SLEEP_DISABLED);
	dt_end();

	/* NVRAM variables (IODTNVRAM publishes /options); none persist yet */
	dt_begin("options");
	dt_end();

	dt_begin("cpus");
	dt_u32("#address-cells", 1);
	dt_u32("#size-cells", 0);
	dt_begin("cpu0");
	dt_str("device_type", "cpu");
	dt_u32("reg", 0);                 /* MPIDR_EL1 affinity (see sysregs.mjs) */
	dt_u32("cpu-id", 0);
	dt_str("state", "running");       /* ml_is_boot_cpu() */
	/* pe_identify_machine(): the 24 MHz counter the host provides (CNTFRQ_EL0) */
	dt_u32("timebase-frequency", 24000000);
	dt_u32("bus-frequency", 24000000);
	dt_u32("clock-frequency", 1000000000);
	dt_end();
#if XNU_WASM_SMP
	{
		extern uint32_t xnu_wasm_ncpus;
		extern int snprintf(char *, size_t, const char *, ...) __printflike(3, 4);
		for (uint32_t i = 1; i < xnu_wasm_ncpus; i++) {
			char node[8];
			snprintf(node, sizeof(node), "cpu%u", i);
			dt_begin(node);
			dt_str("device_type", "cpu");
			dt_u32("reg", i);               /* MPIDR_EL1 affinity */
			dt_u32("cpu-id", i);
			dt_str("state", "waiting");
			dt_u32("timebase-frequency", 24000000);
			dt_u32("bus-frequency", 24000000);
			dt_u32("clock-frequency", 1000000000);
			dt_end();
		}
	}
#endif
	dt_end();

	/*
	 * The SoC node. pe_identify_machine() needs it to exist; nothing behind it
	 * is real hardware. Its "physical" base lies above the 8 GiB of linear
	 * memory the kernel may use, so any MMIO access traps instead of
	 * scribbling on memory.
	 */
	dt_begin("arm-io");
	dt_str("device_type", "xnu-wasm-io");
	{
		uint64_t ranges[3] = { 0, 0x200000000ULL, 0x10000000ULL };   /* child, parent (soc base), size */
		dt_prop("ranges", ranges, sizeof(ranges));
	}
	/* the display (port/iokit-wasm/XNUWasmDisplay.cpp): IOMobileFramebuffer.framework
	 * counts a paravirtual GPU child here, then waits for its AppleParavirtGPU's displays */
	dt_begin("gpu");
	{
		static const char gpu_compat[] = "paravirtualizedgraphics,gpu";
		dt_prop("compatible", gpu_compat, sizeof(gpu_compat));
	}
	dt_str("device_type", "paravirtualizedgraphics");
	dt_end();
	dt_end();

	dt_end();   /* device-tree */

	*len_out = dt_len;
	return dt_buf;
}

/* Lookups the early boot code does; run once after SecureDTInit(). */
void
xnu_wasm_dt_dump(const char *when)
{
	extern void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
	const uint32_t *w = (const uint32_t *)(const void *)dt_buf;
	xnu_wasm_log("  dt@%p %s: %08x %08x %.8s\n", dt_buf, when, w[0], w[1], (const char *)&w[2]);
}

void
xnu_wasm_dt_selftest(void)
{
	extern void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
	static const char *paths[] = { "/", "/chosen", "/cpus", "/cpus/cpu0", "/chosen/asmb", "/chosen/manifest-properties", "/nope" };
	for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
		DTEntry e = (DTEntry)(uintptr_t)0x1234;
		int r = SecureDTLookupEntry(NULL, paths[i], &e);
		xnu_wasm_log("  dt %-28s -> %d %p\n", paths[i], r, (const void *)e);
		if (r == kSuccess) {
			const void *v; unsigned int sz = 0;
			r = SecureDTGetProperty(e, "name", &v, &sz);
			xnu_wasm_log("     name -> %d %s (%u)\n", r, r == kSuccess ? (const char *)v : "-", sz);
		}
	}
}
