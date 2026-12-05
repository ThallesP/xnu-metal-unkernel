# Release checklist: a fresh clone that builds, makes a disk and boots

Audit of 2026-12-04 (read-only; nothing was built or deleted). Source of truth for the
steps: scripts/setup.sh, scripts/xnu-prepare.sh, scripts/xnu-triage-all.sh,
tools/xnu-node/boot-iter.sh, tools/env.sh, deploy/build-site.sh, scripts/make-disk.sh,
web/serve.mjs, .github/workflows/browser.yml (the only recipe that has ever run from a
clean checkout, and only for the one-CPU kernel on Linux).

## 0. Findings in one place

Blockers for "fresh clone to desktop":

1. **The 4-CPU kernel the site uses has no recipe in the repo.** `tools/smp/build.sh`
   hardcodes `~/...`, builds from `work/smp-tree` (a git worktree on
   branch `smp`) and takes its kwemu object from `tools/smp/kwsmp/` (does not exist).
   Nothing applies `patches/xnu-smp/` (0001 spin-waits, 0002 WindowServer CPU bind; the
   agent-log says the site-smp kernel is "XNU 6023558 + patches/xnu-smp/0001" = the local
   `work/xnu-smp` checkout). setup.sh builds only the default kwemu; the site's kwemus are
   `-Dkwemu-mib=32` (one CPU) and `-Dkwemu-atomics -Dkwemu-mib=16` (SMP), and the kernel
   must be built with the matching `-DKW_CPU_MIB=`. These recipes live only in untracked
   `work/site-build/build1.sh` and `buildS.sh` (also absolute paths). Without
   `?cpus=1` a desktop boot (`?gpu=1`) asks for `/build/shared/*` (web/compat.mjs
   defaultCpus: 4 CPUs on >= 8 cores).
2. **Uncommitted work.** `patches/kwemu/0026`, `0027`, `0028` are untracked and
   `port/osfmk-wasm/wasm_pmap.c`, `wasm_user.c`, `web/worker.mjs`, `web/multiuser-prep.sh`
   are modified. setup.sh applies every `patches/kwemu/*.patch`, so a clone from the local
   repo path gets neither. Commit (or decide) before cloning. ~100 commits are unpushed.
3. **CI is red.** The `browser` workflow has failed on every push since 2026-12-01
   (last green 2026-11-29): its "32-bit-memory kernel" step does not produce
   `work/bi4/xnu.wasm`. The base one-CPU build step before it passes. A newcomer's
   first look is a red badge.
