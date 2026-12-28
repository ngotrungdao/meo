# C interop status

> **Status:** current · **Authority:** engineering assessment · **Owner:** compiler and package tooling

**Last assessed after Phase 19.** Meo is ready for real C-backed desktop
packages when the author can maintain a small C adapter. Application code
can stay entirely in Meo. Production readiness still needs evidence from
long-running applications that combine independently maintained packages.

**Recommendation.** Hold the current feature set steady. Fix correctness
and cleanup bugs immediately. Expand the ABI or language when a real
package demonstrates a recurring problem that a small adapter cannot solve
well. Keep vendor logic in packages.

This assessment complements the [earlier C library review](../architecture/c-interop-review.md).
The [language specification](../language/specification.md#which-rule-governs)
governs behavior. See the [author guide](native-review.md) for commands.

## What has been demonstrated

The [Phase 19 evidence](../records/phase-19/practical-interop.md#implementation-and-verification)
covers Windows x64, Linux x64 through WSL and experimental macOS arm64.
The installed tool generated packages that independent consumers could
build after relocation. The GUI checks used offscreen rendering.

| Focused sample | Verified outcome | Handwritten native code in the sample | Draft matches / decision values |
| --- | --- | --- | ---: |
| SQLite | Query returned 42 and SQLite reported zero final bytes | 0 binding lines | 12 / 91 |
| Nuklear | Rendered the expected frame | 231 provider and renderer lines | 28 / 182 |
| LVGL | Matched the frame, delivered eight events, rejected the ninth and closed with zero live registrations | 340 provider lines and a 15-line header | 12 / 59 |

These are focused integrations. Full library coverage and interactive
desktop behavior remain separate questions. The queue capacity belongs to
the LVGL sample. Draft matches count identical values at matching paths in
existing recipes. They do not measure manual edits or time saved.

For a 65,536-byte input, the copied and borrowed programs peaked at
98,816 and 520 tracked bytes respectively. Both ended at zero across
all three hosts. The borrow avoids copying the payload. This measurement
does not predict the memory use of an entire GUI or inference engine.

## Practical limits and workarounds

| Area | What works | Where the author still needs care |
| --- | --- | --- |
| Calls and layouts | Scalar calls, explicit C names, verified records and selected fixed arrays | Use accessors or opaque handles for flexible arrays, complex pointer graphs, bitfields and layouts outside the verified subset. Wrap variadic calls with fixed signatures. |
| Ownership | Explicit native resource owners, checked copies and deterministic cleanup | Establish who releases each resource, which operations invalidate children and when callbacks can no longer arrive. |
| Immediate replies | Scalars, verified records, copied text and collections, weak observations, scoped captures and staged edits | Direct scalar snapshot loops are allowed. Nested loops, loops in helpers, recursion, suspension and arbitrary managed returns remain restricted. Use a cursor or C adapter for more complex work. |
| Borrowed data | A sole read-only, contiguous byte input, checked reads and a scalar answer during synchronous dispatch | No escaping views, writable borrows through this feature or general typed tensor views. Copy before queuing or retaining data. |
| Threads | Bounded copied events, explicit dispatch and registration cleanup | Foreign threads cannot block waiting for arbitrary Meo handler execution. Handle full queues, shutdown and final acknowledgement explicitly. Use a native rule for immediate deadlines. |
| Author tooling | Inspection, deterministic drafts, review, generation, upgrade comparison and atomic publication | Review ownership, extent, threading and error conventions manually. Draft creation needs a new path and hard-link support. Recheck changed evidence on upgrades. |
| Platforms | Tested desktop C workflows and selected Apple bridges | macOS remains experimental. Objective-C support is selective. Use C exports for Swift and C++. Direct bitcode linking and LTO remain limited. Mobile and embedded targets need separate validation. |

### Ordered callback limits

| Resource | Phase 19 boundary |
| --- | --- |
| Expanded C prototype | 32 parameters including hidden and output positions |
| Direct record | 8 KiB each, 20 KiB combined, subject to target stack checks |
| Snapshot entries | 1,024 by default, up to 65,536 with explicit limits |
| Copied text budget | 1 MiB by default, up to 16 MiB with explicit limits |

These bounds apply to [ordered replies](../language/syntax.md#ordered-synchronous-replies).
Use explicit chunking, caller-owned storage or native handles for larger
workloads. A provider can call a handler repeatedly. Bounded dispatch
alone gives no deadline for an entire operation.

### Memory safety boundary

Meo can clean up the resources it tracks and reject invalid shapes,
stale tickets and overlapping answers. Only the provider can guarantee
that a pointer actually covers the declared range, that another thread
will not modify it and that the library honors release and retention
agreements. A C leak or an invalid native pointer remains possible.

The tests exercised allocation denial, cancellation, nested entry,
rollback and cleanup. Linux enabled leak detection alongside ASan and
UBSan. macOS used ASan and UBSan. Windows used allocation accounting.
Zero final tracked bytes is evidence for the tested paths only.

## What to build next

These are suggested validation projects. Effort estimates beyond the
demonstrated samples remain provisional.

1. **SQLite** — extend the sample to transactions, blobs, cancellation
   and repeated open and close cycles.
2. **SDL or GLFW with Nuklear** — build an interactive desktop app.
   Verify input, rendering, resize, shutdown and the outstanding Mac
   window check. Combine it with SQLite to expose dependency conflicts.
3. **libcurl** — exercise fixed wrappers for variadic options, streaming,
   callback deadlines, cancellation and release during shutdown.
4. **ONNX Runtime** — measure tensor copy overhead, alignment, dimensions
   and owner lifetimes. Consider scoped typed views if measurements
   justify a language or ABI change.

Other plausible candidates include compression and image libraries.
Budget more adapter work for Vulkan, FFmpeg and inference engines with
complex memory ownership or native worker pools.

## When to revisit this assessment

After each independent package release or interop change, record the
library version, host, adapter size, unresolved review decisions, failed
build behavior and final live resources. Separate headless and interactive
results. Compare with the [Phase 19 baseline](../records/phase-19/practical-interop.md)
and update the [roadmap](../roadmap.md#phase-19--practical-c-interoperability)
when a measured gap warrants a milestone.
