# A disk without a Mac: from Apple's restore image

Today the disk comes from `make-disk.sh`, which copies the visitor's own Mac.
For anyone else, the model stays "the visitor gets macOS from Apple; we never
host Apple software". The plan below builds the disk from Apple's public
UniversalMac restore image (the IPSW that Virtualization.framework installs),
reading only the parts it needs, on any OS or in the page.

Licensing note for the owner: macOS's license allows virtualization only on
Apple hardware. On anyone else's device that is the visitor's question, not a
technical one. It is still worth deciding how the page words it.

## What the restore image is (measured, 26.6.2 / 25G83)

- **Where:**
  - Apple's catalog `mesu.apple.com/assets/macos/com_apple_macOSIPSW/com_apple_macOSIPSW.xml`
    lists only the newest release (27.2.1 today).
  - Older URLs come from `api.ipsw.me/v4/device/VirtualMac2,1?type=ipsw`.
  - 26.6.2 is
    `updates.cdn-apple.com/2026SummerFCS/fullrestores/140-75212/A2A24B94-1FC1-45A3-93F7-C51B02AF1F4D/UniversalMac_26.6.2_25G83_Restore.ipsw`:
    19.77 GB.
- **HTTP:** the CDN answers Range requests (`Accept-Ranges: bytes`) but sends
  no CORS headers. A CORS preflight (OPTIONS) gets 403. A page can't read it
  directly.
- **Layout:** a ZIP64 archive with 1527 entries. The big images are *stored*
  (method 0), so a byte range of the IPSW is a byte range of the image. From
  `BuildManifest.plist`:

| Role | Entry | Size | Form |
|---|---|---|---|
| OS (the sealed system volume) | `094-96884-092.dmg.aea` | 9.86 GB | AEA-encrypted |
| Cryptex1,SystemOS (the dyld shared caches) | `094-97105-093.dmg.aea` | 5.9 GB | AEA-encrypted |
| Cryptex1,AppOS (Safari and friends) | `094-96883-093.dmg` | 31.5 MB (50 MB raw) | plain APFS (`NXSB` at 32), deflated in the zip |
| BaseSystem (recovery) | `022-22048-093.dmg.aea` | 1.09 GB | AEA |
| RestoreRamDisk (two) | `094-96989-093.dmg`, `094-97199-093.dmg` | 168 MB each | plain |
| ExclaveOS | `094-96734-093.dmg.aea` | 176 MB | AEA |

- **AEA** (Apple Encrypted Archive), from the OS image's header:
  - Magic `AEA1`, profile 1: a symmetric key, HKDF-SHA256 key derivation,
    AES-CTR, HMAC-SHA256, no signature.
  - Its 2568 bytes of auth data hold `com.apple.wkms.fcs-key-url`
    (`https://wkms-public.apple.com/fcs-keys/<id>`). That redirects to
    `fcs-keys-pub-prod.cdn-apple.com`, which serves a 241-byte public PEM, also
    without CORS.
  - It also holds `com.apple.wkms.fcs-response` (`enc-request`, `wrapped-key`).
    HPKE on P-256, with that key, unwraps the archive key.
  - The payload is clusters of segments, each with its own derived key and MAC,
    so any segment decrypts on its own. To find a segment, walk the cluster
    headers: a few dozen small range requests for a 10 GB image.
  - Prior art: blacktop/ipsw's `ipsw fw aea` (MIT) implements exactly this.

Prototype: `tools/ipsw/remote-zip.mjs` (Node and browsers) lists the IPSW's
central directory and fetches single entries over range requests. It fetched
`BuildManifest.plist` (26.5 MB), the AppOS cryptex (31.5 MB in 1.7 s) and the
OS image's AEA header, without downloading anything else:

```
node tools/ipsw/remote-zip.mjs URL                       # 1527 entries, 18.41 GiB, largest first
node tools/ipsw/remote-zip.mjs URL BuildManifest.plist out.plist
```

## The plan

Every stage is plain JS or wasm, so the same modules run in the page (Worker)
and in Node on Windows, Linux or macOS (a `make-disk.mjs`).

0. **Bytes from Apple** (0.5 day).
   - A pass-through Cloudflare Worker next to `deploy/wisp-worker`.
   - It allows only `updates.cdn-apple.com`, `fcs-keys-pub-prod.cdn-apple.com`,
     `wkms-public.apple.com` and `mesu.apple.com`.
   - It forwards GET and HEAD with `Range`, adds `Access-Control-Allow-Origin`
     and `Cross-Origin-Resource-Policy`, and caches nothing on our side.
   - Or the visitor downloads the IPSW and drops it on the page: same code,
     with FileReaderSync instead of range requests.
1. **AEA random access** (2 to 3 days).
   - WebCrypto has every primitive: ECDH P-256 + HKDF + AES-GCM for the HPKE
     unwrap, AES-CTR + HMAC for segments.
   - An index of segment offsets, built from the cluster headers, is cached in OPFS.
   - Segments compressed inside AEA, if any, need LZFSE (below).
2. **Decompressors** (0.5 day): Apple's `lzfse` (BSD-3, LZFSE and LZVN) built
   to wasm. APFS's decmpfs files and UDIF `ULFO` chunks need it too.
3. **APFS, read-only.** Container superblock, object map, the volume's file-system
   tree (inodes, directory records, extents, xattrs), and decmpfs. Choose one:
   - a JS reader: 1 to 2 weeks, about 1.5 to 2k lines;
   - libfsapfs (LGPL-3) via emscripten: 3 to 4 days;
   - blacktop's go-apfs (MIT) via `GOOS=js`: larger output.

   The JS reader keeps one toolchain and fits the lazy design best.
4. **The disk the kernel mounts** (HFS+, as today).
   - a. **Write an HFS+ image** from the selected files: catalog, extents and
     attributes B-trees, hard links (the private directory), symlinks, BSD
     owners and modes, case-sensitive HFSX keys (about 1 week). The file lists
     are make-disk.sh's, shared rather than copied.
   - b. **Better: synthesize it lazily.**
     - Build the HFS+ metadata up front from the APFS tree (about 400k files:
       a catalog of a few hundred MB, cached in OPFS).
     - Map each file's HFS+ extents to "this APFS file", so a block read
       fetches, decrypts and decompresses only what the kernel touches, through
       `web/lazydisk.mjs`'s device and write overlay.
     - Extra 1 to 2 weeks on top of 4a. For scale, booting to a shell from a
       local .dmg touched 679 MB of disk and fetched 233 MB over HTTP
       (docs/any-host.md).
5. **make-disk's own steps in JS** (3 to 5 days).
   - `master.passwd` from the image's passwd, the swap directory, the MDS
     databases, the desktop user, the launchd plist edits.
   - The static trust cache: code signing now needs it, and it is computed
     from the image's cdhashes, so JS can build it.
   - The stand-ins we install, from this site.

Sizes:
- **Full fetch:** the OS and SystemOS images are 15.8 GB.
- **cli profile, built as a file:** reads only the files it keeps (a few GB,
  plus metadata).
- **Lazy, 4b:** the metadata pass (AEA cluster headers, the APFS tree)
  plus whatever the guest reads.

Recommendation: build stages 0 to 3 as a Node CLI first, with stage 4a. That
gives Linux and Windows users a `.dmg`, and the page can test the same modules
in a Worker. Then do 4b, so the page boots straight from Apple's CDN with no
up-front download. Total: about 4 to 6 weeks for the in-page path; the CLI
alone, about 3.
