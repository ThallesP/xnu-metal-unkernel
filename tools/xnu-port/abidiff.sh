#!/bin/bash
# User-facing ABI differences between two xnu tags: what user space (libsystem,
# libmalloc, IOKit.framework, daemons) sees change when the kernel base moves.
#   tools/xnu-port/abidiff.sh XNU_GIT_DIR OLD_TAG NEW_TAG
# Fetch both tags first (git -C DIR fetch --depth 1 origin tag T). Run it for
# every new apple-oss-distributions/xnu tag before rebasing: in-place changes
# (a reply that grows, a struct whose fields move, a trap that takes another
# argument, a sysctl renamed) break user space of the other version, additions
# do not. agent-log "Rebase onto xnu-12377.121.6" has the first report.
set -euo pipefail
D=$1; A=$2; B=$3; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cd "$D"
echo "##### $A -> $B"
echo "--- MIG .defs (routines added/changed/removed; reply layouts)"
git diff -U2 "$A" "$B" -- '*.defs' | grep -E '^(diff|[-+])' | grep -vE '^(---|\+\+\+)|^[-+]\s*(/?\*|$)'
echo "--- syscalls.master (number lines)"
git diff -U0 "$A" "$B" -- bsd/kern/syscalls.master | grep '^[-+][0-9]' || true
echo "--- mach traps (syscall_sw.c table)"
git diff -U0 "$A" "$B" -- osfmk/kern/syscall_sw.c | grep '^[-+]' | grep -v '^[-+][-+]' | grep -E 'MACH_TRAP|/\* *[0-9]+ \*/' || true
echo "--- commpage / cpu_capabilities"
git diff --stat=160 "$A" "$B" -- osfmk/arm/cpu_capabilities.h osfmk/arm/cpu_capabilities_public.h osfmk/arm/commpage osfmk/arm64/commpage | cat
git diff -U0 "$A" "$B" -- osfmk/arm/cpu_capabilities.h osfmk/arm/cpu_capabilities_public.h | grep '^[-+]#define' || true
echo "--- sysctl OIDs (parent.name; heuristic over SYSCTL_* declarations)"
for t in "$A" "$B"; do
	git grep -h -E '^\s*SYSCTL_(INT|UINT|LONG|ULONG|QUAD|UQUAD|PROC|NODE|STRING|OPAQUE|STRUCT|COMPAT_INT|COMPAT_UINT)\(' "$t" -- bsd osfmk iokit security libkern 2>/dev/null |
	    sed -E 's/^\s*SYSCTL_[A-Z_]+\(\s*([^,]+),\s*[^,]+,\s*([^,]+),.*/\1.\2/' | tr -d ' \t' | sort -u > "$T/$t"
done
comm -13 "$T/$A" "$T/$B" | sed 's/^/+ /'; comm -23 "$T/$A" "$T/$B" | sed 's/^/- /'
echo "--- user-visible headers and libsyscall (stat)"
git diff --stat=160 "$A" "$B" -- osfmk/mach/*.h osfmk/mach/arm/*.h bsd/sys/*.h libsyscall | cat
echo "--- IOKit user-client interface (stat)"
git diff --stat=160 "$A" "$B" -- iokit/IOKit/IOKitKeys.h iokit/IOKit/IOUserClient.h iokit/Kernel/IOUserClient.cpp iokit/IOKit/IOKitServer.h | cat