4. **Server and build defaults name directories that exist only on this machine**:
   `web/serve.mjs` defaults to `work/bi-d19` and `work/bi-smp`, and `work/m2w/target-js/...`
   for the AirWgsl wasm; `deploy/build-site.sh` defaults to `work/site-bi`/`work/site-smp`;
   CI and the README produce `work/bi`. serve.mjs's `workDir()` falls back to
   `ROOT/../../work` ("main checkout" for git worktrees): in a fresh clone that is two levels
   above the clone, which is a wrong place to look (harmless unless a `work/` is there,
   but it can silently pick up someone else's build). Pass `--build`, `--smp-build`,
   `--airwgsl` explicitly until fixed.
5. **README is stale and has no desktop path.** Status line is 2026-11-30 ("No Dock, Finder
   or desktop frame has been seen"), "Run it" ends at a cli shell, the Layout list omits
   most of the tree, and it says nothing about the `full` profile, the GPU bundle or
   AirWgsl. `STARTING_ON_MAC.md` is a private agent handoff ("Lucas's MacBook Pro", `~/xnu-wasm-prep`).
6. **`make-disk.sh full` needs a host-GPU bundle from a site**: default
   `https://$SITE/gpu-bundle/...` with `SITE=xnu-wasm` (not a resolvable host). Offline:
   `gpu/metal2webgpu/tools/build-bundle.sh OUT` then `XNU_GPU_BUNDLE=OUT/XnuCpuMetal-bundle.tar.gz`.
   It refuses to run with less than 46 GB free in `$TMPDIR` for `full` (20 for cli, 30 dev),
   although the real peak is about 21 GB sparse + 7-8 GB UDZO (see section 3).
7. **Tools setup.sh does not install or check**: Homebrew `llvm@18` (tools/env.sh looks for
   `/opt/homebrew/opt/llvm@18/bin/clang`), `binaryen` (wasm-opt, CI uses 133), `node@24`
   (keg-only; the default `node` here is 22 and the kwemu JIT tests need >= 24),
   `bison` (tools/migcom/build.sh runs plain `bison -d`; macOS's /usr/bin/bison is 2.3,
   Homebrew's is keg-only: UNVERIFIED that 2.3 works, check in Phase 2), `flex`
   (else it downloads flex 2.6.4 with no checksum), Xcode Command Line Tools (`xcrun clang
   -arch arm64e` for the od-nullsafe shim in build-site.sh and make-disk.sh; the SDK's
   Kernel.framework headers for IOHIDFamily via `HID_KERNEL_SDK`), `cargo` with the
   `wasm32-unknown-unknown` target (AirWgsl; `cargo vendor` fetches crates.io), npm
   (`web`, and `tests/browser` for Playwright). setup.sh's header says "Linux", the README
   says Mac.
8. **Network fetches and pins.** Pinned by commit: unkernel, xnu, xnulinux, hfs, libpthread,
   IOHIDFamily, PureDarwin, libdispatch, macOS-DroidVM, AirWgsl (vendored). NOT pinned:
   `bootstrap_cmds` (`BOOTSTRAP_CMDS_REV=main`, tools/migcom/build.sh), the flex tarball
   (no checksum), PyPI `ziglang==0.16.0` (version, no hash), Homebrew versions, Rust
   toolchain (no `rust-toolchain.toml`).
9. **Private data in tracked files**: `~` in 25 files (list in cleanup item 5
   of section 2), the owner's domain `xnu-wasm.lucasgelfond.online` in `web/ui/src/App.svelte`
   (the "curl ... | bash" command the page shows),
   `deploy/wisp-worker/wrangler.jsonc` (route and ALLOWED_ORIGINS), `TODO.md`.

Not blockers (checked):

- No secrets found (grep for key/token/password/private key: only code identifiers).
- No Apple closed bytes found: no `.dylib/.a/.o/.img/.dmg/.wasm/.metallib/.air` tracked. The
  11 Mach-O files in `tests/darwin/mac-built/` are tiny arm64e test programs (16-35 KB) that
  contain no Apple code. Their sources are in the same directory for `bench_static`,
  `hello_*`, `mem_static`, `trap_static`, `file_static`, `commpage.c`; the `*_dyn` twins
  (trap, mem, file) are "the same sources built without -DSTATIC" (docs/mac-prep/REPORT.md)
  but there is no committed build command, so "built from the repo's sources" is true
  but not reproducible from the repo. The `*.out` files next to them are outputs.
- `docs/mac-prep/*` are listings/dumps of facts from the owner's Mac (sysctl with
  uuid/serial/hostname filtered; shared-cache image paths; load commands). Facts, not bytes.
  REPORT.md has `ls -l` output with the account name `lucasgelfond`.
- `third_party/AirWgsl/upstream` is AGPL-3.0-only, byte-for-byte upstream (tree id checked
  by `airwgsl-js/source.sh`), with LICENSE and NOTICE present. `intrinsics.toml` (360 KB)
  is generated from the `air.*` names in macOS's metallibs: names, not code; worth one more look by the owner.

## 1. Proposed README quickstart (for a Mac, Apple silicon, macOS 26.x, Chrome)

Only valid once items M1-M4 below are done. Until then the SMP step is the hole;
`?cpus=1` boots the desktop on the one-CPU kernel (slower).

```sh
# once: Xcode Command Line Tools, Homebrew, rustup
brew install llvm@18 binaryen node@24 bison flex
rustup target add wasm32-unknown-unknown

git clone https://github.com/lucasgelfond/xnu-metal-unkernel && cd xnu-metal-unkernel

# 1. upstreams at pinned revisions, kwemu, its tests            (network; a few minutes)
scripts/setup.sh
# 2. XNU's generated inputs, objects, trial link                 (~1 min on 10 cores after the first compile)
scripts/xnu-triage-all.sh
node tools/xnu-node/vendor-net.mjs                              # unkernel's network stack -> work/vendor
# 3. the one-CPU kernel + kwemu -> work/bi/{xnu,kwemu}.wasm
XNU_TIMEOUT=5 bash tools/xnu-node/boot-iter.sh work/xnugen/cfg work/triage/objects/obj work/bi
# 4. the 4-CPU kernel -> work/bi-smp/shared/*.wasm               (to be scripted: scripts/build-smp.sh)
# 5. the page, and the shader translator the GPU path loads
(cd web && npm ci --ignore-scripts && npm run build)
gpu/metal2webgpu/airwgsl-js/default.sh                          # work/m2w/target-js/.../airwgsl_js.wasm (cargo, network)
# 6. a disk image from THIS Mac (no sudo); the desktop needs the full profile
gpu/metal2webgpu/tools/build-bundle.sh work/gpu-bundle          # the host-GPU Metal plugin bundle
XNU_GPU_BUNDLE=$PWD/work/gpu-bundle/XnuCpuMetal-bundle.tar.gz XNU_WASM_YES=1 \
  XNU_WASM_OUT=$PWD/work/desktop.dmg scripts/make-disk.sh full  # ~21 GB while it works
# 7. serve and boot
node web/serve.mjs --build work/bi --smp-build work/bi-smp --port 8790
#   open http://127.0.0.1:8790/?multiuser=1&gpu=1   and drop work/desktop.dmg on the page (Chrome with WebGPU)
```

Smaller first run (a console shell, no desktop, ~2.5 GB image): step 6 with
`scripts/make-disk.sh cli` and the URL `?multiuser=1`.

## 2. Cleanup list

Risk is the chance the change breaks something that works today.

| # | Level | What | Files | Risk |
|---|---|---|---|---|
| 1 | must | Commit or drop the uncommitted work, push, so a clone sees one state | `patches/kwemu/0026-0028`, `port/osfmk-wasm/wasm_pmap.c`, `wasm_user.c`, `web/worker.mjs`, `web/multiuser-prep.sh`, `docs/validation-epoch.md`, `tests/darwin/probes/{pfzstress,timeprobe,xpcpair}.c`, `deploy/wisp-worker/package-lock.json`; `work/rerun/results.txt` and `.DS_Store` (see 6, 7) | none for committing; check kwemu 0026-28 do not change the production kwemu the site was built with |
| 2 | must | Script both kernels from a clean tree: `scripts/build-smp.sh` (second unkernel build dir with `-Dkwemu-atomics -Dkwemu-mib=16`; a copy of the xnu checkout with `patches/xnu-smp/*` applied; `XNU_SMP=1 XNU_SHARED_MIB=8192 XNU_ATOMICS_FILES=port/smp-atomics.txt XNU_EXTRA_REBUILD=port/smp-rebuild.txt XNU_EXTRA_CFLAGS="-DXNU_WASM_SMP=1 -DKW_CPU_MIB=16"`), and the one-CPU production variant (`-Dkwemu-mib=32`, `-DKW_CPU_MIB=32`) next to it; take both from `work/site-build/build1.sh`, `buildS.sh`, `tools/smp/build.sh` | new `scripts/build-kernels.sh`; then delete `tools/smp/{build,b,desk,linkkw,timing}.sh` or make them path-free | medium: the SMP tree must match what the site ships (compare sha256 of the outputs against `work/site-smp`; the agent-log says site builds differ from bi-d19 by 189-190 bytes) |
| 3 | must | One name for build dirs: serve.mjs defaults `work/bi` / `work/bi-smp`, else error naming the flag; drop the `../../work` fallback (or restrict to `git rev-parse --git-common-dir`); build-site.sh keeps site-bi/site-smp but its hint prints the script from item 2 | `web/serve.mjs`, `deploy/build-site.sh` | low |
| 4 | must | Rewrite README: current status, the quickstart of section 1, requirements (macOS 26.x Apple silicon, 40 GB free, Chrome with WebGPU), a pointer to `docs/release-checklist.md` -> `docs/building.md`; remove "No Dock, Finder..." | `README.md` | none |
| 5 | must | Remove absolute paths from tracked scripts: `~` in `tools/smp/{b,build,desk,linkkw,timing}.sh`, `tools/kwemu-aot/ab/{chrome1,jobs,rep}.sh`, `tools/kwemu-aot/ceiling/{ceil.mjs,chrome-lock.sh,mix.mjs,rch.mjs,sweep.sh}`, `tools/kwemu-aot/ceiling/jobs*.jsonl`, `work/rerun/*` and the `.out` logs in `tools/kwemu-aot/ab/` (4 files). For research scripts: move under `experiments/` with a README saying "not portable", or replace by `$ROOT`-relative paths | listed | low; `tools/kwemu-aot/{replay,units,replay-chrome}.mjs` default to `work/kwemu-aotp/test/...` (a private clone): point at `work/unkernel` after 0025 |
| 6 | must | Stop tracking `work/rerun/` (the `work/` ignore rule was bypassed): 5 files, one with the owner's timing-lock path | `git rm --cached work/rerun/*` (keep locally) | none; the timing lock lib is the owner's, not the project's |
| 7 | must | Untrack junk: `.DS_Store` (modified), `tools/xnu-link/__pycache__/wasm_imports.cpython-313.pyc`; add `.DS_Store`, `*.pyc` to `.gitignore` (only `__pycache__/` is there now; it was force-added) | `.DS_Store`, `tools/xnu-link/__pycache__/*` | none |
| 8 | must | Fix CI so the badge is green, or remove the failing step: the kva4 `work/bi4` step (the one-CPU build before it passes) | `.github/workflows/browser.yml`, `tools/xnu-link/lower32.sh` | low |
| 9 | must | Replace the owner's domain with a configurable one: `SITE` in `web/ui/src/App.svelte` (shown as the curl command; make it `location.origin` on a non-localhost host, and for localhost show the local `scripts/make-disk.sh` command); wrangler routes become placeholders with a note | `web/ui/src/App.svelte`, `deploy/wisp-worker/wrangler.jsonc`, `TODO.md` | low (page text only) |
| 10 | must | `make-disk.sh`: realistic free-space check (full needs ~21 GB sparse + ~8 GB image = 30, not 46), `XNU_WASM_FORCE=1` to skip it; offline GPU bundle default: if `XNU_GPU_BUNDLE` is unset and no site is reachable, say to run build-bundle.sh | `scripts/make-disk.sh` | low; keep `XNU_WASM_OUT`, `XNU_WASM_YES` as they are |
| 11 | should | Delete or move the private handoff: `STARTING_ON_MAC.md` (names the owner, his machine, `~/xnu-wasm-prep`, "commit and push to main freely") | `STARTING_ON_MAC.md` | none |
| 12 | should | Pin what is floating: `BOOTSTRAP_CMDS_REV` to a commit, flex tarball sha256, `pip install ziglang==0.16.0 --require-hashes` or the zig tarball sha256, a `rust-toolchain.toml`, state the LLVM 18.x and binaryen 133 versions in README; add `setup.sh` preflight that names each missing tool (brew line) before it starts | `tools/migcom/build.sh`, `scripts/setup.sh`, new `rust-toolchain.toml` | low |
| 13 | should | Make setup.sh say macOS is supported (header says Linux) and check `node >= 24`, `/opt/homebrew/opt/llvm@18`, `bison >= 3` | `scripts/setup.sh`, `tools/migcom/build.sh` | low |
| 14 | should | Delete the stale superseded patch series `patches/xnu-121/` (48 files, `STAGED-FROM.md5`) - `patches/xnu/` already holds the 54-patch 121.6 series (checked: same count as `work/xnu`'s `wasm` branch); and `tools/xnu-port/switch-to-121.sh` which reads it | `patches/xnu-121/`, `tools/xnu-port/switch-to-121.sh`, `port/` "for both bases" leftovers | low; first confirm `switch-to-121.sh` is not meant to be rerun (it `git rm`s patches/xnu-121 itself, so the switch was probably committed half-way) |
| 15 | should | Drop the 70 MB dump `docs/mac-prep/shared-cache.txt` (history keeps it; pack is only 32 MiB so clones stay small), keep REPORT.md trimmed of `ls -l` with the account name | `docs/mac-prep/shared-cache.txt`, `docs/mac-prep/REPORT.md` | none; `docs/` mentions it |
| 16 | should | Research logs out of the front: `agent-log.md` (356 KB, 3384 lines), `TODO.md`, `docs/smp-*.md`, `docs/*-plan*.md`, `docs/checkpoint-2026-11-30/*.png`, `tools/kwemu-aot/{ab,ceiling}/*.out`, `experiments/`, `tests/stack-switching/`, `docs/hypervisor-plan.md` -> `docs/history/` or `experiments/`; keep `docs/machine-layer.md`, `docs/metal-device.md`, `docs/gpu-install.md`, `docs/disk-from-ipsw.md`, `docs/code-signing.md` as the "how it works" set. Note build-site.sh excludes `docs`, `experiments`, `agent-log.md` from the served source archive by path: moving files needs that list updated | listed | low; mind inbound links (README, agent-log, comments) |
| 17 | should | Commit a build command for the `_dyn` test Mach-Os (`tests/darwin/mac-built/README` or a script) and say which source each was built from; same for `bench_static` | `tests/darwin/mac-built/` | none |
| 18 | should | License pass: THIRD_PARTY_NOTICES lists the vendored AirWgsl, fflate, xterm, svelte, clsx, the Rust crates and the Metal bundle; add the Apple-derived `patches/` note (patch files carry APSL-covered XNU lines: `patches/xnu*`, `hfs`, `libpthread`, `IOHIDFamily`, `libdispatch` are APSL-2.0/Apache-2.0, not MIT) in a `patches/README` and in LICENSE's header; `tests/gpu`, `tests/darwin/probes` are ours (MIT) | `patches/README`, `LICENSE` | none |
| 19 | could | `.gitignore`: add `.DS_Store`, `*.pyc`, `tools/__pycache__`, `tests/guests/__pycache__`, `deploy/site/` (already in deploy/.gitignore) | `.gitignore` | none |
| 20 | could | Review `gpu/metal2webgpu/results/*` and `scan/baseline.tsv` (function lists derived from macOS shaders; facts only) and `third_party/AirWgsl/intrinsics.toml` with the owner | those files | none |
| 21 | could | Rebuild git history size: not needed (32 MiB pack) | - | - |

## 3. Disk and image sizes (measured on this machine, nothing deleted)

Free now: 37 GiB on `/` (hard floor 15). Swap 1.9 of 3 GB used.

make-disk.sh profiles (from the script and the agent-log):

| Profile | Volume (default) | Data on volume | UDZO .dmg | Boots to | Free the script demands |
|---|---|---|---|---|---|
| `cli` | 16g sparse (HFS needs >= ~11g: 3 GiB free warning) | ~7.5 GB | ~2.5 GB | console shell, multi-user; WindowServer is moved aside | 20 GB |
| `dev` | 16g | cli + Command Line Tools | | same | 30 GB |
| `full` | 40g sparse | ~21 GiB (24g volume leaves 2.8 GiB: "hfs: set VeryLowDisk") | ~7-8 GB (estimate, cli ratio 1:3) | desktop: WindowServer, Dock, Finder, Apps (TextEdit is in `/System/Applications`, copied only by `full`), Metal bundle, user `xnu` | 46 GB |

The smallest image that boots to the desktop is a `full` image: only `full` keeps
`com.apple.WindowServer.plist`, copies the framework resources, fonts, HIDPlugins,
CoreImage, `/System/Applications` (TextEdit, Safari...), `/System/iOSSupport`, installs the
Metal bundle and makes the `xnu` desktop user. `XNU_WASM_SIZE=26g` is the practical
minimum (sparse: it costs nothing until written; 24g works with the VeryLowDisk warning that
the desktop has been seen to live with). Trimming `full` further (Safari 0.6 GB, iOSSupport
0.6 GB, Wallpapers, Video, Audio, PreferencePanes, QuickLook) is possible by editing the
`for p in HIDPlugins CoreImage Components Audio ...` list and `copy_apps`; each removal is
untested against the Dock/Finder/TextEdit boot, so it is not part of the plan.

Peak disk of a fresh-clone Phase 2 with `full`: clone + work/ ~4 GB (xnu 0.14, triage 0.06,
zig cache ~2.3, zigenv 0.4, kernels 0.25 each, web/node_modules 0.04) + cargo target ~1 GB +
sparse image ~21 GB + .dmg ~8 GB = ~34 GB, with 37 GB free: **below the 15 GiB floor**.
Even `make-disk.sh full` alone (29 GB) would leave ~8 GB. So Phase 2 as written cannot do a
fresh `full` make-disk on this machine without first freeing >= 15 GB, or without an
external volume. The existing `work/isa-warm18.img` is already a desktop image from an
older make-disk (24 GiB nominal, 22 GB on disk, 2026-12-01). Chrome's OPFS copy of a desktop
image (lazy file pick, overlay in the profile) adds the writes of the boot (a few GB).

### Plausibly stale items in work/ (NOT deleted; check before removing)

APFS clones (`cp -c`) share blocks: `du` double counts them and deleting one frees only
its unshared part. Items by size:

| Item | Size | Evidence | Verdict |
|---|---|---|---|
| `work/bi-prefix/MB/ab.img` (inside `bi-prefix`) | 9.6 GB of 10.4 | mtime 2026-12-02 14:15; an A/B scratch image (same 9.6 GB as macos-cli.img); referenced only in agent-log; the 3 patch files in `bi-prefix` (0108-0110) are committed as `patches/xnu/0108-0110` | stale: probably a clone of macos-cli.img; the rest (logs, `A_`, `B`, `KW22`, `hidfix`, `d11b-src`) is a build-experiment dump, 0.8 GB |
| `work/kwemu-aotp/.zig-cache` | 8.6 GB of 8.7 | a standalone unkernel clone (branch `aot`, 2026-12-02 19:41). Its work is now `patches/kwemu/0025-aot.patch` and 0026-28, but it has UNCOMMITTED changes (`build.zig`, `src/a64/*`) and tools/kwemu-aot/{replay,units,replay-chrome}.mjs read `work/kwemu-aotp/test/kwemu-jit-host.mjs` | the cache is regenerable (zig) and stale; keep the source tree until 0025-0028 are confirmed to contain its diff |
| `work/macos-cli.img` | 9.6 GB (16 GiB nominal) | 2026-11-29 old cli image; default input of `tests/browser/{chrome-kernel,halt,gpu-needed}`, `tools/xnu-isa/guest-probe.sh`, `tools/xnu-facts/guest-scan.sh` | in use as the default test image, but old; regenerate with the current make-disk (cli, 2.5 GB dmg) before trusting results |
| `work/isa-base.img` | 19.6 GB | 2026-11-29 20:30; agent-log only; `isa-warm18.img` (2026-12-01) is the warmed successor (`tools/smp/desk.sh`, TODO.md use it) | probably stale (a base for `cp -c` clones: its clones, e.g. isa-warm18, share its blocks, so deleting it may free little) |
| `work/isa-warm18.img` | 22.2 GB | the desktop image TODO.md and tools/smp/desk.sh use | keep for Phase 2's boot step |
| `work/ceiling`, `kwemu-memo`, `kwemu-up`, `kwemu-spd`, `gpu-night`, `spd-obj`, `spd-out`, `aot`, `kwemu-aot`, `kwemu-jit` | 2.1, 1.8, 1.6, 1.3, 1.8, 0.55, 0.44, 0.86, 0.63, 0.59 GB | 2026-12-01..03 research dumps; named in agent-log only (kwemu-spd and spd-out are not referenced at all) | research output, stale by name; the owner's call |
| `work/bi-d1..d19`, `bi-*-kva4`, `bi-gui*`, `bi-aot*`, `bi-next*` | ~0.23-0.33 GB each, ~40 dirs | per-experiment kernel builds; `bi-d19` (and `bi-smp`) are what serve.mjs defaults to today; `site-bi`, `site-smp` are the production pair | stale except bi-d19, bi-smp, site-* |
| `work/smp-tree` (85 MB), `xnu-smp`, `xnu-ws1`, `xnu-12377.1.9`, `w121` | small | worktrees of the SMP/old-base work | keep until item 2 is done: they are the only SMP recipe |
| `work/unkernel/.zig-cache` | 2.3 GB | current kwemu build cache | in use |

Total plausibly stale: bi-prefix 10.4 + kwemu-aotp cache 8.6 + isa-base (if unshared) 19.6 +
research dumps ~12 = up to ~50 GB, of which the unambiguous ones are ~19 GB
(bi-prefix/MB/ab.img if not a shared clone, kwemu-aotp/.zig-cache).

## 4. Phase 2: end-to-end test plan

Rules: one heavy thing at a time under `work/rerun/lib.sh` `lock_take`/`lock_free`; wait for
load < 1.5; `df -h /` > 15 GiB at every step (stop if not); kill only own pids; do not touch
the owner's Chrome, the llama-server on 8080, or ports 8100/8101. Use port 8790.

Before starting, decide (owner): (a) commit item 1 so the clone has the real state;
(b) full desktop vs. cli, because of the disk arithmetic above.

| Step | Command (in the temp clone `T=/private/tmp/xnu-e2e`, `git clone ~/Projects/xnu-wasm $T/xnu-wasm`) | Expected time (10 cores, quiet) | Disk after |
|---|---|---|---|
| 0 | `git clone` from the local path; `git -C $T/xnu-wasm status` clean; `df -h /` | 5 s | +0.12 GB |
| 1 | `scripts/setup.sh 2>&1 \| tee $T/setup.log` (clones 7 repos, zig via PyPI, kwemu `zig build -Doptimize=ReleaseFast`, A64 tests) | 3-8 min (network + zig compile of kwemu; CI's whole build job is 8-13 min) | +3 GB (zig cache 2.3) |
| 2 | `scripts/xnu-triage-all.sh` (xnu-prepare: patches 0001-0110, migcom, MIG, config; syntax, objects, trial link) | 5-15 min first time (1 h on 2 cores in the cloud) | +0.2 GB |
| 3 | `node tools/xnu-node/vendor-net.mjs` | 1 s | ~0 |
| 4 | `XNU_TIMEOUT=5 bash tools/xnu-node/boot-iter.sh work/xnugen/cfg work/triage/objects/obj work/bi` (compile port, link, asyncify, kwemu link) | 2-5 min (the agent-log says ~2 min per kernel incremental; asyncify is -O1 off by default: 52 MB module) | +0.25 GB |
| 5 | SMP kernel: today only by hand from `work/site-build/buildS.sh` (item 2). Skip with `?cpus=1`, or run the script from item 2 | ~2 min | +0.25 GB |
| 6 | `(cd web && npm ci --ignore-scripts && npm run build)`; `gpu/metal2webgpu/airwgsl-js/default.sh` | 1 min; cargo build of airwgsl_js 3-6 min | +1 GB |
| 7 | `gpu/metal2webgpu/tools/build-bundle.sh $T/gpu-bundle` | 1 min | ~0 |
| 8a | cli disk: `XNU_WASM_YES=1 XNU_WASM_OUT=$T/cli.dmg scripts/make-disk.sh cli` (writes nothing to the Desktop with `XNU_WASM_OUT`; `open -R` is skipped when it is set; check `~/Desktop` for "Upload me to *.dmg" afterwards anyway) | ~1 min (agent-log) | peak 7.5 + 2.5 GB, then 2.5 GB |
| 8b | full disk: needs >= 46 GB free by the script's own check (see item 10; 30 GB real). `XNU_GPU_BUNDLE=$T/gpu-bundle/XnuCpuMetal-bundle.tar.gz XNU_WASM_SIZE=26g XNU_WASM_YES=1 XNU_WASM_OUT=$T/full.dmg scripts/make-disk.sh full` | 5-10 min (cli took 1 min for 7.5 GB; full copies 21 GB and compresses) | peak ~29 GB, then ~8 GB |
| 9 | Node sanity: `node tools/xnu-node/udif-expand.mjs $T/cli.dmg $T/cli.img && node tools/xnu-node/hfs-rootown.mjs $T/cli.img && XNU_BOOTARGS=-s node tools/xnu-node/run.mjs work/bi/xnu.wasm --boot --disk $T/cli.img --net` | 1-2 min | +9.6 GB for the .img (delete after) |
| 10 | Chrome (own instance, own profile; Playwright `channel:'chrome'` in a new `--user-data-dir`, never the owner's profile): `node web/serve.mjs --build work/bi --smp-build work/bi-smp --port 8790 --disks $T &` then `cd tests/browser && npm ci && node chrome-desk.mjs --base http://127.0.0.1:8790/ --img $T/full.dmg --q 'cpus=1' --profile $T/chrome-profile --out $T/desk --apps --settle 120` | prompt 5-10 min, Dock+Finder 10-40 min on one CPU (recorded: Dock ~2 min after the prompt on warm images, a login storm at ~37 min on 1 CPU); 4 CPUs ~60-70 s to the prompt on a warm clone, 108-171 s on others (agent-log 2026-12-03) | profile OPFS: up to the disk's written blocks, ~21 GB + overlay; delete the profile after |
| 11 | Pass criteria: console prompt `xnu-wasm# `; `pgrep -x Dock`, `Finder`, `WindowServer` all present (chrome-desk checks Dock and Finder); screenshots in `$T/desk/*.png` show the desktop; with `--apps` TextEdit opens (a window counts only when seen in a screenshot). Record a table of times and the kernel's sha256. | | |
| 12 | Cleanup: kill the serve and Chrome pids you started; `rm -rf $T` (images, profile, clone, `work/`), check `~/Desktop` and `/private/var/folders/*/xnu-wasm-disk.*` for leftovers, `hdiutil info` for a stale attach; `lock_free` | | back to ~37 GB |

Suggested order given the disk: run steps 0-9 with the cli profile (peak ~12 GB over the
build), which exercises setup, build, page, make-disk and a Node boot; then boot the desktop
in Chrome from the existing `work/isa-warm18.img` (`cp -c` clone to `$T`, no extra space)
against the fresh clone's kernels, which tests everything except a freshly made `full` image;
run 8b only after >= 20 GB more is freed (or on an external volume with `TMPDIR` set there).
