/* kpageable: kernel buffers that a real kernel fills through page faults, as the user gets them.
 * mach_zone_info / mach_memory_info: names and sizes must not all be zero (kmem_alloc KMA_PAGEABLE + vm_map_copyin).
 * build: cc -arch arm64e -w -o kpageable kpageable.c */
#include <stdio.h>
#include <string.h>
#include <mach/mach.h>
#include <mach_debug/mach_debug.h>
extern kern_return_t mach_zone_info(host_t, mach_zone_name_array_t *, mach_msg_type_number_t *, mach_zone_info_array_t *, mach_msg_type_number_t *);
int main(void)
{
	mach_zone_name_t *n; mach_zone_info_t *i; mach_msg_type_number_t nc = 0, ic = 0;
	kern_return_t kr = mach_zone_info(mach_host_self(), &n, &nc, &i, &ic);
	unsigned named = 0, sized = 0;
	if (!kr) for (unsigned k = 0; k < nc; k++) { if (n[k].mzn_name[0]) named++; if (i[k].mzi_elem_size) sized++; }
	printf("mach_zone_info: kr 0x%x zones %s, named %s, with an element size %s\n", kr, nc > 100 ? ">100" : "few", named > 100 ? ">100" : named ? "some" : "NONE", sized > 100 ? ">100" : sized ? "some" : "NONE");
	return 0;
}
