# SDL applications

> **Status:** current · **Authority:** usage guide · **Owner:** applications

The [open work](../../../docs/roadmap.md#open-work-and-approval-gates) desktop
preview provides [Meo Window and Event classes](../../packages/sdl/src/sdl/api.meo)
and an [eight-second lake example](../../applications/sdl_window/src/lake/main.meo).
Resize the window to redraw the scene. Press Space, click the left mouse
button or tap to switch between sunset and moonlight. Escape, quit and
close requests end the example early. It uses a software renderer.
The brightest stars share one RGBA texture. The example updates its
colors on a scene change and reuploads it after a renderer reset.
SDL is an external path dependency. A clean CLI project needs no SDL files.

## Prepare an offline project

Use the [installation guide](../../../docs/getting-started/installation.md) for Meo. Obtain the exact files
below from the [SDL 3.4.22 release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22).
Place them in a local cache. Keep the original archives for offline rebuilds.

| File | Hosts | SHA-256 |
| --- | --- | --- |
| `SDL3-3.4.22.tar.gz` | All | `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427` |
| `SDL3-3.4.22-win32-x64.zip` | Windows x64 | `274a51d063f1e66dc4a529af80e52e5f9de382be3f045b84f0560d76b277f417` |

[Preparation](../../packages/sdl/prepare.py) verifies the archives, stages the
headers and upstream zlib license, selects a host manifest and publishes a
new directory only after success. It requires Python 3.9 or newer and a fresh
destination. It downloads nothing. For upgrades prepare a sibling directory
and test it before changing the consumer's dependency. Never mix SDL versions.

| Target | Configuration and deployment |
| --- | --- |
| Windows x64 | Official shared DLL with the matching release headers. Deploy `SDL3.dll` next to the executable. |
| WSL Linux x64 | Clang, CMake, make, X11 development headers and X11 runtime. X11 dynamic loading with dummy and offscreen drivers. Deploy `libSDL3.so.0` in the child loader path. |
| Experimental macOS arm64 | Xcode, CMake, make. Cocoa and dummy drivers. Deploy both `libSDL3.0.dylib` and `libmeosdl.dylib` beside the executable. Both use loader-relative identities. The local signature is for testing. |

The source builds used CMake 3.31.10 with Release shared libraries. The
[build flags](../../packages/sdl/prepare.py) exclude the test library, sample
apps and unused subsystems. The Linux test used X11, Xext, Xrandr, Xrender,
Xcursor, Xi, Xfixes and their development dependencies. CMake can auto-detect
additional installed features. Record the toolchain and configuration when
comparing builds. Static linking and cross builds are outside this preview.
For staged X11 development files, make sure their shared-library links
resolve. Check that CMake reports `dynamic libX11 -> libX11.so.6`. An
archive such as `libX11.a` cannot be opened by the X11 driver at runtime.

Run from the repository root with Meo on the command search path. Replace
`CACHE` with the archive directory. The package path is relative to the
[application manifest](../../applications/sdl_window/meo.toml).

```text
python meow/packages/sdl/prepare.py CACHE meow/applications/sdl_window/vendor/sdl
cd meow/applications/sdl_window
meo build
```

On Windows use PowerShell.

```powershell
Copy-Item vendor/sdl/sdk/SDL3.dll build/
meo run
```

On Linux use a shell with a working X11 display.

```sh
LD_LIBRARY_PATH="$PWD/vendor/sdl/sdk" SDL_VIDEO_DRIVER=x11 meo run
```

On macOS use the desktop login session.

```sh
cp vendor/sdl/sdk/*.dylib build/
SDL_VIDEO_DRIVER=cocoa meo run
```

For debug builds copy the same libraries to `build/debug` where applicable.
For redistribution keep `vendor/sdl/sdk/LICENSE.txt` with the executable and
the matching runtime libraries. Review the target's signing and packaging
requirements separately.

## Ownership and API

Create and use every window on the program's main thread. Keep all operations
serialized. Do not mix this package with other owners of SDL, move handles to
workers or call it from a task running on another thread. The first open rejects
a preinitialized subsystem and calls `SDL_SetMainReady`. Each window acquires
one video reference. After the last release the package calls `SDL_Quit`.
On non-Apple hosts SDL identifies the thread initializing video as its main
thread. Callers are responsible for choosing the actual entry thread.

```meo
// requires: SDL package and desktop session
import sdl;
void main() {
    own sdl.Window viewOwner = new sdl.Window("Méo", 320, 200, false);
    viewOwner.clear(0);
    viewOwner.fillRect(20, 30, 60, 40, 16711680);
    viewOwner.present();
    viewOwner.close();
}
```

The last constructor argument selects a hidden window. Width and height
are integers from 1 through 16384. The title is a call-scoped UTF-8 C string.
The normal Meo embedded-NUL restriction applies. SDL takes its own title copy.
The renderer and window never escape the embedded native resource. Explicit
close is idempotent. Normal scope exit and exception unwind use the same
release path. An operation after close throws `SdlError` before native access.

### Display and input

`display(display)` fills a caller-owned `sdl.Display` snapshot. It includes the display ID, desktop bounds,
logical window dimensions, pixel dimensions, pixel density, display scale
and fullscreen and minimized flags. Use `displayCount()` and the zero-based
`centerOnDisplay(index)` to request a move. The return value is the target
display ID. The display list is acquired and freed on each call.
`resize(width, height)`, `fullscreen(on)`, `minimize()`, `restore()` and
centering synchronize with SDL. A window manager can constrain a request or
finish it after a timeout. Call `display(display)` again for the actual result.
An unsupported operation or synchronization failure throws `SdlError` and
leaves ownership unchanged. `renderScale(x, y)` accepts factors from 1/256
through 256. Read back pixels in physical coordinates before presenting.

Use one event loop for all live windows. Pass a caller-owned `sdl.Event` to
`nextEvent(ms, textOwner, eventOwner)`. The Boolean indicates whether the
destination was live. Check `eventOwner.kindValue` for `EventKind.None` to
detect an empty queue. Reuse the event once dispatch finishes. Each call consumes at
most one event from the shared queue. Zero polls and 1–1000 waits for up
to that many milliseconds. Route by `windowId` against live window IDs.
Discard events for closed windows. A global quit applies to all windows.
No callback is registered. Closing the last window shuts down the queue.

| Event fields | Meaning |
| --- | --- |
| `kindValue`, `nativeType`, `timestampNs` | `EventKind.None` means no event. `Unknown` preserves the SDL type and timestamp. Window events include resize, pixel size, scale, exposure, focus, blur, minimize, restore and close. Query the current display on changes. |
| `keyValue`, `scanValue`, `modifiersValue`, `repeatValue` | SDL keycode, scancode, modifier mask and repeat flag for key transitions. |
| `textValue2`, `startValue`, `lengthValue` | `Text` carries committed UTF-8. `Edit` carries composition text and SDL's selection offsets. Pair `textInput(true)` with `textInput(false)`. Window teardown stops active input. |
| `xValue`, `yValue`, `dxValue`, `dyValue` | Mouse coordinates are relative to the window. Touch coordinates are normalized. Wheel deltas account for SDL's flipped direction. |
| `buttonValue`, `clicksValue`, `deviceValue`, `fingerValue`, `syntheticValue` | Button and click counts, device and finger IDs. Ignore synthetic mouse or touch duplicates when handling both sources. Cancel pending interaction on `TouchCancel` or `Blur`. |

Pass a reusable `NativeBuffer` to `nextEvent` and `clipboardText`.
The adapter copies borrowed event text before the next pump and always
frees SDL's clipboard allocation. The returned Meo string survives reuse
of the buffer. If the UTF-8 bytes exceed its capacity the operation throws
without a partial write. A rejected event has already left the queue.
`setClipboardText(text)` borrows the UTF-8 C string for one call.

### Textures and renderer recovery

The window owns its textures. A texture ID is a non-owning `int64` value.
Pass it back to the same window to draw, update or release the texture.
Copying an ID does not copy the image or extend its lifetime.

```meo
// requires: SDL package and desktop session
import sdl;
void main() {
    own sdl.Window viewOwner = new sdl.Window("Pixels", 320, 200, false);
    own NativeBuffer rgba = new NativeBuffer(4);
    rgba[0] = 255;
    rgba[3] = 255;
    int64 dot = viewOwner.createTexture(sdl.TextureFormat.Rgba8, 1, 1, rgba, 4);
    viewOwner.clear(0);
    viewOwner.drawTexture(dot, 20, 20);
    rgba[0] = 0;
    rgba[2] = 255;
    viewOwner.updateTexture(dot, rgba, 4);
    viewOwner.drawTexture(dot, 21, 20);
    viewOwner.present();
    viewOwner.destroyTexture(dot);
    viewOwner.close();
}
```

`createTexture(format, width, height, pixels, pitch)` accepts
`TextureFormat.Rgba8` and `TextureFormat.Bgra8`. These specify the byte
order in memory, with alpha last. Both dimensions must be in 1–16384.
Pitch is the distance in bytes between rows, from `width * 4` through
2147483647. The buffer must hold at least `pitch * height` bytes including
final row padding. The adapter checks this by division before narrowing
the pitch or calling SDL. `updateTexture(id, pixels, pitch)` replaces the
whole image using its original format and dimensions.

Both operations borrow the buffer only for the synchronous upload.
SDL copies the pixels. The caller can immediately reuse the buffer.
The package uses static textures and exposes no lock or mapped pointer.
Any software surface lock inside SDL ends before the call returns.
`drawTexture(id, x, y)` draws at the original dimensions with the current
renderer scale and clipping. `destroyTexture(id)` invalidates every copy
of the ID. A repeated release or a foreign ID raises `SdlError`.
Closing the window frees all remaining textures before its renderer.

On `EventKind.RenderReset` or `EventKind.RenderLost`, route the event
to its window using `windowId`. Both event readers invalidate that
window's native textures and renderer immediately, even if a different
window read the event. Use `nextEvent` to observe the notification.
Call `recreateRenderer()`, reapply the scale and upload the images again
from application data. The package retains no CPU copy for recovery.
Explicit recreation also invalidates every old ID, even when it fails.
The window stays open after failure. Rendering raises `SdlError` until
recreation succeeds. The application can retry or close the window.

### Native boundary

The [independent adapter](../../packages/sdl/native/bridge.c) has 27 entry points.

| Calls | Contract |
| --- | --- |
| `msdl_open`, `msdl_drop` | Transfer one initialized owner to Meo. Roll back partial creation. Destroy renderer before window and release video last. Dropping on the wrong thread is a fatal contract violation. |
| `msdl_message` | Copy the first SDL error from a 512-byte thread-local UTF-8 snapshot. Meo decodes the copy into the exception before another call. |
| `msdl_id`, `msdl_wait` | Borrow a live owner. `waitClose` returns a positive close ID, −2 for quit, or 0 for timeout or another event. It discards other input. Use `nextEvent` for input handling. |
| `msdl_display`, `msdl_display_count`, `msdl_center`, `msdl_resize`, `msdl_fullscreen`, `msdl_minimize`, `msdl_restore` | Borrow the window and return copied values. |
| `msdl_next`, `msdl_text_input`, `msdl_clipboard_read`, `msdl_clipboard_write` | Keep native event unions and text lifetimes inside the adapter. |
| `msdl_scale` | Apply checked scale factors to the window's renderer. |
| `msdl_texture`, `msdl_update`, `msdl_draw`, `msdl_remove` | The window tracks its live IDs in Meo. The adapter checks its own renderer's list before any SDL texture operation. IDs increase across renderer and window restarts. |
| `msdl_recreate` | Release textures, destroy the old renderer and request a new software renderer. |
| `msdl_clear`, `msdl_line`, `msdl_rect` | Borrow the renderer and use packed RGB integers from 0 through 16777215. Check coordinates before float conversion. Rectangle dimensions must be positive. |
| `msdl_pixel`, `msdl_present` | Read RGB before presentation and release the temporary readback surface immediately. Present a completed frame. |

Windows and Linux compile the adapter as an independent package unit. The Mac
driver's deferred binding did not resolve the private SDL calls in this unit.
The [Mac package](../../packages/sdl/macos.toml.in) links them inside an
adapter dylib. All targets use the normal Meo package build and publication
path. The only direct SDL import in Meo is the scalar version query.

## Verification

Run from the repository root with a matching installed compiler and
`meo-bind`. Give the inventory command a fresh output directory. Use
`python3` on POSIX systems and unset `MEO_CLANG` for installed-tool review.
On macOS use the [packaged Clang and SDK](../../../scripts/package_posix_toolchain.py)
for this review. An external Xcode SDK is outside the author's include roots.

```text
python meow/packages/sdl/inventory.py --compiler COMPILER --package meow/applications/sdl_window/vendor/sdl --out REPORT
python meow/tests/integration/graphics/sdl.py --compiler COMPILER --package meow/applications/sdl_window/vendor/sdl
```

Add `--desktop` to the harness command for a short visible window test.
The default uses dummy video. Only the dummy-driver tests write clipboard data.

The full umbrella header exceeded the author tool's output bound. The
[inventory tool](../../packages/sdl/inventory.py) selects 70 referenced
prototypes including the mobile adapter. Clang checks their compatibility with
the complete headers. A named boolean typedef preserves C boolean semantics
across target type spellings. The tool checks the generated version declaration
against Meo. Ownership-bearing declarations stay behind the reviewed adapter.
No callback or native event union crosses into Meo.

The [triangle adapter](../../packages/sdl/native/triangles.h) takes a live
window texture, packed XY UV RGBA8 vertices, unsigned 32-bit indices, an
element range, logical clip and per-axis scale. Each input buffer has a
16 MiB limit. It checks the whole range before drawing in bounded chunks
and restores scale, clip, sampling, tint and opacity on every submission.
The [workbench](workbench.md) exercises this path with copied GUI frames.

| Host | CLI control, debug and release, dummy video | Real display | Memory checks |
| --- | --- | --- | --- |
| Windows x64 | Passed | Windows, two displays, minimize and restore | Meo and SDL counters, no sanitizer |
| WSL Ubuntu x64 | Passed | X11, two displays | Counters, ASan, UBSan and Linux leak detection |
| Experimental macOS arm64 | Passed | Cocoa, one display | Counters, ASan and UBSan, no LSan |

The [project harness](../../tests/integration/graphics/sdl.py) creates a CLI project,
builds and runs it first without SDL, then adds the local dependency. It
checks clipped and scaled colors, pitched RGBA and BGRA uploads, updates,
stale and foreign texture rejection, two simultaneous windows, survival after
closing one, repeated close, invalid arguments, exception cleanup and restart.
Dummy video exercises fullscreen entry and exit and checks that unsupported
minimize reports an error and still permits drawing. Visible runs exercise
resize, centering on each available display, pixel comparisons before and
after renderer recreation, presentation and close. Missing and incompatible
shared libraries must preserve the previous executable and leave no extra
build entries.

The [native tests](../../tests/integration/graphics/sdl/lifetime.c) simulate owner
allocation, subsystem, window and renderer failures plus a version mismatch.
They repeat each rejection with an existing client and check rendering after
failed fullscreen, minimize and restore requests. A delayed quit wakes a
waiting consumer. A fixed trace exercises window IDs, timestamps, keys,
composition, text, mouse, wheel, touch cancellation, focus loss, unknown
events and a short destination. Restart checks for stale events.

Texture tests inject record allocation, SDL creation and upload failures.
The native probe counts calls to ensure rejected IDs never reach SDL
texture operations. It verifies texture destruction before renderer release,
injects device loss through the other window's event pump, denies recreation
once, then checks a clean background and new texture pixels after retry.
The Meo probe also checks that a failed ID registration releases the image
while its window remains open. Device loss is simulated on the software
renderer. Physical GPU loss is outside this package's test coverage.

The diagnostic process installs counting allocators before its first SDL call.
The Meo probe injects one-shot and persistent failures at each measured
site. Before the move to caller-owned classes it measured 93 sites. All 186
cases per host ended with zero tracked Meo bytes, SDL blocks and bytes, and
adapter resources. Sanitizers cover the instrumented test executables. OS,
display driver and other unwrapped allocations are outside these counters.

The timed demo launched and closed on all three hosts. Physical keyboard,
IME, mouse and touch input, the system clipboard, mixed-DPI transitions and
real fullscreen remain unverified. Minimize and restore on X11 and Cocoa
and multi-display moves on Cocoa were also untested. The separate
[mobile workbench](mobile-workbench.md) exercises the Android and
UIKit entry points, safe-area viewport, virtual keyboards and lifecycle.

## Desktop performance

The [benchmark](../../tests/integration/graphics/sdl_performance.py) builds a
temporary release project with `meo create cli lake`, `meo build` and
`meo run`. It uses the demo's [drawing code](../../applications/sdl_window/src/lake/scene.meo)
with a fixed 800 × 448 sunset, one reused 7 × 7 RGBA star texture and
SDL 3.4.22's software renderer. Vsync is requested off. Run from the
repository root with the same prepared package as the demo. Supply a new
path to save the raw samples.

```text
python -B meow/tests/integration/graphics/sdl_performance.py --compiler COMPILER --package meow/applications/sdl_window/vendor/sdl --desktop --out lake.json
```

Omit `--desktop` for dummy video only. Use `python3` on POSIX. Keep the
window at its original size and avoid interacting with it during the run.
The [measurement fixture](../../tests/integration/graphics/sdl/performance.meo)
checks the SDL version, pixel dimensions and reference pixels in the sky,
sun and foreground. The untimed CLI pass and separate instrumented dummy
run precede three direct launches per driver. Each launch starts a fresh
process with normal OS caches.

- **Startup** is the median time from launching the release executable to
  receiving its first marker after `present()`. It includes process startup,
  loading libraries, creating the window and renderer, uploading the texture,
  drawing the first frame and the marker's pipe latency. It excludes builds
  and does not measure when a compositor displays the pixels.
- **Frame cost** includes drawing the entire scene and presenting it.
  After five warm-up frames each process times 60 frames. The median and
  nearest-rank p95 pool 180 samples per driver. The event poll, pixel
  checks and result logging are outside the timed intervals.
- **Idle CPU** is total process CPU time divided by elapsed time across
  three two-second windows, expressed as a percentage of one core. The
  loop waits up to 50 ms per event without drawing. The report records
  both waits and received events. Windows process CPU accounting can miss
  short bursts. The harness also records `QueryProcessCycleTime` deltas on
  Windows and reports cycles per elapsed second. CPU frequency can vary,
  so the report keeps cycles separate from time.
- **Peak memory** is the largest process high-water mark across the three
  launches, sampled after window teardown. The [native helpers](../../tests/integration/graphics/sdl/metrics.c)
  use Windows peak working set, Linux `VmHWM` and macOS `ru_maxrss`. Each
  OS accounts for shared pages differently. These figures include runtime
  and library memory. The allocation probe reports managed bytes separately.

### Measured SDL baseline

The raw measurement record
includes every launch, frame duration, idle counter, library size and the
shared scene checksum. These observations describe a bounded workload on
these machines. They establish a baseline without imposing timing thresholds.

| Host and video driver | Startup ms | Idle CPU | Median frame ms | p95 frame ms | Peak MiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 · Windows | 100.01 | Below clock resolution | 2.332 | 3.413 | 19.36 |
| Windows x64 · dummy | 16.74 | 0.78% | 1.934 | 2.023 | 10.34 |
| WSL2 Linux x64 · X11 | 41.67 | 0.18% | 2.282 | 2.719 | 8.01 |
| WSL2 Linux x64 · dummy | 6.68 | 1.14% | 1.864 | 1.979 | 5.54 |
| Experimental macOS arm64 · Cocoa | 101.35 | 0.66% | 8.062 | 9.460 | 88.56 |
| Experimental macOS arm64 · dummy | 27.58 | 0.99% | 2.440 | 3.354 | 9.91 |

Windows recorded zero CPU ticks in all three visible idle intervals.
The process still consumed 3.47 million cycles per elapsed second, compared
with 18.49 million on dummy video. X11 received five events during its first
idle interval. All other intervals on all hosts received none. Cocoa showed
the largest increase in frame cost and peak memory over dummy video. This
test includes presentation and cannot isolate driver or compositor costs.

| Host | Release benchmark bytes | Interactive lake bytes | Shared runtime bytes |
| --- | ---: | ---: | ---: |
| Windows 11 · Ryzen 7 2700X | 193,536 | 178,688 | 2,876,416 |
| WSL2 Ubuntu 26.04.1 · Ryzen 7 2700X | 161,392 | 146,832 | 2,505,216 |
| macOS 27.2.1 · Apple M4 | 150,208 | 132,384 | 2,240,576 |

The benchmark includes the measurement helpers. The runtime column counts
the SDL shared library and, on macOS, the adapter dylib. System libraries,
the compiler and the SDK are excluded. Each separate diagnostic run peaked
at 6,068 tracked Meo bytes and finished with zero tracked Meo bytes,
SDL blocks, SDL bytes and native resources. These checks cover dummy video.
The visible memory figures are process peaks and cannot establish leak freedom.

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
