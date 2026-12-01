# First login work in the disk maker: a design study

Status: design only. No boot, no image build and no `make-disk.sh` run was done for this
note (make-disk needs 46 GB free for the full profile). Each claim is marked **verified**
(read in the repo or run on this Mac today, read-only) or **inferred**.

## The problem

A fresh disk reaches the Dock in about 31 min in Chrome; the same disk used once reaches it
in 2.5 to 4.7 min (agent-log.md, "the desktop driven in Chrome", "CHECKPOINT"; boot 12 was
15 min in Node on a fresh disk, boot 14 about 6.5 min on its second boot). The difference is
first-login work: LaunchServices registration (lsd), icon caches (iconservicesd/agent), mobileassetd,
secinitd, opendirectoryd, duet/coreduet, Spotlight (mds), preferences, new-user setup plug-ins.
The owner's decision: do that work in the disk maker "as long as you can guarantee correctness".

What the disk maker produces today (verified, scripts/make-disk.sh): a case-sensitive journaled
HFS+ image built by `cp` from the host's own system files; system accounts rebuilt from `dscl`
into dslocal; for the `full` profile a desktop user (`tools/xnu-gui/desktop-user.sh`: uid 501,
autologin, `.AppleSetupDone`); a static trust cache; output as UDZO. It never runs a guest
binary. It detaches the volume cleanly before converting, so the image is already
fsck-clean and unmounted. The site later inflates it into OPFS (host/udif.mjs, web/lazydisk.mjs
with a 4 KiB write overlay in OPFS) and makes files root's (host/hfs-rootown.mjs, which needs a
cleanly unmounted volume).

## 1. The options

### (a) The disk maker runs our emulator headless on the Mac

What it needs: the kernel (`xnu.wasm`, `kwemu.wasm`), host/kernel.mjs, a block device, a JS runtime.

- **Node**: not on a stock Mac (verified: no `node` in a fresh macOS; one is installed on this
  machine via nvm, which proves nothing for users). tools/xnu-node/run.mjs is the existing
  headless runner and needs Node >= 24 (memory64; this machine has 22.x, so the run script's header
  is the requirement, not what is installed here).
- **System `jsc`** (verified: present at
  `/System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc`, not on PATH):
  Safari 26.6.2's engine. Verified here: `WebAssembly` and `SharedArrayBuffer` exist,
  `WebAssembly.Suspending`/`promising` (JSPI) do not, no `Worker`. docs/any-host.md (verified,
  read): no memory64 by default, with `--useWasmMemory64=1` a memory64 module compiles but never grows,
  no multi-memory. So only the 32-bit lowered kernel (`xnu32.wasm`, "w32") can run under jsc, as
  tools/xnu-jsc/run.mjs does for a RAM-disk guest. Its disk story is missing: jsc's shell reads
  whole files only (run.mjs header), so a multi-GB HFS+ disk needs a new host disk (inferred: a native
  helper or a chunk server; nothing exists).
