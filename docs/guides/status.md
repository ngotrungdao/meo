# Implementation status

> **Status:** current · **Authority:** current implementation status · **Owner:** language implementation

See the [local 0.1.0 candidate](release-0.1.0.md) for compatibility and
release blockers. See [standard library foundations](standard-foundations.md) and the
[Wave A](wave-a.md), [Wave B](wave-b.md) and [Wave C](wave-c.md) package guides for APIs, host dependencies and limits.
[Phase 23](phase-23.md) adds numeric spellings and ownership and generic diagnostics.
[Phase 28](phase-28.md) adds revision 66 asynchronous writes, pipe buffers,
timers and bounded application examples. The [static TCP map trial](../language/syntax.md#static-tcp-stream-maps)
adds direct construction in an embedded slot. A [local stream cannot move](socket-handoff.md).
[Phase 28B](phase-28b.md) checks task progress, channel saturation, cancellation,
allocation failures and scaling under bounded desktop workloads.
[Phase 28C](../roadmap.md#phase-28c--unsafe-resource-transfers) requires
[`transfer` inside `unsafe`](../language/syntax.md#explicit-resource-transfers).
[Phase 28D](../roadmap.md#phase-28d--permanent-native-resource-ownership)
adds [direct field construction](../language/syntax.md#direct-resource-field-construction)
and checked field access for native workers. Use revision 70 of the standard
packages with this compiler. Standard packages keep each native resource
in one owner. External wrappers can still use explicit transfers inside `unsafe`.
The [Phase 25B library experiment](mobile-libraries.md) runs one Meo
library on three desktop hosts, Android Emulator and iOS Simulator.
Device execution, Android task stacks and mobile TLS remain open.
The [Phase 25C SDL3 desktop preview](sdl.md) adds a separately staged
external package for scoped windows, display changes, copied input events,
text, clipboard and scaled software drawing. Windows own their RGBA and
BGRA textures. Tests cover simulated renderer loss and recreation. The
bounded lake example ran with Windows, X11 through WSL and Cocoa video
drivers. The [desktop baseline](sdl.md#desktop-performance) covers startup,
idle CPU, frame times, executable size and peak memory.
The [Phase 25D Nuklear package](nuklear.md) builds a headless interface,
checks input and layout, and hands copied indexed triangles to an external
renderer. The package has no SDL dependency.
The [Phase 25E workbench](workbench.md) combines the two packages on
desktop. The [mobile workbench](mobile-workbench.md) runs on Android
x86_64 Emulator and iOS arm64 Simulator with touch, virtual keyboards
and clipboard checks. Android arm64 is packaged. Physical-device
execution and store distribution remain unverified.
The [Phase 25F.1 data list](nuklear.md#selectable-data-lists) adds
selectable labels, aligned text, mixed column widths and a visible row
range for large lists. The [Phase 25F.2 form controls](nuklear.md#editing-and-forms)
add multiple caller-owned text fields, keyboard focus, selection, commit
and cancellation, numeric properties and sliders, and an RGBA picker.
The [desktop API](nuklear.md#desktop-panels-and-navigation) adds named
panels, flexible layouts, menus and keyboard navigation. The
[Records view](workbench.md#records) demonstrates a sortable, filtered
table. Scoped button styles, clipped drawing and caller-supplied stroke
fonts complete the [25F application inventory](nuklear.md#application-coverage).
The [25G review](../roadmap.md#phase-25g--nuklear-application-readiness)
tracks incomplete operations, missing features and clean installation.
The [desktop starter](gui-starter.md) packages Nuklear, SDL3 and
their Meo integration together for offline project creation.
The [interaction API](nuklear.md#interaction-and-keyboard-focus) adds
frame input queries, disabled scopes, keyboard traversal between controls,
panel visibility, group scrolling and local coordinate transforms.
The [controls and styling API](nuklear.md#controls-and-styling) adds
selectable trees, icon menus, links, repeat buttons, knobs, chart events,
palettes, cursors, texture regions and nine-slice drawing.
The optional desktop [OpenType package](nuklear.md#opentype-lines) renders
TTF and OTF captions with script shaping and bidirectional ordering.
The [paragraph editor](nuklear.md#editable-opentype-text) supports visual
selection, wrapping and composition. Ordinary fields use a scalar atlas.
The [application examples](application-validation.md) combine SQLite, GUI
and bounded HTTP handling, and compare Meo inference with Genann.
The [Phase 26.1 search CLI](../../examples/regex_search/README.md)
searches bounded UTF-8 directory trees, reuses a compiled pattern across files
and supports JSON, timing and cooperative cancellation.
The [Phase 26.2 REST client](../../examples/rest_client/README.md)
posts JSON and downloads binary responses with a single transfer deadline.
It publishes a file only after a complete 2xx response. Project checks
retain the native release contract when a resource transfers into a local
from a field, function or method.

New installations build
`meo-bind` from [Meo sources](../../tools/bind/meo/README.md). The historical
C++ tool remains available for comparison and rollback.

**Current entry point for implementation status.** The design documents
describe intended rules and limits; the compiler and tests establish current
behavior. See the [V1 specification guide](../language/specification.md) for
rule precedence and the [test inventory](../../tests/test_inventory.json) for
verification.
The latest stabilization candidate, its exact identity and unverified
exclusions are recorded in [stabilization verification](stabilization.md).
See [C interop status](c-interop-status.md) for package readiness,
remaining limits and suggested validation projects.

[Final declarations](../language/syntax.md#final-values) cover module
values, initialized locals, value parameters and instance and static
value fields. They preserve existing native `const` contracts.

Meo is an experimental language compiled to C99 by a C compiler written in C.
The primary verified host remains Windows x64. Linux x86-64 through WSL and
macOS arm64 have experimental source/package drivers; Linux arm64 and Android
targets have separate feasibility and CI evidence. See the
[platform matrix](../architecture/platform-support.md#current-platform-matrix)
and [installation guide](installation.md).

## Implemented surface

The current compiler supports:

- functions, closures, control flow, explicit checked casts and exceptions;
- primitive values, strings, enums, flags and nullable values. Use a
  `record` for channel messages, C export layouts and ordered reply text
  rows. The [migration guide](class-migration.md) covers the removal of
  ordinary structs and the new standard package signatures.
- classes, single inheritance, interfaces, virtual dispatch and generic
  classes/interfaces/inheritance;
- generic functions, classes and methods with constraints and
  monomorphized specializations;
- ownership, weak and embedded references, native resource release rules,
  deterministic cleanup and allocation-failure unwind checks;
- strings, lists, maps, sets, nested owned collections and nullable elements;
- native C declarations/calls, typed arrays, opaque pointers, owned outputs,
  conditional native ownership transfers and standalone library ABI v2
  slices described in the design records;
- [thin, nested and wide-index native archives](../language/native-packages.md#portable-archive-inputs)
  and [offline scalar C bitcode conversion](../language/native-packages.md#preparing-llvm-bitcode-offline)
  on Windows x64, Linux x64 and experimental macOS arm64 within the
  [verified profile](../language/native-packages.md#portable-archive-inputs),
- [macOS arm64 static archives](../language/native-packages.md#static-archives-on-macos-arm64)
  in experimental release, debug and exported library builds, including
  mixed archive and dylib providers with
  [SDK frameworks](../language/native-packages.md#combining-archives-and-sdk-frameworks)
  on the [verified SDK configurations](../records/phase-15/sdk-compatibility.md);
- an experimental [Objective-C package example](../language/native-packages.md#objective-c-behind-a-c-interface)
  for macOS arm64 using private C bindings, entry-thread delivery and
  deterministic resource cleanup. The [private dispatch trial](../language/native-packages.md#private-typed-dispatch-trial)
  verifies six fixed message signatures. [Author tooling](../language/native-packages.md#generate-reviewed-objective-c-bindings)
  generates reviewed scalar and void bindings for those signatures.
  [Typed object bindings](../language/native-packages.md#review-objective-c-object-ownership)
  cover reviewed factories, initialization, retain, copy, consumption
  and owned byte snapshots on sealed classes.
  [Inherited calls and native delegates](../language/native-packages.md#bind-an-inherited-method-or-native-delegate)
  support one reviewed superclass and fixed native notifications and replies.
  [Block adapters](../language/native-packages.md#bridge-a-reviewed-block)
  use fixed native replies and the existing retained integer notification API.
  [Tested examples](../records/phase-15/objc-verification.md) include eleven
  generated operations and a private Apple provider for Foundation, offscreen
  AppKit and a bounded Metal copy.
  The [Swift example](../language/native-packages.md#swift-through-a-c-provider)
  uses four C exports. The [window fixture](../language/native-packages.md#window-provider-lifecycle)
  exercises polling and deterministic cleanup. See the
  [desktop release decision](../records/phase-15/release-review.md) for
  the verified platform combinations and remaining limitations.
- [retained integer notifications](../language/native-packages.md#native-notifications-and-immediate-replies)
  with four pending values, explicit dispatch and final acknowledgement.
  [Immediate replies](native-review.md#choose-where-a-callback-gets-its-answer)
  support [`c_reply<Input, Output>`](../language/syntax.md#synchronous-scalar-replies) for named scalar handlers
  on the calling thread. [Ordered replies](../language/syntax.md#ordered-synchronous-replies)
  support 32 positions per expanded C prototype, verified records, explicit
  UTF-8 copies, typed snapshots, private collection outputs, scoped captures,
  call-only IDs, staged scalar edits, sequential scalar snapshot iteration
  and scoped read-only byte inputs. Authors can start with
  [`meo-bind draft`](native-review.md#from-inspection-to-a-scalar-binding). The
  [review format](native-review.md#generate-an-ordered-synchronous-reply)
  separates provider results from handler answers. Retained synchronous
  handlers, arbitrary closures and public byte events remain deferred.
- explicit class copies for eligible classes, including inherited fields,
  generic base/specialization fields and constructor bypass;
- [regular expressions](regex.md) in revision 65 through explicit `std.regex`,
  including bounded Unicode matching, captures, splitting and replacement.
- [revision 64 networking candidate (Windows release review pending)](phase-24.md) with address resolution, TCP and UDP
  owners, bounded HTTP(S) client transfers and HTTP/1.1 and WebSocket codecs.
  HTTPS uses Schannel, OpenSSL 3 or Network.framework by default.
- standard packages (`console`, `filesystem`, `process`, `net`, `text`,
  `native`) with provider identity, lockfiles, staged output and failed-build
  preservation;
- reusable check-only analysis contexts with structured diagnostics and
  resolved symbol/type snapshots.
- [developer commands](developer-workflow.md) for help, versions, installation
  diagnostics, `meo create cli <name>`, `meo create lib <name>` and `meo run` over the
  existing package build and publication path;
- an explicit debug build profile via `meo build --debug`, with `-g -O0`
  Clang flags and a separate `build/debug/` artifact;
- a versioned, validated debug-map contract with a deterministic JSON writer
  and reader. Debug builds emit function/statement/local records, per-line
  native `#line` mappings and a published sidecar. Line-table and LLDB source
  breakpoint coverage includes locals, calls, branches, loops, switch,
  exceptions and closures on Windows and WSL/Linux. On experimental macOS arm64,
  debug builds also publish the matching `.dSYM` beside the executable and
  pass the same source breakpoint probe with ad-hoc get-task-allow signing on
  noninteractive SSH. `meo debug --dap` now runs scripted DAP sessions on
  Windows, WSL/Linux and experimental macOS arm64, forwarding the built
  program, caller cwd, arguments and exit status. The macOS debug command
  ad-hoc signs its debug executable with `get-task-allow` before launching the
  adapter; normal builds are unchanged. `meo check [path]` now validates a
  project root or source path through the reusable analysis service without
  emitting C, running native validation or leaving build artifacts.
  [Native package analysis](../roadmap.md#141--make-analysis-and-installed-builds-agree)
  covers prebuilt and mixed providers in the CLI and LSP. Build the package
  to check the C headers and native inputs.
  The [installed `meo-bind` command](native-review.md#installed-c-author-workflow)
  prepares and publishes reviewed C packages without Python on the author
  search path. Consumer builds never invoke it. Objective-C generation,
  custom Python recipes and offline bitcode preparation remain separate.
  Offline [C header inspection](../language/native-packages.md#offline-package-review-and-delivery)
  reports public declarations, target layouts and excluded names using the
  package configuration. [Versioned author reviews](native-review.md)
  check per-function ownership and lifetimes and reject stale generation.
  [Package generation](native-review.md#generate-a-package) emits private
  scalar, string and typed resource bindings plus selected C adapters.
  [Workspace delivery](native-review.md#deliver-a-locked-native-workspace)
  publishes a locked application, local providers, reviewed assets and
  notices with a target-specific receipt and a reproducible ZIP.
  [Record generation](native-review.md#generate-records-and-checked-accessors)
  covers nested records, [fixed array fields](../language/syntax.md#fixed-arrays-in-c-records),
  scoped scalar arrays, nullable handle
  borrows, typed outputs and checked field and fixed-format adapters.
  Handwritten imports share local pointee checks across analysis and
  builds. Target layout errors identify the Meo record or field.
  [Deferred workers](native-review.md#generate-a-deferred-worker) stage
  bytes in bounded native storage and drain before returning the lease.
  Authors must verify the final-access guarantee in the C provider.
  [Generated resource support](native-review.md#generate-resource-owners)
  includes ordered field cleanup, conditional transfer, staged byte
  transforms and private C helpers for child keys and retained copies.
  [Private call plans](native-review.md#generate-private-calls-and-child-constructors)
  check projected arguments and stage child setup until the last required
  step succeeds. Authors supply the public API, native deletion and
  replacement hooks and rollback for failures after parent adoption.
  [Generated notifications](native-review.md#generate-bounded-events)
  support nonblocking polling and acknowledged stop on desktop executables.
  Existing reviews keep four integer snapshots. [Version 2](native-review.md#configure-a-larger-queue-or-a-counted-payload)
  supports 1 to 1,024 snapshots within a byte budget, typed integers,
  copied bytes or UTF-8 and optional merging of adjacent state updates.
  [Version 3](native-review.md#use-independent-registrations) supports
  multiple independent registrations under one binding's byte limit.
  Versions 1 and 2 retain their single-owner behavior. The separate
  [reply contract](native-review.md#generate-a-synchronous-scalar-reply)
  requires a provider that stops and cleans up before returning.
  [Ordered replies](../language/syntax.md#ordered-synchronous-replies) include
  typed collections, staged outputs and input lists of non-null string
  records. Larger payloads require explicit limits. Queued handlers may borrow a
  local closure on their owner task.
  Direct foreign-thread invocation and blocking replies remain unsupported.
  An independent [Nuklear package](native-review.md#exercise-an-immediate-mode-package)
  demonstrates generated input and widget operations, a Meo counter
  and UTF-8 editor, and a package-owned software renderer.
  [Desktop checks](../records/phase-15/nuklear.md) present one frame
  with scripted input. The fixture requires a pinned local header.
  The [LVGL example](native-review.md#exercise-a-persistent-object-tree)
  uses the same presenters, a generated child registry and queued
  notifications. Its [verification record](../records/phase-15/lvgl.md)
  covers recursive replacement, stale events and shutdown during a flush.
  The native display backend stays in the example package.
  The [published samples](native-review.md#build-a-published-sample) bundle
  reviewed SQLite, Nuklear and LVGL packages with CLI consumers. All three
  build offline with the matching extracted Meo toolchain. The
  [delivery record](../records/phase-15/publication.md) covers reproducibility,
  scripted presentation, failure recovery and cleanup on Windows x64,
  WSL Linux x64 and experimental macOS arm64. The application code is Meo.
  Both GUI package authors still supply toolkit-specific C templates and
  native lifetime or rendering hooks.
  `meo test [path]` now discovers `src/*_test/` modules, generates a runner for
  `bool test_*()` functions, publishes test executables as separate
  `build/__meo_test_<module>` artifacts and reports per-test pass/fail lines
  with exit status. [Test Explorer](testing.md#vs-code-test-explorer)
  uses execution-free discovery, exact selection, per-case JSON results and
  selected-test debugging. Application packages and bool tests are supported.
  The first debugger-presentation slice now shows qualified Meo frame names,
  hides unmapped helper frames/temporaries and presents scalar arguments,
  locals, booleans and typed enum/flags numbers from sidecar metadata,
  including Locals for a selected non-top frame. Nullable primitive values and
  encoding-safe, length-bounded string values use internal DAP child/readMemory
  queries; simple sidecar-backed class fields are presented on expansion;
  synthetic helper frames without user statements are hidden by default while
  closure bodies remain visible for stepping. Statement-level synthetic
  markers for generated cleanup remain deferred.
  `MEO_DEBUG_RAW_C=1` returns raw C details. Milestone 5 is complete.
  The first Milestone 6 stepping slice now skips generated validation/cleanup
  stops in `next`, `stepIn` and `stepOut`, returning to source-visible lines;
  the matrix covers methods, generics, closures, switch, try/finally, loops,
  short-circuit expressions, for-in, interface dispatch and stepping from
  catch-handler/finally/outer-catch code. [Synchronous stepping](../architecture/debugger-roadmap.md#synchronous-stepping-139)
  follows throw and rethrow across source files, restores user breakpoints
  and covers nested loop exits and switch arms without fallthrough on
  Windows and WSL. Arithmetic faults reach `finally` cleanup and exit 1.
  Stepping covers labeled `break` and `continue` through `finally`. Put one statement per line and rebuild
  after editing a source. Conditional breakpoints, hit counts and logpoints
  are unsupported in the Meo adapter.
  Milestone 7 is complete for synchronous ordinary exceptions: throw/rethrow
  statement site metadata is emitted,
  the DAP `meo-throw` filter adds throw-site breakpoints, and the uncaught
  runtime trace origin matches the sidecar/observed throw location. Known
  throw sites report an exception stop reason and readable exception type;
  the `meo-uncaught` filter stops uncaught throws and suppresses caught ones.
  Caught/uncaught native frames are cross-checked against the runtime trace
  origin, and `exceptionInfo` exposes the exception type plus throw-site
  description/message and a readable frame chain (`details.stackTrace`).
  The frame chain is cross-checked with the runtime trace. A throw-stop
  lifetime probe verifies exactly-once catch/finally cleanup and exit 0.
  Throw-site records include exception payload field metadata and literal
  string `v_message` values; dynamic `v_message` values are captured in the
  runtime record and printed by uncaught diagnostics. A runtime exception
  hook exposes both literal and dynamic payload messages through
  `exceptionInfo`. Awaited task failures expose their runtime-recorded logical
  await origin in `exceptionInfo`. Debug builds enable runtime allocation
  validation, and a managed-allocation lifetime probe exits 0 after a throw
  pause without a ledger failure. The runtime `MeoThrowTrace` is exposed
  separately in `exceptionInfo` (`details.runtimeTrace`) even when it differs
  from the native frame chain.
  [Live task inspection](../architecture/debugger-roadmap.md#async-tasks-and-isolates)
  is opt-in through `meo.debugTasks` or `MEO_DEBUG_TASKS=1`. It presents
  paged logical frames, wait and cancellation state, live parked locals,
  checked object relationships, recursive fields, nested lists, maps,
  sets, string pages, verified closure captures and native resource
  status for the selected isolate in a separate Variables scope.
  Milestone 8 is complete for the editor extension: `.meo` highlighting and
  language configuration are generated from the lexer vocabulary; VS Code
  create/check/build/test/run/debug commands use the `meo` CLI; the `meo` launch type
  starts `meo debug --dap`; error/status actions cover missing compiler,
  LLDB, outside-project files and unsupported targets. The installable VSIX
  passed the [installed workflows](../roadmap.md#1315--verify-the-shipped-developer-workflow)
  on Windows x64, native Linux
  VS Code under WSLg x64 and experimental macOS arm64. The Mac screen
  was locked. The editor verified changes and restoration there, with native
  Undo excluded. The Windows full
  ZIP includes LLDB DAP and its DLLs. Linux and macOS use
  [host debugger tools](installation.md#debugger-prerequisites).
  [Paused inspection](../architecture/debugger-roadmap.md#read-only-debugger-hover-and-watch)
  shares scoped values between Variables, Watch and debug hover. Supported
  reads include nullable strings, bounded Unicode previews, aggregate fields,
  nested value, strong and embedded paths, and literal indices into strong
  local `List<int64>` values. Calls, assignments and stale references are
  rejected. Set `MEO_DEBUG_OWNERSHIP=1` for [ownership summaries](../architecture/debugger-roadmap.md#ownership-aware-inspection),
  live isolate counts and validated weak paths such as `this?.v_x`.
  Larger registries defer detailed reads until managed values are requested. Compiler mappings also
  expose scoped local and parameter values held in exception storage.
  LSP Phases L0 through L6 are complete: generic JSON is shared under
  `driver/common`, the immutable `driver/analysis` service/snapshot boundary is
  implemented, and `MeoAnalysisResult` exposes locals, parameters, fields,
  members, type declarations and resolved reference occurrences with their
  resolved types. `meo check [path]` and the shared project/source loader with
  in-memory overrides are implemented. The Phase L3 LSP server core now serves
  stdio JSON-RPC with full-document sync, versioned diagnostics, definition,
  typed hover, document symbols, references, document highlights and workspace
  symbols. [Completion and signature help](../architecture/lsp.md#completion-and-signature-help-137)
  use compiler-backed cursor probes. [Project rename](../architecture/lsp.md#safe-rename-138)
  verifies bindings in an isolated analysis before returning edits.
  Renaming an explicit module alias updates only its declaring file.
  A loop label supports definition, references, highlights and rename within
  its jump scope. The Meo grammar highlights label declarations and uses.
  [Semantic highlighting and edits](../architecture/lsp.md#semantic-highlighting-hints-and-edits-1312)
  include optional type hints, checked import suggestions and document
  formatting shared with `meo fmt`.
  The dependency-free VS Code LSP client now
  spawns `meo lsp --stdio`, publishes inline diagnostics and serves definition
  and hover providers, Outline, Find All References, document highlights and
  symbol search within a file or workspace. The client
  retries a crashed root once and supports manual restart. Dynamic snapshot paths, multi-root clients, repeated
  edits/restarts and WSL/Linux plus macOS package validation are covered by the
  hardening pass.

[CI and release](ci-cd.md) stage each archive once and use one VSIX.
The installed checks exercise CLI rollback and LSP reuse, native debugger
sessions and the LSP and debugger in separate desktop editor profiles.
The release job requires all three hosts before publication.
The quick tier also includes a non-network async runtime smoke covering tasks,
channels, atomics and async operations/backends; counted async allocation
audits and sanitizer coroutine probes exercise cancellation, cleanup and
delayed-acknowledgement paths outside the quick tier.

The implementation remains a subset of the broader design. Features marked
planned or deferred in the roadmap, stress-only workloads, live TCP/10.10
probes, full Android/iOS product support and formal memory-safety proofs
remain outside this status statement. Native interoperability is unsafe at
the declared boundary; the compiler validates contracts but does not prove
external memory lifetime.

## Compiler and tooling

The top-level layout is:

```text
compiler/   API, core/context, frontend, sema, ownership, effects,
            lowering, codegen/c, source, symbols, types
driver/     cli, common, host/{windows,linux,macos}, target, toolchain, native
runtime/    readable inc sources and generated headers by family
stdlib/     standard packages, provider catalog and default bindings
scripts/    build, source lists, generators, distribution manifest/verify
tests/      harness, fixtures, runtime and platform suites
```

Clang compiles the compiler; LLD is used on Windows and Linux. Windows source
and library builds, Linux source/package builds and macOS source/package builds
retain host-specific path, lock and publication operations. The compiler,
runtime snapshot, catalog, bindings and installed library form the versioned
set described in [distribution](../records/phase-11/phase-11-distribution.md).

For build commands use only the [installation guide](installation.md). Older
phase records preserve historical evidence and may show commands or paths that
have since moved.
