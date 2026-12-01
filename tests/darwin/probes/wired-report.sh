#!/bin/bash
# What is wired in this guest, by class (run inside it, as root for zprint): VM counters, the kernel's own memory tags, the biggest
# zones, IOKit objects, and kern.wasm_wired where the kernel has it (arenas, surfaces, fibers, page tables, pv, domap).
echo "== wired-report $(date +%H:%M:%S) processes $(ps ax | wc -l | tr -d ' ') threads $(ps -AM 2>/dev/null | wc -l | tr -d ' ') memory $(sysctl -n hw.memsize)"
sysctl -n kern.wasm_wired 2>/dev/null | tr ' ' '\n'
vm_stat | egrep 'free|active|inactive|wired|purgeable|compressor|stored|Swap'
sysctl vm.swapusage kern.memorystatus_level 2>/dev/null
zprint > /tmp/wired-z 2>/dev/null
echo "-- memory tags over 512K"; awk '/^wired memory/ {on = 1} /^maps/ {on = 0} on && $NF ~ /K$/ && $NF + 0 >= 512' /tmp/wired-z; awk '/^total/ || /^zones / || /COUNT_WIRED/' /tmp/wired-z
echo "-- zones over 1M"; awk '$3 ~ /K$/ && $3 + 0 >= 1024 && $2 ~ /^[0-9]+$/ {print $1, $2, $3, "inuse", $7}' /tmp/wired-z | sort -k3 -n -r | head -25
echo "-- IOKit"; ioclasscount IOBufferMemoryDescriptor IOMemoryMap XNUWasmGPUUserClient XNUWasmSurface IOSurfaceRootUserClient 2>/dev/null
echo "-- resident, the ten biggest"; ps axo rss,pid,comm | sort -n -r | head -10
echo "== end"