- **Kernel requirements** (verified): the kernel is synchronous with Asyncify fibers (host/kernel.mjs
  header, docs/smp-plan.md), not JSPI; the `machine-layer.md` JSPI text is the plan not the build.
  So JSPI is not a blocker; memory64 (or w32) and synchronous disk calls are. w32 has a 4 GiB layout limit; the
  desktop boots measured so far were on memory64 with 2 to 4 GiB of RAM (agent-log). Whether the
  full desktop login runs on w32 in jsc at all is **not tested**. Speed in jsc is unknown (inferred: slower than Chrome's
  V8; the kwemu CPU is a JIT-to-wasm design, and jsc's wasm tiering differs).
- **GPU**: the desktop needs a Metal device. The host GPU path (host/gpu.mjs) is WebGPU in a
  browser; jsc has none. Headless would need the parked lavapipe bundle (software, slow) or a native
  Metal translator. Login without a GPU (WindowServer crash-loops) is the unfinished part
  (agent-log: "the desktop cannot start" without the bundle). Much first-login work (iconservices,
  Dock, Finder) is GPU-driven (iconservicesagent opened the GPU in a boot, verified in the log).
- **Time**: the first login is the slowest thing we have (31 min in Chrome with the host GPU). On a user's
  Mac in jsc it would be at least that, in a terminal, while the user watches `make-disk`.

Verdict: possible in principle, but needs a runtime the stock Mac has in jsc without memory64
(so w32), a disk bridge, and a GPU path jsc lacks. Largest work, least evidence. Not first.

### (b) The page does it: boot once, settle, shut down, keep or export

After the site imports the disk, it boots it once to a settled desktop (detect: the Dock process
up, load average low for N minutes, no `lsd`/`iconservicesd` activity), asks the guest to shut
down, waits for the kernel's `halt(0)` (host/kernel.mjs: `GuestHalt`), and marks the overlay
"warm". The state is already kept: web/lazydisk.mjs writes into an OPFS overlay, so the used
disk persists across visits (verified; boot 14 and the checkpoint "used disk" are exactly this).

Pros: all code paths exist (a used disk reaches the Dock in 2.5 to 4.7 min); the work is done
by macOS itself on this exact build; nothing to precompute. Cons: the user waits 31 min once, and
the overlay is per browser, per origin (lost with site data); an "export" (write the overlay merged
into a `.dmg`) does not exist. Also the first-login state includes things the page's *session*
decides: user name, uid, time zone, locale, the window server's display id (inferred), so it must
be done with the same disk-maker defaults. It is correct by construction but not faster for
the first visitor, which was the point.

### (c) The disk maker precomputes the databases on the Mac, without booting

Per database, what ties it to its environment, and whether Apple's own tools on the host can write
it into the mounted image. **Everything here is inferred** unless marked: nothing was run, and the
formats are private.

| State | Where (inferred unless marked) | Tied to | Host tool on a mounted volume | Verdict |
|---|---|---|---|---|
| LaunchServices (csstore, lsd) | per-user, under the user's Darwin cache dir in `/private/var/folders/..` (verified on this Mac: a `com.apple.LaunchServices.dv` entry exists there), plus a system one | bundle paths, bundle mod dates and **inode/file ids** of each registered bundle, the uid, OS build (a "database version"), volume (device) | `lsregister` exists (verified: `Support/lsregister`, `-f -r -R -dump -gc -seed`). It registers into the *host's* running lsd database; there is no documented flag to target another volume's store or path prefix | cannot produce a store for the image's paths and ids; `-dump` can read a `.csstore` file (verified in its help), so it can verify, not build |
| Icon caches (iconservices) | `/Library/Caches/com.apple.iconservices.store` (verified exists on this Mac) and a per-user store | bundle paths and mod dates, the uid, appearance, display scale, GPU-rendered (RenderBox) | none (`iconservicesagent` man page: it is the generator; `iconutil` only converts icns) | cannot; needs the agent running |
| Spotlight (mds) | `/private/var/db/mds` (verified exists) and a volume `.Spotlight-V100` | **volume UUID**, file ids, importer versions | `mdutil -i off/-E` can turn indexing off or erase (verified man page) | do not precompute; disable and erase, or let it be empty. A policy, not a database |
| mobileasset | `/private/var/MobileAsset`, `/private/var/db/...` | OS build, device model, network catalogs | none | skip: start empty; the daemon fetches on demand (inferred: the first-login cost is its network timeouts) |
| opendirectoryd / dslocal | `/private/var/db/dslocal/nodes/Default` | the account GUIDs, uids; password hash | `dscl`, plist writers | **already done** by `make_dslocal` and `desktop-user.sh` (verified) |
| TCC | `/Library/Application Support/com.apple.TCC/TCC.db`, per-user `TCC.db` | the OS build's schema; csreq blobs of the apps; SIP-protected | none | start absent; macOS creates it |
| Keychains | `/Library/Keychains`, `~/Library/Keychains` | the user's password, machine-bound keys (inferred) | `security create-keychain` | would carry a host-made secret; do not copy host keychains; create the user's with the guest password |
| Preferences | `~/Library/Preferences/*.plist`, `/Library/Preferences` | mostly plain; some hold machine/host UUIDs (`ByHost`) | `defaults write` / `plutil` | partly: **only keys we set on purpose** (autologin, Dock layout), never `ByHost` files |
| secinitd, duet/coreduet, setup choices | `/private/var/db/...`, per-user | sandbox extension state, interaction history, per-uid `com.apple.sbd` | none | start empty |

Net: apart from accounts and a few preference keys (already done), nothing in this list can be
produced from the host's tools into the image. The one tool that exists, `lsregister`, writes the
host's own store with the host's volume and file ids. Producing the same bytes by writing the
csstore format ourselves is a reverse-engineering project and cannot satisfy "what macOS itself
writes". Not recommended.

### (d) Hybrid

- (c) for what is a policy (dslocal, autologin, `.AppleSetupDone`, Spotlight off, empty TCC),
  (b)-style boot for what must be macOS's own writing, **moved to a place the user does not wait**:
  do it once on our side, off the user's machine.
- That suggests (d'): **a published "warm" image delta**. We boot a clean disk once in the
  lab, and ship the result. This breaks the rule that the disk is built from the user's own Mac
  (the site serves nothing of Apple's; the owner's decision "Mac-only make-disk"), and the delta
  would contain Apple-derived state for this build only. A user's Mac is on 26.6.2; the doc's target is
  26.6 (memory file), so the delta could be keyed by the build. The legal/ownership question is the
  owner's; the technical one is whether the state is portable across Macs: inode numbers and volume
  UUIDs are assigned by the disk maker's own `hdiutil create`, so a delta applied to a different
  image would have wrong ids (inferred; the verification below would catch it). Therefore a shipped delta is
  safe only if the *container image is also ours*, which contradicts the design. **Rejected** unless the owner
  changes the Mac-only decision.
- (d''): the site warms in the background (b) while the user gets a usable but slow desktop, and
  **exports the warmed overlay back to a file** (merged `.dmg`) so the user keeps it and any later
  import is warm. This keeps the Mac-only rule and the "macOS writes it" rule.

## 2. Correctness rules ("the guarantee")

What a guarantee can honestly be: **the warm state is what macOS wrote itself, on this very disk,
and we can detect when it no longer matches**. We cannot prove byte-equality with a first login,
because first login is not deterministic (timestamps, uuids, ordering); we can check
*equivalence* of the things that matter.

Rules:

1. **Same build and same disk.** The warm state is produced by the guest booted from this image,
   so it carries the image's volume UUID, inode numbers, bundle paths and OS build. Never moved
   between images. Stamp `/.xnu-wasm-warm` with: OS build (`sw_vers` in `.xnu-wasm-source`, verified exists),
   the hash of the sorted list of installed bundles (path, CFBundleVersion, mod time), volume UUID,
   kernel and kwemu hashes that did the warming, our patch set id, uid and user name.
2. **No host identifiers.** The guest has no host identity to leak: make-disk copies system
   files only, accounts are rebuilt with no passwords or personal accounts (verified in `make_dslocal`),
   and the desktop user is the fixed `xnu`. Add a scan for the host's user name, host name, serial,
   hardware UUID, Apple ID and home path in every file under `/private/var/db`, `/Library`, `/Users` before
   export; a hit fails the warm. (The scan is new; an `ioreg`-style value read on the
   host at make time is only used as the *search pattern*, never written.)
3. **Clean end.** The guest must reach the kernel's `halt(0)` after launchd's orderly shutdown
   (agent-log: boot 11 "I first reported a clean shutdown; wrong": the check must be mechanical,
   not a log line). Then, offline on the Mac or in the page's HFS reader: journal empty (journal
   info block and `lastMountedVersion`), the volume header's `kHFSVolumeUnmountedBit` set,
   `kHFSVolumeInconsistentBit` clear, and `fsck_hfs -n` clean (verified: the log already runs
   `fsck_hfs` on a halted image; agent-log line ~2226-2231). The unmounted bit and journal
   are also what host/hfs-rootown.mjs requires.
4. **Quiet.** Shut down only after the machine has been idle: no running `lsd`, `iconservicesd`,
   `mds`, `mobileassetd`, `secinitd` work for a window (load < 0.5 for 5 min), so no database is mid-write.
5. **Whole or nothing.** The warm overlay is committed by a single rename of the overlay/index
   pair after the clean halt, so a tab closed mid-warm leaves the cold disk, not a half-warm one.

Verification (each is a test we can run, none has been run):

- **Equivalence with a real first login** (lab, once per OS build and per change of the patch set):
  take a fresh image F, boot to a settled desktop, clean-halt: F1. Take the same image, boot,
  settle, halt, boot again, halt: F2, F3. Compare, with the guest's own tools offline or in a
  maintenance boot: `lsregister -dump` of the system and user stores (count, bundle list,
  and the hash of the sorted `path+version+uuid` per entry, excluding ids and dates); the
  icon store entry list; the `defaults read` of the chosen preferences; the dslocal plist set; `launchctl`
  job list. Rule: F2 and F3 equal each other and equal F1 on those hashes (the third boot
  separates "settled" from "still changing"). Differences only in an allow-list (timestamps,
  ids, per-boot UUIDs, caches' LRU order).
- **Time as an oracle**: a warmed disk's next login should be in the used-disk range
  (2.5 to 4.7 min in Chrome) and its second login should not be faster by more than noise;
  if it is, work remained.
- **Self-check at boot** (a small host-side check before the guest starts, plus a guest launch
  daemon): the stamp matches the image's current OS build, the bundle-list hash recomputed from the
  disk's directory (the page already reads HFS: host/kernel.mjs `hfsVolume`, hfs-rootown), the volume
  UUID in the volume header, the kernel hash. Mismatch means **discard the warm state and redo it**:
  the overlay's warm commit is deleted and the disk boots cold, once, and re-warms. In the guest, a
  boot-time `lsregister -dump` count against the bundle list (a mismatch leads to the same discard).
- **Redo rule**: automatic, without asking, because the cold path is always correct (a fresh
  disk works); the guarantee is "warm is an optimisation that can be thrown away", never a different
  semantics.

What could go wrong silently, and its detection:

| Failure | Why silent | Detection |
|---|---|---|
| Stale csstore after the app set changes (the profile `dev` adds the Command Line Tools; a different profile or macOS patch) | LaunchServices would show missing or ghost apps | bundle-list hash in the stamp, `lsregister -dump` count at boot |
| Wrong volume or file ids (warm state copied to another image, or the disk re-made) | Spotlight and LaunchServices key on them (inferred) | volume UUID in the stamp; never move warm state; self-check |
| uid mismatch (a second user, or uid != 501) | per-user caches (`/var/folders/..`) are keyed by uid | stamp lists uid and user; a new user gets the first-login path, as on a real Mac |
| Unclean snapshot (halt mid-write, overlay torn) | HFS replays or the databases are corrupt; the 2nd boot hung once for a different reason (agent-log boot 13, `dirs_cleaner`) | journal/unmounted-bit/fsck checks, atomic commit, third-boot comparison |
| OS build changes (host updated; the site's disk made on a new build) | schema differs | build string in the stamp; a new image has no warm state |
| Our own patches change what the guest writes (e.g. sandbox, MRS, GPU) | the F1 equivalence was taken under old patches | patch-set id in the stamp, F-comparison rerun in CI before a release |
| Host identity in the state | privacy | the scan in rule 2 |

## 3. Recommendation

Go with **(b) with an export, as a lab test first**, and keep (c) to the policy items already done.
Reject (a) for now and (d'). Reason: (b) is the only option where macOS writes its own state with no
reverse-engineered format and with the build, volume and uid implied by construction; (a) has
open runtime questions (w32 on jsc, a disk bridge, a GPU path) that are each a project; (c) cannot be done
with the host's tools.

**Smallest first step (no product change):** on the existing evidence, measure whether the used
disk is equivalent to a first login. Take the already-kept used disk (`work/isa-warm12.img`, a
fresh-login image boot with a clean halt) and a freshly made image F:

1. From the host (macOS), read-only attach each image, `fsck_hfs -n` it, check the volume header
   unmounted bit and empty journal, and `lsregister -dump <path>.csstore` for the stores in
   each (the `-dump <file>` form is verified in `lsregister -h`; where the per-user store sits in the guest is
   inferred, so first list it with `find / -name '*.csstore'`).
2. Compute the normalised hashes of rule "Equivalence" above for the used disk's boot 1, 2 and 3 (boot 14
   is its second boot; a third is needed).
3. **Pass**: boots 2 and 3 are equal to each other on the hashes, and the number of
   `.csstore`, icon store and dslocal entries is stable. Then implement the stamp, the whole-or-nothing
   commit, the self-check and the "export merged overlay to `.dmg`", and run the warm in the page after import.
   **Fail** (the databases change between boots 2 and 3): the first-login work is not finished at
   boot 1, and a warm must run several boots or until quiet.

Needs: three boots (about 15 min total in Chrome on a used disk) and no builds. It answers the
only unknown that matters before any code: does the work done in one login stay done, identically.
