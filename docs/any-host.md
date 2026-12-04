# Any host, any browser

Goal: the page runs on whatever the visitor has, including Windows, Linux,
ChromeOS, Intel Macs, phones and tablets, in Chrome, Edge, Firefox or Safari.
We emulate one macOS version: the 26.6 user space that make-disk.sh copies.
Target since 2026-11-29 evening (owner): **Chrome, on any platform** (Windows,
Linux, ChromeOS, Android, Intel and Apple Macs). Firefox and Safari still work
(the 32-bit kernel, the fallbacks and their tests stay) but are no longer
targets.
This note covers what the page needs from a browser, what it does about each
need, and how disks reach small devices.

## What the page needs, and the fallbacks

| Need | Why | Where it is missing | What the page does |
|---|---|---|---|
| wasm memory64 + table64 | xnu.wasm is a wasm64 kernel; kwemu's table is 64-bit | Safari 26 (behind a flag in its JSC, checked with the system `jsc`), so every iOS browser | **w32 build**: binaryen `--memory64-lowering` of a kernel whose VA fits 4 GiB (below) |
| SharedArrayBuffer, Atomics.wait | keyboard/pointer rings, idle sleeps in the Worker | pages without COOP/COEP | the dev server and the site send COOP/COEP; otherwise the page says so |
| module Worker + sync APIs | the kernel is synchronous (Asyncify fibers, sync disk calls) | very old browsers | blocked with a message |
| OPFS sync access handles | importing an image | private windows, WebKit's ephemeral contexts | images are read in place by default (lazy disks), so OPFS is only needed for the write overlay; without OPFS, changes stay in memory |
| linear memory up to the kernel's VA top | linear memory grows to `VM_MAX_KERNEL_ADDRESS` at boot | old 32-bit-only engines; Windows CI runners couldn't commit two 8 GiB memories | the 4 GiB layout halves it; host/kernel.mjs checks it against a known limit |
| WebGPU (a hardware adapter) | the desktop: the guest's Metal on the host GPU (`?gpu=1`) | browsers or machines without it | no software rendering (owner, 2026-11-30): a desktop boot stops before the download and says what is missing; Shell and a text Full boot go on |
| JIT (runtime wasm compiles) | kwemu's JIT tier | nowhere relevant; iOS Lockdown Mode turns wasm off entirely | the w32 build's blocks import a memory32 (cap_mem32); Lockdown Mode gets a message |

The checks are in `web/compat.mjs`:
- `probePage()` runs on the page.
- `probeInWorker()` runs `probeWorker()` in a Worker that is then thrown away.
- `plan()` picks the build.
- `pickDram()` picks the guest's RAM: 1024 MiB, or 512 MiB on Chromium devices that report 2 GiB or less.

`web/compat.html` shows the result to a visitor. `tests/browser/compat-matrix.mjs`
prints the same thing for each Playwright browser.

The memory-growth probe (`?probe=memory`) is off by default. In WebKit,
growing a memory64 toward 8 GiB took about 10 s, and the reservation stayed
around: a later boot in the same process was killed, with no exception. So the
kernel reports its own limit instead: host/kernel.mjs reads the kernel's VA top
and clamps the guest's RAM to fit under it.

## The 4 GiB kernel layout and the w32 build

Kernel VA is linear-memory address. XNU's kmem ranges run up to
`VM_MAX_KERNEL_ADDRESS`, so linear memory grows that far at boot. Untouched
pages cost nothing, but the address space has to exist.

`patches/xnu/0046` makes that top `XNU_WASM_KVA_GIB` (the default stays 8).
Built with `-DXNU_WASM_KVA_GIB=4`:
- the zone map shrinks to 1 GiB of VA (512 MiB max);
- the IOKit pageable map shrinks to 384 MiB;
- a pointer range's kmem metadata may be a single page, which is now populated once instead of twice.

The guest's RAM can be up to 2 GiB in this layout (0047, below).

Building it takes about 2 minutes on the Mac, incremental:

```
XNU_EXTRA_CFLAGS=-DXNU_WASM_KVA_GIB=4 XNU_EXTRA_REBUILD=$PWD/port/kva4-rebuild.txt \
  bash tools/xnu-node/boot-iter.sh $PWD/work/xnugen/cfg $PWD/work/triage/objects/obj $PWD/work/bi-any
bash tools/xnu-link/lower32.sh work/bi-any      # -> xnu32.wasm, kwemu32.wasm (~10 s)
```

