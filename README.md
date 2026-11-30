# xnu-wasm

Experimental: XNU, Apple's open-source kernel, compiled to WebAssembly, with
Darwin arm64e user space run by an emulated AArch64 CPU (kwemu, from
[unkernel](https://github.com/pithings/unkernel)) in a separate wasm module.
Users bring their own macOS system disk; nothing of Apple's closed software is
in this repository or served by its page.

Status (2026-11-30). The goal is the whole macOS desktop in the page at about
30 fps, in Chrome; it is not there. The three parts below are kept apart on
purpose.

On the live site (deployed 2026-11-30 02:20, commit ed09088): Shell and Full
boot to a text console, from a disk image the user makes on their own Mac
(`scripts/make-disk.sh`) and drops on the page. The deployed build was checked
in headless Chromium on a Mac: Shell, and a Full boot that idled 16 minutes
(locally, before deploying) and reached its prompt (live). The program list
below is from earlier kernels, in Node and headless Chrome, and was not all
rerun on this build:

- single-user boot to Apple's bash in ~4 s; ps, sed, awk, tar, openssl,
  sqlite3, perl, zsh, python3, git, and clang compiling and running C
- a network (en0 to the host, unkernel's user-mode stack; a Wisp proxy in the
  browser): curl over HTTPS downloads jq, ripgrep and fzf from GitHub, and
  they run
- multi-user boot: launchd runs every boot task and ~55 daemons and a bash on
  the console, with DHCP, DNS and HTTPS by name (tests/macos net-multi-user)

Experiments, not on the site (Node only): WindowServer drawing, login starting
the user's session (gui/501), input reaching WindowServer, and the WebGPU
graphics path (`?gpu=1` is served, but untested live with a desktop). Login
currently stops in UserAccountUpdater, because every App-Sandboxed process dies
at launch; the kernel fix is not written. No Dock, Finder or desktop frame has
been seen, and no frame rate has been measured.

Graphics: WebGPU only is the plan. Without WebGPU the page says so and stops.
The software path (metal2vulkan + lavapipe in the guest) is parked, not
deleted.

Not there: the desktop (Dock, Finder, windows on screen), a measured frame
rate, Docker.

See [agent-log.md](agent-log.md) (decisions, how-tos, lessons, next steps) and
[docs/machine-layer.md](docs/machine-layer.md).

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
