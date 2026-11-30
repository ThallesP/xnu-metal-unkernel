# Code signing in xnu-wasm

## How a Mac does it

XNU parses a binary's code signature itself (`ubc_cs_blob_add`): the
SuperBlob, the code directories, the cdhash (the best code directory's hash,
20 bytes) and, as pages are faulted in, each page's hash. What the signature
is *worth* comes from AMFI (AppleMobileFileIntegrity.kext, closed), through
`mpo_vnode_check_signature`:

- every signature AMFI accepts is `CS_SIGNED` (ad-hoc ones too);
- code whose cdhash is in a **trust cache** is platform code:
  `CS_PLATFORM_BINARY` (and the kernel adds `CS_DYLD_PLATFORM` to processes
  whose dyld is platform code). The static trust cache, which lists every
  binary of the OS, sits in Preboot; iBoot loads it and AMFI's libTrustCache
  answers the kernel's queries (`amfi->TrustCache.query`: exec, the shared
  region's "in trust cache" check);
- policy flags: `CS_HARD`, `CS_KILL`, `CS_RESTRICT`, `CS_ENFORCEMENT`,
  `CS_REQUIRE_LV` (library validation), `CS_ENTITLEMENTS_VALIDATED`;
- user space reads the result with `csops` (`CS_OPS_STATUS`, `CS_OPS_CDHASH`,
  entitlements) and judges peers by it: Security.framework's SecCode,
  SecTask, libxpc launch constraints, SecurityAgent's "Apple software only".

Measured on this Mac (`tests/darwin/probes/secprobe.c`): Finder, Dock,
loginwindow `0x26017b01`; Chrome (Developer ID) `0x22017b01`; an ad-hoc
binary `0x22000201`.

## What xnu-wasm does

The same split, with our stand-ins for the closed parts:

1. **make-disk builds the static trust cache** (`scripts/make-disk.sh`,
   "static trust cache", embedded perl so the script stays self-contained):
   the cdhash of every code directory (SHA-1 and SHA-256 alike) of every
   signed Mach-O, fat slice and dyld shared cache file on the image, in
   Apple's trust cache format version 2 (header `u32 version, u8 uuid[16],
   u32 count`; entries `u8 cdhash[20], u8 hash_type, u8 flags, u8
   constraint_category, u8 reserved`, sorted), written to
   `/System/Library/xnu-wasm/StaticTrustCache`. ~8,400 cdhashes / 200 KB for
   the full profile. `tools/xnu-amfi/trustcache.sh ROOT OUT` runs the same
   generator (for an existing image: attach it with `hdiutil attach
   -imagekey diskimage-class=CRawDiskImage`).
2. **The kernel loads it at boot** (patches/xnu 0042: `bsd_init` right after
   the root vnode is set, before launchd's exec; file read instead of
   iBoot's memory map so the dropped .dmg is all a browser needs).
3. **libTrustCache's interface** over it (`port/bsd-wasm/wasm_trustcache.c`,
   registered in `wasm_amfi.c`): `query` (binary search), `queryGetTCType`
   (static), hash type, flags, constraint category, `checkRuntimeForUUID`.
   XNU's own callers (shared region, exec) use it unchanged.
4. **AMFI's verdict** (`wasm_amfi.c`, `mpo_vnode_check_signature`): after
   XNU's validation of the blob, `CS_SIGNED`; `CS_PLATFORM_BINARY` if the
   cdhash is in the trust cache; `CS_ENTITLEMENTS_VALIDATED` if the
   signature carries entitlements. Result in the guest: launchd
   `0x26004001`, bash `0x26000001`, an ad-hoc binary `0x22000001`.

Not done on purpose: `CS_HARD`/`CS_KILL` (a page that fails its hash would
kill the process; emulation bugs should not look like tampering),
`CS_REQUIRE_LV` (library validation: make-disk's ad-hoc shims are inserted
into platform daemons, e.g. opendirectoryd's NULL-lock interposer), and
CMS/certificate checks of non-platform signatures (CoreTrust's job: every
signature XNU parses is accepted). Entitlements stay the developer-VM policy
of `wasm_amfi.c` (granted, except a deny list). Boot-arg `wasm_cs_signed`:
-1 (default) on when the trust cache loaded, 1 always, 0 never (status then
says `CS_VALID` only, the old behaviour).

## Next

- Launch constraints and lightweight code requirements (`__mac_syscall`
  AMFI 102, libxpc peer checks) answer "match" for everything; they could be
  evaluated against the trust cache entry's constraint category and the
  process's real status.
- amfid's questions (non-platform code) are not routed anywhere: no amfid
  is needed while every signature is accepted.
- The trust cache could carry the image's own extra binaries (make-disk's
  shims, tools/guest) as a second, "loadable" cache instead of being
  non-platform code.