`port/kva4-rebuild.txt` lists the tree files whose code depends on the top.
Other objects keep the 8 GiB bound only in range checks, which stay true with a
lower top. A full object build with `-DXNU_WASM_KVA_GIB=4` would make it
uniform.

### The w32 build: portability first, and not slower

It is the only kernel Safari 26 can run. For speed, repeated runs on 2026-11-29
~20:40 (load average 9-14 on 10 cores, three alternating runs each, JIT at its
default; `tests/browser/w32w64.mjs` and `w32w64-guest.mjs`, both builds from
`work/bi-any`, so both use the 4 GiB VA layout):

| Measurement | w32 | w64 (memory64) |
|---|---|---|
| mem_static kernel boot, Firefox | 193-265 ms (3 runs) | 687-1064 ms |
| mem_static kernel boot, WebKit | 276-281 ms | 788-827 ms |
| mem_static kernel boot, Chromium | 655-678 ms | 667-771 ms |
| macOS single-user to a shell, Firefox | 4.4, 4.5, 5.6 s | 5.4, 5.6, 10.0 s |
| macOS single-user to a shell, WebKit | 11.0, 14.6, 18.8 s | 10.4, 17.5, 24.2 s |

mem_static's gap (about 0.5 s per boot in Firefox and WebKit, none in Chromium)
is a fixed cost; the likely cause is growing the memory64 at boot, which
nobody has tested. For a macOS boot the difference is small: Firefox's medians
are 4.5 vs 5.6 s, and WebKit's ranges overlap completely.

Correction: earlier versions of this table (Firefox 153 vs 3807 ms, WebKit 274
vs 3373 ms; macOS 5.4 vs 10.7 s and 12.4 vs 16.5 s) were single runs at unrecorded
load. They overstated the w64 side by up to 10x. Any claim that memory64 is
slow because of missing guard pages was a guess and is withdrawn.

Which one the page loads (`plan()`, and the Worker for a Full boot; since
2026-11-30): where memory64 works, the memory64 kernel for `?gpu=1`, for a Full
boot of a disk and for `XNU_DRAM_MIB` above 2048. The 32-bit kernel
for everything else (Shell, guests), for devices reporting 2 GiB or less, and
for browsers without memory64; a site without xnu32.wasm falls back to
memory64. `?w32=0/1` override. RAM for Full boot and `?gpu=1` on memory64 is picked
from the device (`pickDram()` in web/compat.mjs; an explicit `?XNU_DRAM_MIB=` always wins): 512 MiB
at 2 GiB or less, 2048 at 4 GiB, 4096 at 8 GiB or more (Chromium caps `navigator.deviceMemory` at 8, so a
16 GiB machine looks the same), 1024 where the device is unknown or for a Shell. Capped at half of the memory
limit when `?probe=memory` found one, and by the kernel itself at kvaTop/2 (host/kernel.mjs: 4096 on today's
8 GiB VA top). Thresholds are chosen, not measured. `?auto=1` counts as Full: it is known only once the disk is open.

The guest cannot open the host GPU on the 32-bit kernel (GPU fork: 64 MiB arena,
0xe00002c7 in Chromium), so `?gpu=1` there prints "No host GPU: ..." with the
reason on the console and in the status line.
(Since 2026-11-30 an arena that does not fit is halved, down to 8 MiB, instead of failing: arenaprobe, single-user
with a host GPU in Node, opens two 64 MiB arenas on the 32-bit kernel with 1 GiB of RAM with patches/xnu/0108
(none before either change). Rendering there was not tried, so the sentences above about the page may be out of date.)

