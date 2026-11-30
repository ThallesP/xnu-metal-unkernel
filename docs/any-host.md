# Any host, any browser

Goal: the page runs on whatever the visitor has, including Windows, Linux,
ChromeOS, Intel Macs, phones and tablets, in Chrome, Edge, Firefox or Safari.
We emulate one macOS version: the 26.6 user space that make-disk.sh copies.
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
| WebGPU | `?gpu=1`, the guest's Metal on the host GPU | Firefox and Safari without flags, many phones | the in-guest CPU renderer (lavapipe) draws everything |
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

### The w32 build is faster as well as more portable

memory64 costs bounds checks without guard pages in Firefox and JSC. The
mem_static guest, boot time per build:

| Browser | w64 + JIT | w64, JIT off | w32 (JIT off) |
|---|---|---|---|
| Chromium 159 | 1315 ms | 1311 ms | 1233 ms |
| Firefox 159 | 4353 ms | 3807 ms | **153 ms** |
| WebKit 27.2 | 3684 ms | 3373 ms | **274 ms** |

macOS 26.6 single-user, raw image read in place, time to a root shell
(`tests/browser/macos-speed.mjs`):

| Browser | w64 + JIT | w32 |
|---|---|---|
| Chromium | 10.1 s | 9.4 s |
| Firefox | 10.7 s | 5.4 s |
| WebKit | 16.5 s | 12.4 s |

So `plan()` loads `build/xnu32.wasm` by default, everywhere. It falls back to
the memory64 kernel when a build has no xnu32.wasm, and uses it with `?w32=0`
or for `XNU_DRAM_MIB` above 1024, which needs the 8 GiB layout.

Safari's own engine: `tools/xnu-jsc/run.mjs` runs the w32 kernel in this Mac's
system `jsc` shell (Safari 26.6's JavaScriptCore, no memory64). mem_static
prints exactly the Mac's output.

kwemu's JIT runs in the w32 build too: kwemu already knows a
memory64-lowered host (`cap_mem32`: its blocks import a 32-bit memory and table
and wrap every address). host/kernel.mjs turns that on when the kernel's memory
is 32-bit (`grow(0n)` throws).

### With the JIT on (2026-11-29 ~20:00; load average 60-80 on 10 cores, other forks building)

CPU benchmark guest (`tests/browser/bench-matrix.mjs`, bench_static total ms; JIT gains 6-9x everywhere):

| Browser | w32 + JIT | w32, JIT off | w64 + JIT | w64, JIT off |
|---|---|---|---|---|
| Chromium | 150 | 1162 | 152 | 961 |
| Firefox | 321 | 2312 | 177 | 2161 |
| WebKit | 177 | 1018 | 245 | 1130 |

macOS single-user, time to a root shell (`macos-speed.mjs`, same load):

| Browser | w64 + JIT | w32 + JIT | w32, JIT off |
|---|---|---|---|
| Chromium | 12.5 s | 12.0 s | 11.5 s |
| Firefox | 22.0 s | 29.5 s | 14.9 s |
| WebKit | 34.2 s | 25.3 s | 15.3 s |

So the JIT pays for itself in long CPU-bound work: Firefox and WebKit run the
benchmark 6-9x faster with it. In a boot, though, thousands of short-lived
blocks each become a module, and SpiderMonkey and JSC compile modules slowly,
more so with the CPU contended. There the JIT costs time (WebKit 25 vs 15 s).
The JIT stays on by default; the GUI is CPU-bound.

Next: an engine-specific compile threshold (kwemu's `jit_threshold` is a
build option today), or several blocks per module. Measure again on an idle
machine.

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
