# Implementation status

> **Status:** current · **Authority:** current implementation status · **Owner:** language implementation

**Current entry point for implementation status.** The design documents
describe intended rules and limits; the compiler and tests establish current
behavior. See the [V1 specification guide](../language/specification.md) for
rule precedence and the [test inventory](../../tests/test_inventory.json) for
verification.
The latest stabilization candidate, its exact identity and unverified
exclusions are recorded in [stabilization verification](stabilization.md).

Meo is an experimental language compiled to C99 by a C compiler written in C.
The primary verified host remains Windows x64. Linux x86-64 through WSL and
macOS arm64 have experimental source/package drivers; Linux arm64 and Android
targets have separate feasibility and CI evidence. See the
[platform matrix](../architecture/platform-support.md#current-platform-matrix)
and [installation guide](installation.md).

## Implemented surface

The current compiler supports:

- functions, closures, control flow, explicit checked casts and exceptions;
- structs, managed/unmanaged values, enums, flags, nullable primitive values;
- classes, single inheritance, interfaces, virtual dispatch and generic
  classes/interfaces/inheritance;
- generic functions, structs, classes and methods with constraints and
  monomorphized specializations;
- ownership, weak and embedded references, native resource release rules,
  deterministic cleanup and allocation-failure unwind checks;
- strings, lists, maps, sets, nested owned collections and nullable elements;
- native C declarations/calls, typed arrays, opaque pointers, owned outputs,
  conditional native ownership transfers and standalone library ABI v2
  slices described in the design records;
- explicit class copies for eligible classes, including inherited fields,
  generic base/specialization fields and constructor bypass;
- standard packages (`console`, `filesystem`, `process`, `net`, `text`,
  `native`) with provider identity, lockfiles, staged output and failed-build
  preservation;
- reusable check-only analysis contexts with structured diagnostics and
  resolved symbol/type snapshots.
- developer entry commands `meo create cli <name>` and `meo run` over the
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
  `meo test [path]` now discovers `src/*_test/` modules, generates a runner for
  `bool test_*()` functions, publishes test executables as separate
  `build/__meo_test_<module>` artifacts and reports per-test pass/fail lines
  with exit status. The first test slice is limited to bool-returning tests and
  has no filtering, per-test process isolation or `std.test` package yet.
  The first debugger-presentation slice now shows qualified Meo frame names,
  hides unmapped helper frames/temporaries and presents scalar arguments,
  locals, booleans and typed enum/flags numbers from sidecar metadata,
  including Locals for a selected non-top frame. Nullable primitive values and
  encoding-safe, length-bounded string values use internal DAP child/readMemory
  queries; simple sidecar-backed struct fields are presented on expansion;
  synthetic helper frames without user statements are hidden by default while
  closure bodies remain visible for stepping. Statement-level synthetic
  markers for generated cleanup remain deferred.
  `MEO_DEBUG_RAW_C=1` returns raw C details. Milestone 5 is complete.
  The first Milestone 6 stepping slice now skips generated validation/cleanup
  stops in `next`, `stepIn` and `stepOut`, returning to source-visible lines;
  the matrix covers methods, generics, closures, switch, try/finally, loops,
  short-circuit expressions, for-in, interface dispatch and stepping from
  catch-handler/finally/outer-catch code. Stepping directly over a
  same-function throw/rethrow now uses temporary handler breakpoints from
  sidecar metadata, including caller-frame propagation in the same source
  file, and restores user breakpoints. Arithmetic faults reach `finally`
  cleanup and exit 1 with their diagnostic. Cross-source handler files,
  switch fallthrough and loop `break`/`continue` are documented unsupported;
  Milestone 6 is complete for the current matrix.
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
  Milestone 8 is complete for the editor extension: `.meo` highlighting and
  language configuration are generated from the lexer vocabulary; VS Code
  create/build/run/debug commands use the `meo` CLI; the `meo` launch type
  starts `meo debug --dap`; error/status actions cover missing compiler,
  LLDB, outside-project files and unsupported targets. The installable VSIX
  and a real Windows VS Code extension-host breakpoint/continue acceptance
  were verified. Linux/WSL and macOS extension-host UI runs remain unverified;
  their package and CLI/DAP paths are covered separately.
  The first read-only debugger evaluate slice now answers DAP `evaluate` for
  primitive locals/parameters, enum/flags values and one primitive field on a
  value or strong local (including strong `this` fields). Unsupported calls,
  assignments and expressions are rejected without changing target state.
  String/aggregate values, weak `this` member access and nested/optional paths
  remain deferred. Verified on Windows and WSL, plus the real Windows VS Code
  extension-host paused-value path.
  LSP Phases L0 through L6 are complete: generic JSON is shared under
  `driver/common`, the immutable `driver/analysis` service/snapshot boundary is
  implemented, and `MeoAnalysisResult` exposes locals, parameters, fields,
  members, type declarations and resolved reference occurrences with their
  resolved types. `meo check [path]` and the shared project/source loader with
  in-memory overrides are implemented. The Phase L3 LSP server core now serves
  stdio JSON-RPC with full-document sync, versioned diagnostics, definition,
  typed hover and document symbols. The dependency-free VS Code LSP client now
  spawns `meo lsp --stdio`, publishes inline diagnostics and serves definition
  and hover providers. Dynamic snapshot paths, multi-root clients, repeated
  edits/restarts and WSL/Linux plus macOS package validation are covered by the
  hardening pass.

GitHub Actions CI now runs the quick tier, analysis probes, docs checks and
(on Windows) the real VS Code extension-host acceptance for pull requests and
`main` pushes. A tag-driven release workflow builds verified Linux, Windows
and macOS self-contained archives (all bundling their Clang toolchain) plus
the VSIX and publishes checksummed GitHub release assets. See
[CI/CD and releases](ci-cd.md).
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
