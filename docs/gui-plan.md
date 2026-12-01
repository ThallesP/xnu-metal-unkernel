# GUI plan: WindowServer -> loginwindow -> Dock/Finder/Terminal

Research notes (2026-11-29) for task 6. Nothing here has been built or run yet.
The evidence comes from this Mac's macOS 26.6.2 (25G83, arm64e): WindowServer,
and SkyLight, QuartzCore, IOMobileFramebuffer, IOSurface, IOKit and Metal taken
out of the dyld shared cache with `ipsw dyld extract` (see "Reproducing" at the
end). It also draws on xnulinux (`work/xnulinux`, kexts/XnuDisplay, XnuInput,
XnuCpuMetal) and on XNU's `iokit/`. Function names are the binaries' own
symbols. **[?]** marks an inference that has not been checked.

## TL;DR

- On arm64, WindowServer has no IOFramebuffer path. Displays come from
  CoreAnimation's IOMFB backend (`CA::WindowServer::AppleDisplay` ->
  IOMobileFramebuffer.framework). That backend matches the **class
  `IOMobileFramebuffer`** and talks to the user client through about 40
  selectors. Its "family" half (IOMobileGraphicsFamily) is closed, so xnulinux's
  XnuDisplay cannot be reused directly: it subclasses that family. We
  reimplement the family's user-client surface in `port/iokit-wasm/`.
- WindowServer also needs (closed kexts on a real Mac) an **`IOSurfaceRoot`**
  (name match), an **`IOHIDSystem`** (class match, open type 0, selector 0;
  else `exit()`) and **at least one Metal device** (else `abort()` after 30 s).
  IOHIDFamily is open source; IOSurface must be reimplemented; for Metal,
  xnulinux's CPU plugin (lavapipe) is the proven route.
- Once a Metal device exists, compositing can still run on the CPU. SkyLight has
  `CompositorSW` and uses it for any display with no accelerator. CoreAnimation
  has `CA::OGL::SWContext` and falls back to it when no Metal context can be
  made.
- The `exit(78)` in our boots is not a WindowServer check. launchd reports
  `access(.../SkyLight.framework/Resources/WindowServer, X_OK) failed with errno
  2` (work/sc.log): the cli image has no WindowServer. Build the `full` profile.

## 1. What WindowServer runs into, in order

| # | Where (symbol) | Needs | Without it |
|---|---|---|---|
| 1 | launchd, com.apple.WindowServer.plist | the executable and `-daemon`; started on demand when someone looks up `com.apple.windowserver` (no RunAtLoad); `_Conclave`: com.apple.backboardd.conclave | xpcproxy exit(78) (what we see now). Without CONFIG_EXCLAVES, `posix_spawn` ignores the conclave (kern_exec.c:4464, `#if CONFIG_EXCLAVES`) |
| 2 | WindowServer `main` (158 KB, imports only `SLXServer` from SkyLight) | `getpwuid` (`_windowserver`, uid 88), `confstr` for TMPDIR and cache dirs, `sandbox_init_with_parameters("com.apple.WindowServer")` | "Failed to enter sandbox" -> exit. Our interim Sandbox policy (wasm_sandbox.c) answers 0 |
| 3 | `WSInitialize` | `IOServiceMatching("IOHIDSystem")`, not busy, `IOServiceOpen(type 0)`, `IOHIDCreateSharedMemory(c, 4)` (IOHIDUserClient selector 0, 1 scalar), `IOConnectMapMemory(type 0)` | "Cannot open the HID and display/cursor system." -> `exit()` |
| 4 | `WSInitialize` -> `CARenderServerStart` | CA's render server, displays (section 2) | |
| 5 | IOSurface.framework `__ioSurfaceConnectInternal_block_invoke` | `IOServiceNameMatching("IOSurfaceRoot")`, retried with `sleep(1)` about 241 times; open type 0; selectors 0xd, 0x2c, 0x2b | every IOSurface call fails after a ~4 min stall |
| 6 | `CGXInitializeGL` -> `WSCompositorActivateDefault` -> `activate_compositor_default` -> `WSSystemCanCompositeWithMetal` | `MTLCopyAllDevicesWithObserver` non-empty, or a device added within 30 s | "No suitable Metal devices present after 30 seconds." -> `abort()` (`___WSSystemCanCompositeWithMetal_block_invoke`) |
| 7 | IOMobileFramebuffer.framework `iomfb_populate_all_display_infos` | the expected display count from the device tree, then that many IOMobileFramebuffer services within 30 s | no display, or a 30 s wait |
| 8 | loginwindow (`console`, MultipleInstances) | LaunchServices etc. (full image); it looks up `com.apple.windowserver` | crash loop (mu boots: libLaunchServicesSupport missing on cli) |

