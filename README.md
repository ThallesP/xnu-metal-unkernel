# xnu-metal-unkernel

I got macOS 26.6 to run in the browser, by compiling [xnu](https://github.com/apple-oss-distributions/xnu) to WASM (running via [unkernel](https://github.com/pithings/unkernel)), and translating Metal graphics instructions to run in WebGPU (with [AirWgsl](https://github.com/BrowserPorts/AirWgsl) and the [xnulinux](https://github.com/AFK-surf/xnulinux) Metal device).

It's still quite slow and a work in progress! Also, NO CLOSED SOURCE APPLE CODE IS SHIPPED IN THIS REPO. The only way to produce an image for virtualization is to run a script on a macOS device. It is against the Apple EULA to virtualize macOS on non-Mac devices.

Open for PRs (particularly interested in speedups!) and issues.

## Demo

**<https://xnu-metal-unkernel.lucasgelfond.online>** (Chrome on a Mac). On your Mac, make a disk image from your own macOS:

```
curl -fsSL https://xnu-metal-unkernel.lucasgelfond.online/make-disk.sh | bash
```

then drop the image on the page. It is unpacked into the browser's private storage and never uploaded.

## Licenses

There are several dependencies here that all have different licenses, so different modules of the code are licensed differently. The core xnu-metal-unkernel code is MIT (`LICENSE`). But parts include:

- vendored [AirWgsl](https://github.com/BrowserPorts/AirWgsl) (`third_party/AirWgsl`, our changes as patches beside it), the Metal shader (AIR) to WGSL translator, built as its own module `airwgsl_js.wasm`: AGPL-3.0-only. The Rust crates linked into it: serde_json, serde_core, itoa, zmij (MIT) and memchr (MIT or Unlicense).
- [XNU](https://github.com/apple-oss-distributions/xnu), Apple's open-source kernel, fetched at a pinned revision, with our changes in `patches/xnu/`: APSL-2.0
- Apple's open-source [HFS+](https://github.com/apple-oss-distributions/hfs), [libpthread](https://github.com/apple-oss-distributions/libpthread) (kernel part) and [IOHIDFamily](https://github.com/apple-oss-distributions/IOHIDFamily), with our changes in `patches/libpthread/` and `port/hid-wasm/`: APSL-2.0
- XNU's external headers (via [PureDarwin](https://github.com/PureDarwin/PureDarwin)) and DriverKit iig output (via [macOS-DroidVM](https://github.com/Droid-VM/macOS-DroidVM)): APSL-2.0, plus the headers' own notices
- [libdispatch](https://github.com/apple-oss-distributions/libdispatch)'s firehose buffer: Apache-2.0
- zlib, inside XNU: zlib license
- kwemu, the AArch64 CPU emulator from [unkernel](https://github.com/pithings/unkernel), fetched at a pinned revision, with our changes in `patches/kwemu/`, built as its own module `kwemu.wasm`: GPL-2.0-or-later
- unkernel's network stack: MIT
- XnuCpuMetal, the Metal device plugin from [xnulinux](https://github.com/AFK-surf/xnulinux), with our changes in `patches/xnulinux/`, shipped as a separate bundle that make-disk installs into the user's own image: GPL-2.0-or-later (its shim header: BSD-2-Clause-Patent)
- the page's libraries, [xterm.js](https://github.com/xtermjs/xterm.js) and its fit addon, [Svelte](https://github.com/sveltejs/svelte), [clsx](https://github.com/lukeed/clsx) and [fflate](https://github.com/101arrowz/fflate): MIT

Each piece keeps its own license and notices. Exact revisions, what the site serves, and where its source is: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Status

On a Mac in Chrome, with 4 emulated CPUs: the login prompt appears after about 70 s and the Dock after about 95 s. TextEdit's window opens about 15 s after launch the first time and 9 s the second. A booted desktop can be saved and resumed in about 9 s (`?resume=1`). The goal is the whole desktop at about 30 fps, with apps opening in seconds. The emulator's speed is the limit now: see [TODO.md](TODO.md) for what is being tried, and [agent-log.md](agent-log.md) for decisions, how-tos and measurements.

## Run it (on a Mac)

```
scripts/setup.sh && scripts/xnu-prepare.sh        # upstreams, kwemu, XNU's inputs
scripts/xnu-triage-all.sh                          # the XNU objects (~1 min on 10 cores)
node tools/xnu-node/vendor-net.mjs                 # unkernel's network stack -> work/vendor
W=$PWD/work; bash tools/xnu-node/boot-iter.sh $W/xnugen/cfg $W/triage/objects/obj $W/bi

XNU_WASM_OUT=$PWD/work/macos-cli.dmg scripts/make-disk.sh cli   # a disk from this Mac (no sudo)
node tools/xnu-node/udif-expand.mjs work/macos-cli.dmg work/macos-cli.img
node tools/xnu-node/hfs-rootown.mjs work/macos-cli.img
XNU_BOOTARGS=-s node tools/xnu-node/run.mjs work/bi/xnu.wasm --boot --disk work/macos-cli.img --net
```

The last line is an interactive macOS shell (Ctrl-] quits). In the browser:
`node web/serve.mjs` (after `cd web && npm install --ignore-scripts`), open
`http://localhost:8080/?XNU_BOOTARGS=-s&net=1` and drop the .dmg on the page:
it is inflated into the page's private storage (OPFS), never uploaded.

Tests: `python3 tests/guests/run.py work/bi` (static guests, HFS+ roots),
`python3 tests/macos/run.py` (macOS user space), `cd tests/browser && npx
playwright test` (the same in Chrome), `tests/link/arm64_div.test.mjs`.

## Layout

- `port/`: the wasm machine layer (pmap, fibers, interrupts, user mode on
  kwemu, devices: disk, console, network) and stand-ins for closed kexts
  (AMFI, Sandbox policies); `patches/xnu/`, `patches/kwemu/`,
  `patches/libpthread/`, `patches/libdispatch/`: changes carried on pinned
  upstreams
- `host/`: the one host (kernel imports, fibers, disk, UDIF, HFS+ ownership),
  used by `tools/xnu-node/run.mjs` (Node) and `web/` (page + Worker)
- `tools/xnu-gen/`, `tools/migcom/`, `tools/xnu-triage/`, `tools/xnu-link/`:
  XNU's generated inputs, the compile and the link (`arm64_div.mjs` gives the
  module arm64's division semantics)
- `scripts/make-disk.sh`: a bootable disk image from this Mac's macOS
- `.github/workflows/browser.yml`: build on Linux, boot in Chrome on Linux and Windows
