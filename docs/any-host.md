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
| JIT (runtime wasm compiles) | kwemu's JIT tier | nowhere relevant; iOS Lockdown Mode turns wasm off entirely | the w32 build runs with the JIT off (its modules import a memory64); Lockdown Mode gets a message |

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

The guest's RAM is limited to 1 GiB in this layout.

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

To do: make kwemu's JIT emit memory32 modules, or lower them in JS at
instantiate time. Today the w32 build runs without the JIT, which mostly
matters for long CPU-bound guests.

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
