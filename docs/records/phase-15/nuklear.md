# Phase 15.8 — A fixed-memory Nuklear package

> **Historical record.** See the [author guide](../../guides/native-review.md#exercise-an-immediate-mode-package)
> and [installation guide](../../guides/installation.md) for current instructions.

## What ran

The [harness](../../../tests/harness/native_nuklear_tests.py) builds a
temporary author project and publishes an independent `canvas` library.
A separate `meo create cli consumer` project receives just the published
library and the installed toolchain. `meo check` and LSP diagnostics leave
the consumer tree unchanged. Release, `meo run` and debug use the normal
package driver. Changing the fixed-type selection rejects publication.
Changing vertex output rejects the consumer build at `provider.c` and
preserves every prior build artifact. The previous executable still
produces the same frame.

The [application](../../../tests/fixtures/nuklear158/main.meo) starts
at zero, sends one press and release, and counts exactly one click.
It focuses the edit control, enters `aé` and checks a three-byte snapshot
(`61 c3 a9`). It collapses and reopens the window, checks the preserved
text and sends the RGB frame to the presenter. After 14 bytes, another
two-byte scalar is rejected before input begins. One ASCII byte still
fits. An invalid surrogate is rejected and the saved string stays
independent. The native probe additionally rejects negative and
over-capacity lengths and a truncated UTF-8 sequence before byte access.

## Results

All ten published files and the 280 × 150 RGB image matched byte for
byte on all three hosts. The [measurements](nuklear.json) include
tool and source hashes. Every consumer probe recorded 22 rendered
frames and one collapsed frame. The interruption probe recorded two
discards and two redraws. All three probes closed their panel once and
ended with zero tracked bytes and zero live native blocks. Each host
passed 28 managed allocation sites in both failure modes.

Peak values below are tracked Meo bytes. They exclude the native
blocks, static data, OS resources and presenter processes.

| Host | Window | Consumer | Interrupt | Allocation | Instrumentation |
| --- | --- | ---: | ---: | ---: | --- |
| Windows x64 | Tk | 789 | 1,192 | 534 | Ledgers |
| WSL Linux x64 | X11 | 789 | 2,200 | 534 | ASan, UBSan and leak detection |
| macOS arm64 | AppKit | 789 | 1,424 | 534 | ASan and UBSan |

All hosts ran the distribution verification, quick tier, native package
generation and resource suites. Linux and macOS also checked the bundled
toolchain after extraction. The sanitizers cover the instrumented probes.
macOS leak detection was disabled. The native and managed ledgers ran
on all three hosts. AppKit additionally checked that the window and view
were released. macOS arm64 remains experimental.

## Ownership and interruption

- The [binding recipe](../../../tests/fixtures/nuklear158/generate.py)
  checks the pinned v4.13.4 SHA-256 and the [selected calls](workflows.json).
  It uses the [frozen declarations](windows-headers.json) and checks the
  types again with the target Clang. The three flags select fixed types,
  the default allocator API and vertex output. Only `provider.c` includes
  `nuklear.h` and defines `NK_IMPLEMENTATION`. The package never calls
  `nk_init_default`. The built-in font baker stays disabled.
- The [Meo owner](../../../tests/fixtures/nuklear158/api.meo) transfers one
  successful `NativeResource` into a private embedded field. The native
  panel owns its context, font descriptor, configuration, edit bytes, RGB
  pixels, one fixed context block and three fixed conversion blocks.
  The font callbacks use an immutable static atlas. The layout and atlas
  live for the process lifetime without heap allocations. Calls borrow
  the handle synchronously. The button copies its temporary label into
  the draw list. Text leaves the panel through checked bytes and a
  `NativeBuffer.readUtf8` copy.
- Input, the window and frame each have a cleanup path. A false window
  begin skips the widgets and still runs `nk_end`. Successful conversion
  requires nonempty commands and valid indices. The renderer consumes
  every element before clearing the descriptors and context. The last
  complete image belongs to the panel independently of those buffers.
  The [interruption test](../../../tests/fixtures/nuklear158/interrupt.meo)
  inserts a checkpoint after begin in a checked copy of the frame method.
  It throws once and cancels a suspended Meo task once. The same panel
  draws again after each exit. The shipped frame has no test suspension.
- The [native ledger](../../../tests/fixtures/nuklear158/probe.c) rejects
  duplicate acquisition or release. It runs five individual native
  allocation failures and stops after each of nine acquisition stages.
  Descriptor cleanup runs in reverse order, followed by the context,
  backing blocks and finally the panel with its embedded font. No task,
  new allocation, native registration or worker is needed for release.
  The shorter managed allocation probe covers construction, one visible
  frame, a text snapshot and destruction. Each observed allocation site
  fails once and then persistently in separate processes.

## Native work remaining

Counts include comments and blank lines. The [provider](../../../tests/fixtures/nuklear158/provider.c)
and [renderer](../../../tests/fixtures/nuklear158/render.h) contain all
231 handwritten C source lines in the package.

| Work | Source lines | Count |
| --- | --- | ---: |
| Feature checks, owner layout, includes and accounting hooks | provider.c 1–42 | 42 |
| Acquisition, rollback and destruction | provider.c 43–89 | 47 |
| UTF-8 and bounds checks for snapshots | provider.c 90–106 | 17 |
| Atlas, font callbacks and conversion layout | render.h 1–56 | 56 |
| Software drawing and command validation | render.h 57–113 | 57 |
| RGB output | render.h 114–125 | 12 |
| Handwritten ordinary input or widget operations | None | 0 |

The 111-line package-specific Python recipe also supplies eight literal
header lines for the opaque type, header guard and six manual lifecycle,
snapshot and backend declarations. It emits 15 further declarations and
96 lines of checked operation adapters for the 18 selected functions
and `nk_window_collapse`. Existing tooling generates 21 private Meo
declarations in 44 lines, a 45-line C header and a two-line C unit.
There are no new shared generator rules. The filter is Nuklear's
`nk_filter_default`. The software backend needs no texture upload.

The 126-line C probe, 99-line Python presenters and 60-line AppKit
presenter are test infrastructure. None enters the package. The desktop
test uses the same release executable and waits for an acknowledgement
after drawing and closing the window. It checks the counter digit and
both editor glyph regions against the headless frame. Inputs are
deterministic Meo calls. Physical keyboard and mouse translation, an
interactive event loop, general font coverage and GPU rendering remain
outside this demonstration. No focus or unlock is requested on the Mac.
