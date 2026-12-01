# tests/desktop: the macOS desktop in Chrome, as a regression test

`smoke.mjs` does by script what was done by hand: boot a used macOS disk to the Dock, move the pointer, open Finder and
Calculator (7 x 6 = 42 by clicking), type into TextEdit (capitals through Shift+letter), shut down cleanly, boot the same
browser profile again and check the windows came back. Playwright is the one in `tests/browser/node_modules`.

```
node tests/desktop/smoke.mjs --site DIR --image FILE --profile DIR [--out DIR] [--dram 4096] [--port 8798]
     [--timeout SECONDS] [--baseline FILE [--update-baseline]] [--strict] [--headless] [--query 'a=1&b=2']
     [--no-server] [--allow-drops N] [--drag-seconds 8] [--min-fps F] [--text 'Hello World XNU 42']
```

- `--site`: a built site directory (kernel, kwemu, host files) served by `deploy/preview.mjs --dir DIR --port N`, which the
  script starts and stops (`--no-server`: use one already on `--port`).
- `--image`: a **used** disk (booted before, so first-boot work is done: a fresh disk takes ~30 minutes to the Dock in
  Chrome, a used one 2.5 to 5). It is given to the page through the file input, on both boots.
- `--profile`: a **persistent** Chrome profile directory (default `OUT/profile`). A private/incognito context keeps OPFS
  in memory only: the disk's changes would not survive the browser closing, so the second boot (and "windows restored")
  could not work. Use a fresh directory for a fresh run, or reuse one together with the same image to continue its state.
- `--timeout`: seconds per step (default 1800; the two boot steps get twice that). Every wait polls a condition (a
  state, a pixel pattern, a shell marker) and returns as soon as it holds; the timeout is only the failure bound.
- `--out`: where `result.json` and the screenshots go (default `tests/desktop/out/<time>/`, git-ignored). A failing step
  saves `fail-<step>.png` and the tail of the guest's console in `result.json` instead of hanging.
- Page: `?multiuser=1&gpu=1&fps=1&w32=0&XNU_DRAM_MIB=<dram>&XNU_BOOTARGS=-disable_aslr` (+ `--query`). The disk must be a
  multi-user image with user uid 501 (the commands are `launchctl asuser 501 /usr/bin/open ...` typed into the guest's
  console shell, `xnu.type`).
- Headed Chrome (the default) with the GPU flags of the hand-driven session; `--headless` is untested with WebGPU.

## Steps (each prints PASS/FAIL and its time; a failure skips the rest except the counters)

| step | passes when |
|---|---|
| server | the preview answers on the port |
| boot-1: page running | `xnu.state === 'running'` (fails fast on `error`) |
| boot-1: dock | two screenshots in a row show the Dock: the bottom band of `#gpuscreen` has > 100 colours and > 12% of its pixels differ from the band's main colour (a bare wallpaper has 1 to a few colours; `pix.mjs dockStats`) |
| pointer | the mouse moved to a point: pixels around its hotspot change; moved to a second point: they change there and (if it was not animating before, i.e. no wait cursor) at the first |
| finder window | after `open /System/Applications` a light window appears whose region differs from before |
| window drag (fps) | the Finder window follows a drag; records frames drawn per second (`gpuStats().frames.drawn`) and the counter's peak; `--min-fps` makes it a bound |
| calculator opens | the orange operator column appears: by double click on the icon in the Finder window (found by pixels, table `FINDER_ICONS`), else (icon not found, or nothing after half the timeout) `open -a Calculator` |
| calculator 7x6=42 | clicks 7, x, 6 at positions from the operator column (table `CALC`, in units of the 52 px key spacing), then `=` (clicked, or Return when it is behind the Dock); passes when the read-out's white-ink mask matches `ref/calc-42.json` (>= 0.8). No OCR. |
| textedit typed text (Shift) | see below |
| counters | no page errors, no refusals/pipeline errors, drops <= `--allow-drops` (0); crashes (`xnu-wasm: crash: pid N (name)`) are counted by process and judged against the baseline (no baseline: any crash is a problem) |
| clean shutdown | `shutdown -h now`; `xnu.state === 'done'` and the output has `CPU halted`/`PowerOff` (or the result says `guest shut down`) |
| boot-2: page running / dock / windows restored / text survived / counters / shutdown | the same checks on the second boot; "restored" needs a Calculator window (found whether active or greyed) and a light window; "text survived" reads the text back again |

### How the typed text is verified (not by OCR)

Keys go through the page's keyboard (`Shift+KeyH` for H, ...). Then, polling the guest through the console shell:
1. `osascript -e 'tell application "TextEdit" to get text of document 1'` run as the user (`launchctl asuser 501`);
2. TextEdit's autosave files (`~/Library/Containers/com.apple.TextEdit/Data/Library/Autosave Information/`, and the older
   `~/Library/Autosave Information/`) through `textutil -convert txt -stdout`;
3. only if both fail: dark text pixels in the document's text area. The step then passes with `WEAK` in its detail
   (and `verifiedBy: "pixels (weak)"` in the JSON); `--strict` makes that a failure.

Which of 1 and 2 works on a real guest is **not known yet** (not tried: written without a boot): Apple events from a root
caller may be refused, and the autosave path/timing is from knowledge of macOS, not observation. Expect to fix the path
or the command on the first run.

## Baseline

`--baseline FILE --update-baseline` writes each passing step's time and the crash counts by process (only when all
steps passed). `--baseline FILE` later fails a step that takes more than 1.5x its baseline (steps under 2 s both
times are ignored) and any process crashing more often than in the baseline.

## Expected times (the GUI today: minutes per action; estimates from the hand-driven session, not from this script)

Used disk: boot to the Dock 2.5 to 5 min; Finder window up to ~8 min after the shell is ready; Calculator window ~5
min after the double click; TextEdit ~4 min; each Calculator click returns after the screen changes (seconds to
minutes); shutdown + second boot ~5 to 10 min. A full run: roughly 45 to 90 minutes. The window drag measured 26
frames/s, the busy cursor 55.

## The detectors are tested on real pictures

`node --test tests/desktop/pix.test.mjs` runs `pix.mjs` on `docs/checkpoint-2026-11-30/*.png` (Dock, Finder/TextEdit
window boxes, Calculator key positions against where the clicks went, the read-out mask, the icon). Set
`XNU_DESKTOP_PNGS=DIR` to also run all detectors over any directory of screenshots (crash check only). `make-ref.mjs`
regenerates `ref/calc-42.json` from a screenshot. The geometry assumes the 992 x 745 canvas of the hand-driven session
and scales with the canvas width.
