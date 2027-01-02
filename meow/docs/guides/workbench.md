# Desktop workbench

> **Status:** current · **Authority:** usage guide · **Owner:** applications

The [workbench](../../applications/workbench/src/workbench/view.meo) combines
the independent [SDL](sdl.md) and [Nuklear](nuklear.md) desktop packages through
[a Meo session](../../packages/nuklear_sdl/src/nuklear_sdl/session.meo).
Use the [desktop starter](gui.md) for a minimal editable counter.
The [one-frame fixture](../../tests/integration/graphics/workbench/counter.meo) tests the renderer.
The workbench adds an integer calculator, a 24-value chart, a UTF-8 note,
an optional read-only file preview, a light theme, a configurable counter step
and a desktop table with two filters.

## Build and launch

Use a matching [installed Meo and meo-bind](../../../docs/getting-started/installation.md), Python 3.9+
and the unmodified [Nuklear header](nuklear.md#source-and-abi) and
[SDL 3.4.22 archives](sdl.md). The [preparation script](../../packages/nuklear_sdl/prepare.py)
checks both pins through their package recipes and publishes three sibling
packages together in a fresh directory. It makes no network requests. Stage
again on each target. Use a new directory for an upgrade. The manifests
use relative paths, so keep all three siblings together.

From the repository root on Windows x64 with the installed compiler in
`dist`, run

```powershell
python -B meow/packages/nuklear_sdl/prepare.py --compiler dist/meo.exe --header dist/phase15.1/inputs/nuklear.h --cache dist/phase25c meow/applications/workbench/vendor
Set-Location meow/applications/workbench
../../dist/meo.exe build
Copy-Item vendor/sdl/sdk/SDL3.dll build/
../../dist/meo.exe run
```

On Linux x64 with X11 or experimental macOS arm64 use an absolute
`MEO` path to the installed compiler. Building the pinned shared library
requires Clang, CMake and make. Linux also needs X11 development headers,
the X11 runtime and a display. macOS needs Xcode and the corresponding SDK.

```sh
python3 -B meow/packages/nuklear_sdl/prepare.py --compiler "$MEO" --header dist/phase15.1/inputs/nuklear.h --cache dist/phase25c meow/applications/workbench/vendor
cd meow/applications/workbench
"$MEO" build
# Linux
LD_LIBRARY_PATH="$PWD/vendor/sdl/sdk" "$MEO" run
# macOS
cp vendor/sdl/sdk/libSDL3.0.dylib vendor/sdl/sdk/libmeosdl.dylib build/
"$MEO" run
```

For debug builds deploy the same libraries beside the debug executable.
Retain SDL's zlib license from `vendor/sdl/sdk/LICENSE.txt`, the full Nuklear
header and its MIT/public-domain notices, and the [Meo license](../../../LICENSE)
for the original bitmap glyphs. All artwork uses those glyphs and geometry.
There are no external font or graphics files. See the SDL guide for loader
and signing limits.

Press Space on Counter to increment. Use the buttons across the top
to switch views. Escape exits except in Records, where it cancels a field
edit. The window close control exits from any view. Pass
`run -- --demo` for a 2.2-second launch. With `run -- --read-sample`,
Notes can open [sample.txt](../../applications/workbench/sample.txt) in the
working directory. Use a trusted project directory. The launch option grants
that one relative name, subject to normal host file and symlink resolution.
It confers no OS sandbox. Without the option the view denies access before
opening anything. Cancel drops the preview. Reads are capped at 128 bytes,
and unreadable, oversized or invalid UTF-8 files report an error in the view.

## Records

Open **Records** on desktop. Type part of a record number in the first
field and press Tab to filter the group as well. Enter commits a filter.
Click a header to sort and click it again to reverse. Use the slider to
resize the Record column from 80 to 240 pixels. Scroll the list and click
a record number to select it. Filtering it out preserves its selection.

The [RecordTable example](../../applications/workbench/src/workbench/view.meo)
stores selection by ID and computes two index orders for 128 sample records.
Its two filters match substrings of the displayed numbers. For a real
data source replace the index construction with a query. Keep the returned
row range separate from stable IDs. The visible row limit bounds drawing.
It does not reduce the cost of computing the example's index on each event.
Mobile retains its four touch views and original note field.

## API and resource review

A desktop host can wait for events on its main thread. The
[mobile host](mobile-workbench.md) uses SDL's platform entry point,
bounded waits and a native lifecycle watch. The common boundary is a synchronous call to
`Session.frame(view, event)`. No stored application callback, cross-thread
Meo reference or second event loop is needed. The [desktop loop](../../applications/workbench/src/workbench/main.meo)
owns the strong session and view separately. Application state stays in the
view and survives renderer recreation.

1. Create `sdl.Event eventOwner = new sdl.Event();` once, then poll the single
   SDL queue with `app.nextEvent(waitValue, textOwner, eventOwner)` on the creating thread.
   Text is copied into a caller-owned buffer and decoded to an independent
   string before returning. Route each event to its window in order. Pass
   quit to every session. An empty event is an explicit request to redraw.
2. A frame brackets one event with input begin and end. Focus, minimize
   and restore gate keyboard and pointer dispatch. Mouse buttons 1–3,
   position and both wheel axes use logical coordinates. The first real
   finger owns the gesture until release or cancellation. Additional
   fingers and synthetic mouse/touch duplicates are ignored. Focus loss,
   cancellation and suspension clear held input. Focus loss and suspension
   also stop text input. A focused restore restarts it if requested.
3. The session opens the top-level panel, lends its context and input to
   `View.layout(ui.Context uiView, gui.Input inputView)` and ends the panel.
   Use only layout, widget and nested scope methods inside that call.
   Keep both weak parameters local. The input expires after layout. End every
   opened inner scope normally. Early return from a complete layout is safe.
   An unbalanced scope rejects conversion. Exceptions unwind through
   `clear`. Reentering a frame, polling, closing or changing the registry
   during layout raises `GuiError`.
4. Conversion produces [copied vertices, indices and batches](nuklear-rendering.md#backend-consumption).
   Each batch maps its image through the session's registry. The adapter
   validates the entire element range and unpacked vertices before submission.
   It transforms positions with pixel width / window width and pixel height /
   window height. Clip edges round outwards and intersect the pixel output.
   Each SDL call borrows only its arguments. It restores the previous scale,
   clip, texture sampling, tint and opacity even on draw failure.
5. The session presents only after all batches succeeded. A failed submission
   can dirty the back buffer. The next draw clears it before reuse.
   A `finally` block clears Nuklear on success, error and early return.
   No native frame pointer escapes. A close or quit result is false. Stop
   dispatch, then call `close` in the owner's `finally` block. This stops
   typing, drops the context and its dependent storage, clears identities
   and releases textures before renderer, window and SDL. Repeated close
   is safe. Construct a fresh session to restart.

### Images, clipboard and interruption

`upload(width, height, pixels)` takes tightly packed RGBA8 and returns an
image token. SDL owns the texture. The caller keeps its CPU source if it
wants to upload it again. A failed registry insertion destroys the partial
upload. `remove(image)` retires the mapping and the Nuklear ID. A reset or
device loss invalidates all custom images and recreates the renderer. Keep
sources in the view and replace old IDs before using them again. The next
frame uploads the font atlas automatically. A failed upload leaves no
published mapping and can be retried. Neither adapter uses an SDL or
application callback after shutdown.

Use `subImage(parent, x, y, width, height)` between frames to share
part of an upload with another widget. Pass the result to a control,
cursor or [skin](nuklear-rendering.md#texture-regions-skins-and-cursors).
`removeSubImage(region)` releases the region and leaves the SDL texture
live. Removing the parent or recreating the renderer retires all its
regions. Recreate them from the new upload after a reset.

Between frames, `useStrokes(data, first, count, fallback, height)` bakes
and uploads a [scalable face](nuklear-rendering.md#scalable-stroke-fonts). The session
activates it only after a successful upload, releases the previous texture
and reuploads the active atlas after renderer loss. Retain the source if
you want to rebake it at another resolution.

Arrow keys, Home, End, Shift, Enter, Backspace and Delete use key transitions.
Control or Command with A, C, X or V selects, copies, cuts or pastes.
`textInput(true)` requests text events. Composition text and its selection
metadata are display-only. A committed event replaces the active editor's
selection at UTF-8 scalar boundaries. The one-line editor accepts a single
commit of up to 1,024 bytes subject to caller capacity. The demo keeps
128 bytes. Control characters, multiline paste and oversized clipboard
payloads can raise an error. Previous text survives a rejected edit.
For [forms](nuklear.md#editing-and-forms), Tab and Shift+Tab move focus.
Escape restores the focused field's original text. Enter commits a single
line or inserts LF in a multiline field. Control+Enter or Command+Enter
commits either mode. Multiline fields accept LF in pasted text.
The demo's bitmap font has [limited coverage](nuklear-rendering.md#text-style-and-atlas).
There is no shaping or IME candidate positioning. Mobile users can
copy the note or append clipboard text using touch controls between frames.

## Verification and limits

From the root with the staged vendor directory run

```text
python -B meow/tests/integration/graphics/workbench.py --compiler dist/meo.exe --vendor meow/applications/workbench/vendor --desktop
python -B meow/tests/integration/graphics/workbench_performance.py --compiler dist/meo.exe --vendor meow/applications/workbench/vendor --desktop --out results.json
```

Use the installed executable path on each target. Omit `--desktop` for
dummy video only. The [project harness](../../tests/integration/graphics/workbench.py)
starts with `meo create cli workbench`, builds and launches the counter,
[keyboard traversal form](../../tests/integration/graphics/workbench/traversal.meo) and
[replay](../../tests/integration/graphics/workbench/replay.meo) in release and debug, runs
through `meo run` and checks that a rejection preserves the prior executable.
The separate visible launch opens and closes the actual workbench.
The [pixel test](../../tests/integration/graphics/workbench/checks.c) compares a 20 × 20
reference mask at 2× scale and checks renderer state on success and rejection.
The first successful presentation after fault injection must also match
the [complete reference frame](../../tests/integration/graphics/workbench/panel.png).

| Host and build tools | Build / link | Dummy replay and cleanup | 25E visible launch |
| --- | --- | --- | --- |
| Windows x64, Clang 23.1.5 | Passed | Passed, allocation counters | Windows |
| WSL Ubuntu 26.04 x64, Clang 21.1.8 | Passed | Passed, counters, ASan, UBSan and leak detection | X11 |
| Experimental macOS arm64, Xcode 27.2, SDK 27.2 | Passed | Passed, counters, ASan and UBSan | Cocoa |

All used Meo standard library revision 65. Unix hosts used CMake 3.31.10.
Windows used the pinned SDL DLL. The 25E visible runs exercised launch,
software presentation and bounded close. The 25F desktop rerun used
dummy video for interaction, image comparison and allocation checks.
The replay populates SDL event objects for mouse, touch, focus, synthetic
duplicates, selection, UTF-8, composition, clipboard, suspension, lost
releases and reset. The traversal form checks keyboard activation, held
keys, disabled and disappearing controls, focus loss and late pointer
release. The form replay checks Tab in both directions, paste
into the focused field, cancellation and multiline commit. The Records
replay clicks rows and headers, pastes filters, traverses fields and checks
selection and width after resizing and renderer loss. The mobile-layout
replay resizes a window from landscape to portrait.
It also checks calculator results and cancellation, denied access and a
permitted sample read. The desktop tests use dummy video for clipboard
checks to leave the system clipboard alone.

The [instrumented lifecycle](../../tests/integration/graphics/workbench/ledger.meo)
denies atlas upload, presentation and geometry submission, retries, renders
and recreates the renderer. One live window, renderer and atlas remain
during steady drawing. The native checks verify that textures disappear
before their renderer and that typing, window and subsystem counts reach
zero. The 25F ledger also denies a replacement atlas upload, verifies
the previous texture survives, retries and checks recreation. The region
test verifies two subimages keep a single uploaded texture live, drops
one region and checks that reset invalidates the second. The harness
injects single and persistent failures at every measured Meo allocation.
Before the move to caller-owned classes, 332 sites per host yielded
664 cases plus a clean retry. Meo, Nuklear and SDL counters
ended with zero tracked blocks and bytes.

For the 320 × 240 one-button scene the original measured repeat frame made 36
managed allocation attempts. The lifecycle peaked at 19,859 managed bytes
with 1,792 live between frames. Exact-length vertex and index copies are
released per frame. Fixed Nuklear storage retained 2,016,295 requested
native bytes including the two atlas slots, arena, owner and output buffers
in the 25E benchmark. The [current measurements](nuklear-rendering.md#storage-and-verification)
include another 48 bytes for lists, 2,888 bytes for forms, 680 bytes
for desktop layout, drawing and atlas metadata, 2,424 bytes for input
and focus state, 1,080 bytes for regions and cursors and 9,296 bytes
for editing history per context.
Fixed storage with the default font totals
2,032,711 bytes. The lifecycle test's 16-pixel stroke atlas brings this to
2,049,095 bytes.
The geometry adapter uses a 384-vertex stack chunk. SDL allocation hooks
count provider requests. They exclude OS windowing, drivers and allocator
overhead. The timing builds use separate process peak-memory measurements.

## Desktop comparison

The [measurement harness](../../tests/integration/graphics/workbench_performance.py)
alternates three launches of the [Meo project](../../tests/integration/graphics/workbench/performance.meo)
and [C reference](../../tests/integration/graphics/workbench/reference.c) per host. Both
use the same native adapters, SDL 3.4.22 software renderer, Nuklear v4.13.4
fixed storage, 320 × 240 logical window, one button and checked buffer
copies. The normal Meo project uses Clang's default optimization level.
The reference uses explicit `-O0` with assertions enabled. Both use the same
[monotonic and process clocks](../../tests/integration/graphics/sdl/metrics.c).
The raw observations
include every measured frame.

Startup runs from process launch to the ready marker after window and
context creation. First frame includes atlas upload and presentation.
Five warmup frames precede 30 timed frames. The frame columns summarize
90 samples per row. Response measures one injected press through completed
presentation per process. It excludes hardware, event queue and display
latency. Startup, first frame and response are medians of three samples.
Idle is process CPU divided by elapsed time during a separate one-second
interval with 50 ms event waits. Peak is the largest process working set
or resident high-water mark in MiB. Executable sizes exclude the shared
libraries, whose sizes are in the raw record. Times are in milliseconds.

| Host | Code | Startup | First | Median | p95 | Response | Idle CPU | Peak MiB | Executable bytes |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows | Meo | 82.291 | 1.112 | 0.751 | 1.400 | 0.783 | 1.00% | 19.07 | 687104 |
| Windows | C | 84.350 | 0.991 | 0.735 | 1.341 | 0.704 | 0.00% | 18.66 | 489984 |
| X11 | Meo | 31.156 | 1.216 | 0.686 | 0.965 | 0.788 | 0.27% | 7.25 | 644112 |
| X11 | C | 32.155 | 1.085 | 0.639 | 0.859 | 0.716 | 0.21% | 7.29 | 446920 |
| Cocoa | Meo | 96.263 | 1.555 | 8.191 | 9.578 | 8.427 | 6.95% | 84.08 | 593072 |
| Cocoa | C | 95.081 | 1.392 | 8.172 | 9.553 | 8.085 | 6.78% | 83.97 | 438936 |

The Windows C idle interval registered zero CPU ticks at the available
clock resolution. A longer run would be needed to quantify that cost.

These are short local samples of a small software-rendered scene.
The response and frame numbers include host presentation scheduling.
Use the measurements as a comparison point for the database workbench
in Phase 26.4. They do not establish a general language speed ratio.

## Device and release checklist

* Recheck a physical mouse and keyboard, native clipboard ownership,
  IME composition and candidate placement, fractional scaling, monitor
  changes, renderer loss and accessibility on each supported desktop.
* Repeat the [emulator and simulator checks](mobile-workbench.md#evidence-and-limits)
  on each new SDK. Check low-memory cancellation, GPU loss, keyboard
  variants, safe areas and file permissions separately.
* On physical devices repeat touch, multiple fingers, synthetic duplicate
  suppression, text input, clipboard denial, lifecycle and restart with
  native resource counts. Record SDK, OS, architecture, display scale,
  signing and distribution status.
* Before publication recheck ABI pins, generated bindings, notices,
  clean-machine deployment, signatures and native memory outside the
  ledgers. Keep macOS experimental until its release criteria are met.

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
