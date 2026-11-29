# TODO

Ordered; see agent-log.md for history and how-tos.

## Now
- [ ] Multi-user networking: en0 is published in IOKit (XNUWasmEthernet.cpp) and
      configd's plug-ins run, but configd creates no network service for it, so no
      DHCP and no DNS configuration (curl by name times out; by IP works).
      Get configd's own log under launchd (`configd -d -v` via its plist) and see
      why PreferencesMonitor/InterfaceNamer skip en0.
- [ ] GUI (agent working; docs/gui-plan.md): full-profile disk, IOMobileFramebuffer
      display + canvas (XNUWasmDisplay.cpp), IOSurfaceRoot (XNUWasmIOSurface.cpp),
      IOHIDSystem (XNUWasmHID.cpp), a Metal device, WindowServer drawing, then
      loginwindow autologin, Dock/Finder/Terminal.
- [ ] Redeploy the site with the current kernel and page (Clear stored disk button,
      raw-image guard, boot mode by image); `deploy/build-site.sh` + `wrangler pages deploy`.

## Next
- [ ] Network toggle in the page UI (relay on by default on the deployed site).
- [ ] Apps: Terminal.app, Ghostty, Chrome (need the GUI); Postgres natively.
- [ ] Quiet the crash-looping hardware daemons (powerd, bluetoothd, loginwindow
      without a GUI, corebrightnessd, kernelmanagerd/kmutil traps).
- [ ] logd: `log show` fails ("Connection to logd failed").

## Smaller disk, faster import (after everything runs)
- [ ] Don't expand the .dmg in OPFS: keep it as is and decompress UDIF chunks on
      demand (LRU cache), writes to an overlay file. Storage ~ .dmg + changes;
      near-instant import.
- [ ] Small base image + optional second HFS+ volume (frameworks resources, CLT,
      apps) mounted from OPFS, fetched only when wanted.
- [ ] decmpfs LZFSE/LZVN (types 7/8/11/12) so files keep macOS's own compression.
- [ ] A real WKdm/LZ4 in C for the VM compressor (pages are stored raw now).
