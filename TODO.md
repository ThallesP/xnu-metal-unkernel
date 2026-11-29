# TODO: blockers to a full end-to-end macOS-in-the-browser

Goal: `curl -fsSL https://xnu-wasm.lucasgelfond.online/make-disk.sh | bash`, drop the
.dmg on the page, get the macOS desktop with Terminal, a browser, network.
History and how-tos: agent-log.md (read its last sections first).

## Works today (locally and on the live site)
- make-disk.sh (asks up front, no sudo) -> ~3.6 GB .dmg that boots multi-user.
- Single-user and multi-user boot in Node and Chrome; console root shell; ~55 daemons;
  bash/zsh, Unix tools, python3/clang/git (dev profile); TCP by IP from multi-user;
  full networking (DNS by dig, curl HTTPS, downloaded apps) in single-user.
- Site deployed (Cloudflare Pages + Wisp relay Worker on the same host).
- GUI building blocks: in-kernel IOSurfaceRoot, IOMobileFramebuffer display, a frame
  from a guest program reaches the host (work/gui-fb.png). No WindowServer yet.

## Done 2026-11-29 afternoon (agent-log "Crash causes, logd up")
- [x] Crash lines name signal/pc/backtrace; -disable_aslr + work/bin/cache-sym symbolize.
- [x] logd stays up (kernel data linked at 0x4000; kern.bootsessionuuid by name works).
- [x] AirPlayXPCHelper: AMFI call 102 (launch constraints) answered.
- [ ] `log show` still "Connection to logd failed"; then read opendirectoryd's and
      configd's own logs.
- [x] securityd (MDS databases from Security.framework, make-disk).
- [ ] amfid nil queue; UserEventAgent "error on event stream"; drop syspolicyd,
      Installer Progress and other GUI/cloud daemons on the cli image.

## Blocker 1: multi-user networking (DNS/DHCP)
State: configd plug-ins run; en0 is in IOKit (XNUWasmEthernet.cpp) and in
State:/Network/Interface; no network service gets created; no DHCP (tx 0); scutil --dns
empty; curl by name times out; `networksetup` hangs.
Root cause found last: daemons call services whose daemon never checks in, and launchd
holds those ports forever. networksetup -> logd -> com.apple.iohideventsystem, which is
WindowServer's (the cli image has WindowServer's binary now, it fails, the port stays held).
- [ ] make-disk.sh: drop LaunchDaemon plists whose program is missing (7 on the cli image)
      and, in the cli profile, WindowServer and other GUI-only daemons (loginwindow,
      corebrightnessd, ...). Tested (work/mu28.txt, from single-user): 7 plists moved
      + WindowServer off is NOT enough: networksetup still hangs, no DHCP, no DNS. Trace
      networksetup again (wasm_user_trace_name=networksetup) to find the next held port.
- [ ] Then re-check networksetup / ipconfig set en0 DHCP / scutil --dns / curl by name.
- [ ] If configd still creates no service: `networksetup -createnetworkservice
      Ethernet en0` + `-setdhcp`, or bake a preferences.plist with an en0 service.
- [ ] Bake the fix into make-disk, redeploy.

## Blocker 2: user lookups for non-root users (GUI blocker, maybe networking too)
dirhelper: `mbr_uid_to_uuid returned 5` for uid 88 (_windowserver), 65, 205, 282.
_windowserver LaunchDaemons fail to spawn with EACCES. WindowServer exits(1) asking for
its temp dir. root works since /etc/master.passwd was added.
- [ ] Find why opendirectoryd's membership (uid->uuid) fails: dslocal records have
      generateduid? (make-disk make_dslocal copies GeneratedUID from dscl); check
      /var/db/dslocal permissions/ownership after hfs-rootown; trace opendirectoryd.

## Blocker 3: the GUI (docs/gui-plan.md; agent's notes in agent-log)
- [ ] WindowServer past user/temp-dir setup (Blocker 2), then reaching HID, IOSurface,
      display (all exist in-kernel now: XNUWasmHID/IOSurface/Display.cpp).
- [ ] A Metal device: stub Metal plugin (Metal.framework calls initWithAcceleratorPort:)
      so WindowServer doesn't abort after 30 s; software compositing (CompositorSW).
- [ ] Input: real IOHIDFamily (open source) or a fuller IOHIDSystem stand-in; host
      keyboard/mouse -> guest (new import).
- [ ] Frames to a canvas in the page (web/worker.mjs forwards xnu_host.fb_present).
- [ ] loginwindow autologin as root (or a user), Dock/Finder, Terminal.app.
- [ ] Full-profile image needs XNU_WASM_SIZE=24g; test cryptex library copy end to end.

## Blocker 4: apps
- [ ] Terminal.app (needs GUI), Ghostty, Chrome (heavy: GPU process, sandbox).
- [ ] Postgres natively (no Docker: needs Hypervisor.framework).

## Site
- [ ] Redeploy with the current kernel/page (Clear stored disk button, raw-image guard,
      boot mode by image): `XNU_SITE_URL=https://xnu-wasm.lucasgelfond.online bash
      deploy/build-site.sh && (cd deploy && wrangler pages deploy)` from a clean tree.
- [ ] Network toggle in the page UI; relay on by default on the deployed site.

## Faster iteration (do early: every test currently costs a 2-6 min boot)
- [ ] Snapshot after boot: save wasm memory + kernel/kwemu state + disk overlay once
      multi-user is up, restore in seconds for each test.
- [ ] Host-side file injection into the HFS+ image (or a host-shared volume) instead of
      single-user prep scripts.
- [ ] Kill the crash-loopers (powerd, bluetoothd, loginwindow, ...) on the cli image:
      less CPU per boot.

## Smaller disk, faster import (after everything runs)
- [ ] Keep the .dmg in OPFS, decompress UDIF chunks on demand, writes to an overlay.
- [ ] Small base image + optional second volume for big extras.
- [ ] decmpfs LZFSE/LZVN; a real WKdm/LZ4 in C for the VM compressor.
- [ ] logd `log show` ("Connection to logd failed"); kmutil traps.
