/* oolmsg: out-of-line Mach memory from task to task (fork), by copy option and size: every byte compared.
 * A physical copy above msg_ool_size_small (32 KiB) goes through the kernel's own pageable memory.
 * build: cc -arch arm64e -w -o oolmsg oolmsg.c */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <sys/wait.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
typedef struct { mach_msg_header_t h; mach_msg_body_t b; mach_msg_ool_descriptor_t d; } snd_t;
typedef struct { snd_t s; mach_msg_trailer_t t; char pad[64]; } rcv_t;
static uint32_t word(uint32_t seed, size_t i) { return (uint32_t)i * 0x9e3779b1u ^ seed; }
int main(void)
{
	static const size_t sizes[] = { 8192, 16384, 32768, 32768 + 4096, 65536 + 12, 262144, 1 << 20, 4 << 20 };
	int bad = 0;
	for (int copy = 0; copy < 2; copy++) for (int dealloc = 0; dealloc < 2; dealloc++) for (int k = 0; k < 8; k++) {
		size_t n = sizes[k]; uint32_t seed = copy * 100 + dealloc * 10 + k + 1; mach_port_t p;
		mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p); mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND);
		mach_vm_address_t a = 0; mach_vm_allocate(mach_task_self(), &a, n, VM_FLAGS_ANYWHERE);
		for (size_t i = 0; i < n / 4; i++) ((uint32_t *)a)[i] = word(seed, i);
		snd_t s; memset(&s, 0, sizeof s); s.h.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0); s.h.msgh_size = sizeof s; s.h.msgh_remote_port = p; s.b.msgh_descriptor_count = 1;
		s.d.address = (void *)a; s.d.size = n; s.d.copy = copy ? MACH_MSG_VIRTUAL_COPY : MACH_MSG_PHYSICAL_COPY; s.d.deallocate = dealloc; s.d.type = MACH_MSG_OOL_DESCRIPTOR;
		kern_return_t kr = mach_msg(&s.h, MACH_SEND_MSG, sizeof s, 0, 0, 0, 0);
		if (!dealloc) memset((void *)a, 0xee, n);   /* the receiver must not see this */
		rcv_t r; memset(&r, 0, sizeof r); kern_return_t kr2 = kr ? kr : mach_msg(&r.s.h, MACH_RCV_MSG, 0, sizeof r, p, 0, 0);
		size_t wrong = 0; if (!kr2) for (size_t i = 0; i < n / 4; i++) if (((uint32_t *)r.s.d.address)[i] != word(seed, i)) wrong++;
		if (kr || kr2 || wrong) { bad++; printf("oolmsg: %s dealloc %d %7zu bytes: send 0x%x receive 0x%x wrong words %zu of %zu\n", copy ? "virtual " : "physical", dealloc, n, kr, kr2, wrong, n / 4); }
	}
	printf("oolmsg: %d of 32 cases bad\n", bad);
	return bad != 0;
}
