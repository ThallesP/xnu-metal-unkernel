# Putting the host-GPU Metal device on a user's disk (2026-11-30: section 1's build, site and make-disk are implemented, see Status; the rest is a plan)

**Status, 2026-11-30 (section 1 only).** Implemented, not run end to end:
- Done: `build-bundle.sh` (1a); `deploy/build-site.sh` builds the bundle and serves `gpu-bundle/XnuCpuMetal-bundle.tar.gz` + `.sha256`,
  `source/xnu-cpu-metal-src.tar.gz` and `licenses/{GPL-2.0-or-later,BSD-2-Clause-Patent,MIT}.txt`, its home-path guard also scans the unpacked
  archives; `scripts/make-disk.sh` (full profile, before the trust cache) fetches and verifies the sha256, unpacks into `Library/GPUBundles`,
  sets `CA_DISABLE_GENERIC_SHADERS` in WindowServer's job, and stops with the reason if it cannot (`XNU_NO_GPU_BUNDLE=1`: go on without; `XNU_GPU_BUNDLE=FILE`
  (+ `FILE.sha256`): a local archive; `XNU_GPU_BUNDLE_URL`: another base URL; the owner's decision (b) below was taken: stop). The lavapipe path
  stays in make-disk, only with `XNU_LAVAPIPE=1`. THIRD_PARTY_NOTICES has the bundle's own section; SPDX MIT lines on our glue.
