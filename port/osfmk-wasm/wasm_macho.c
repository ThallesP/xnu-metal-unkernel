/*
 * The kernel's own Mach-O header, synthesized. XNU reads _mh_execute_header
 * all over (OSKext's fake kernel kext and its UUID, getsegbyname() bounds,
 * backtraces, kernel collections); a wasm module has none. This one describes
 * the image as it sits in linear memory:
 *
 *   __TEXT      [VM_MIN_KERNEL_ADDRESS, __data_end)   wasm data segments
 *                                                     (rodata + data + bss;
 *                                                     code lives in the module)
 *   __DATA      [__data_end, __heap_base)              the boot C stack
 *   __LINKEDIT  [__heap_base, +0)                      empty
 *
 * Filled in by xnu_wasm_macho_init() before anything reads it.
 */
#include <mach/vm_param.h>
#include <mach-o/loader.h>
#include <string.h>

extern char __data_end[], __heap_base[];

struct wasm_kernel_header {
	struct mach_header_64           mh;
	struct segment_command_64       text, data, linkedit;
	struct uuid_command             uuid;
};

/* the symbol XNU declares as kernel_mach_header_t _mh_execute_header */
__attribute__((aligned(16)))
struct wasm_kernel_header wasm_kernel_header __asm__("_mh_execute_header") = {
	.mh = {
		.magic = MH_MAGIC_64,
		.cputype = CPU_TYPE_ARM64,
		.cpusubtype = CPU_SUBTYPE_ARM64E,
		.filetype = MH_EXECUTE,
		.ncmds = 4,
		.sizeofcmds = sizeof(struct wasm_kernel_header) - sizeof(struct mach_header_64),
		.flags = MH_NOUNDEFS | MH_PIE,
	},
	.text = { .cmd = LC_SEGMENT_64, .cmdsize = sizeof(struct segment_command_64), .segname = "__TEXT",
		  .maxprot = VM_PROT_READ | VM_PROT_EXECUTE, .initprot = VM_PROT_READ | VM_PROT_EXECUTE },
	.data = { .cmd = LC_SEGMENT_64, .cmdsize = sizeof(struct segment_command_64), .segname = "__DATA",
		  .maxprot = VM_PROT_READ | VM_PROT_WRITE, .initprot = VM_PROT_READ | VM_PROT_WRITE },
	.linkedit = { .cmd = LC_SEGMENT_64, .cmdsize = sizeof(struct segment_command_64), .segname = "__LINKEDIT",
		      .maxprot = VM_PROT_READ, .initprot = VM_PROT_READ },
	.uuid = { .cmd = LC_UUID, .cmdsize = sizeof(struct uuid_command),
		  /* "xnu-wasm" + a fixed tail; a build id would be better */
		  .uuid = { 'x', 'n', 'u', '-', 'w', 'a', 's', 'm', 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 } },
};

void
xnu_wasm_macho_init(void)
{
	struct wasm_kernel_header *h = &wasm_kernel_header;
	uint64_t text = VM_MIN_KERNEL_ADDRESS, data = (uint64_t)__data_end, end = (uint64_t)__heap_base;

	h->text.vmaddr = text;
	h->text.vmsize = h->text.filesize = data - text;
	h->text.fileoff = 0;
	h->data.vmaddr = data;
	h->data.vmsize = h->data.filesize = end - data;
	h->data.fileoff = data - text;
	h->linkedit.vmaddr = end;
	h->linkedit.fileoff = end - text;
}
