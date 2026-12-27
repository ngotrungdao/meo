# Phase 15.9 — A persistent LVGL tree

> **Historical record.** See the [author guide](../../guides/native-review.md#exercise-a-persistent-object-tree)
> and [installation guide](../../guides/installation.md) for current instructions.

## Scope

The [offline author build](../../../tests/fixtures/lvgl159/vendor.py)
checks the [v9.6.1 digest](windows-headers.json) before extracting
source files. It uses the software renderer, RGB565, the default theme
and Montserrat 14. It keeps `LV_CONF_SKIP=1` from discovery and sets
`LV_MEM_SIZE=524288` for the private fixed TLSF pool. There is one draw
unit, no OS worker and no GPU. Bundled Clang compiles the provider
separately for each host. The package includes the LVGL license.
The static library is target-specific.

The [recipe](../../../tests/fixtures/lvgl159/recipe.py) checks 15
[package calls and 11 backend signatures](workflows.json) against the
real vendor declarations. It emits the ordinary widget and tree calls.
The general author tools generate a private three-slot registry, a
four-entry notification queue, the callback adapter and Meo declarations.
The [package](../../../tests/fixtures/lvgl159/api.meo) uses one local
`NativeCallback` as the entry-thread session owner. Its
[Meo consumer](../../../tests/fixtures/lvgl159/main.meo) supplies the
increment function. No application C, unsafe block or provider branch in
the compiler, runtime, standard library or shared generator is required.

## What the tests prove

The [harness](../../../tests/harness/native_lvgl_tests.py) builds a fresh
`meo create cli consumer` against the published package. `check` and
LSP diagnostics leave the workspace unchanged. The release program and
debug build draw the same 320 × 240 frame. An invalid provider archive
is rejected at publication and at build time. All prior artifacts survive,
including the executable which is run again.

One display, original screen and pointer device survive both generations.
Each has a centered 96 × 48 button and a child label set with the copying
setter. Each input step advances 40 ms and calls the timer handler once.
A press and release at (160, 120) copies the code, slot and generation
into a ticket. Meo drains it after the native call, runs the increment
function and changes the label from `0` to `1`. A second click crosses
the first parent deletion. Its stale ticket is consumed without invoking
the handler. The old key cannot relabel or delete the replacement.

The [interruption checks](../../../tests/fixtures/lvgl159/interrupt.meo)
cancel a task after registration and before building the tree. They fill
the queue, reject a fifth post, recursively delete the screen, then
drain all four stale tickets after recreation. A test-only exception in
the Meo receiver exercises the generated dispatch's `finally`. A fresh
click succeeds. Closing twice with another queued event and live tree
still releases the owner once.

## Release order

1. Stop new input. Remove the click descriptor while its button is
   valid. Switch back to the original screen before deleting the parent.
   Synchronous deletion hooks retire all three keys during recursion,
   independently of queue capacity. No child gets a second delete.
2. Keep the display, draw buffer and borrowed callback state alive
   through the final RGB565 read. Call `lv_display_flush_ready` once.
   An in-flight stop waits for the timer handler to return. The
   [native probe](../../../tests/fixtures/lvgl159/probe.c) requests stop
   inside a flush, marks the last pixel red, verifies it in the copied
   frame and requires acknowledgement after shutdown.
3. Delete the input device and display, release draw storage, deinitialize
   LVGL, free the session and acknowledge the generated adapter. The
   [channel ledger](../../../tests/fixtures/lvgl159/account.c) counts its
   separate allocation. Every checked process requires zero sessions,
   displays, devices, buffers, tracked objects, registrations, outstanding
   flushes, scratch slots, vendor blocks and managed bytes.

LVGL temporarily attaches observers when it switches screens. It also
shrinks arrays during deletion. The [provider](../../../tests/fixtures/lvgl159/provider.c)
keeps sixteen aligned 256-byte slots inside the session. During retirement
and shutdown, shrink requests keep their existing storage, and the
temporary observers use reserved slots. Instrumentation rejects fresh
TLSF allocation or reallocation during these paths. The reserve is specific
to this fixed tree and pinned provider. Exceeding it is a hard failure.
The tests cover both package allocations, a failed channel allocation,
an actual failed LVGL click-descriptor allocation, and rollback at ten
construction stages. They do not establish recoverability from arbitrary
exhaustion inside all LVGL APIs.

## Results

The [host measurements](lvgl.json) include tool, source, package and RGB
hashes. The 186 LVGL translation units were rebuilt for each host. All
three hosts produced the same RGB frame and identical generated source
files. The static archive differs by platform.
The desktop comparison checks the RGB input to each presenter and a
successful native draw. It does not sample the desktop compositor.

Peak values are Meo bytes observed by the allocation ledger. They
exclude the LVGL pool, native buffers, window systems and presenters.
Fault sites are measured during initialization, creation, label copy,
timer steps and automatic close. Each failed once and persistently in
separate processes.

| Host | Window | Consumer peak | Interruption peak | Setup peak | Fault sites per mode |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows x64 | Tk | 664 | 1,368 | 402 | 14 |
| WSL Linux x64 | X11 | 664 | 2,376 | 402 | 14 |
| macOS arm64 | AppKit | 664 | 1,600 | 402 | 14 |

All three hosts finished with zero live tracked bytes, native blocks
and channels. The native ledger observed four clicks across four trees,
three comparisons where the same button address reappeared,
33 completed flushes and eight acknowledged shutdowns.
The final red pixel check ran before flush completion and the stop
acknowledgement followed completion. The release reserve used at most
four of its sixteen slots.

- Windows used the ledgers. Linux and macOS additionally rebuilt the
  LVGL sources and probes with AddressSanitizer and UndefinedBehaviorSanitizer.
  Linux enabled leak detection. macOS leak detection was disabled.
  AppKit checked release of the view and window. macOS arm64 remains
  experimental.
- Quick, distribution, architecture, desktop Nuklear and independent
  native controls passed. The controls cover adapter linking, delivery,
  configuration, author review, constants, registry and buffer lifetimes,
  callbacks, event generation, native contracts and analysis cleanup.
  They ran without GUI headers, libraries or presenters as dependencies.
- The generated SQLite 3.55.0 control and the system SQLite tests each
  returned 42, finalized one statement, closed one database and reported
  zero live SQLite bytes. Failed prepare, byte copying and shutdown
  were checked separately from the GUI workloads.

## Handwritten work

The 340 lines of [provider C](../../../tests/fixtures/lvgl159/provider.c)
and 15 [header lines](../../../tests/fixtures/lvgl159/tree.h) include
comments, whitespace, assertions and test hooks. Widget creation, size,
centering, the copying setter and descriptor calls are emitted from
the reviewed recipe. The provider still specifies acquisition order,
when to watch each object, how to validate a key and how to roll back.
Neither the recipe nor the package is a general LVGL binding.

| Provider lines | Responsibility | Lines |
| --- | --- | ---: |
| 1–52 | Configuration, state and test hooks | 52 |
| 53–112 | Fixed-pool accounting and release storage | 60 |
| 113–167 | Key lookup, notification hooks and recursive retirement | 55 |
| 168–207 | Tree acquisition, rollback and checked updates | 40 |
| 208–235 | Pointer snapshot, RGB conversion and flush completion | 28 |
| 236–309 | Session acquisition, stop and acknowledgement | 74 |
| 310–340 | Timer step and frame transport | 31 |

The Python recipe and offline build use 83 and 84 lines respectively.
The stage probe and channel ledger add 171 and 32 lines of test C.
The shared desktop presenters use 98 lines of Python for Tk and X11
and 62 lines of Objective-C for AppKit. The application uses zero C.
No handwritten renderer rasterizes widgets. LVGL draws the software
buffer, and the provider converts its pixels for presentation.

## Remaining work

The desktop presenters map the same RGB bytes while the Meo owner waits
for acknowledgement. This verifies output with deterministic native
pointer snapshots. Physical mouse and keyboard translation, accelerated
or asynchronous rendering, multiple simultaneous sessions and arbitrary
widget trees remain untested. Display flush, input read, deletion tracking
and copying the borrowed event are native callbacks. A callback that must
obtain an immediate decision from Meo remains unsupported.
