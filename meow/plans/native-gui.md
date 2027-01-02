# A Meo GUI library for Meow

> **Status:** proposed, 2027-01-01 · **Authority:** design and implementation plan · **Owner:** Meow maintainers

Build a GUI library in Meo that lets an application **keep widgets, declare
controls on demand, or mix both in one window**. Use one implementation of
each control. Start with a complete, small application that works without
a desktop window or GPU. Prove the same design on a small display and in a
desktop application with live video and a 3D viewport.

Read the [LVGL source review](lvgl-research.md) for the evidence and alternatives.
This plan proposes original Meo code. It adds no dependency on LVGL, Nuklear
or Dear ImGui. [Nuklear remains the approved default](outlook.md#default-gui-and-interoperability).
The new library is opt-in until a separate decision following G7. Names,
budgets and API sketches below are proposals. No new platform is qualified.

Start with the [delivery order](#delivery-order-and-stop-conditions) for
implementation tasks. The key design decisions are [control identity](#how-the-two-apis-coexist),
the [shared animation engine](#shared-animation-engine), [small displays](#small-displays)
and [GPU composition](#gpu-and-external-surfaces).
The [acceptance matrix](#acceptance-and-measurements) defines what to measure.

## The first application

Build a small instrument panel. A retained header displays a count and a
Reset button. An immediate panel declares Add, Pause and a short plot from
application data. A value change updates both panels. Keyboard focus crosses
their boundary. Pausing freezes the plot without freezing controls. When idle,
the app sleeps. It must also run with **only** the retained API and **only**
the immediate API. Compare the same interaction trace in all three forms.

The following is behavioral pseudocode for the proposed API. Ordinary Meo
ownership, errors and explicit weak arguments apply when writing real programs.

```text
Mount once
    create a session with caller-chosen limits
    attach a retained label, a retained Reset button and a named panel
    store the count and paused flag in the application model

On an update
    route input against the last published layout
    read Reset actions from the retained button
    begin the named panel
        declare button with key "add" and label "Add" and read its activations
        declare toggle with key "pause" and read its proposed value
        draw the visible samples in a clipped plot
    end the panel
    validate the update and apply actions in event order once
    update the retained label and request another panel update if needed
    sample active transitions once at the session timestamp
    lay out, paint changed areas, present and wait for the next deadline
```

The application should not implement an event loop per platform, manage
texture fences for ordinary controls, or maintain a mirrored widget tree.
It can use the library directly from a Meo CLI project. The Meow template
will supply the default application runner and provider selection.

### First replay to automate

Use a synthetic clock and a fixed sample sequence. For each version, save
the ordered actions, focus key, count, plot samples, changed rectangles
and final pixels at every step. Compare logical keys across versions,
since slot numbers and the amount of invalidated area may differ.

| Step | Expected observation |
| --- | --- |
| Mount at count 9 and show the first sample. | One completed layout and initial frame. |
| Press and release Add. | Exactly one activation, count 10, both digits visible. |
| Move focus from Reset to Add, activate with Space, then tab to Pause. | Count 11, one focus indicator on Pause, no second click from key release. |
| Activate Pause and advance three sample intervals. | Plot unchanged, no periodic painting once settled. |
| Reset and resume. | Count 0. The next tick adds one sample without replaying missed ticks. |
| Force a full redraw without input, then close. | Identical pixels, no repeated actions and no live session resources. |

Run it again with a 239-pixel display height and an overlapping popup.
Make a failed comparison report the first divergent event, widget key and
pixel coordinate where applicable.

### Animation replay

Give the panel a collapsible inspector. Use a linear width transition from
60 to 300 logical units over 300 ms. In the mixed example a retained button
and an immediate control can each request a change to the same inspector.
Run the following trace in all three versions.

| Active time | Action and expected result |
| --- | --- |
| 0 ms | Expand. Width starts at 60. |
| 75 ms | Width is 120. Resubmit the same target and rebuild an unrelated scope. |
| 150 ms | Width is 180. Retarget to 60 over 150 ms. No jump. The original run is superseded. |
| 225 ms | Width is 120. Hit-test the moving edge against the displayed geometry. |
| 300 ms | Width is exactly 60. Drain one completion for the return run. No motion wake remains. |

Replay with 15, 60 and 144 Hz presentation schedules. Inject the same update
times above independently of presents. Compare samples at equal active times,
not the number of frames. Then omit all updates between 150 and 350 ms and
verify that the next update settles once without replaying missed frames.
Repeat with removal and slot reuse, a rejected scope, reduced motion enabled
halfway through and a redraw split across tiles.

## Ownership and directory layout

All proposed paths below are relative to `meow/`. Start with one portable
source package. Split optional dependencies at the package boundary and
give internal modules distinct names to avoid collisions.

| Proposed path | Owns |
| --- | --- |
| `packages/gui/src/gui/` | Public session, explicit limits, retained and immediate entry points, errors and application actions. |
| `packages/gui/src/gui_tree/` | Node store, stable IDs, update transactions, logical links and disposal. |
| `packages/gui/src/gui_controls/` | One behavior, measurement, painting and semantic description per control. |
| `packages/gui/src/gui_input/` | Input routing, activation, focus, capture, gestures, edit sessions and modal policy. |
| `packages/gui/src/gui_layout/` | Constraints, styles, geometry, clipping, scrolling and hit geometry. |
| `packages/gui/src/gui_motion/` | Shared Meo animation engine. Owns tracks, playback, easing, physics, interruption, sampled values, completion and the next motion deadline. |
| `packages/gui/src/gui_frame/` | Monotonic clock, wake scheduling across all producers, damage, immutable command batches, resource leases and presentation state. |
| `packages/gui_soft/` | Meo reference rasterizer, packed pixels, tiles and memory display. Depends only on the portable contracts and allowed stdlib subset. |
| `packages/gui_sdl/`, `packages/gui_text/` | Optional integrations with [SDL](../packages/sdl/src/sdl/api.meo) and [typography](../packages/typography/src/typography/api.meo). |
| `packages/gui_gpu/`, `packages/gui_panel/` | Optional graphics and small-display providers. Narrow native bindings live with their owning provider. Add a provider only with its tests. |
| `applications/gui_panel/`, `applications/gui_workbench/` | Shared instrument panel and desktop application, used as real consumers. |
| `catalogue/`, `templates/`, `adapters/`, `src/` | Versioned selections, starters, SDK/device operations and Meow orchestration. |
| `tests/integration/graphics/gui/`, `tests/test_inventory.json`, `docs/guides/` | Replay inputs, reference images, lifecycle and performance tests, command inventory, API and porting guides. |

Dependencies point from application to providers and portable contracts.
Core modules never import a concrete provider. Use one-way module dependencies
and a small shared types module if required. Verify the actual package graph
in G0. An ordinary CLI project and the Meow executable must not link the GUI.
Build only requested providers. Keep optional shaders, test videos, captures,
large fonts and SDK binaries outside the default package tree because the
[archive builder](../../scripts/release_archive.py) ships package files.

**Meo owns GUI behavior.** Implement the tree, controls, layout, input,
animation, draw recording, software rasterizer and scheduling in Meo.
Native code may bridge OS windows, device input, display transfers, graphics
and specialized text/media operations. Keep those interfaces versioned,
small and testable. GPU shaders belong to their renderer. Keep media
decoding, networking, scene modeling and game logic outside the GUI.
Do not create a new language, compiler backend, build grammar or runtime
extension as part of this plan.

## How the two APIs coexist

| Contract | Retained | Immediate |
| --- | --- | --- |
| Lifetime | Create a node once. Update properties explicitly. Remove it or dispose its subtree. | Submit controls for one named scope on each requested update. An omitted key in a successfully rebuilt scope disappears. Unvisited clean scopes remain unchanged. |
| Application state | The app can set values and read actions by node ID. | The app supplies current values and reads proposed changes or activations at submission. No persistent widget object required in user code. |
| Identity | Session, slot and generation. | Session, parent scope, user key and control kind resolve to the same kind of generational ID. Visible labels, indices and addresses are unsuitable keys. |
| Private state | Keep only what the control needs while alive. | Retain bounded interaction state such as focus, drag, selection and scroll. Reuse transient description and paint storage. Evict retired state deterministically. |
| Composition | Host an immediate region anywhere children are allowed. | Run the whole screen as one scope, or reference a separately owned retained subtree through a single attachment slot. |

**One update protocol** governs both APIs.

1. A session has one UI owner. Drain a bounded batch of normalized events
   in sequence order. Convert physical coordinates once using the last
   committed display transform. Resolve hits against visible clipped bounds in
   reverse paint order. A first layout must exist before targeting controls.
2. Focus, pointer capture, modal scope and dispatch use the same IDs across
   both APIs. Route to the target, then eligible ancestors until consumed.
   Keyboard, touch, encoder and accessibility actions enter the same behavior.
   A drag claimed by a scroller cancels the pending click. Blur, removal,
   hide, disable and device loss cancel capture and composition explicitly.
3. Stage actions with a sequence number and target generation. Retained
   polling and immediate submission consume the same per-target actions.
   Deliver each at most once. Expose counts or ordered events for repeated
   activations. Keep irreversible application effects after validation.
   Do not execute user handlers inside layout, tile replay or GPU completion.
4. Validate and commit a rebuilt scope as a unit. Reject duplicate sibling
   keys, cycles, double attachment, stale IDs, unclosed scopes and exceeded
   limits with the scope and offending key. Compare full keys on hash
   collision. Preserve identity on reorder, retire it on removal or kind
   change, and cancel abandoned actions. Never recycle a wrapped generation.
   A rejected update keeps the prior valid UI and reports discarded inputs.
5. Sample the [animation engine](#shared-animation-engine) for this update.
   Measure, arrange, publish hit and accessibility snapshots, then record
   paint. A layout retry can reuse descriptions without rerunning application
   code. A moved or hidden node damages its old and new visual bounds. If a
   display transfer fails, mark the display for resynchronization. A partial
   physical update cannot be undone by rolling back the widget tree.

**Example failure to prevent.** Press a row in an immediate table, sort it
and release over a different row. The original stable item retains capture
until release or cancellation. An activation requires release on that same
enabled item. If the item was removed, neither its replacement nor the
retained control underneath receives a click. Repeat with a popup stealing
focus and with two pointers. Include the sequence in the replay suite.

## Meo lifetime rules

- A strong local session owns embedded stores. Prototype a bounded slot
  table using value columns or embedded entries with a free list. The
  visual parent is a link, so docking or reordering never transfers managed
  ownership. Validate the session and generation on every public handle.
  Logical removal retires descendants, pending operations and resource
  references. Reclaim backing slots only when safe.
- Follow [Meo ownership](../../docs/memory/ownership.md). Pass explicit
  weak views to ordinary calls. Prefer actions over retained user closures.
  Where callbacks are needed the app keeps the closure owner, passes a
  callable handle and handles expiry. Never let native code retain a managed
  reference. Avoid a heap object per primitive or widget submission.
- Keep classes and [boundary records](../../docs/language/records.md)
  separate. Convert supported messages at top-level functions. No record
  fields in widget classes, cross-isolate widget references or raw GPU
  addresses in messages. The baseline requires no worker, filesystem,
  process spawning, networking or device clock in the core.
- A [NativeBuffer](../../docs/interop/native-views.md#scoped-buffer-parameters)
  belongs to a strong local in the pump. Borrow it synchronously. A DMA
  driver or GPU upload that continues after return must use independently
  owned storage and signal completion. Wrap eligible handles with existing
  [native resource contracts](../../docs/interop/native-resources.md).
  Account for every staging copy. Test cleanup on early exits, allocation
  denial, exception, cancellation and loss of the device.
- Bound nodes, scope depth, keys, event and action queues, text bytes,
  glyphs, commands, clips, surfaces, scratch and in-flight frames explicitly.
  Reject unsupported requests before publication. Coalesce replaceable
  motion or damage only. On input overflow cancel active gestures and report
  the loss. Never silently lose a release, permit unbounded growth or present
  a truncated command stream.

## Layout, text and interaction

Use logical coordinates, half-open rectangles and a single rounding rule at
the pixel boundary. Start with integer geometry and rational display scale.
Check overflow, invalid strides and negative sizes before allocation or
drawing. Define minimum, preferred and maximum constraints, padding, spacing,
alignment, remaining-space distribution and clipping. Measure children,
arrange from the root and bound layout passes. Report a non-converging
dependency with its node path. Hit testing and drawing share transforms.

Start with row, column, overlay and scroll. Add wrapping, grid tracks,
virtualized lists, tables and resizable panes against real examples. A virtual
row's logical key survives reuse of its visible slot. Define focus restoration
when scrolled out. Styles resolve from theme defaults, inherited properties,
local values and explicit state overrides. Classify changes as measurement,
paint or semantics. Supply the animation engine with the effect of each
property change so it can request the minimum necessary work.

Use a small, licensed bitmap font with explicit coverage and a visible missing
glyph for the minimal target. The optional full-text provider must share
measurement, shaping and glyph positions with paint, caret and hit testing.
Test UTF-8, combining marks, emoji sequences, bidirectional runs, fallback,
line breaks, selection, undo, clipboard and IME preedit/commit/cancel. Distinguish
byte offsets from grapheme navigation. Limit the claims of each provider.

Generate one semantic tree with stable role, name, value, state, bounds,
reading order and actions for both APIs. Include a keyboard focus indicator,
tab traversal, modal trapping and restoration. Give charts and surfaces a
summary and accessible controls. Validate platform bridges with real assistive
technology before claiming screen-reader support. A snapshot alone proves
only the internal contract.

## Shared animation engine

Implement `gui_motion` entirely in Meo, with one engine per GUI session.
Both control APIs submit the same typed property requests. The engine reads
the session timestamp, produces presentation values and reports the next
deadline. It works with a fake clock and no display. Providers may accelerate
blending and transforms. Playback and completion stay in Meo even when the
renderer changes.

### Three ways to drive one track

| Entry point | Example | Contract |
| --- | --- | --- |
| Implicit transition | A retained sidebar changes its target width from 60 to 300. | Configure duration and easing for the property once. A committed target change starts or retargets the transition. First mount uses the initial value unless an entrance is explicitly requested. |
| Immediate declaration | Submit the same sidebar key, target width and transition each time the panel rebuilds. | A stable key resolves to the same track. Repeating the target never restarts it. The engine can advance the stored presentation without resubmitting the panel. |
| Explicit control | Slide two pages together, scrub a preview or reverse a dismiss gesture. | Either API can bind properties to one timeline and play, pause, resume, seek, reverse, repeat or cancel it. Group tracks in sequence or parallel with bounded keyframes. A gesture can drive progress directly, then release into a timed or spring finish. |

Keep the application's target separate from the displayed value. The session
owns bounded track slots keyed by node ID including generation and property.
An explicit controller uses a checked ID. One writer drives a property at
a time. Reject ambiguous simultaneous bindings before commit. An explicit
handoff samples the old value before replacing its driver. Reordering items
preserves motion. Changing kind or removing a committed key retires its
tracks. Skipping a clean immediate scope leaves its tracks running.

For custom immediate drawing, let the caller read the current sample and
declare a dependency on it. Rebuild only that scope when the sample changes.
Recorded commands for standard controls can instead reference a sampled
property. Neither path may repeat input actions or advance time on tile replay.

### Time, interruption and lifetime

1. Read one monotonic timestamp for the whole update. Stage track changes
   with the UI transaction. Reject invalid durations, unordered keyframes,
   unsupported property types, non-finite inputs and capacity overflow
   before mutation. A rejected update leaves the previous timeline intact.
2. For a positive duration, clamp elapsed active time divided by duration
   to the unit interval, apply the curve and interpolate between endpoints.
   Start with linear and ease-in/out curves. Define rounding and bounds for
   coordinates, opacity and premultiplied colors. Snap exactly to the final
   value at completion. A zero duration settles in the same update.
3. Pause freezes progress. Resume excludes paused time. Reverse retraces the
   timeline from its current position. A new target begins at the sampled
   value even between presents. A spring also carries velocity through a
   retarget. Use bounded evaluation with rest thresholds and a time limit.
   Skip obsolete intermediate frames on a long stall. Never run an unbounded
   catch-up loop or tie duration to frame count.
4. Commit one terminal outcome per run. Completion, replacement and
   cancellation are distinct. Queue outcomes for the next action drain,
   outside layout and drawing. Drop delivery to expired recipients. Cancel
   on removal and shutdown without retaining widgets or invoking handlers
   during disposal. An exit transition needs a live, noninteractive outgoing
   view until completion or cancellation. Already submitted frames keep
   their own resource leases.
5. Honor reduced motion on mount and when preferences change mid-flight.
   Settle decorative movement immediately, stop decorative loops and keep
   essential status visible through a static indicator. Preserve final
   application state, focus and completion semantics. Suspend presentation
   timelines while the app is backgrounded, then rebase on resume. Sample
   externally timed media from its own clock on return.

### What a sample costs

| Property or operation | Work required |
| --- | --- |
| Width, padding, font metrics | Recompute affected layout and damage displaced siblings. |
| Fill, border, progress or glyph tint | Repaint changed pixels without remeasurement. |
| Translation, scale, rotation or grouped opacity | Reuse a valid cached layer when supported. Otherwise repaint old and new bounds in order if the profile supports equivalent rendering. Apply group opacity once to the composed group. |

Use the same sampled transform for visual bounds, clipping, accessible
bounds and pointer mapping. A singular transform cannot receive a hit.
An invisible outgoing page cannot intercept input. Keep the logical value
available to assistive technology without announcing every interpolated step.

The engine returns no wake request when nothing can advance. Otherwise
request the earliest next visible change or timeline boundary, including
completion of a track whose pixels already rounded to the endpoint. The
frame scheduler combines this with input, timers and producer deadlines.
Sample once even when the same update redraws many strips or GPU passes.

## Rendering and presentation

```text
Input, timer, model change, exposure or ready producer frame
                             ↓
            UI update → Meo animation samples
                             ↓
             Shared layout, hit testing and paint
                             ↓
          bounded paint commands + damage + leases
                     ↙                ↘
       Meo software rasterizer       GPU renderer ← video or 3D producer
              ↓          ↓                ↓
       panel transfer   window upload   window or host texture
              └──────────┴────────────────┘
                   completion and retirement
```

**Frame contract.** Keep a private, versioned command vocabulary with
clip push/pop, filled and outlined rectangles, lines, glyph runs, image
regions and a surface reference. Add paths, masks and layers only with
bounded storage and provider tests. Define logical bounds, blend order,
stride, color space, sampling, origin and alpha convention. Use premultiplied
RGBA8 for the reference blend and define RGB565 quantization, byte order
and opaque background explicitly. Use checked size arithmetic. Freeze a
batch and its resources until the consumer finishes. No per-tile callbacks.

**Damage.** Mark old and new extents including outlines, shadows, ancestor
clips and exposed siblings. Clip to the display, discard contained regions,
merge when cheaper and collapse overflow to full damage. Repaint intersecting
content in order, including the background under translucent layers. For
rotating buffers track buffer age or redraw fully. Never assume a swapchain
preserves the previous frame. An idle scene receives no paint or present
unless the host requests one.

**Timing.** Wait for input, cancellation, the earliest timer, an invalidation
or a producer signal. A 1 Hz clock, a 30 fps movie and an interactive 3D
view may share one 60 Hz window. Update only due content, coalesce presents
and keep input responsive when a producer misses a deadline. A continuously
submitted immediate scope opts into a cadence. Hidden windows suspend
unneeded work, discard obsolete frames and repaint on restore. The
application owns pause and audio policy.

### Small displays

Begin with a synchronous, write-only panel interface taking an area, stride,
format and pixels. Replay the validated batch into reusable strips. Check
unaligned damage, a final short strip, rotation, clipping and RGB/BGR
conversion. A panel retaining pixels and a memory-scanned display need
different strategies. Negotiate partial, direct or full rendering per
provider. Use the [buffer calculations](lvgl-research.md#buffers-and-cost-on-a-small-display)
to choose a starting point.

The first host model uses a 320 × 240 RGB565 display, one 16-row strip
(10,240 bytes), at most 32 active nodes, 128 paint commands, eight clips,
eight damage rectangles, 16 queued input events and four simultaneous
animation tracks. These are **trial
limits for the panel fixture**. Count both sides of any staged update.
Run the fixture at each limit and one over. Target no growing allocations
after warm-up and measure allocation count separately from leaks. If fitting
the board requires a change to Meo, document it as a separate prerequisite.

Preallocate track and outcome storage in this profile. Start with checked
integer interpolation, compact easing and no required offscreen layers.
Measure track bytes, sample cost, peak scratch and bus traffic. Test four
active tracks and a rejected fifth without disturbing the first four.
Reduce the sampling cadence to fit panel bandwidth while preserving duration.
Skip identical quantized frames. A profile may exclude springs, rotation
or group opacity. Validate required effects up front and allow only declared
alternatives, such as a slide in place of a crossfade.

On hardware, include runtime, stacks, heap high-water mark, alignment,
fragmentation, glyphs, native staging, DMA buffers and SDK reservations in
the RAM ledger. Measure flash from the linked image and map. Name the board,
display controller, bus clock, usable RAM regions, firmware, input device
and toolchain. Freeze a budget before the board trial. Reject a profile
that cannot fit its measured worst scene with the agreed safety margin.

### GPU and external surfaces

Keep three independent capabilities in the profile. A backend can present
CPU pixels, rasterize GUI primitives on a GPU, or compose an external
surface. Test each separately. The current [SDL bridge](../packages/sdl/native/bridge.c)
selects software on desktop. First compare a new SDL3 GPU provider with the
existing SDL path, then choose supported APIs by measured results. Record
driver, shader format, precision and texture limits. Avoid a backend per
platform until a demonstrated feature requires one.

1. A viewport participates in ordinary layout, z-order, focus, clipping and
   semantics. It translates pointer positions into content coordinates.
   The producer owns its scene or decoder and may target an offscreen image.
   Provide a reverse path for drawing the GUI into a host-owned target.
2. Negotiate device identity and generation, format, dimensions, stride or
   planes, origin, alpha, color space/range, timestamp and synchronization.
   Keep backend-specific resources behind opaque IDs. Start with same-device
   RGBA textures, then test format conversion, YUV planes and cross-API import
   separately. An explicit copy path is allowed if requested and measured.
3. The producer publishes a ready signal and a release obligation. Use a
   bounded mailbox. For a live view take the newest ready frame, for video
   take the newest frame due on the playback clock. Keep the last valid image
   if none qualifies. Drop superseded frames, respect outstanding writes,
   and return each lease exactly once after its last read. Do not block the
   UI waiting for a decoder, render worker or missing GPU signal.
4. Resize or loss advances the generation. Stop new submissions, detach old
   views and drain or explicitly abandon work under the device's loss rules.
   Remove stale input and resolve pending releases even after widget removal.
   Restore from valid CPU descriptions, negotiate again and redraw. Show a
   recoverable error if a required capability is unavailable.
5. Batch adjacent compatible draws, cache static layers within a budget,
   clip offscreen work and pin glyph pages while in use. Measure upload,
   readback and conversion bytes, CPU/GPU time and queue depth. A claim of
   zero-copy requires transfer evidence. GPU presentation alone proves none
   of the other capabilities.

## Integration with Meow

The proposed starter is `meow create gui panel`, followed by `meow check`,
`meow build`, `meow run` and `meow debug` inside the project. This is a
future template ID. Leave existing project spellings, locks and the
`meow create app` Nuklear template working. No manual compiler bootstrap
or GUI-specific compiler flags should be required for installed users.

- Add a [template](../catalogue/templates.toml) with `kind = "app"`,
  `backend_template = "cli"`, a distinct SDK ID and an editable source file.
  Reuse [project creation and projection](../src/projects/api.meo), the
  SDK asset manifest, package lock and atomic publication. Move the fixed
  Nuklear package requirements in [SDK preparation](../scripts/meow_gui_sdk.py)
  into validated profile data, preserving existing SDKs and tests.
- Extend [profile data](../catalogue/gui-profiles.json) and the
  [target catalogue](../catalogue/targets.toml) with versioned provider
  requirements. Keep application features, target/board limits, and
  detected device capabilities separate. Resolve their intersection once
  for create, build, run, debug and the editor. Lock provider versions,
  assets, licenses, shader identities and permitted alternatives. Reprobe
  volatile device facts on launch. Never lock a temporary driver handle.
- A panel requests RGB565, partial transfer and pointer or encoder. A phone
  requests touch, safe areas and a text-input service. A workstation can
  require native texture composition and fences. Reject an unavailable
  required feature with the profile, missing capability and remedy. Expose
  the selected backend, limits and explicit fallbacks through Meow diagnostics.
  No executable snippets in data. Board wiring belongs to board adapters.
- Include motion capabilities in those same profiles. Declare track and
  keyframe limits, supported effects, layer memory and pacing constraints.
  Read reduced-motion preferences at runtime. Keep animation policy out of
  platform adapters and use the same Meo engine for every profile.
- Preserve the [mobile workflow](mobile-workflow.md) and [product boundary](product-migration.md).
  Keep platform packaging in Meow and all language decisions in Meo.
  LSP, DAP and VS Code must see the same dependencies, original source paths
  and selected build. Never make a parallel code generator or debugger.

## Delivery order and stop conditions

Each gate produces a runnable artifact and evidence. G0–G3 are the first
sequence. After G3, qualify G4, G5 and G6 independently as resources permit.
Start portability and shader feasibility probes early without committing to
host APIs. A blocked board port does not prevent a desktop preview.

| Gate | Deliverable | Required evidence before expanding scope |
| --- | --- | --- |
| G0 · Prove the boundaries | Real CLI consumer, bounded session, fake clock, memory display, two keys, one solid rectangle. Inventory node size, buffer copies, native requirements and target blockers. | Create with `meo create cli`, import the package, build and run on Windows and Linux. Compare baseline binary and peak memory. Reject a stale key and an invalid buffer. Stop for design review if the smallest proof needs new ownership or ABI rules. |
| G1 · Prove both APIs | The instrument panel in retained, immediate and mixed form. Shared label, button, toggle, row, column, plot, input and bitmap text. | Same event, focus and pixel results. Verify one action per press, reordering, duplicate keys, removal during dispatch, cancellation, idle and rejected-update recovery. Full and tiled renders agree. This is the first reviewable MVP. |
| G2 · Ship an opt-in desktop preview | SDL window, provider profile, verified SDK, template and editable panel. | Actual display, pointer, keyboard, resize, scale change, lost focus, close and recreation on Windows x64, Linux x64 and macOS arm64. Installed Meow create through source debug and VS Code. Record headless and visible runs separately. |
| G3 · Build a useful application | A second [workbench](../applications/workbench/src/workbench/view.meo) using the new package. Counter, calculator, chart, filterable table, UTF-8 notes, menus, dialogs, settings, themes, text input and focus. | Compare user tasks, latency, idle cost and memory with the Nuklear workbench. Test virtualization, editing, semantics, nested scrolling, navigation, undo, keyboard-only use and accessibility bridge feasibility. Publish missing controls and an API review. |
| G4 · Qualify small hardware | Start with a simulated constrained panel. Select one actual board and panel after runtime review, provisionally Pico 2 class. Qualify an ESP32 variant separately. | A real project builds, transfers to the device and responds to physical input. Record panel output, bytes and transfer timing, stack and memory margins, clean reset and failed-transfer recovery. Qualify source debugging separately per probe and device. |
| G5 · Qualify mobile | Reuse the panel and workbench on Android and iOS. Add lifecycle, touch cancellation, rotation, keyboard, safe areas and app navigation. | Create, deploy, edit, rebuild, debug at original source and uninstall on emulator and simulator. Prove resume after surface loss. Repeat on named physical devices before device claims. |
| G6 · Qualify GPU desktop | Dockable panes, splitter, a virtualized inspector, independent offscreen 3D producer, local timestamped video and a live chart under interactive overlays. | Test each real GPU/backend pair, delayed producers, clipped translucency, hit coordinates, resize, minimization, twice-repeated device recreation and resource retirement. Report copied and imported paths separately. |
| G7 · Decide on adoption | Compatibility guide, version policy, migration sample, API coverage, per-target support matrix, size and maintenance review. | Compare with the current [application coverage](../docs/guides/nuklear.md#application-coverage). Keep a template fallback and existing projects runnable. Require an explicit product decision to switch defaults or retire any package. |

### Animation deliverables at each gate

These checks are part of the corresponding gates above. Keep the baseline
small enough to exercise on every target before expanding the effect set.

| Gate | Required animation evidence |
| --- | --- |
| G0 | Drive a fixed-capacity track store from a fake clock. Test zero duration, invalid inputs, checked time arithmetic, cancellation, rollback and resource cleanup without a renderer. |
| G1 | Pass the [animation replay](#animation-replay) using implicit transitions from both APIs. Add pressed-color easing, verify no layout work on tint alone, and compare partial and full rendering. |
| G2 | Add explicit timelines, pause, resume, reverse, seek, repeats and grouped keyframes. Verify that repeated hover, window hide/restore and changes to reduced motion leave no duplicate completions or idle wakeups. |
| G3 | Add interruptible page changes, animated layout, spring motion and momentum scrolling. Verify bounded settling, velocity continuity, focus restoration, cancellation on removal and zero live tracks at teardown. |
| G4 | Measure the four-track fixture on the named board. Check for zero steady-state allocations in the motion sampler, unchanged pixels outside damage and safe delayed transfers. Record actual cadence and worst deadline lateness. |
| G5 | Scrub a page with touch, reverse direction and release into a spring. Test gesture cancellation, screen rotation, background/resume and system reduced motion on each device. |
| G6 | Animate a clipped translucent inspector over video and 3D at the same time. Compare cached transforms with reference pixels, track input latency and layer memory, and test delayed fences and device loss. Active surfaces must keep their own timing when UI motion pauses. |
| G7 | Publish the supported effects, budgets, measured cadence and accessibility behavior for each qualified profile. Record unsupported combinations and migration impact. |

### Portability blockers

The [platform matrix](../../docs/internals/platforms.md#current-platform-matrix)
and [Pico experiment](../../tests/platform/pico2_usb_serial/README.md)
establish no working board GUI. The current [C source artifact](../../docs/getting-started/projects.md)
rejects native provider inputs. The [library runtime](../../runtime/platform/library_runtime/00_meo_library_runtime.inc)
has hosted threading assumptions. Before G4 or an affected G5 path, demonstrate
the target ABI, allocator, stack, clock, locking, startup/shutdown, exported
buffer cost, native dependency closure and error handling through the shared
pipeline. Record missing generic driver/runtime work as separate reviewed Meo
items. Never patch generated C to pass a board demonstration. The existing
[mobile workbench](../docs/guides/mobile-workbench.md) provides test scenarios,
not acceptance for this new workflow.

## Acceptance and measurements

These are proposed workloads and targets. Record each result as passed,
failed, skipped or unsupported. Before a performance comparison, fix the
hardware, resolution, scale, fonts, input trace, build mode and provider.
Retain raw traces and explain any budget change.

| Check | Oracle or initial target |
| --- | --- |
| Determinism | Replay input and fake time. Compare action order, focus, semantic nodes, geometry and software pixels. Include controls entirely off-screen, transparent overlap, odd strides, invalid IDs, lost input and font replacement. Require exact equality for the same software format and assets. |
| Small panel | Compare full and strip output for every changed frame including a non-multiple height. Inject delayed completion. Canaries intact, no reuse before completion, no writes for unchanged content. Report transfer bytes versus full-screen and peak total memory. |
| Desktop idle | After settling with no scheduled animation or caret, inject ten seconds of idle time. Zero new app paints or uploads. Record actual OS wakeups, CPU time and exposure events separately. |
| Animation | Record timestamp, track and target generation, sampled value, terminal outcome, next deadline, layout passes, damage and layer reuse. Require the same discrete outcomes across renderers. Specify numeric tolerances for springs and transforms before comparison. Verify no stale callbacks, retained layers or motion allocations after teardown. |
| Desktop load | First reference workload on declared hardware at 1920 × 1080, 60 Hz, 30 fps local video, active 3D pane, chart and scrolling inspector. Target p95 CPU work and p95 GPU work each within 16.7 ms, p95 input-to-present within two refresh periods. Measure presentation intervals and missed deadlines independently. |
| Overload | Stall one producer for 250 ms, then resume. No blocked input, unbounded queue or stale frame after generation change. Count late/dropped frames and queue peaks. Record p50/p95/p99, VRAM, upload and readback. Compare deterministic GPU fixtures with declared tolerances for edge coverage. |
| Resource safety | Inject capacity, allocation, submit, shader, font, transfer and device failures. Check zero live tracked allocations at exit plus balanced native handles, GPU leases and pending callbacks. Preserve previous good build and report the first error. Stop on an alarm. |
| Developer workflows | Verify editable sources, imports, diagnostics, definition, hover, rename, breakpoints in app and library, stepping, locals, rebuild after edit and clean shutdown in packaged VS Code. Cover both UI modes. Existing CLI, Nuklear and package commands must pass. |

Register tests in the [Meow inventory](../tests/test_inventory.json). Reuse
[GUI project checks](../tests/gui_tests.py), [session checks](../tests/sessions_tests.py),
[memory checks](../tests/memory_tests.py) and [workbench measurements](../tests/integration/graphics/workbench_performance.py).
Keep compiler conformance and native ABI cases with Meo. Run Windows then
Linux through WSL serially, macOS separately, and named device checks with
their own receipts. Include tool and asset hashes, provider selection,
actual device, debug/release behavior, archive-size delta and known limitations.
Use local video and deterministic synthetic producers. Live network and
stress runs remain separate approvals.

**First implementation decision.** Review G1's three small applications and
resource traces before freezing any public API. If the widget model works
only with desktop allocations, or if immediate controls need a second focus
or layout implementation, revise the common design before adding more widgets.
