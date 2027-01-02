# What Meow can learn from LVGL

> **Status:** research, 2027-01-01 · **Authority:** design evidence · **Owner:** Meow maintainers

The [Meo GUI plan](native-gui.md) owns the proposed design and delivery order.
This review follows [LVGL v9.6.1](https://github.com/lvgl/lvgl/releases/tag/v9.6.1)
at [a57f5f6](https://github.com/lvgl/lvgl/tree/a57f5f6880774798fed780267f0c7f7ed28e4973).
Source links below use that tag. The online guides explain integration and can
change independently. These are source observations and design deductions.
We have no Meow performance measurements for this design yet.

## Which parts answer our problem?

LVGL is a **retained** UI. The application can create a button once, change
its label later and let the library repaint the affected area. An LVGL draw
event can emit extra primitives. That alone does not give an application
an immediate API for declaring a button and receiving its activation.

There are three independent choices.

| Question | Choices for Meow | Example |
| --- | --- | --- |
| Who describes the controls? | Persistent objects, per-update declarations, or both | A settings screen keeps a slider while a diagnostic panel submits controls on demand. |
| When does work happen? | Input, damage, timer deadline or producer readiness | A video changes without remeasuring the settings panel. |
| Where are pixels produced? | CPU tiles, CPU framebuffer, GPU draw commands or external images | An immediate button can draw on a tiny SPI panel. A retained panel can contain a fast 3D viewport. |

Implementing immediate mode by constructing and destroying an LVGL-style
object tree every frame would defeat the memory goal. Implementing it as
only a canvas would lose focus, keyboard editing and accessibility. Keep a
small amount of interaction state by stable identity, build transient control
descriptions on demand, and share the control logic. See Dear ImGui's
[description of the programming model](https://github.com/ocornut/imgui/wiki/About-the-IMGUI-paradigm)
and [ID stack guidance](https://github.com/ocornut/imgui/blob/master/docs/FAQ.md).

## Trace a press to the display

Consider a button that increments a counter from 9 to 10. This crosses
more boundaries than a color change because the label can grow.

| Step | Observed in LVGL | Consequence for Meow |
| --- | --- | --- |
| Wake | The [timer handler](https://github.com/lvgl/lvgl/blob/v9.6.1/src/misc/lv_timer.c#L58-L150) guards against reentry, accounts for timer list mutation and calculates the next wait. [Animations](https://github.com/lvgl/lvgl/blob/v9.6.1/src/misc/lv_anim.c) can use a timer or display timing. | Inject monotonic time. Wake for input, work or a deadline. A dormant panel needs no periodic rebuild. |
| Target | [Input processing](https://github.com/lvgl/lvgl/blob/v9.6.1/src/indev/lv_indev.c) searches the tree, tracks active and scrolling objects, and handles lost presses and long presses. [Groups](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_group.c) track focus and editing. | A pointer leaving a button, an encoder entering edit mode and a scroll taking over a drag have different outcomes. The same input router must handle retained and immediate controls. |
| Dispatch | [Object events](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_obj_event.c#L350-L407) distinguish dispatch phases, optional propagation and deletion. The [object tree](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_obj_tree.c#L674-L731) also unwinds input references on deletion. | An event can close its own dialog. Keep a validated route and apply structural edits at a safe boundary. Never send the release to a new occupant of a recycled slot. |
| Change state | [Style refresh](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_obj_style.c#L271-L321) distinguishes layout, extended draw area, layer and inherited changes. [Layout](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_obj_pos.c#L311-L353) marks work and drains invalidation. | A pressed color changes paint. A new font can change every affected measurement. Handle a larger label, displaced neighbors and previous bounds. Cap feedback between layout and changes. |
| Resolve geometry | [Flex](https://github.com/lvgl/lvgl/blob/v9.6.1/src/layouts/flex/lv_flex.c) deals with tracks, growth and wrapping. [Grid](https://github.com/lvgl/lvgl/blob/v9.6.1/src/layouts/grid/lv_grid.c) adds track descriptions, sizing and spans. | Start with constrained rows and columns. Specify how spare pixels, overflow and clipping work before adding wrapping and grids. Use the same geometry for hit testing, painting and focus. |
| Collect damage | The [refresh code](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_refr.c#L273-L351) clips invalidations, rejects contained regions and falls back to the whole screen on list overflow. It [merges overlapping regions](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_refr.c#L638-L673) when the bounding area costs fewer pixels. | Bound memory even under many changes. Measure transferred bytes and transaction count. On a serial display two small writes may cost more than one larger write. |
| Draw | [Draw tasks](https://github.com/lvgl/lvgl/blob/v9.6.1/src/draw/lv_draw.c) are evaluated and dispatched to [draw units](https://lvgl.io/docs/open/main-modules/draw/draw_units). The [software unit](https://github.com/lvgl/lvgl/blob/v9.6.1/src/draw/sw/lv_draw_sw.c) is one implementation. | Use one ordered command stream first. A faster batch must preserve ordering for overlapping translucent primitives, masks and text. Add parallel dispatch only after measurement. |
| Present | [Display setup](https://github.com/lvgl/lvgl/blob/v9.6.1/src/display/lv_display.c#L532-L581) accounts for stride and buffer geometry. [Flush and wait](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_refr.c#L1401-L1510) separate submission from reuse. | A panel that accepted a transfer may still be reading its source. Do not recycle pixels at submission. A failed transfer requires damage recovery. |

**Regression derived from the trace.** Draw a translucent popup over the
counter. Move it and increment the counter in the same update. Repainting
only the label leaves the old popup behind. Painting the popup twice darkens
the overlap. For each damaged area, reconstruct visible layers in order from
a known base. Compare against a clean full render, including edge tiles.

## Buffers and cost on a small display

LVGL's [display guide](https://lvgl.io/docs/open/main-modules/display/setup)
distinguishes three useful strategies. They are independent of widget API.

| Strategy | Storage and work | Hidden constraint |
| --- | --- | --- |
| Partial | Rasterize a region in chunks and transfer each chunk. | The panel or another backing store must retain the rest of the image. A raw scanning display may require a complete framebuffer elsewhere. |
| Direct | Write dirty regions into a full-size buffer at their final coordinates. | With multiple buffers, synchronize unchanged pixels or track damage since each buffer was last current. |
| Full | Produce a complete image when the display refreshes. | Often simplest for changing scenes or swapchains with undefined prior contents. Higher bandwidth on a serial panel. |

For 320 × 240 RGB565 at a tightly packed 640-byte stride, a 16-row scratch
buffer needs **10,240 bytes**. Two need **20,480 bytes**. A full frame needs
**153,600 bytes**. Fifteen full-width strips cover one frame. At a hypothetical
40 Mbit/s serial link, a full transfer alone takes at least 30.72 ms. A 60 Hz
full-screen refresh is impossible on that link even with free rasterization.
An isolated 80 × 32 change needs 5,120 bytes before bus overhead. These are
arithmetic bounds. Measure alignment, setup, clipping, conversion, waiting,
scanout and actual board throughput separately. The proposed strip size trades
more transfers for lower RAM and needs measurement against larger strips.

[LVGL's built-in allocator](https://github.com/lvgl/lvgl/blob/v9.6.1/src/stdlib/builtin/lv_mem_core_builtin.c)
can manage a TLSF pool. [Cache entries](https://github.com/lvgl/lvgl/blob/v9.6.1/src/misc/cache/lv_cache.c)
have acquisition, release and eviction rules. [Font lookup](https://github.com/lvgl/lvgl/blob/v9.6.1/src/font/lv_font.c)
can fall through a font chain, and glyphs may require release. A fixed pixel
buffer therefore says little about total peak RAM. Measure persistent stores,
text, temporaries, stack, native allocations, pending transfers and caches.
Never borrow an upstream RAM figure as the budget for a different language.

## Fast surfaces and slow controls

The [OpenGL integration guide](https://lvgl.io/docs/open/integration/embedded_linux/opengl)
separates three operations that are often conflated.

1. A driver can upload an image rasterized entirely on the CPU and present it
   with OpenGL. This proves presentation only.
2. A GPU draw unit can rasterize GUI primitives. The cache strategy, supported
   operations and amount of CPU work vary by backend.
3. A producer can render somewhere else and expose a texture. The
   [3D texture widget](https://lvgl.io/docs/open/widgets/3dtexture) records
   an ID, orientation and opacity. Its [implementation](https://github.com/lvgl/lvgl/blob/v9.6.1/src/widgets/3dtexture/lv_3dtexture.c#L108-L165)
   does not release the producer's texture in its destructor. Meow needs an
   explicit rule for who may recycle it while a frame is in flight.

The [optional glTF renderer](https://lvgl.io/docs/open/libs/gltf) is a useful
viewer precedent. A modeling tool still needs its own scene, camera, picking,
geometry and editing logic. LVGL's [FFmpeg widget](https://github.com/lvgl/lvgl/blob/v9.6.1/src/widgets/ffmpeg/lv_ffmpeg.c)
contains frame decoding, pixel conversion, timed updates and invalidation.
Treat a video frame with a timestamp as a producer input. Playback controls,
clipping and scheduling belong to the UI. Decode, audio synchronization,
network buffering and codecs belong to a media package. Availability of a
decoder says nothing about whether the composition path copies pixels.

For scale, one tightly packed 3840 × 2160 RGBA8 frame is 33,177,600 bytes.
At 60 frames/s one full copy moves about **1.99 GB/s** of payload, before
counting separate reads, writes and any additional conversions. A CPU
readback followed by upload can dominate the entire UI. Start GPU work with
a texture produced on the same device, then measure interop costs independently.

For a first backend experiment consider SDL3's GPU API separately from the
existing software window. Its [command buffers](https://wiki.libsdl.org/SDL3/SDL_AcquireGPUCommandBuffer)
have thread affinity. [Swapchain acquisition](https://wiki.libsdl.org/SDL3/SDL_WaitAndAcquireGPUSwapchainTexture)
belongs on the window creator thread and can yield no image while minimized.
A [submission fence](https://wiki.libsdl.org/SDL3/SDL_SubmitGPUCommandBufferAndAcquireFence)
can indicate completion. A fence by itself does not establish an external
decoder's ownership transfer or cross-device import support.

## What changes when the implementation is Meo?

| LVGL pattern | Meo constraint and design choice |
| --- | --- |
| Tree membership can change through [parent reassignment](https://github.com/lvgl/lvgl/blob/v9.6.1/src/core/lv_obj_tree.c#L149-L202). | [Managed ownership](../../docs/memory/ownership.md) is permanent. Keep nodes in one session-owned store. Reorder logical links without moving a strong owner. |
| C APIs pass object pointers and user data. | Use session-scoped IDs with generations, explicit weak access and caller-owned results. Keep event handling within the owning UI loop. |
| A draw buffer can be passed to an asynchronous display driver. | [Meo buffers](../../docs/interop/native-views.md#scoped-buffer-parameters) are local with scoped borrows. Use synchronous transfers first. Later use independently owned native storage and explicit completion. Count any [C export copies](../../docs/interop/c-export.md#string-and-buffer-arguments). |
| C build switches select allocators, font engines and drivers. | Let Meow resolve a versioned profile, lock its packages and validate capabilities. The portable library should also work in an ordinary Meo project with no CLI process present. |

## Alternatives considered

| Route | Benefit | Cost for this project |
| --- | --- | --- |
| Bind LVGL and expose a Meo facade | A fast way to trial mature controls and display drivers. | Leaves lifetime, layout and behavior in C, adds another long-lived GUI dependency and still needs an immediate API. |
| Extend Nuklear with a second retained framework | Reuses the current starter and many existing controls. | Hard to keep focus, editing, accessibility, invalidation and identity consistent across both engines. |
| Build one Meo core and keep Nuklear available | Own the behavior and test both APIs against the same reference renderer. | Higher initial cost. Requires explicit limits, text and input work, and evidence before considering a default switch. |

Choose the third route. Use upstream as a design reference. Keep any future
comparison harness optional and out of shipped packages. If code, fonts,
shaders or example assets are imported later, review their individual versions
and notices under the [redistribution guide](../docs/guides/redistribution.md).
