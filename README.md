# xnu-metal-unkernel

I got macOS 26.6 to run in the browser, by compiling [xnu](https://github.com/apple-oss-distributions/xnu) to WASM (running via [unkernel](https://github.com/pithings/unkernel)), and translating Metal graphics instructions to run in WebGPU (with [AirWgsl](https://github.com/BrowserPorts/AirWgsl) and the [xnulinux](https://github.com/AFK-surf/xnulinux) Metal device).

![macOS booting in Chrome (sped up 7x)](docs/demo.gif)

It's still quite slow and a work in progress! Also, NO CLOSED SOURCE APPLE CODE IS SHIPPED IN THIS REPO. The only way to produce an image for virtualization is to run a script on a macOS device. It is against the Apple EULA to virtualize macOS on non-Mac devices.

Open for PRs (particularly interested in speedups!) and issues.

## Licenses

Each part keeps its upstream's license. The core xnu-metal-unkernel code is MIT.

- **MIT**: our code (everything not listed below: `port/`, `host/`, `web/`, `gpu/`, `tools/`, `scripts/`, `tests/`, `deploy/`, `docs/`); unkernel's network stack; xterm.js, Svelte, clsx, fflate; the Rust crates linked into AirWgsl (memchr: MIT or Unlicense)
- **APSL-2.0**: Apple's open-source XNU, HFS+, libpthread and IOHIDFamily, XNU's external headers, DriverKit iig output, and our patches to them (`patches/xnu*/`, `patches/hfs/`, `patches/libpthread/`, `patches/IOHIDFamily/`)
- **Apache-2.0**: libdispatch's firehose buffer and our patch to it (`patches/libdispatch/`)
- **zlib**: zlib inside XNU
- **GPL-2.0-or-later**: kwemu (unkernel's CPU emulator) and xnulinux's XnuCpuMetal plugin, and our patches to them (`patches/kwemu/`, `patches/xnulinux/`)
- **BSD-2-Clause-Patent**: XnuCpuMetal's shim header
- **AGPL-3.0-only**: AirWgsl (`third_party/AirWgsl/`)

The other upstreams are fetched at pinned revisions by `scripts/setup.sh`, not stored here. [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists the revisions, what each built module contains, and where its source is.
