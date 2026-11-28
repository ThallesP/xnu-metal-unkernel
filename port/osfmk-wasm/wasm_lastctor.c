/*
 * libsa/lastkernelconstructor.c for wasm: the kernel's last static
 * constructor finishes IOKit's early initialization (OSKext::initialize(),
 * IORegistryEntry::initialize(), ...). XNU gets "last" by linking that object
 * after everything else; tools/xnu-link/select_objs.py puts this object at
 * the end of the link, and wasm-ld runs constructors of one priority in input
 * order. (The Mach-O __LAST,__last zerofill marker has no wasm equivalent and
 * nothing in the port reads it.)
 */
extern void iokit_post_constructor_init(void);

__attribute__((constructor))
static void
last_kernel_constructor(void)
{
	iokit_post_constructor_init();
}