The software compositor cannot be chosen at boot: `activate_compositor_sw` is
reached only through debug option 0x800000fe (`WSCompositorSetDebugOptions`,
from `CGSSetDebugOptions`), after startup. No getenv or defaults key that
reaches it was found; SkyLight's literal `getenv` names are only
`__OSINSTALL_ENVIRONMENT`, `METAL_DEVICE_WRAPPER_TYPE`, `SL_CAPTURE_BACKTRACE`
and `HOME`.

## 2. Display discovery (question 1)

IOMobileFramebuffer.framework (`___iomfb_populate_all_display_infos_block_invoke`,
`iomfb_populate_thread`, `iomfb_match_callback`):

1. It walks the IODeviceTree children of `IODeviceTree:/arm-io`. Each child
   whose `device_type` is `display-subsystem` or `ext-display-subsystem` adds
   one to the expected count. A child whose first `compatible` is
   `paravirtualizedgraphics,gpu` makes it match `AppleParavirtGPU` services and
   add each one's **`DisplayPortCount`** (must be a 32-bit CFNumber).
2. A thread runs `IOServiceAddMatchingNotification(IOServiceFirstMatch,
   IOServiceMatching("IOMobileFramebuffer"))` with a 30 s run loop ("Start
   Runloop for 30 seconds"). The match is by class, so our class or its
   superclass must be named exactly `IOMobileFramebuffer`.
3. For each match it reads the Booleans `dfr`, `AppleTV` and `external`
   (`IORegistryEntrySearchCFProperty`, IOService plane; CFStrings at
   0x1ef2c99b8/9d8/9f8 decoded from `__cfstring`). It names the display
   `"%s-%d"` (`external-0`) and opens it with `IOServiceOpen(service, task, 0,
   ...)`: QuartzCore `CA::WindowServer::AppleDisplay::AppleDisplay` passes
   `w2 = 0`. `IOMobileFramebufferOpen` reads the optional device-tree
   properties `canvas-width`, `canvas-height` and `GainMapVersion`.

This Mac (t8142) has 3 × `IOMobileFramebufferShim` (provider `AppleARMIODevice`,
`IONameMatch` disp0/dispext0/dispext1,t8142) and 8 ×
`IOMobileFramebufferUserClient`; `AppleCLCD2 = 0` (`ioclasscount`). xnulinux
publishes the paravirtual pair instead (proven to reach the desktop):
`AppleParavirtGPU` with `DisplayPortCount = 1`, and the display under the
metaclass name `AppleParavirtDisplay`. SkyLight's
`WS::Displays::SLCADisplay::read_pv_preferences` looks for that class with a
`ParavirtDisplayPrefs` dictionary and then names the display by `IOMFBUUID`.

Properties on the display service. CA reads them in `AppleDisplay` and
`IOMFBDisplay::update_framebuffer_locked/update_digital_modes`;
IOMobileFramebuffer reads them in `kern_GetSupportedDigitalOutModes` and
`OpenByName`. XnuDisplay `createDisplayAttributes` shows the values that work:

- `external` = true, `primary` = 0, `IOMFBUUID` (string),
  `ParavirtDisplayPrefs` = {}.
- `DisplayAttributes` = {`ProductAttributes` {ManufacturerID "APP", ProductID,
  SerialNumber, ProductName, WeekOfManufacture, YearOfManufacture},
  `Chromaticity` {Red, Green, Blue: {X, Y} 16.16}, `DefaultWhitePoint` {X, Y,
  Gamma}, `SupportsPQEOTF` false, `NativeFormatHorizontalPixels/VerticalPixels`,
  `MaxHorizontalImageSize/MaxVerticalImageSize` (cm), `PreciseAspectRatio`,
  `ContinuousFrequencySupport`, `SupportsStandby`}.
- `Transport` = {Upstream "Other", Downstream "Other"}.
- `TimingElements`, `ColorElements`: arrays. **[?]** XnuDisplay publishes
  closed IOAVFamily objects (`IOAVVideoTimingElement::withData`,
  `IOAVVideoColorElement::withCapabilities`). We would publish OSDictionaries
  with the keys CA reads. Timing: `ID`, `Score`, `IsVirtual`, `IsPreferred`,
  `PreciseSyncRate`, `SyncRate`, `PixelRepetition`, `IsOverscanned`,
  `ColorModes`, `HorizontalAttributes`/`VerticalAttributes` {`Active`, ...}.
  Color: `ID`, `Score`, `PixelEncoding`, `Depth` (8), `Colorimetry`, `EOTF`,
  `DynamicRange`. Capture the exact shape with `ioreg -lw0 -c
  AppleParavirtDisplay` in a Virtualization.framework macOS guest (data only).
- `IOMFBMaxSrcPixels` {MaxSrcBufferWidth/Height 16384, MaxSrcRectWidth,
  MaxSrcRectTotal, IOMFBMaxCompressedSizeInBytes 0}, `IOMFBScalingLimits`
  {RGBLayer_MinScaleFraction, RGBLayer_MaxScale}.
- `IOMFBNumLayers` {MaxNumLayers, FullFrameRequired 0},
  `DisplayPipeStrideRequirements` {StrideLinearHorizontal 64,
  StrideLinearVertical 1}, `DisplayPipePlaneBaseAlignment`
  {PlaneBaseAlignmentLinear 64, LinearX_Alignment 64, LinearY_Alignment 1,
  DefaultStride 0}, `IOMFBDisplayRefresh` {...}. The values are the host's
  (`ioreg -c IOMobileFramebufferShim`); the family publishes these, so we must.
- `DisplayWidth`, `DisplayHeight`, `DPTimingModeId`, set when the digital out
  mode is set.
- `CursorPlane` (the layer of the hardware cursor, read on a virtual machine) with
  `IOMFBNumLayers.MaxNumLayers` > 1 (without it CoreAnimation never tries one and the cursor is
  drawn into layer 0): XNUWasmDisplay.cpp's header. `IOMFBSupportsHeadOfLineSwaps` false forbids it.

## 3. IOMobileFramebuffer user client (question 2)

Every `kern_*` backend in IOMobileFramebuffer.framework was scanned for its
`IOConnectCall*Method` (`w1` = selector, `w3` = input count). The table below
lists what CA calls (the imports of QuartzCore plus SkyLight's
`IOMobileFramebufferOpenByName`/`CopyProperty`). Selectors not listed are
either not called on macOS (0, 1, 2, 9, 0x15, 0x20, 0x24-0x28, 0x2d, 0x2e,
0x3a-0x41, 0x46, 0x47, 0x4c) or harmless to answer with success.

| sel | framework fn | in -> out | minimum answer |
|---|---|---|---|
| 0x04 | SwapBegin | - -> 1 (swap id) | a new id (monotonic) |
| 0x05 | SwapEnd | struct 0x588 (IOMFBSwapRec) | queue; complete at the next VBL (below) |
| 0x06 | SwapWait | 3 (id, options, timeout) | success once that swap is done. XnuDisplay: answer success, not Busy, for the swap on screen, or CA runs at ~10 fps |
| 0x07 | GetID | - -> 1 | 0 |
| 0x08 | GetDisplaySize | - -> 2 | width, height |
| 0x0c | RequestPowerChange | 1 | success, then a power notification (type 1) "on". CA waits for it before swapping (XnuDisplay `do_power_state_change_gated`) |
| 0x0e/0x0f | SetFlags/SetDebugFlags | 2 -> 1 | 0 |
| 0x12 | IsMainDisplay | - -> 1 | 1 |
| 0x16 | SetDisplayDevice | 1 | success |
| 0x17 | SetDigitalOutMode | 2 (color id, timing id) | accept the published ids; set DisplayWidth/Height/DPTimingModeId |
| 0x19 | GetDigitalOutState | - -> 1 | **nonzero**. CA's `update_framebuffer_locked` treats 0 as unplugged and loops `usleep(50)`; XnuDisplay: unplugged made WindowServer use a virtual display |
| 0x1c / 0x5a | GetDotPitch / Float | - -> 1 | dpi |
| 0x1d | GetDisplayArea | struct out 8 | zeros/area |
| 0x11/0x1b, 0x33/0x39, 0x36/0x37, 0x54, 0x32, 0x45 | gamma, color remap, matrix, contrast, brightness, swap color matrix | | success / last value / 0 |
| 0x44 | SetParameter | 1 + struct | success (AppleParavirtDisplay parameter -1 = cursor x, y, visible) |
| 0x48 | Enable/DisableNotifications | 4: {callback, refcon, type, 0}; disable = {0, 0, type, 0} | keep an `OSAsyncReference64` per type on the port from `registerNotificationPort` |
| 0x49 | ChangeFrameInfo | 2: {3, mask} | keep the mask |
| 0x4a | SupportedFrameInfo | 1 -> 2 + struct 0x40 (key name) | `kIOReturnUnsupported` (what XnuDisplay returns; no frame-info keys) |
| 0x4d | GetCurrentAbsoluteTime | - -> 1 | `mach_absolute_time()` |
| 0x50, 0x52 | GetLinkQuality, GetProtectionOptions | - -> 1 | 0 |
| 0x51, 0x5b, 0x5c, 0x34 | SwapCancelAll(2), SwapGetCurrent, SwapCancelAllGetCurrent, SwapCancel(1) | -> 1 | current id |
| 0x53 | CopyLayerDisplayedSurface | 1 -> 1 (surface id) | **[?]** 0 or kIOReturnNotFound. AppleDisplay calls it at init |
| 0x57, 0x59, 0x0d, 0x1e, 0x1f | AnnounceNextSwapTimestamp, SetClamshellState, EnableStatistics, dithering, underrun color | | success |
| 0x58 | (OpenByName, virtual-display path) | 1 | success |
| 0x03 | GetLayerDefaultSurface | 2 -> 1 | not imported by CA; unsupported |

`registerNotificationPort`: accept any type. `clientMemoryForType(3)`
(IODataQueue) is used only if notification type 3 is set up and a flag at
fb+0xf38 is 1 (`kern_GetRunLoopSource`): don't advertise it.

Async results arrive through `IODispatchCalloutFromMessage` as
`callback(refcon, result, args, n)`. The callback table at 0x1ef2c9198 gives the
notification types:

| type | callback | args |
|---|---|---|
| 0 / 1 | HotPlug / Power | state 1 (send hotplug when it is enabled) / on-off |
| 3 | FrameInfo, i.e. swap done | `{mask, swapID, ...}`; numArgs ≥ 2, else "dropped notification" (`FrameInfoNotifyFunc`); XnuDisplay `do_swap_info_notify_gated` |
| 5 | VSync | 6 × 32-bit = 3 u64, the first is the timestamp (`IOMobileFramebufferVsyncNotifyFunc`) |
| 4, 6, 7 | CRC, NeedSwap, Relbufinfo | not needed |

IOMFBSwapRec, the 0x588-byte struct of SwapEnd. The framework copies it from
fb+0x18 (`kern_SwapBegin` bzero, `kern_SwapSetLayer`):

| offset | field |
|---|---|
| +0x98 | u32 swap id (XnuDisplay `rec[38]`) |
| +0x9c | u32 IOSurface id per layer (4 layers) |
| +0xac + 16·i | layer i source rect, s32 x,y,w,h |
| +0x14c, +0x150 | layer masks: set / cleared on SetLayer |
| +0x15c + 4·i | layer i transform (from the flags' low 4 bits) |
| +0x2a8 + 4·i, +0x50 + 8·i | wait-event Mach port names and values |
| +0x2bc + 4·i, +0x78 + 8·i | signal-event Mach port names and values |

The event ports come from `IOSurfaceSharedEventGetMachPort`. **[?]** The
destination rect follows the source rect; read it out of `kern_SwapSetLayer`
before relying on it.

**Minimum for a static framebuffer:** open, notification port, 0x48 (power,
hotplug, frame info), 0x19, 0x08, 0x07, 0x12, 0x17, 0x0c, then 0x04/0x05/0x06
with frame-info completion and the signal events set. The rest can be stubs
that return success.

## 4. IOSurface and the GPU (question 3)

### IOSurfaceRoot

Match: name "IOSurfaceRoot" (on the host it is class `IOSurfaceRoot` on
IOResources with `IOResourceMatch` IOBSD). User client:
`IOSurfaceRootUserClient`, open type 0. Selectors from IOSurface.framework
(`IOConnectCallMethod` / `IOConnectTrapN`):

- **Connect:** 0xd (no args), 0x2c (1 scalar), 0x2b (struct in): succeed.
- **0 create:** in 1 scalar (parent id, 0) + struct (`IOCFSerialize` binary
  properties; XNU's `OSUnserializeBinary` reads it) -> struct **0xc68** "lock
  result" (`IOSurfaceClientCreateChild`). **4 lookup by id:** in 1 -> lock
  result. **0x22/0x23:** lookup from / create a Mach port (-> scalar).
- **Traps:** 0/1 use count +/-; **2 lock / 3 unlock** (id, options, &seed);
  5 release **[?]** (4 a variant); 6/7 shared-event wait/signal; 0xa signal
  event; 0xb append, 0xc prune transaction.
- **Values:** 9 SetValue, 0xa UpdateNonBulkValueCache, 0xb RemoveValue,
  0x1a/0x1b bulk attachments, 0x35-0x37 data properties. **Shared events:**
  0x24 create, 0x26 lookup by port, 0x27 notify, 0x28 add listener (async),
  0x29 remove. **Misc:** 0x14 purgeable, 0x15/0x2f ownership, 0x16 tiled,
  0x18/0x21 timestamps, 0x20 graphics comm page, 0x31-0x34 memory pools,
  0x11/0x12 surface notify (async).

Lock-result layout. The framework copies it to client+0x70
(`_ioSurfaceClientCreateWithLockResult`); offsets come from the
`IOSurfaceClientGet*` accessors:

| offset | field |
|---|---|
| +0x00 | u64 user address of the mapping |
| +0x08 | u64 user pointer to shared state, seed at +0xc (`IOSurfaceClientGetSeed`) **[?]** |
| +0x18 | u32 id |
| +0x20 | alloc size |
| +0x28 / +0x30 | width / height |
| +0x38 | bytes per row |
| +0x40 | base offset |
| +0x48 | u32 pixel format |
| +0x58 | u32 plane count |
| +0x60 | u16 bytes per element (+0x62 element width) |
| +0x88 + 0x98·i | plane i: +0 width, +8 height, +0x18 offset, +0x20 bytes per row, +0x30 bytes per element |

The copy length is `0x88 + max(1, n)·0x98`. Up to 20 planes.

A minimal in-kernel reimplementation is plausible (~1,000-1,500 lines): a
table of surfaces, each an `IOBufferMemoryDescriptor` mapped into every task
that creates or looks it up (`createMappingInTask`); a properties dictionary
and a seed that lock/unlock bump; use counts; Mach ports (CA backing stores
travel as IOSurface ports); shared events (u64 + waiters; Metal and IOMFB swap
fences); a kernel lookup by id for our IOMFB. Pixel formats: BGRA; XnuDisplay
also converts `RGhA` and `b3a8`, or publish only an 8-bit SDR color element.

### Metal and IOAccelerator

A Metal device is **required** (section 1, row 6). Metal.framework matches
`IOServiceMatching("IOAccelerator")`, reads `MetalPluginName` and
`MetalPluginClassName`, skips services with `Removable`/`SafeEjectRequested`,
and loads the bundle (XnuCpuMetal: `/Library/GPUBundles`, which needs
`CSR_ALLOW_UNRESTRICTED_FS`; our lp-sip0 = 0x67 grants it). No AGX is needed
once a device exists:

- SkyLight `WSGetCompositorForAccelerator` returns the CPU compositor
  (`CompositorSW`, 0x1ea5eec88) for a display whose accelerator is 0. The
  Metal one is used only when the accelerator is nonzero.
- QuartzCore `CA::WindowServer::AccelServer::render_update`: if
  `AccelServer::renderer()` is NULL, it tail-calls `Server::render_update` ->
  `Server::sw_renderer()` (a `CA::OGL::Context` plus a Renderer over
  `CA::OGL::SWContext`). `renderer()` is NULL when `CAMetalContextCreate` or
  `new_metal_context` fails.
- But `CAMetalContextCreate` takes the first device from `MTLCopyAllDevices`.
  With a working device, CA renders through Metal.

Two routes, both user-space and built on the user's machine:

- **(A), proven: xnulinux `gpu/xnu-cpu-metal`** (Metal -> metal2vulkan ->
  Mesa lavapipe; GPL-2.0+, built locally, never committed). Kernel side, as
  `kexts/XnuCpuMetal`: a registry-only `IOAccelerator` subclass (we declare
  `class IOAccelerator : public IOService`) with `MetalPluginName`
  "XnuCpuMetal", `MetalPluginClassName` "XnuCpuMetalDevice", `model`,
  `IOUserClientClass` "AGXDeviceUserClient". Costs: an arm64e LLVM build
  (~40 min); llvmpipe's JIT runs inside kwemu (slow); written for macOS 27.
- **(B), experiment [?]: a small stub Metal plugin, written by us.** Its device
  shows up in `MTLCopyAllDevices`, so SkyLight does not abort, but it makes
  CA's `new_metal_context` fail (e.g. `newCommandQueue` returns nil), so CA
  drops to `sw_renderer`. SkyLight's compositor is already SW (accelerator
  0). Much cheaper than (A) and keeps everything on CPU paths Apple ships.
  Untested; any SkyLight/CA path that dereferences the device's objects
  breaks it.
- Do (B) first as a one-day spike, and fall back to (A).

## 5. Other blockers (question 4)

- **Launchd:** com.apple.WindowServer.plist: `ProgramArguments`
  [.../WindowServer, -daemon], `POSIXSpawnType` Interactive, no RunAtLoad
  (spawned on demand for `com.apple.windowserver`). It also vends
  `com.apple.iohideventsystem` (the HID event system lives in WindowServer),
  CARenderServer, CoreDisplay.master. Start it with `launchctl kickstart
  system/com.apple.WindowServer`; for its os_log on the console add
  `EnvironmentVariables` {OS_ACTIVITY_DT_MODE=1} and `StandardErrorPath`
  /dev/console in the prep step (agent-log's configd trick).
- **Entitlements:** WindowServer is the server, so its own (hid.*, iomfb.set-block,
  iosurfaceinfo, exclaves.conclave-host, tcc...) are checked by other
  processes. Our AMFI grants all, which is fine here. The grant-all lesson
  still applies to clients: WindowServer and TCC decide on client
  entitlements.
- **HID (exit at row 3):** IOHIDFamily is open source (APSL,
  apple-oss-distributions/IOHIDFamily; **[?]** confirm the latest tag still
  has the kernel sources); the SDK has the headers
  (`Kernel.framework/Headers/IOKit/hidsystem/IOHIDShared.h` = EvGlobals,
  `IOKit/hid/*.h`). WindowServer needs `IOHIDSystem` + `IOHIDUserClient`
  (host: on IOResources, `IOResourceMatch` IOBSD): `IOHIDCreateSharedMemory` =
  selector 0 (version 4), `IOHIDSetEventsEnable` = 1, `IOHIDPostEvent` = 3,
  `IOConnectMapMemory(type 0)` of EvGlobals. Keyboard and mouse go through
  IOHIDEventServicePlugin (matches `HIDServiceSupport` = true) ->
  `IOHIDEventServiceUserClient` on an `IOHIDEventService` (IOHIDEventDriver
  over IOHIDInterface over an IOHIDDevice; 141 such clients on the host).
  XnuInput (BSD-2-Clause-Patent) is the model: keyboard + absolute tablet
  IOHIDDevices with QEMU's report descriptors.
- **Other daemons:** WindowServer talks to displaypolicyd,
  colorsync.displayservices, backlightd, corebrightnessd, runningboardd,
  tccd, watchdogd (our stand-in). Crash-loopers named in the agent-log
  (corebrightnessd, powerd...) may block synchronous calls **[?]**.
- **Exclaves:** `kern.exclaves_status` / `kern.task_conclave` sysctls are read
  (WindowServer has the sysctl entitlement); our kernel must say "not
  supported". Verify that CONFIG_EXCLAVES is off in xnugen's config.

## 6. Ordered implementation plan

Each step ends at the next failure in WindowServer's log (run as in section 5).

0. **Disk.** Use the `full` profile (`scripts/make-disk.sh full`): WindowServer,
   SkyLight Resources (CursorAsset, SkyLightShaders.metallib), all frameworks,
   LaunchServices. Boot multi-user and kickstart WindowServer. Expected: the
   exit at row 3 ("Cannot open the HID and display/cursor system."). This
   confirms the analysis cheaply.
1. **HID system** (`port/iokit-wasm/hid/`): pin IOHIDFamily in
   scripts/setup.sh and compile IOHIDSystem, IOHIDUserClient,
   IOHIDParamUserClient, IOHIDDevice, IOHIDInterface, IOHIDEventDriver,
   IOHIDEventService, IOHIDEventServiceUserClient and IOHIDEvent(+queue) into
   the kernel, with stubs for whatever pulls in IOGraphics/IOUSB. Publish
   IOHIDSystem from `XNUWasmPlatform::start` (make_child, like
   IONetworkStack). Test: a single-user probe calling `IOHIDCreateSharedMemory`
   and mapping type 0; then WindowServer gets past `WSInitialize`.
2. **IOSurfaceRoot** (`port/iokit-wasm/XNUWasmSurface.cpp`): section 4,
   names `IOSurfaceRoot` and `IOSurfaceRootUserClient`. Test from
   single-user with a small C probe on the disk: `IOSurfaceCreate`,
   `IOSurfaceLock`, write, `IOSurfaceCreateMachPort` -> a child process
   `IOSurfaceLookupFromMachPort` reads the same bytes; `IOSurfaceGetSeed`
   changes after an unlock; `IOSurfaceSharedEvent` signal/wait. Then
   `tests/macos` gets a case.
3. **Display** (`port/iokit-wasm/XNUWasmDisplay.cpp`): (a) wasm_dt.c: an
   /arm-io child `gpu` with `compatible` "paravirtualizedgraphics,gpu"
   (device_type not display-subsystem); (b) `AppleParavirtGPU : IOService`
   with 32-bit `DisplayPortCount` = 1; (c) `IOMobileFramebuffer : IOService`
   (abstract, ours) and `AppleParavirtDisplay : IOMobileFramebuffer` with the
   section 2 properties at 1024×768 (or 1280×800), 60 Hz; (d)
   `IOMobileFramebufferUserClient` with the section 3 table; (e) a 60 Hz
   `IOTimerEventSource` VBL: take the newest queued swap, look up layer 0's
   surface by id, copy (convert) it into a kernel scanout buffer, call the
   host, then complete it (frame-info `{mask, id}`, signal events, wake
   SwapWait/VSync). Test: a single-user probe doing
   `IOMobileFramebufferCreateDisplayList` / `OpenByName("external-0")` /
   SwapBegin / SetLayer / SwapEnd / SwapWait draws a pattern on the canvas.
4. **Host framebuffer** (host/kernel.mjs, web/):
   `xnu_host.fb_present(kva, width, height, stride, format)` (Node: a PPM for
   tests, `XNU_FB=file`; Worker: copy into a SharedArrayBuffer the page blits
   to a `<canvas>` on `requestAnimationFrame`), and `xnu_host.input_read(buf,
   max)`: page pointer/key events as {type, code, value} records (XnuInput's
   evdev format) through a second SAB ring, polled or via `xnu_wasm_raise_irq`.
5. **Metal device:** the (B) spike, then (A) if needed (section 4). Publish
   the `IOAccelerator` from the platform. Test: `MTLCopyAllDevices` from a
   probe; WindowServer survives `CGXInitializeGL` and logs "Software
   compositor activated." or "Metal compositor activated.".
6. **Input devices:** XnuInput-style IOHIDDevice keyboard and tablet over
   `input_read`. Test: `hidutil list` shows them; WindowServer moves the
   cursor.
7. **Session:** loginwindow. Autologin for a test user goes through
   /Library/Preferences/com.apple.loginwindow `autoLoginUser` and
   /etc/kcpassword; the prep step writes them only if the user asks, because
   it is their password. Then the Aqua launchd session: Dock, Finder,
   SystemUIServer. Open Terminal with `open -a Terminal` from the console
   shell. Quiet the crash-loopers that block WindowServer
   (corebrightnessd, displaypolicyd) with stand-ins if needed.

Rough size: step 1 build glue + ~200 lines, 2 ~1,200, 3 ~1,000, 4 ~150 JS,
6 ~300.

## 7. Open questions

- The exact serialized form of TimingElements/ColorElements (section 2). It
  decides whether CA sees any mode.
- Whether CA's AppleDisplay tolerates 0x53 (CopyLayerDisplayedSurface)
  failing, and what 0x0d/0x2b/0x2c are on IOSurfaceRoot (assumed: process
  info, client options, bridged keys).
- What lock-result +0x08 (the seed page) points to, and whether it is shared
  between processes.
- Whether the (B) stub-device spike gets SkyLight past
  `SLSCreateDefaultMetalDevice`, `MPSSupportsMTLDevice` and
  `CompositorMetal::new_compositor` callers without crashing.
- Speed: CPU compositing of 1280×800×4 per frame under kwemu. The frame rate
  is bounded by CA's SW renderer; start at 1024×768.

## Reproducing the evidence

```
DSC=/System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e
for d in IOMobileFramebuffer SkyLight QuartzCore IOSurface IOKit Metal CoreDisplay; do
  ipsw dyld extract $DSC $d --stubs -o $SCRATCH; done        # into scratch space, never the repo
otool -tV $SCRATCH/IOMobileFramebuffer | awk '/^_kern_SwapEnd:/,/retab/'
# CFString constants: decode __AUTH_CONST,__cfstring (data ptr low 36 bits + 0x180000000)
plutil -p /System/Library/LaunchDaemons/com.apple.WindowServer.plist
codesign -d --entitlements - /System/Library/PrivateFrameworks/SkyLight.framework/Resources/WindowServer
ioclasscount | grep -E 'IOMobileFramebuffer|IOSurfaceRoot|IOHIDSystem'
ioreg -r -c IOMobileFramebufferShim -w0 -d1 -l
```
