# Performance profile (perf fork, 2026-11-30)

Marked: **measured** (this run), **derived** (arithmetic from measured), **guess** (not tested).
Phase A host load 4-7; desktop boot: load 2.9 at start, 1.4-7.6 during (other forks and the owner's Chrome).
Host code 1ae3efa, kernel work/bi-d11 (121.6 base, -O1 after asyncify), kwemu patches 0001-0010,
RAM 2 GiB, 1 CPU, disk work/isa-warm12.img (clone), memory64, Node (not Chrome), XNU_GPU host GPU.
Desktop boot with a `-Dkwemu-stats` kwemu and a CPU profile: both slow it (stats kwemu about 20 % in single-user tests), so **use
shares, not wall times**. One boot, one pass: no spread. d1: work/perf/p1/d1 (boot.log, cpuprofile), scripts in the same dir.

## A. Microbenchmarks: guest wall / Mac wall (best of N; min of two passes; ns/op of the Mac in the first column)
Columns: kwemu JIT threshold 2^18 / 2^12 / 2^8 / JIT off, memory64 then the lowered 32-bit kernel. **measured**
```
test                 mac ns        m64_18    m64_12     m64_8   m64_off    w32_18    w32_12     w32_8   w32_off
alu                         1.1        1.1       1.2       1.1       7.6       1.1       1.4       1.6       5.5
branch                      0.8        3.8       3.8      15.0      37.8       3.3       4.0      17.1      31.4
memcpy1M                14072.0        7.0       6.8       6.6      31.4       5.5       7.2       6.4      21.9
stream1M                32842.3       84.8      85.1      85.1      90.2      82.8      83.9      85.6      78.1
chase16M                   13.1        2.4       2.3       2.2       1.6       2.1       2.3       2.3       1.6
fp                          2.5       25.5      25.1      24.7      23.8      24.4      23.8      26.6      20.3
neon                        1.6       63.7      71.6      68.0      81.7      61.7      64.5      67.0      72.5
objc_msgSend                1.6       17.5      14.0      13.3      57.1      11.9      10.7      15.7      46.0
malloc                     18.0       50.6      45.3      45.9      83.1      47.0      41.3      61.0      65.2
getpid                    106.9        6.1       6.2       6.1       5.9       6.0       6.0       6.5       4.9
getppid                   106.7        6.2       6.6       6.2       5.9       6.2       7.0       6.5       4.9
thread_self_trap          196.8        4.3       4.5       4.3       4.4       4.5       4.5       5.1       3.6
pthread_create_join     12071.8        9.3       9.6       9.3      10.8       8.3       9.8      10.6       8.2
mach_rpc                 2943.9        7.8       8.5       7.6       7.0       7.3       7.0       8.2       5.5
pipe_pingpong            3779.9        5.2       5.4       5.0       4.8       4.6       4.8       5.1       3.7
anon_fault                806.8        6.0       5.7       5.7       5.3       5.5       5.5       5.4       4.0
file_fault_hot            535.5        5.0       5.2       5.1       4.8       4.9       4.8       5.2       4.0
mmap_munmap               462.0        9.2       9.3       9.2       8.4       8.4       8.5       9.0       7.2
stat                      851.9        2.9       3.2       3.2       2.9       2.9       2.7       2.9       2.5
read64k_hot              1314.7        2.6       2.6       2.6       2.4       2.5       2.4       2.7       2.2
fork_exit              386086.2        2.9       3.4       6.6       3.0       2.6       2.5       5.4       2.6
exec_true              948384.6       18.2      56.9     200.3      19.9      15.6      38.9     172.6      16.5
cocoa_launch          3228000.0       25.4      62.0     230.5      32.0      24.0      64.5     209.3      26.7
dlopen_appkit         3131125.0       23.9      64.4     270.6      33.1      24.7      56.7     216.3      29.7
```
- fp/neon partly overflow to inf/NaN in my loops: upper bounds, not class ratios. stream (finite) is real.
- Threshold 2^8: launches 4-11x worse than 2^18; 2^12 2-3x worse: V8 compile cost in short processes. JIT off is
  only 1.1-1.4x worse than 2^18 for launches: launches are interpreter + kernel time, hardly compiled code. **derived**
- micro2 (one program, 2^18): LDAPR 42x, LDXR/STXR and atomics 0.6-2x, unfair_lock 5.7x, retain/release 4.3x, NSObject new 25x,
  CFString 26x, scalar FADD 6x, FMADD 10x, FCMP 8x, vector FMLA 31x (overflow possible), mach_absolute_time 9x,
  call 3x, indirect call 6x, dispatch_async round trip 3x; integer SIMD, LSE RMW, memcpy, PAC near or below 1x. **measured**

## B. Desktop boot (d1): one thread computes; nothing waits
Guest thread 98 % busy in every phase; idle (WFE) 0.0-0.4 s in all 1920 s. **measured.** User instructions come mostly from the JIT (70 %).

Host time of the guest thread by category (CPU profile, 4 ms samples; %):
| phase (as the marks bound it) | s | JIT code | interp | dispatch (kw_run/enter) | kwemu other | kernel wasm | host JS | idle |
|---|---|---|---|---|---|---|---|---|
| boot to the console prompt (50 s) | 60 | 34.6 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| prompt -> Dock up (150 s) | 150 | 39.3 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| Dock -> +60 s (120 s) | 120 | 34.3 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| TextEdit opening (780 s) | 780 | 40.7 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| System Settings opening (640 s) | 640 | 39.2 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| + drag prep (100 s) | 100 | 42.6 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| drag a selection (80 s) | 80 | 39.1 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| idle (29 s sampled) | 29 | 41.4 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |

Instructions and CPU per phase (stats kwemu, per interval; **measured**):

| phase | interpreted | compiled | interpreted share | Minsn/s | modules |
|---|---|---|---|---|---|
| boot (50 s) | 3.4 G | 9.5 G | 27 % | 215 | 1500 |
| prompt -> Dock (150 s) | 7.9 G | 18.5 G | 30 % | 176 | 2010 |
| +60 s (120 s) | 5.2 G | 7.7 G | 41 % | 108 | 777 |
| TextEdit opens (780 s) | 36.4 G | 73.2 G | 33 % | 141 | 6593 |
| System Settings opens (640 s) | 35.8 G | 70.4 G | 34 % | 166 | 5048 |

The share includes blocks still counting down, and code that stays below the threshold. How much of it is
never compiled, distinct pages/blocks, and executions per block are **not measured** (needs a stats kwemu change).
Module compile time: 0.1-2.6 s per phase (0.3 % of the time): compile cost is not what limits this boot.

Per-process guest CPU, seconds gained per phase (ps TIME, **measured**; only processes with >= 1 s):
- prompt -> Dock: WindowServer 12, launchd 10, ReportCrash 9, Dock 5, opendirectoryd 4, cfprefsd 4.
- Dock +60 s: WindowServer 30, com.apple.dock.extra 5, quicklook ThumbnailsAgent 5, launchd 4.
- TextEdit opens (780 s): **WindowServer 602**, fontd 35, TextEdit 23, secinitd 22, iconservicesagent 15, fontworker 15.
- System Settings opens (640 s): **iconservicesagent 166**, secinitd 38, openAndSavePanel 20, loginwindow 15, System Settings 14;
  WindowServer is not in this phase's top eleven (it was 602 s in the phase before).
- drag (80 s): WindowServer 29, iconservicesagent 18. idle (60 s): iconservicesagent 26, secinitd 10, ReportCrash 8.
Totals: WindowServer 680 of ~1920 s (35 %), iconservicesagent 227, secinitd 74, launchd 40, fontd 36, ReportCrash 24. Crashes: analyticsd x3.

Kernel time by what returned from user code (time from a kw_run return to the next entry; it includes context
switch and the work of threads running meanwhile; TextEdit phase, **measured**): mach_msg trap (m47) 590k calls 37 s
(63 us each), budget expiry 326k 14 s, read faults 365k 13 s, exec faults 37k 8.3 s, write faults 459k 5.3 s,
syscall 368 (thread-related) 82k 2.3 s, 75 (madvise/...) 272k 2.2 s. The kernel is 4-9 % of the CPU profile in every phase.
Disk: 2.7 GB read in 182k reads during the TextEdit phase, 15.8 s of
blocked `readSync`; total 5.6 GB in 1920 s. lz4 encode/decode 3.3 s (the VM compressor): the guest is under memory pressure
at 2 GiB (**derived**: 5.6 GB re-read from disk).
Console: 23k writes, 24 KB in that phase: 56 ms. Not a cost here.
GPU (host GPU counters, `[ts].gpu`, **measured**): in the TextEdit phase 33.5k batches, 133k draws, 5.0 GB uploaded, 25.4 s
(3.3 % of the phase) in the GPU host code, pipeline waits 1.6 s; System Settings phase 23.2k batches, 5.96 GB up,
1.41 GB down, 21.5 s, pipelines waited 3.6 s, readback waits 5.5 s. WindowServer submits up to 4,900 batches/min at times; its CPU does not
follow the batch count (602 s of CPU in the 12 minutes with 1-5 k batches/min, then almost none with 0). What it runs is **not known yet** (stacks next).

## Boot 2 (d2, plain kwemu and bi-d11's own, no profile, 22:22 end): the WindowServer result did not reproduce
Same image and kernel, same TextEdit step (no CPU profile, no stats kwemu, no trap wrapper). Over 32 minutes (21:50:39 to 22:22:33)
WindowServer gained about 19 s of CPU (1:27 -> 1:46), not 602 s; its submitted batches stood at 9270. 476 samples of its 26 threads
(kern.wasm_ustack, 27 times, 1 per ~6 s of guest time) are all waits (mach_msg2 in CFRunLoop, SkyLight server loop, QuartzCore
and CoreDisplay listeners, idle worker threads). The guest thread was 97-98 % busy throughout, so another process was computing:
**which one is unknown** (this boot recorded no ps). d1's 602 s is one boot only; it is not known what made the two differ
(candidates: the instrumentation of d1, or different on-screen activity, 43 batches/s in d1 against about 6/s in d2).

## Boot 3 (d3, 04:42-05:05 on 2026-12-01, bi-d15, host fc47739, isa-warm17 clone, DRAM 4096, load 2.5-3.8, kwemu bi-d15)
CPU profile and wasm_prof=1 on; stats kwemu and the trap wrapper off. One boot. **My own dump of the profiler (`sysctl | gzip | base64 | sed`,
about 1 MB of console each) polluted three phases** (settled, opened, idle: sed 73 s of CPU at the end); the clean phases are boot, dockup, openret.
Guest thread by phase (CPU profile): emulation (kwemu + JIT code) / kernel wasm / host JS / idle+gc:
- boot 180 s: 80 / 8.6 / 10.2 %; dockup 440 s: 82 / 6.5 / 9.9; openret 280 s (TextEdit opening): 89 / 5.4 / 5.0.
So outside user code is 11-19 % here, not 41-50 %. The SMP agent's counting boot (59 % user) used other instrumentation; the difference is unexplained.
In the polluted phases host JS is 37-51 % of the thread, and most of it is **run.mjs `print`** (76.8 s and 85.4 s of 191 s / 310 s) plus the prompt
regex (13-16 s): `tail = (tail + s).slice(-1 MiB)` costs about 59 us per console write once the tail is 1 MiB (measured offline) and the
regex on the tail 2.9 ms per check (offline). Node runner only; the page does not print that way. **measured here; the share in other boots is not known.**
Kernel wasm by function (clean phases): flat, the highest are ccsha256 1.3-2.6 s (code signing), xnu_wasm_user_loop, vm_fault_internal,
sleh_synchronous, pmap_zero_page; nothing above 0.5 % of the phase. JS read (disk) 6.7-8.7 s per phase.

TextEdit: `open` returned in 9 s; the process was there by the first ps 20 s later and used 12.3 s of CPU in all, i.e. its launch is cheap. My `opened` mark
(4:49 after the open) is my loop's own 9 x 20 s minimum, **not** a measurement of when its window appears. What ran in the five minutes: WeatherWidget
9.7 %, iconservicesagent 9.3 %, secinitd 8.8 %, openAndSavePanel 5 %, chronod 4.5 %, TextEdit 4.0 % (2.39 G user instructions), extensionkitservice,
linkd, siriactionsd, NotificationCenter ... (59.7 G user instructions; wasm_prof, whose sample table lost 439,555 samples, but instruction totals stand):
the login storm (widgets, services) not the app. The 602 s / 349 s WindowServer numbers of other boots did not show: WindowServer 2.2 s of CPU
user time (0.31 G instructions) in this boot's TextEdit phase; top functions shape_difference (CoreGraphics), server_loop memset, CGXReloadCursor.

### d4 and d5 (2026-12-01): is the app in front? (bi-d15, host HEAD 89842dd, warm17 clone, 4 GiB, frames kept)

d4: no profiler, display allowed to sleep. d5: `caffeinate -dimsu`, CPU profile, no input. **Disturbed**: another process ran storms of 200 threads on this
Mac from about 06:46 to 06:53 (d4's `open` phase and the start of its double-click launch); a second desktop ran from about 07:15 (all of d5 from then on). Host
times of those phases are not results. What the guest says of itself (roles, priorities, its own CPU times, frame order) is used.

- **The front app gets its role.** Display awake: TextEdit 47, `UI_FOCAL` requested and effective, no QoS clamp, darwin BG NO, `live-donor ui-is-urgent`
  (d5, `open`); 47 also in d4 after a Finder double-click, and 4 from the first sample after the display went to sleep (07:04:11; last frame 07:03:04, 10 min after the
  last mouse event; the disk's Display Sleep Timer was 10 min). 4 with role `FOREGROUND_APPLICATION` while the display sleeps: App Nap is a guess. One reading of 47 with the display
  asleep (06:49:48) is not explained. Single-user, `qosapp` matches the Mac (7824ec6).
- **The console shell is clamped**: `req/eff qos clamp THREAD_QOS_UTILITY`, `DAEMON_STANDARD`, so 20. `qosapp` run from it reads max 20 for every type: not evidence about apps.
  It is also why a sample of mine took up to 10 minutes. Use `launchctl asuser 501` with a user shell, or a higher priority, for probes.
- **WindowServer at 79 is the largest CPU user named.** d5: 107 s at 07:24:30, 583 s at 07:36:22, 797 s in the report started 07:43:31. d4: 52 s at 06:52:49, 478 s at 07:03:05; with the
  display asleep at most 0.17 s per 30 s (07:03:40-07:06:05). Only 2 s from 07:22:44 to 07:24:30 in d5 (display awake, no new frames to speak of). d1 saw 602 s; d2/d3 saw next to none
  (d3's last frame is 10 min after its start, so its display probably slept). The spinning wait cursor was on screen for most of 07:27-07:37 (d5), two minutes of d4, so it goes with the load but cannot be all of it: in d5
  WindowServer used about 110 s more between two reports (started 07:37:46 and 07:43:31) while the pointer was an arrow in the frames looked at (07:37:54, 07:39). Not proven: the cursor being drawn in software (d3 names `CGXReloadCursor`, `shape_difference`).
- **The login storm is real.** 233 of 1323 threads in state R at dock-up in d4 (load 322), RUN 350 on average at the peak; of those counted, nearly all at 4 or 20, among them cfprefsd, launchservicesd, tccd, lsd, trustd.
- **Time to window**: not measured undisturbed. d4's double-click showed the window 134 s after the click (disturbed at the start). d5's window was drawn in the frames at 07:37:46-07:37:58,
  open at 07:26:39 (disturbed throughout, and the shell was starved).
- **User and system time**: the guest counts everything as system. `recount_enter_user`/`recount_leave_user` are called in locore.s only; the port's `xnu_wasm_user_loop` calls neither
  (code reading). A fix there is not built or tested.
- **Outside user code**: d5's profile (shares of 4 ms samples): kernel wasm 4-10 %, host JS 6-15 %, idle 1-2 %, so 18-22 % outside kwemu and its compiled code (idle and (program) included); by `XNU_SMP_M` 22-30 % outside `kw_run` from 1200 to 1690 s, 11-16 % after (minute samples). Of the host JS
  in `openret` (15.2 % of 946 s), 61 s (6.5 % of the phase) was PNG compression of my own captured frames. `print` and the prompt regex are gone from the top of the list (prompt.mjs). In d4 without
  a profiler, per-minute samples were mostly 5-18 %. The SMP agent's plateau of 70 % (m1.log, 250-580 s, RUN above 63 by its clamp) did not appear in d4 or d5; one 10 s sample of d4 at 71 %, in the disturbed
  window, is the only thing like it. What filled it is not known.

Not done: a WindowServer profile in the window where it burns; cursor drawing turned off as a test; a boot without frame capture.

## C. Not done
Chrome vs Node, memory64 vs 32-bit in the page: not run. Per-process user instructions, runnable threads and page moves (SMP rules): not
measured; the kernel-fork profiler (X12) is suspect and not used. First-login list: not measured (this was a warm disk).

## D. Ranking (see the report; this run)
1. WindowServer 35 % of the guest's CPU in d1 (680 s of 1920 s, 602 s while TextEdit opens). NOT reproduced in d2 (about 19 s in 32 min): **unproven**; which process is busy in d2 is unknown.
2. The emulator is the cost (81 % of the guest thread in the TextEdit phase): 5.7 ns of host time per guest instruction averaged over
   that phase (**derived**: 81 % of 780 s over 110 G instructions, ~20 cycles). Interpreted instructions are NOT much dearer than compiled ones here: per
   instruction 1.25x by the profile's shares (interpreter 25 % of the time for 33 % of the instructions; compiled code 41 % for 67 %). So compiling more
   would gain a few per cent at most; dispatch (15 %) and the compiled code itself are the larger part.
3. FP/SIMD and acquire loads (LDAPR) are the slow classes of the JIT (micro2).
4. iconservicesagent 227 s: crash/restart and work per icon (Settings phase).
Amdahl bounds and class fixes: in the report; guesses are labelled.

## E. 2026-12-02: a TextEdit launch on a resumed settled desktop (bi-d18, Node, 1 CPU, 4 GiB; details and limits in agent-log.md)
Guest user instructions over the 100 s after `open -a TextEdit` (kern.wasm_prof): **WindowServer 68-74 %**, TextEdit 4-8 %. WindowServer composites
once per VSync while anything moves (wait cursor, Dock icon, caret) and never keeps up. 55-60 % of its instructions were os_log fault backtraces for
"IOSurfaceQueryTransactionList got non-success return from kernel" (our IOSurface user client answered selector 0x3d unsupported, once per frame):
fixed in port/iokit-wasm/XNUWasmIOSurface.cpp; WindowServer then drew more frames with the same CPU, no launch gain measured (2 runs each).
Host time of the guest thread in the launch: user code 82 % (kwemu interpreter 22, dispatch 13, lookupSlow 10-11, decode 5-6, compiled code 22),
kernel 4-5 % (no subsystem above 1.3 %), host JS 10.5 % (GPU 6-7), JIT compile 0.1 %. The CPU profiler slows the launch 2.5x.
Next lever, not measured yet (to be measured in Chrome): fewer VSyncs (boot-arg wasm_vsync_hz in port/iokit-wasm/XNUWasmDisplay.cpp, default 60 = unchanged). All of E is Node.