Safari's own engine: `tools/xnu-jsc/run.mjs` runs the w32 kernel in this Mac's
system `jsc` shell (Safari 26.6's JavaScriptCore, no memory64). mem_static
prints exactly the Mac's output.

kwemu's JIT runs in the w32 build too: kwemu already knows a
memory64-lowered host (`cap_mem32`: its blocks import a 32-bit memory and table
and wrap every address). host/kernel.mjs turns that on when the kernel's memory
is 32-bit (`grow(0n)` throws).

### Chrome: 32-bit or memory64 kernel? (2026-11-29 20:44, load average 10-13)

`tests/browser/chrome-kernel.mjs`: headless Chromium 159 on this Mac, JIT on, both
kernels from `work/bi-any` (4 GiB VA layout, 1 GiB of RAM), ABBA order, one warm-up
discarded, 4 runs each. Values in run order; CPU is the browser's processes.

| | 32-bit | memory64 |
|---|---|---|
| boot to a shell, wall s | 4.6, 4.0, 3.7, 3.6 | 4.3, 3.9, 3.7, 3.7 |
| boot, CPU s | 8.0, 7.1, 6.8, 6.5 | 7.7, 7.1, 6.7, 6.9 |
| command mix, wall s | 4.4, 4.1, 3.9, 4.1 | 4.4, 4.3, 4.0, 4.0 |
| command mix, CPU s | 6.4, 5.6, 5.4, 5.7 | 6.2, 5.9, 5.6, 5.6 |

No difference beyond the run-to-run spread, so speed does not pick the default.
Not measured: the 8 GiB-layout memory64 kernel, the GUI, and Windows, Android
or x86 hosts.

### The JIT (w32, 2026-11-29 evening, load average 10-80)

bench_static, total ms, single runs at load 60-80 (`tests/browser/bench-matrix.mjs`);
a repeat at load 12 (`jit-matrix.mjs`, 2 runs each) gave Firefox 1405-1607 ms off
vs 145-149 on, and WebKit 1109-1113 vs 170-198:

| Browser | w32 + JIT | w32, JIT off | w64 + JIT | w64, JIT off |
|---|---|---|---|---|
| Chromium | 150 | 1162 | 152 | 961 |
| Firefox | 321 | 2312 | 177 | 2161 |
| WebKit | 177 | 1018 | 245 | 1130 |

The JIT is 6-11x on CPU-bound loops in every engine.

On real macOS work (`jit-work.mjs`: perl, find, ls -R, awk, shasum; 2 off/on
pairs per pass, wall time as off / on; two passes at different loads):

| Browser | Pass 1 (load 12-64) | Pass 2 (load 11-79) | Compiles per run, total ms in compiles |
|---|---|---|---|
| Firefox | 31.4 / 22.1, 35.9 / 36.1 s | 59.5 / 42.8, 48.4 / 24.7 s | ~305, 290-410 ms |
| WebKit | 45.6 / 39.4, 33.1 / 32.6 s | 15.0 / 10.7, 20.9 / 11.4 s | ~300, 130-230 ms |
| Chromium | 22.3 / 17.9, 24.6 / 18.0 s | 9.6 / 13.6, 17.0 / 15.0 s | ~300, 240-410 ms |

Counting the pairs: JIT-on was faster in 10 of 12, and slower in 2
(Firefox by 0.2 s, Chromium by 4 s). Two caveats:
- Every pass ran off, on, off, on in that order, so warm-up (host page cache)
  and drift are not ruled out.
- The same JIT-off configuration varied up to 2x between pairs.

Browser CPU time (pass 2, descendants of the test process; less load-sensitive,
not immune): Firefox 29.4/29.2 s off vs 23.9/20.7 s on, which agrees. Chromium
11.2/19.1 off vs 17.6/18.9 on, no conclusion. WebKit's content process isn't a
descendant, so its 0.8 s means nothing.

What this shows:
- **No JIT-on regression was found.** Correction: an earlier version of this
  section said the JIT slows Firefox and WebKit boots (29.5 vs 14.9 s, 25.3 vs
  15.3 s) because each short block becomes its own slow-to-compile module.
  Those were single runs at load 60-80, and the explanation was never
  measured. Repeated boots to a shell at load 9-14 (`jit-macos.mjs`, two
  alternating pairs): Firefox 11.7/9.5 s off vs 9.6/10.4 on; WebKit 16.2/12.5 off
  vs 13.8/15.3 on. The JIT counter read 0 compiles at the prompt, so it
  can't have cost the boot anything.
- **Compiling is 1-2% of the time** (~1 ms per block): batching blocks into
  one module, async compile, or caching modules across boots could save at
  most that. None of it was built.

Not tested: lower compile thresholds (kwemu's `-Dkwemu-jit-threshold`, 131072
retired instructions by default) to make the JIT help short programs, and
any of this on an idle machine. The noise above would hide a 20-30% effect.

### Up to 2 GiB of guest RAM in the 4 GiB layout (patches/xnu/0047)

DRAM and the kernel map share the 4 GiB:
- 1 GiB of RAM leaves 2.94 GiB of kernel VA.
- 2 GiB of RAM leaves 1.88 GiB.

In the 4 GiB layout, 0047 sizes the kernel map at boot from `xnu_wasm_dram_size`:
- zone map VA: 768 MiB above 1 GiB of RAM (1 GiB otherwise), 512 MiB max;
- IOKit pageable map: 192 MiB;
- compressor pool: host/kernel.mjs rewrites `vm_compression_limit` to 512 MiB
  above 1 GiB of RAM (`XNU_COMPRESSOR_PAGES` overrides it).

With 2048 MiB the ranges come out as: compressor 512M, zones 768M, IOKit 192M,
three pointer ranges of 39M, two data ranges of 80M. macOS boots single-user
with the JIT on (`XNU_DRAM_MIB=2048`, xnu32.wasm). `plan()` keeps the w32 build
up to 2048 MiB; more needs the 8 GiB memory64 layout.

Trade-offs:
- The kernel fork found that at a 512 MiB pool with 1 GiB of RAM, pushing far
  past RAM livelocked the pageout threads (1 GiB pool now). The 2 GiB-RAM w32
  configuration has the smaller pool, so it reaches that point later but can
  still reach it.
- The small kmem ranges have not been tried under the GUI yet.

Second wasm memory for guest RAM (multi-memory): not an option.
- Safari 26.6's JSC has no multi-memory at all, not even behind a flag.
- clang cannot address a second memory from C, and XNU reaches every physical
  page through plain pointers.

### What devices allow

- **This Mac's Safari 26.6 JSC:** a memory32 grows to 4 GiB at once, and the
  last page is writable. No memory64 by default; with `--useWasmMemory64=1` a
  memory64 module compiles but never grows. No multi-memory.
- **WebKit 27.2 (Playwright):** memory64 on. Growing toward 16 GiB kills the
  page; 8 GiB works but is slow (above).
- **iPhone/iPad (WebKit reports, not measured here):** a WebContent process
  has a soft jetsam limit around 1.5 GB; Pro models were seen at 2 to 3 GB
  before a reload. A failed grow can mean a silent tab reload rather than an
  error. So iOS gets 1024 MiB by default, or 512 MiB where Chromium's
  deviceMemory says <= 2 GiB. 2048 is for desktops.
- **Chrome/Edge/Firefox desktop and Android:** memory32 up to 4 GiB, memory64
  up to 16 GiB.
- **Windows runners:** could not commit two 8 GiB memories at once
  (browser.yml), so the 4 GiB layout helps there too.

Resident memory is what jetsam counts: guest pages the kernel maps move to
their kernel VA (wasm_pmap.c), and wasm cannot give pages back. A long-running
guest can therefore approach RAM plus the touched kernel map.

## Disks on small devices: read in place, on demand

`web/lazydisk.mjs`: a picked file (FileReaderSync), or a URL (`?disk=URL`,
synchronous XHR with Range requests), read where it is.
- **Raw images:** read as they are.
- **UDIF .dmg (make-disk.sh's UDZO):** read through its block table. A read
  inflates only the ~1 MiB chunks it touches (fflate, synchronous, LRU 64 MiB).
- **Writes:** go to a 4 KiB-block overlay in OPFS (`overlay-KEY.data` plus an
  index; the key is the file's name, size and date, or the URL), or to memory.
- **Default:** this is now how the page boots a disk. `?import=1` gives the
  old inflate-into-OPFS path; `?direct=1` the older raw reader. The dev server
  answers Range requests and serves `--disks DIR` at `/disks/`.

macOS 26.6 single-user from the 3.8 GB cli .dmg, no import:

| | Chromium | Firefox | WebKit |
|---|---|---|---|
| picked file, time to a root shell | 8.8 to 9.7 s | 11.5 s | 17.0 s |
| URL (`?disk=`), time to a root shell | 8.4 to 11.4 s | 18.9 s | 16.6 s |

The boot plus a few commands inflated 650 chunks (679 MB). Over HTTP that was
**233 MB fetched out of 3.8 GB**. Before this, the page inflated the whole
image into OPFS first: minutes, and 9 to 24 GB of storage.

## Tests

- `tests/browser/playwright.config.mjs`: `XNU_BROWSERS=chromium,firefox,webkit,mobile`
  plus `-w64` variants (`all` runs all 8). The boot cases run 40/40 across them.
  CI (`.github/workflows/browser.yml`) builds the w32 kernel and runs Chromium,
  Firefox and WebKit, plus Chromium on w64, on Linux and Windows.
- `tests/browser/speed-matrix.mjs`, `macos-speed.mjs`, `lazy-speed.mjs`: the timings above.
