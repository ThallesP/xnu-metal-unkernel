# xnu-metal-unkernel

I got macOS 26.6 to run in the browser, by compiling [xnu](https://github.com/apple-oss-distributions/xnu) to WASM (running via [unkernel](https://github.com/pithings/unkernel)), and translating Metal graphics instructions to run in WebGPU (with [AirWgsl](https://github.com/BrowserPorts/AirWgsl) and the [xnulinux](https://github.com/AFK-surf/xnulinux) Metal device).

![macOS booting in Chrome (sped up 7x)](docs/demo.gif)

It's still quite slow and a work in progress! Also, NO CLOSED SOURCE APPLE CODE IS SHIPPED IN THIS REPO. The only way to produce an image for virtualization is to run a script on a macOS device. It is against the Apple EULA to virtualize macOS on non-Mac devices.

Open for PRs (particularly interested in speedups!) and issues.

## Setup

To run this, you'll need a working installation of macOS, and to run the scripts in this package to create a usable image for the browser. [AGENTS.md](AGENTS.md) has more detailed information about this process. You then upload that image into the Svelte app (either by running it locally or on <https://xnu-metal-unkernel.lucasgelfond.online>) and it should run.

## Licenses

Our code is MIT. Code from elsewhere keeps its own license:

- **APSL-2.0**: Apple's open-source XNU (and its headers), HFS+, libpthread and IOHIDFamily, and our patches to them (`patches/xnu*`, `hfs`, `libpthread`, `IOHIDFamily`)
- **GPL-2.0-or-later**: kwemu (unkernel's CPU emulator) and xnulinux's Metal plugin, and our patches to them (`patches/kwemu`, `patches/xnulinux`)
- **AGPL-3.0-only**: AirWgsl (`third_party/AirWgsl`)
- **Apache-2.0**: libdispatch's firehose buffer (`patches/libdispatch`)
- **MIT**: unkernel's network stack, xterm.js, Svelte, clsx, fflate
- **Also**: zlib (inside XNU), BSD-2-Clause-Patent (the Metal plugin's shim header)

[Third-party notices](THIRD_PARTY_NOTICES.md) has all of the directory-by-directory licensing (some patches fall under a different license than the rest of their upstream package), plus pinned revisions and sources.