- Tested: the make-disk functions on a fake volume (success from a local archive and a `file://` base, wrong sha256, missing archive, missing
  `.sha256`, no site, an archive with files outside the bundle, `XNU_NO_GPU_BUNDLE=1`, `XNU_LAVAPIPE=1`, cli profile untouched; the unpacked bundle's
  signature verifies; WindowServer's plist gets the variable); `bash -n` on both scripts; `build-bundle.sh` twice, same bundle hash.
- Not tested: a run of `build-site.sh` (not run; read and `bash -n` only); `make-disk.sh` on a real image, with a real download or
  with `curl | bash` on a Mac without Command Line Tools; the trust cache holding the bundle's cdhashes; loading the bundle in a guest; the
  version handshake and everything under "Does the host GPU answer?"; the page-side pack (section 2); legal review of the licenses.
- Ownership: nothing sets owners, as for every other file (the import makes them root's).

Owner's decision: WebGPU only. The software path (lavapipe) stays as it is, by `XNU_WASM_GPU_BUNDLE`, and gets no more work.

## 1. The bundle in make-disk's full profile

**Today.** scripts/make-disk.sh installs a bundle only if this checkout has one built (lavapipe, 165 MB), relabels it with
python3 and signs it. Run as `curl | bash` there is none, and /usr/bin/python3 on a Mac without the Command Line Tools
is a stub that asks to install them.

**Prebuilt and served, not built there.** The plugin needs clang and a macOS SDK with the private IOGPU framework's stub. So
deploy/build-site.sh builds `guest/XnuCpuMetal-<version>.tgz`: arm64, relabeled arm64e, ad-hoc signed, root-relative, ready to
unpack. On the user's Mac: curl, shasum, tar, PlistBuddy. No Xcode, Command Line Tools, python3 or codesign.

| In the archive | Size | License |
|---|---|---|
| MacOS/XnuCpuMetal (the plugin, xnulinux, our patch 0002) | 315 KB (240 KB stripped) | GPL-2.0-or-later; XnuCpuMetalShim.h BSD-2-Clause-Patent |
| Frameworks/libxnu_m2v.dylib (gpu/metal2webgpu/guest) | 82 KB | MIT OR Apache-2.0 (ours) |
| Info.plist, a NOTICE, the license texts | 20 KB | |
| the archive, gzip | about 110 KB | |

Checked: the plugin links against our dylib alone (it needs 142 of its 145 functions; otherwise only system frameworks). metal2vulkan, Mesa, the Vulkan loader
and LLVM are not in the binary and not in the source offer. This build has not run anywhere yet (the ones that did were linked against
metal2vulkan's library and loaded ours).

### 1a. Built: the local build (gpu/metal2webgpu/tools/build-bundle.sh OUT, 2026-11-30)

`build-bundle.sh OUT` makes `XnuCpuMetal.bundle/`, `XnuCpuMetal-bundle.tar.gz` and `xnu-cpu-metal-src.tar.gz`, each with a `.sha256`. It takes
the plugin from work/xnulinux **by `git show` of b180a6a** (not the shared working tree), applies patch 0002 in a temp copy, builds our dylib and the
plugin from fixed relative paths, strips, relabels arm64e, signs ad hoc, and checks (`build-bundle.sh --check DIR`: libraries only /System,
/usr/lib and our dylib; every binary signed and verifying; no `/Users` or account name). Archives: fixed mtime, owner and order, `gzip -n`.
The source archive holds the same script, and run from the unpacked archive it makes the same bundle archive.
- Measured: two runs gave byte-identical archives (bundle 121,883 bytes, source about 76 KB); the source archive's build gave the same bundle hash.
  The plugin is 257 KB and the dylib 114 KB stripped (the table above says 240 KB and 82 KB: older numbers).
- The bundle links no Mesa, lavapipe or Vulkan; its only non-system library is the dylib.
- Untested: loading in a guest (the host probe on this Mac says "no XNUWasmGPU service (host GPU) ... no device", as it must without a guest); a different
  Xcode/SDK or clang may give other bytes (reproducible on one toolchain, not across them); signatures are ad hoc, so the bundle's cdhashes
  change with any rebuild, and make-disk's trust cache must be made from the unpacked file; the licence text for the plugin's GPL-2.0-or-later
  and the "Apache-2.0 offer" for the dylib are as the doc above says, nothing legal was checked; `-fixup_chains` is passed to the plugin as well as the dylib
  (patch 0001 did that for the lavapipe build).

**Licenses.** The site already serves GPL (kwemu) and AGPL (airwgsl) binaries with their source beside them; the same here:
- `/source/xnu-cpu-metal-<rev>.tar.gz`, 76 KB: the plugin, its shim, Info.plist and xnu_m2v.h from xnulinux
  (b180a6a), patch 0002 and its date, our m2w_guest.c and m2w_proto.h, relabel-arm64e.py, the build script, GPL-2.0 and BSD texts. "Complete
  corresponding source" with the script that makes exactly the served file.
- THIRD_PARTY_NOTICES, /licenses, and a NOTICE in the bundle saying where the source is.
- Our dylib goes under MIT there (Apache-2.0 does not combine with GPL-2.0; MIT does).
- The plugin is loaded into Apple's processes (WindowServer) on the user's own disk. Whether GPL-2.0's system-library clause
  covers a plugin's host is a question I cannot answer; the owner decides. xnulinux ships the same plugin for the same use.

**In make-disk**, where the Metal section is now (it is before the static trust cache, so the bundle's code directories get into
it without more work; a bundle staged afterwards, as in isa-login3.img, is not):
1. full profile only: fetch from the site, or take a local build (a checkout with clang: the same script). `XNU_WASM_GPU_BUNDLE` still installs any other bundle.
2. compare sha256 with the value build-site.sh wrote into make-disk.sh; unpack to /Library/GPUBundles.
3. PlistBuddy: CA_DISABLE_GENERIC_SHADERS=1 in WindowServer's job.
4. no owners to set: the import makes everything root's, and the homes have their list (xnu-wasm-owners).
5. no bundle (no network, wrong sum): **stop**, with the reason. A full image without a Metal device cannot show a desktop. `XNU_WASM_NO_GPU=1` makes one anyway.
stage-host-backend.sh stays for existing images and uses the same script for the build.

**Does the host GPU answer?** Today: without one the kernel publishes no XNUWasmGPU, but always the accelerator; the plugin then returns nil and
WindowServer aborts 30 s later, again and again; nothing says why. And a disk outlives the page that made it, with no version between them.
- *Page, before the boot*: a Full boot without WebGPU says so (web/compat.mjs knows it) and offers the shell; no boot that cannot work.
- *Kernel*: `xnu_host.gpu_present()` returns the protocol version the host speaks instead of 1 (0: none; 1 stays 1, so old hosts and kernels
  still match). With 0: no accelerator either, and one line: "no host GPU (WebGPU): no Metal device; the desktop cannot start". The version goes to
  the plugin in kM2WInfo.
- *Plugin, at open*: the version it needs against the host's; then the first batch (the process's name, sent already) must be answered within
  2 s of it. Else the device is nil, with one line to the system log and, when the kernel is reachable, the console: which of "no service", "page speaks protocol N, this
  disk needs M: reload the page or make the disk again", "the host GPU did not answer". The 2 s only count while the host runs.
- *Host*: refuses an arena of a newer version by name.
- Not known: what WindowServer does without an accelerator beyond the abort after 30 s (docs/gui-plan.md row 6). Whether its job should be off then is
  read from one boot with XNU_GPU unset.

**Order of work** (each tested before the next; no boot needed up to the last): build script + source archive; make-disk section against a small
made-up volume (tests/disk: unpack, plist, trust cache holds the cdhashes, wrong sum stops); version in kernel, plugin, host (host test, plus
single-user in the guest: device, no device, old version, host that never answers); site; then a full make-disk run and a GUI boot.
About a day without the boots.

**For the owner to decide**: (a) serving the GPL plugin with its source as above; (b) make-disk stopping when the bundle cannot be fetched.

## 2. The pipeline pack for the page

The pack is WGSL translated from Apple's shaders: a derivative of their code, so **not served and not in an image made elsewhere**. What made it
is: the list of requests (function names, constants, formats, bindings; no code). 74 requests, 362 KB, 5.5 KB gzipped.
- The site serves `gpu/requests-<translator id>.jsonl` (id: airwgsl-js/source-id.mjs, in the module as m2w_source). Built by build-site.sh from a
  list in the repo, refreshed from boots' `requests.jsonl`.
- The page translates it **when the guest gives it a library** (LIBRARY_NEW: QuartzCore's and SkyLight's metallibs are in guest memory then), in idle
  slices: all of it takes 5 s (0.15 s at most at a time), into IndexedDB under the usual keys, and makes the pipelines (0.9 s in Chromium). Nothing to read from the disk, nothing at make-disk
  time, no Apple bytes on the site. The first boot translates while WindowServer starts, later ones have it.
- Versions: the keys begin with the translator's hash; at start, entries of other hashes are deleted (IndexedDB keeps them for ever now). Another macOS: other AIR,
  other keys, the same list.
- Node: the same code; a directory instead of IndexedDB. pretranslate.mjs stays for measuring.
- Risk: a translation in a slice delays a batch by up to 0.15 s once. Not measured in a boot.
