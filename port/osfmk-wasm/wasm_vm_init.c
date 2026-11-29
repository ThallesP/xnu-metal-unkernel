/*
 * xnu-wasm machine layer: the VM bootstrap (arm_vm_init()'s part).
 *
 * arm64 builds kernel page tables, slides the kernel, sets up the physical
 * aperture and computes segment bounds from the kernel's Mach-O header.
 * None of that exists here: kernel addresses are wasm linear-memory
 * addresses, the "physical aperture" is the identity, and the image is
 * whatever wasm-ld laid out below __heap_base. This file sets the globals
 * the machine-independent VM reads, then hands over to wasm_pmap.c.
 */
#include <kern/misc_protos.h>
#include <mach/vm_param.h>
#include <vm/pmap.h>
#include <vm/vm_page_internal.h>
#include <arm/pmap.h>
#include <pexpert/arm64/boot.h>
#include <pexpert/pexpert.h>

extern void xnu_wasm_log(const char *fmt, ...) __printflike(1, 2);
extern void wasm_pmap_bootstrap(vm_offset_t first_free, vm_offset_t dram_end);

/* Physical memory (DRAM) and its identity "aperture". */
/* The page shift that code built against the KPI headers (kexts: HFS)
 * sees as PAGE_SHIFT (mach/arm/vm_param.h); arm64's arm_vm_init.c defines it
 * and arm_init.c sets it. Left 0 (the stub linker's zero-filled default), a
 * kext's PAGE_SIZE is 1. */
SECURITY_READ_ONLY_LATE(int) PAGE_SHIFT_CONST;
unsigned int page_shift_user32; /* page size seen by a 32-bit task (arm_init.c) */
SECURITY_READ_ONLY_LATE(vm_offset_t)  gVirtBase;
SECURITY_READ_ONLY_LATE(vm_offset_t)  gPhysBase;
SECURITY_READ_ONLY_LATE(vm_offset_t)  gPhysSize;
SECURITY_READ_ONLY_LATE(vm_offset_t)  physmap_base;
SECURITY_READ_ONLY_LATE(vm_offset_t)  physmap_end;
SECURITY_READ_ONLY_LATE(vm_offset_t)  static_memory_end;
SECURITY_READ_ONLY_LATE(uint64_t)     gDramBase;
SECURITY_READ_ONLY_LATE(uint64_t)     gDramSize;

vm_size_t mem_size;
uint64_t  max_mem;
uint64_t  max_mem_actual;
uint64_t  mem_actual;
uint64_t  sane_size;

/* The kernel image: wasm-ld's data + bss + shadow stack, [0, __heap_base). */
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_base;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_top;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_stext;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_etext;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_slide;      /* no slide */
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_slid_base;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_slid_top;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kext_base;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kext_top;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_builtinkmod_text;
SECURITY_READ_ONLY_LATE(vm_offset_t) vm_kernel_builtinkmod_text_end;

extern unsigned char __heap_base;
extern unsigned char __data_end;

void
wasm_vm_init(uint64_t memory_limit, boot_args *args)
{
	vm_offset_t image_end = (vm_offset_t)&__heap_base;

	gVirtBase = args->virtBase;
	gPhysBase = args->physBase;
	gDramBase = args->physBase;
	gDramSize = args->memSize;
	gPhysSize = mem_size = ((gPhysBase + args->memSize) & ~PAGE_MASK) - gPhysBase;
	mem_actual = args->memSizeActual ? args->memSizeActual : mem_size;
	if (memory_limit != 0 && memory_limit < mem_size) {
		mem_size = memory_limit;
	}
	max_mem = mem_size;
	max_mem_actual = mem_actual;
	sane_size = mem_size;

	/* code is not in linear memory: text bounds are empty */
	vm_kernel_base = VM_MIN_KERNEL_ADDRESS;
	vm_kernel_top = image_end;
	vm_kernel_stext = vm_kernel_etext = VM_MIN_KERNEL_ADDRESS;
	vm_kernel_slide = 0;
	vm_kernel_slid_base = vm_kernel_base;
	vm_kernel_slid_top = vm_kernel_top;
	vm_kext_base = vm_kext_top = image_end;

	physmap_base = gPhysBase;
	physmap_end = gPhysBase + mem_size;
	static_memory_end = args->topOfKernelData;

	PAGE_SHIFT_CONST = PAGE_MAX_SHIFT;      /* as arm_init.c without -use_hwpagesize */
	page_shift_user32 = PAGE_MAX_SHIFT;
	vm_set_page_size();

	xnu_wasm_log("xnu-wasm: vm: image [0x%lx, 0x%lx), DRAM [0x%llx, 0x%llx), %u-byte pages\n",
	    (unsigned long)VM_MIN_KERNEL_ADDRESS, (unsigned long)image_end,
	    (unsigned long long)gPhysBase, (unsigned long long)(gPhysBase + mem_size), (unsigned)PAGE_SIZE);

	wasm_pmap_bootstrap(args->topOfKernelData, gPhysBase + mem_size);
}
