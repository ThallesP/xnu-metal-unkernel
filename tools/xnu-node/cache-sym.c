/*
 * Guest shared-cache addresses -> symbols, using this Mac's own dyld cache
 * (the disk's user space is a copy of it). Unslid addresses: boot with
 * -disable_aslr (cache slide 0), or subtract the "cache slide" the kernel's
 * crash line prints.
 *   cc -o work/bin/cache-sym tools/xnu-node/cache-sym.c
 *   work/bin/cache-sym 0x18022e068 0x18022e044 ...
 * Addresses in a main executable (0x100000000 + offset with -disable_aslr):
 *   lldb --batch -o "dis -s ADDR-0x40 -e ADDR+4" /usr/libexec/logd
 */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <mach-o/dyld.h>
extern const void *_dyld_get_shared_cache_range(size_t *len);
int main(int argc, char **argv) {
  size_t len; uintptr_t base = (uintptr_t)_dyld_get_shared_cache_range(&len);
  /* unslid cache base on arm64e: 0x180000000 */
  intptr_t slide = base - 0x180000000ULL;
  for (int i = 1; i < argc; i++) {
    uintptr_t a = strtoull(argv[i], 0, 16) + slide; Dl_info d;
    if (dladdr((void *)a, &d) && d.dli_sname) printf("%s = %s`%s+0x%lx\n", argv[i], d.dli_fname, d.dli_sname, a - (uintptr_t)d.dli_saddr);
    else if (dladdr((void *)a, &d)) printf("%s = %s +0x%lx\n", argv[i], d.dli_fname, a-(uintptr_t)d.dli_fbase);
    else printf("%s = ?\n", argv[i]);
  }
}
