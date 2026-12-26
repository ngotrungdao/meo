# Source debugger roadmap

> **Status:** proposed · **Authority:** debugger architecture roadmap · **Owner:** developer tooling

This roadmap turns the debugger part of the
[CLI and project workflow design](cli-and-project-workflow.md) into an
implementation sequence. It is based on the current compiler, runtime,
toolchain and distribution code in this tree.

## Decision and scope

Build a **Meo source-level debugger using the Debug Adapter Protocol (DAP) and
a native debugger engine**, initially Clang plus LLDB DAP. Do not build a
separate interpreter, bytecode VM or memory debugger to obtain debugging.

The compiler owns the mapping from Meo source to generated C. The C compiler
owns native debug information (DWARF first). LLDB owns execution control.
Thin Meo-specific code fills the semantic gaps that a C debugger cannot know:
readable names, generic origins, ownership meaning and language-level frames.

The first usable target is:

```text
meo create cli cli_app
cd cli_app
meo debug --dap
```

with ordinary synchronous functions, source-line breakpoints, stepping, call
stack and basic locals. Async tasks, isolates, optimized code, expression
evaluation and ownership-graph inspection are later milestones.

## Research findings: what already exists

### Source identity and compiler locations

- `SourceRange` in
  [compiler_internal.h](../../compiler/src/core/compiler_internal.h) contains a
  source file plus byte offsets. `SourceFile` has the path and line index.
  `source_position()` maps an offset to line and column in UTF-8, UTF-16,
  UTF-32 or display columns.
- Every `Token` has `path`, `line` and `range`; every `Statement` has a
  `SourceRange`; functions and expressions carry origin tokens/ranges.
- [emit_c_statements.c](../../compiler/src/lowering/emit_c_statements.c) sets
  `ctx->current_statement` for each statement in a sequence and already emits
  `meo_source_line = <line>` for runtime exception traces. Other control-flow
  emitters also update that line at conditions and branches.
- A simple CLI example generated roughly 8,700 lines of C. Most of that is
  generated/runtime support; a debugger cannot assume generated C structure
  mirrors source structure.

### Function and stack metadata

- [emit_c_functions.c](../../compiler/src/lowering/emit_c_functions.c) emits a
  per-function `MeoTraceFunction { name, path }` and a `meo_source_line` slot.
- The runtime's `MeoExceptionFrame` chain records the active function and line.
  `MeoThrowTrace` and `MeoAwaitTrace` already provide readable exception and
  await-site traces, including task origins.
- This is useful for exception diagnostics and future logical stacks, but it
  is not a complete breakpoint/stepping line table.

### Generic and generated identity

- `Function` has `generic_instance` and `generic_origin`;
  `Specialization` has `first_use`, type arguments and a stable `id`.
- Generated C names are not readable source names:
  `emit_c_name()` hex-encodes identifiers, producing names such as
  `meo_f_...`, `meo_v_...` and field equivalents. The suffix can also encode
  specialization identity.
- Consequently, a native debugger can show a source line after line mapping
  while still showing opaque function/local names. A sidecar map is required
  for a readable debugger, not merely a nice-to-have.

### Runtime control flow

- Cleanup and exception paths lower to explicit `goto` paths,
  `setjmp`/`longjmp` exception frames and generated state transitions.
- Stackful tasks have their own stacks and are switched by the runtime;
  isolates have separate execution state.
- Exception and await traces capture logical sites at failure time.
  [Live task views](#async-tasks-and-isolates) are collected separately.

### Driver and build pipeline

- `meo create cli <name>` and `meo run` exist and share the existing package
  pipeline. Package builds produce `build/<name>[.exe]` atomically and print
  their artifact path when `report` is set.
- There is no debug build profile yet. Generated-C commands have no `-g` and
  no explicit optimization choice. Build callbacks receive only source and
  destination paths.
- `meo debug` and `meo check` are reserved but return a not-implemented
  error. `meo debug --dap` does not exist.
- The local development LLVM directory contains `lldb-dap.exe`, but the
  distribution scripts do not mention LLDB, and the Windows CI install list
  does not install an LLDB package. A local file is not proof that LLDB ships.
- No VS Code extension, syntax grammar or language server exists yet.

## Semantic constraints

The debugger must preserve the language contract:

- Debug and release builds have identical arithmetic and floating-point
  semantics. Debugging may change optimization/debug metadata, not observable
  language behavior.
- Debugger inspection is read-only. It must not promote a weak reference,
  create an owner, release a resource, call a destructor or keep an object
  alive after continuing.
- Expression evaluation that can call user code is out of the first scope
  because it can allocate, throw, mutate or violate ownership rules.
- Runtime/manual memory and native interoperability remain unsafe boundaries.
  Their failures are not made memory-safe by a debugger.
- Compiler state stays invocation-local; debug maps and DAP sessions must not
  become persistent global compiler state.

## Alternatives considered

| Approach | Decision |
| --- | --- |
| Compile generated C with `-g`, map lines, use LLDB DAP | Primary path; reuses existing toolchain and native execution. |
| Build a Meo interpreter/VM just for debugging | Rejected for the MVP: duplicates semantics and ownership cleanup and makes drift a correctness risk. |
| Build a debugger from scratch with ptrace/Win32 APIs | Rejected: high platform cost; LLDB/GDB already own this layer. |
| Instrument every statement with runtime hooks only | Keep as a fallback for targets/backends without DWARF (for example future TCC/embedded work), not the primary MVP. |
| Rely on runtime exception traces as the debugger | Rejected: they only observe failures, not arbitrary pauses, source breakpoints, stepping or locals. |
| Expose generated C as the debugging source | Rejected as the product experience: cleanup gotos and generated names make it unusable for ordinary Meo users. |

## Target repository layout

New code is separated by ownership rather than placed in one debugger directory.
The expected additions are shown with `[new]`; existing files that need
targeted changes are shown with `[modified]`.

```text
compiler/
  include/
    meo_debug_map.h                    [new] public map schema/read API
  src/
    debug/                             [new]
      debug_map.h
      debug_map.c                      map model: sources, functions, statements, locals
      debug_map_reader.c               validated read/query API for driver DAP
      debug_map_writer.c               deterministic sidecar publication
    codegen/c/
      emit_c_debug.h                   [new] #line/debug-state emitter API
      emit_c_debug.c                   [new] emitted-C line tracking and map records
    lowering/
      emit_c_statements.c              [modified] statement debug begin/end
      emit_c_statement_control.c       [modified] condition/branch locations
      emit_c_statement_jumps.c         [modified] return/throw locations
      emit_c_functions.c               [modified] function origin records

driver/
  cli/
    main.c, main_linux.c, main_macos.c [modified] build --debug and debug command
  common/
    package_plan.h/.c                  [modified] normal/debug profile
    debug_plan.h                       [new] debug profile and launch policy
    debug_plan.c
  debug/                               [new] adapter/presentation layer
    dap_server.h/.c                    DAP session for `meo debug --dap`
    dap_message.h/.c                   Content-Length JSON-RPC framing
    dap_forward.h/.c                   LLDB DAP forwarding and lifecycle
    debug_view.h/.c                    Meo names, frames and locals presentation
    task_snapshot.h                    logical task validation and Variables presentation
  host/
    windows/debug_session.h/.c         [new] wide-path launch, pipes and child lifetime
    linux/debug_session.h/.c           [new] POSIX launch, pipes and child lifetime
    macos/debug_session.h/.c           [new] macOS adapter/process integration
  toolchain/
    clang_windows.c/.h                 [modified] debug flags/profile
    clang_linux.c/.h                   [modified] debug flags/profile
    lldb_*.c/.h                        [new] debugger discovery/version validation

runtime/
  memory/object_runtime/
    01_meo_object_runtime.inc          validation registries and ownership export
  concurrency/task_runtime/
    01_meo_debug_task_runtime.inc      isolate-local task descriptor

editors/
  vscode/                              [new]
    package.json
    tsconfig.json
    language-configuration.json
    syntaxes/meo.tmLanguage.json
    src/extension.ts
    src/debug.ts                       debug configuration/provider
    src/commands.ts                    create/build/run/debug CLI commands
    test/dap.test.ts

tests/
  harness/
    driver_commands_tests.py           [modified] add debug command cases
    debug_engine_probe.py              [new] Milestone 0 native-engine spike
    debug_map_tests.py                 [new] debug-map contract probe
    debug_locations_tests.py           [new] map/DWARF line-table assertions
    debug_dap_tests.py                 [new] headless DAP lifecycle/breakpoints
    debug_stepping_tests.py            [new] source-visible stepping matrix
    debug_support.py                   [new] created-project and DAP test helpers
  fixtures/
    debug_map_probe.c                  [new] debug-map record/round-trip fixture
    debugger/                          [new] source payloads copied into created projects

scripts/
  build.py                             [modified] compile new driver units
  architecture.edges                   [modified] reviewed ownership edges
  generate_vscode_grammar.py           [new] lexer vocabulary -> TextMate grammar

docs/
  architecture/
    debugger-roadmap.md                [new] this plan
    debugger-internals.md              [new later] authoritative map/DAP contract
    cli-and-project-workflow.md        [modified] implementation status
  guides/
    debugging.md                       [new later] user-facing debugging guide

.github/workflows/driver-regression.yml [modified] debugger test prerequisites
```

The adapter reads the public debug-map records and the internal source stamp
accessor in [source_stamp.h](../../compiler/src/debug/source_stamp.h). Host files never
interpret Meo types; they only spawn processes and own pipes/signals.
`driver/debug/` owns DAP presentation policy. Runtime introspection is added
only in the later ownership/logical-stack milestones, not as a first-MVP
dependency.

Generated project artifacts remain outside source control:

```text
cli_app/
  build/
    cli_app[.exe]                      normal build
    debug/
      cli_app[.exe]                    debug build
      cli_app.meodbg.json              compiler-owned debug map
```

## Milestone 0 — Retire the engine and packaging risks (complete)

**Completed 2026-12-24.** The reproducer is
[tests/harness/debug_engine_probe.py](../../tests/harness/debug_engine_probe.py).
It creates a real project with `meo create cli m0_probe`, replaces the starter
source with a two-function program, emits C, compiles that C with `-g -O0`,
starts LLDB DAP over stdio, sets one breakpoint in the generated C, checks the
top frame and a local, continues, and verifies process exit. This is an engine
spike, not Meo source debugging.

### Results

| Host | Compiler | LLDB DAP | Breakpoint/frame result |
| --- | --- | --- | --- |
| Windows x64 | Clang 23.1.5, MinGW-w64 target | LLDB DAP 23.1.5 from the local LLVM bundle | PASS at generated `spike.c:4198`; top frame `meo_f_6d305f70726f62652e616464_2`; raw local `meo_v_765f73756d=3`; 11 locals entries; exit 0 |
| WSL/Linux x64 | Ubuntu Clang 21.1.8 | Ubuntu LLDB DAP 21.1.8, extracted from `lldb-21`, `liblldb-21` and `python3-lldb-21` packages under `/tmp` because sudo was unavailable | PASS at `spike.c:4198` with the same generated frame/local names and value; exit 0 |
| macOS arm64 | Apple Clang 21.0.0 | Xcode `lldb-dap` 21.0.0 (`lldb-2103.0.34.407`) | PASS at `spike.c:4198` with the same generated frame/local names and value; exit 0 after the debug-artifact fixes below |

The probe also established three integration facts:

1. LLDB 23.1.5 sends `initialized` after the `launch` request; it delays the
   launch response until `configurationDone`. A client must send the
   configuration requests after `initialized` and must not wait for the launch
   response first. LLDB 21.1.8 behaved with the same ordering in this probe.
2. The generated C names are opaque even in a native frame and variable view:
   `meo_f_6d305f70726f62652e616464_2` and `meo_v_765f73756d`, not `add` and
   `v_sum`. This confirms that the compiler-owned sidecar and adapter name
   mapping are required; source `#line` alone cannot provide a usable debugger.
3. Straight-line generated C is already debuggable after compiling with
   `-g -O0`; no code-emitter change was required for this engine-only spike.

### macOS debug-artifact findings

- Apple Clang's normal one-shot compile left the debug map pointing at a
  temporary object file that had been removed. LLDB saw no line table and the
  breakpoint was unverified. Compiling to a retained `spike.o`, linking it, and
  running `dsymutil` produced a loadable `spike.dSYM` with generated-C line
  information.
- On this SSH host developer mode is disabled. LLDB DAP failed launch with
  `process exited with status -1` and `cannot get permission to debug
  processes`. Ad-hoc signing the probe with a
  `com.apple.security.get-task-allow` entitlement allowed the same session to
  pass. Real macOS users normally have Xcode/developer mode enabled; the debug
  profile must still account for headless CI and unsigned debug artifacts.

### Provisioning decision

- **Windows:** bundle LLDB DAP in the existing full/debug LLVM toolchain
  installation, not in a future minimal runtime-only distribution. The MSYS2
  `mingw-w64-x86_64-lldb` package is a direct addition to the current Clang/LLD
  bundle (12.78 MB compressed, 37.08 MB installed at the reviewed version
  23.1.8-2), with most large LLVM dependencies already present. The local
  development bundle used 23.1.5 and passed. Phase 13.5 separately verified
  the pinned package beside `clang.exe` in an extracted full archive.
- **Linux/WSL:** do not bundle LLDB by default. Discover a host `lldb-dap`
  matching the selected Clang where possible, and report it as a debugger
  prerequisite. The probe used extracted Ubuntu LLDB 21.1.8 packages without a
  system installation; normal setup should use the distribution package
  manager.
- **macOS:** use the Xcode-provided LLDB DAP (`xcrun --find lldb-dap`), do not
  ship another copy. The debug profile must preserve or generate a dSYM; for
  unsigned/headless debug artifacts it must apply the debug entitlement or
  report the developer-mode requirement clearly.

Phase 13.5 implements this decision. The Windows full package stages the
pinned adapter, LLDB server, transitive DLLs and notices. The compiler-only
profile excludes LLDB. VS Code asks `meo debug --adapter-path` for the
selected executable. See [installation](../guides/installation.md#debugger-prerequisites)
and the [archive checks](../roadmap.md#135--make-the-debugger-available-after-installation).

Phase 13.15 tests the packaged adapter. The Windows driver defaults to the
native process plugin (`LLDB_USE_LLDB_SERVER=0`) when spawning LLDB DAP,
leaves an explicit setting intact and restores its environment before
starting the pumps. The pinned adapter's server path acknowledged detach
but terminated a stopped program before cleanup. The
[detach regression](../../tests/harness/debug_tasks_tests.py) now holds
a query and synchronization handle across disconnect on Windows, checks
the child's exit code and releases the handle even on failure. Every host
requires the program's ordered cancellation and zero-allocation receipt.
No ownership or target ABI changes are involved.

**Gate passed:** the same trivial generated program was breakpointed and
inspected with a scripted DAP session on Windows, WSL/Linux and macOS, and the
debugger provisioning paths are recorded above.

## Milestone 1 — Add an explicit debug profile (complete)

Implement `meo build --debug` and the shared build-profile contract.

Required plumbing:

- add a profile (`normal` / `debug`) to the host-independent package request
  and plan in [package_plan.h](../../driver/common/package_plan.h);
- propagate it through the package builder and the Linux, Windows and macOS
  build callbacks;
- make Clang executable commands add `-g -O0` only for debug builds;
- publish debug output separately, initially:
  ```text
  build/debug/<name>[.exe]
  ```
- retain the existing default artifact and its behavior;
- preserve atomic publication, lock serialization and failed-build
  preservation for the debug artifact;
- refuse debug builds on a backend that cannot satisfy the profile.

Do not implement this as a hidden environment variable or by appending flags to
a global command string. The profile must be visible in plans and callback
signatures so tests can verify it.

Tests must use the required workflow:

1. `meo create cli <name>`;
2. request a debug build;
3. verify a separate artifact exists and the normal artifact is unchanged;
4. run the debug artifact and compare output/exit behavior;
5. force a build failure and verify the previous executable is preserved.

**Gate:** `meo build --debug` works on Windows and WSL and the created CLI
project continues to run unchanged. `meo run` still uses the normal profile.

**Completed 2026-12-24.** The debug profile is now part of
`MeoPackageRequest`/`MeoPackagePlan` and reaches Linux, Windows and macOS
package builders and Clang command construction. Windows, Linux and macOS
commands add `-g -O0` only for debug builds. Debug applications publish to
`build/debug/<name>[.exe]`; the normal `build/<name>` path, `meo run` and
existing package lock/publication behavior are unchanged. Debug library
packages are rejected clearly because their bundle publishing path is not
part of this profile yet.

The required created-project regression in
[driver_commands_tests.py](../../tests/harness/driver_commands_tests.py) now
checks the separated artifact, unchanged normal build, expanded DWARF
sections where an objdump is available, runtime behavior, failed-build
preservation and library rejection. The low-level Linux and Windows toolchain
probes also assert the exact debug flags. The Apple Clang command path builds
and runs the debug artifact on macOS; preserving a published dSYM there remains
part of the source-location milestone.

## Milestone 2 — Define compiler-owned debug locations (complete)

Create a versioned source-map contract before emitting `#line` everywhere.

The map must identify:

- format version, compiler version/identity and source root convention;
- canonical source file IDs/paths and their encoding;
- user functions: qualified display name, generic origin and specialization
  arguments/identity, generated C symbol;
- statement records: Meo source range and the generated C interval or
  statement identifier it produced;
- locals/parameters: Meo name, type, ownership role, generated C name and
  lexical scope, where known;
- explicit `synthetic` markers for cleanup, checks, dispatch and runtime
  support so consumers can hide them.

Use original statement/source ranges as authority. Do not derive locations by
searching generated C text.

Recommended first schema: deterministic JSON sidecar next to the debug
artifact, for example `build/debug/<name>.meodbg.json`. A compact schema can
replace it after measurement; the version and semantic fields must remain.
Write it through the same staged/atomic publication path as the executable.

**Completed 2026-12-24.** The version-1 contract is implemented in
[compiler/include/meo_debug_map.h](../../compiler/include/meo_debug_map.h).
`compiler/src/debug/` owns the map model, clone/append validation, deterministic
JSON writer and strict JSON reader. The contract carries compiler identity and
standard-library revision, source-root convention, canonical source records,
qualified/C function identities, generic origin and specialization arguments,
source ranges, optional generated-C line ranges, local/parameter metadata
(including ownership role and optional lexical scope) and explicit synthetic
markers. Invalid references, ranges, ownership values, versions, malformed
JSON and truncated input are rejected.

The contract is exercised by
[debug_map_tests.py](../../tests/harness/debug_map_tests.py) and
[debug_map_probe.c](../../tests/fixtures/debug_map_probe.c), including
deterministic round-trip output, escaping, generic/locals/statements coverage
and malformed-input rejection. It is registered in the quick tier and passes
on Windows and WSL/Linux; the Linux run also passed under ASan/UBSan.

## Milestone 3 — Emit and validate the native line table (complete)

Add emitter helpers around the existing statement/control-flow emitters:

- at each real user statement boundary emit a `#line <meo-line> "<meo-path>"`
  mapping;
- emit function entry location at the declaration or first executable
  statement, consistently with the line table tests;
- reset to the generated C file's physical line before emitting generated
  helpers, cleanup, validation, dispatch and runtime text;
- never attribute a generated helper block to a nearby user line;
- account for physical generated line numbers and both `\` and `/` path
  separators on Windows.

The simplest safe implementation is a line-tracking output wrapper plus paired
`emit_c_debug_begin`/`emit_c_debug_end` calls. `EmitCContext.current_statement`
and the runtime `meo_source_line` updates are useful anchors, but every direct
emission point in the lowering files must be audited. Do not leave `#line`
active after a statement and accidentally tag hundreds of generated lines.

The native line table may carry only file/line (and sometimes column). The
sidecar map carries the richer truth. Test both:

- compare map records against emitted C directives;
- run `llvm-dwarfdump --debug-line` (or the backend equivalent) and assert
  selected addresses map to expected `.meo` file/line pairs;
- assert generated helper addresses do not claim a user source line;
- test spaces, Unicode, relative/absolute and Windows path spelling;
- verify repeated compilation yields identical maps.

Start with one straight-line function plus a call, branch and loop. Extend to
switch, try/catch/finally, closures, constructors, generic specializations and
generated cleanup one at a time.

**Gate:** setting a line breakpoint through LLDB at a Meo statement stops at
that statement for a simple program on WSL, then Windows.

**Completed 2026-12-24 on Windows x64, WSL/Linux and macOS arm64
(experimental).** The debug profile writes `build/debug/<name>.meodbg.json`
through a temporary file and publishes it only after the executable is built.
Failed debug builds preserve the previous map and remove temporary map files.
The emitted map carries compiler/source metadata, lowered functions with source
ranges and generic identity, user statements with generated-C line intervals,
and emitted local/parameter records with type, ownership role, C name,
parameter flag and declaration scope.

[emit_c_debug.c](../../compiler/src/codegen/c/emit_c_debug.c) writes typed
markers while lowering into temporary function bodies. During final assembly
those markers become `#line` directives with the final generated-C physical
line count. Every generated C line belonging to a user statement is preceded
by that statement's user line, so multi-line statement lowering cannot leak
successive pseudo source lines. Generated text returns to the generated source
after each statement and at function exit; function entry is represented by
the first executable statement. Directives use the canonical source path from
the map, with Windows separators normalized to forward slashes for LLDB. The
map captures exact generated line ranges from the same marker translation
rather than searching C text.

[debug_locations_tests.py](../../tests/harness/debug_locations_tests.py) creates
real `meo create cli` projects under a path containing spaces and Unicode. It
checks repeated debug builds produce identical maps, failed builds preserve the
previous map, locals and parameters round-trip, and decoded DWARF lines contain
the expected project lines without out-of-range user lines. It drives LLDB DAP
to stop at `main.meo:5` on Windows, WSL/Linux and macOS.

[m3_matrix.meo](../../tests/fixtures/debugger/m3_matrix.meo) adds map and native
line-table coverage for while loops, switch arms, try/catch/finally, throw,
closures, a constructor/method and a generic specialization. Closure functions
are emitted with the synthetic marker; generated cleanup stays in the
generated-C line space outside statement ranges.

On macOS, Apple Clang's temporary dSYM is published beside the debug executable
as `build/debug/<name>.dSYM` using the executable basename for its DWARF
member, with the previous dSYM backed up and restored if publication fails.
The noninteractive SSH validation uses the documented ad-hoc get-task-allow
signing step so LLDB DAP verifies and stops at the Meo source breakpoint.

## Milestone 4 — Implement `meo debug --dap` (complete)

Add an explicit debug command, not a hidden flag on `run`.

Required behavior:

- resolve and build the application project in the debug profile;
- launch the debugger adapter with the built executable and original caller
  working directory, environment and program arguments after `--`;
- keep DAP stdout protocol-clean; compiler output and logging go elsewhere;
- terminate child processes and debugger cleanly on normal exit, adapter exit
  and user cancellation;
- report clear errors for no project, library package, unsupported backend,
  failed debug build, missing debugger and missing map.

Start with Windows and WSL/Linux x64. Use the bundled/provisioned LLDB DAP if
the Milestone 0 spike succeeds; keep the adapter boundary capable of a
GDB-DAP fallback for a C backend that provides DWARF but not LLDB. macOS comes
after the protocol and build-profile behavior are proven, using the debugger
available on that host.

Add a headless DAP test harness that creates a CLI project with `meo create`,
starts the debug command, speaks initialize/launch/setBreakpoints/configurationDone/
continue and asserts stopped/stackTrace/exit behavior. Do not require the VS
Code UI to test the adapter.

**Gate:** a scripted DAP session can set a source breakpoint, reach it, get the
correct source line, continue and observe program exit. This is the first
usable debugger milestone even before VS Code integration.

**Completed 2026-12-24 on Windows x64, WSL/Linux and macOS arm64
(experimental).**
`meo debug --dap [-- program arguments...]` resolves the nearest project manifest, validates that
it is an application package, builds through the normal package plan in the
debug profile, and requires both the debug executable and its `.meodbg.json`
sidecar. It then discovers the adapter and forwards the DAP session over
stdin/stdout without mixing compiler output into the protocol stream.

Client `launch` requests are rewritten from the compiler-owned debug plan:
`program` becomes the built executable, `cwd` is the caller's original working
directory, and `args` are the arguments after `--`; caller-supplied conflicting
launch fields do not override these values. Compiler-side output remains on
stderr while adapter responses inherit stdout directly.

Linux uses host `lldb-dap` discovery from `PATH` (with `MEO_LLDB_DAP` override);
Windows discovers the bundled `llvm/bin/lldb-dap.exe` similarly, and macOS
checks active Xcode via `xcrun --find lldb-dap` before `PATH`. Missing
project, library package, missing debugger, and failed debug build produce
clear nonzero failures with clean stdout. The adapter and forwarding worker
are reaped after normal adapter exit. After forwarding a disconnect request,
the bridge closes the adapter input and drains its response before cleanup.
macOS resolves editor path aliases against the source map. The bridge hides
location events for the exact breakpoint ID returned by its internal
exception-hook request.

[debug_dap_tests.py](../../tests/harness/debug_dap_tests.py) creates a real
`meo create cli` project, launches `meo debug --dap`, and drives initialize,
launch, setBreakpoints, configurationDone, stopped, stackTrace, continue,
exited and disconnect. The launched program verifies two forwarded arguments
and a marker file in the original caller cwd, then exits with status 7. The
test passes on Windows, WSL/Linux and macOS arm64. Before launching the adapter
on macOS, `meo debug --dap` ad-hoc signs the debug executable with a temporary
`com.apple.security.get-task-allow` entitlement so noninteractive SSH can
verify source breakpoints; normal builds are unchanged.

## Milestone 5 — Make frames and locals readable (complete)

Native symbols alone are insufficient because generated identifiers are
hex-encoded. Add a Meo-aware presentation layer using the sidecar map.

Support, in order:

1. function display names, owner/type prefix and generic specialization
   identity in stack frames;
2. hiding generated helper frames and synthetic statements by default;
3. arguments and in-scope locals with original Meo names and types;
4. primitive values, booleans, enum/flags and nullable primitives;
5. strings using an explicit length/encoding-safe view; and
6. simple class/struct fields only after ownership lifetime rules are clear.

The first implementation may be a DAP response translator or LLDB formatters.
Whichever is selected, the sidecar remains the source of truth; do not parse
hex-encoded names back into English names.

Read-only inspection must not allocate through user allocators, invoke user
code, mutate source line slots or retain references. Show expired/absent weak
handles as such rather than promoting them.

**Gate:** a paused frame shows meaningful Meo function names and scalar
arguments/locals; generated temporaries are hidden unless a debug switch asks
for raw C details.

**Complete — validated 2026-12-24.** The DAP
response path is now a translator over the sidecar:
[debug_view.c](../../driver/debug/debug_view.c) and
[json.c](../../driver/common/json.c) rewrite adapter responses after the
adapter output pipe. Frames use qualified Meo names, generic arguments are
shown with the function specialization, and frames without a sidecar function
are removed. The top Meo frame initially selects the sidecar function; variables
matching its mapped C names receive their original Meo names and types.
Generated temporaries and LLVM runtime frames are hidden. Primitive scalars
and booleans display as Meo values. Enum and flags locals display a typed
numeric value (for example `Color(2)` or `Permission(3)`) using the sidecar
type.

LLDB enumerates native locals before the adapter can filter them.
During a mapped debug build, [lowering](../../compiler/src/codegen/c/emit_c_lowering.h)
uses Clang's `nodebug` attribute on generated expression temporaries,
cleanup marks, weak cleanup records and strong owner records. This leaves
the declarations and cleanup operations in the program. Source bindings,
receivers, exception storage and the ownership snapshot keep their debug
information. Set `MEO_DEBUG_RAW_C=1` before `meo debug` to keep the
generated locals in debug information and bypass Meo translation.
Release code generation is unchanged.

Each `scopes` request binds its Locals handle to the selected frame and
source offset. Concurrent requests retain their own frame association.
Nullable primitive locals and strings trigger internal DAP `variables`
queries for the adapter's child values; the view now presents `null` or the
inner primitive value. String presentation uses an internal DAP `readMemory`
query bounded by the declared byte length and a 4,096-byte preview limit.
Valid UTF-8 is shown with explicit byte length and invalid/non-printable bytes
fall back to escaped byte form. The internal request writes are serialized
with client request writes. Simple struct fields are emitted in each local
record as sidecar metadata (`name`, generated `c_name`, type and ownership);
expanding a simple aggregate translates child fields from those records
without decoding hex names. Generated helper functions without user
statements are marked synthetic and hidden from the default view; user
closure bodies remain visible so `stepIn` can enter them. The raw-C switch
bypasses that presentation. Dedicated statement-level synthetic markers for
generated cleanup remain deferred.

[debug_view_tests.py](../../tests/harness/debug_view_tests.py) creates a real
CLI project and checks the paused frame stack and Locals response, including
parameters, a local, a boolean, enum/flags values, nullable primitives,
length-annotated UTF-8 strings (including a non-ASCII string), simple
sidecar-backed struct fields (`Pair.v_x`, `Pair.v_y`) and the raw-C switch. It
passes on Windows, WSL/Linux and macOS arm64, including Locals for a selected
non-top frame. Milestone 5 is complete; Milestone 6 defines stepping policy.

## Milestone 6 — Define and verify stepping semantics (complete)

C-level stepping is not automatically Meo-level stepping. Cleanup `goto`s,
expanded conditions, short-circuit expressions, generated copy operations and
exception bookkeeping can create multiple C locations for one source
statement.

Define the policy:

- breakpoints bind to the executable source line chosen for the statement;
- step over advances to the next source-visible statement and does not stop in
  synthetic cleanup/validation;
- step into enters the next user function (and optionally the standard library
  when its source map is available);
- step out returns to the caller's next source-visible statement;
- a generated/synthetic frame may appear only in raw-C mode;
- uncaught runtime faults remain distinguishable from catchable Meo
  exceptions.

Build a fixture matrix rather than patching observed mismatches ad hoc:
if/else, while, for-in, switch arm boundaries, break/continue, short-circuit
conditions, try/catch/finally, throw/rethrow, nested calls, constructors,
closures, methods/interfaces, generic specializations and cleanup after
errors. For each, record expected stop lines and stack names.

**Gate:** the fixture matrix passes through the headless DAP test on Windows
and WSL. Any construct not yet mapped is documented as unsupported rather than
allowed to step into generated code silently.

**Complete — stepping policy validated 2026-12-24.** The DAP view
now observes `next`, `stepIn` and `stepOut` requests and holds adapter `step`
stops while it queries the raw top frame. A stop is accepted only when its
source path and line lie in a non-synthetic sidecar statement range. Hidden
generated validation/cleanup stops are automatically stepped over; a
`stepOut` stop on the caller's call line is advanced to the caller's next
source statement. Source paths are compared with normalized separators and
Windows case folding. Method calls, generic specializations, closures, switch
arms, try/finally, repeated loop-iteration stops, short-circuit expressions,
for-in iteration, interface dispatch, and stepping out of catch-handler/
finally/outer-catch cleanup are covered by
[debug_stepping_tests.py](../../tests/harness/debug_stepping_tests.py). The
second fixture is
[m6_remaining_matrix.meo](../../tests/fixtures/debugger/m6_remaining_matrix.meo).
The sidecar now publishes top-level `handlers` records (`function_id`,
`source_id`, `kind`, protected `try` range and handler body range) for every
catch and finally body. The [stepping harness](../../tests/harness/debug_stepping_tests.py) checks
the emitted ranges against real projects and expected source stops.

### Synchronous stepping (13.9)

The adapter matches a compiled throw or rethrow against the visible source
location. For each mapped frame in the returned stack, it selects handlers
by function, file and protected range. It merges the landing lines with
each file’s saved user breakpoints. A redirected step waits for verified
breakpoints before continuing. The adapter restores the saved sets before
reporting a stop or a rejected resume. A pause keeps its reason. When LLDB
supplies breakpoint IDs, an unrelated breakpoint keeps its reason too.
Disconnect sends restoration requests before forwarding disconnect. Delivery
cannot be guaranteed after a transport failure.

The sidecar’s optional `stamp` records a 64-bit fingerprint of each source’s
compiled bytes. It detects ordinary edits, including line ending changes.
It does not authenticate artifacts. Missing or mismatched stamps require a
rebuild for source locations. When different statements in a frame start
on one line, the adapter reports the exact location as unavailable. Separate
the statements onto different lines for line breakpoints. The Meo adapter
declines source breakpoint conditions, hit counts and logpoints. It never
passes these expressions to LLDB for evaluation.

The three-file regression follows a throw through a caller’s catch and a
rethrow through the outer catch and finally. It checks nested loop exits,
switch arms without fallthrough, a callback’s captured integer and the
cleanup trace against `meo run`. A checked arithmetic fault reaches the
user `finally` before exiting with status 1 and the integer arithmetic
diagnostic. Constructors and specialized generics have source frames.
Generated cleanup stays hidden. V1 forbids user destructors, general
operator overloading is deferred. Labeled jumps use the same compiled source
spans and stepping policy as ordinary loop exits. The headless debugger
test steps through a switch inside a labeled `while` and through a nested
loop inside a labeled `for-in`. It compares both finalizer executions and
the final output with an uninterrupted run and waits for adapter shutdown.
The installed Windows VS Code test steps from a named break in the inner
loop to the first statement after the outer loop.

## Milestone 7 — Exception debugging (complete)

Reuse the existing throw/await trace model so debugger displays and printed
exception diagnostics agree.

Add:

- stop-on-throw and stop-on-uncaught-exception modes;
- mapping runtime throw boundaries to the active Meo statement;
- readable exception type and message where safe;
- original throw frame chain, including awaiting/task origin where the runtime
  already records it.

Do not assume native C unwinding is the complete Meo stack. `setjmp`/`longjmp`
and runtime cleanup frames have different meanings. For synchronous code the
native stack should agree with runtime frames; add cross-checks for both.

**Gate:** caught and uncaught ordinary exceptions stop with the same source
origin that the existing runtime trace reports; no object is released or
retained merely because the debugger stopped.

**Complete — synchronous ordinary-exception slice validated 2026-12-24.**
The sidecar now
publishes a top-level `throws` array (`function_id`, `source_id`, `kind`,
`begin`, `end`) for every `throw` and `rethrow` statement. The stepping
harness asserts emitted throw/rethrow sites, including nested rethrow chains.
The DAP `initialize` response advertises a `meo-throw` exception filter.
While enabled, `setBreakpoints` requests are rewritten to include sidecar
throw/rethrow lines. A headless probe stops at the throwing statement
`fail:8`; without the filter, the runtime uncaught diagnostic reports the same
`main.meo:8` origin and the `fail`/`main` frame chain. Throw-site records now
carry `exception_type`; the stopped event is reclassified as
`reason: "exception"` with `text: "Boom"` and a Meo description when the
stopped frame is a known throw site. The `meo-uncaught` filter is now
advertised: it stops an uncaught throw as an
exception, while a caught throw is classified from handler ranges and
automatically continued.
The probe now also cross-checks native frame chains against the runtime trace
origin: caught and uncaught throws stop at the same `fail:8` throw site, with
`fail`/`main` frames at the matching caller lines; enabling only
`meo-uncaught` suppresses the caught throw while `meo-throw` still stops it.
The DAP view also answers `exceptionInfo` for the last exception stop with
`exceptionId`/`details.typeName` set to the sidecar exception type and a
description/message carrying `type at path:line` (for example `Boom at ...:8`).
`details.stackTrace` lists readable Meo frame names with source lines; this
native chain is asserted to agree with the uncaught runtime trace in the
probe. A lifetime-gate probe stops at a caught throw, continues, and verifies
the catch/finally message runs exactly once with exit 0, so the pause neither
skips nor duplicates user cleanup. On awaited task failure the runtime
delivery hook records the logical await origin; `exceptionInfo` carries it in
`details.stackTrace` as `awaited by main (...:11)` alongside the original task
throw frame and message. Debug-profile project builds now enable the
`MEO_RUNTIME_VALIDATE` allocation ledger; the lifetime probe allocates a
managed `List<int64>` before a throw pause and still reports exactly-once
catch/finally cleanup with exit 0 and no ledger failure. The runtime hook also
emits the captured `MeoThrowTrace` separately from native frames: `exceptionInfo`
provides `details.runtimeTrace`, and `details.stackTrace` appends the runtime
frames after the native/await chain. Awaited task delivery demonstrates the
divergence: the native/logical origin is the caller's await site while the
runtime trace preserves the original task throw frame.
Throw-site records now also carry payload field metadata (`name`, generated
`c_name`, `type`, ownership). A literal string `v_message` constructor argument
is recorded as a safe payload message and included in `exceptionInfo`
description/details.message. Generated throw helpers also copy dynamic
`v_message` bytes/length into the runtime exception record; a runtime debug
hook at record-ready time carries type/path/line and the dynamic message to
the DAP view. Both literal and non-literal values are included in
`exceptionInfo` at the throw stop, and uncaught diagnostics print `message:`.

## Milestone 8 — VS Code extension and discoverability

After the DAP server works independently:

### Phase 0 — Editor/CLI contract (complete)

- [x] Verify that `meo debug --dap` accepts a working directory at either the
  project root or the active source directory; parent discovery finds
  `meo.toml`.
- [x] Accept a VS Code-shaped full `initialize` and `launch` configuration;
  the CLI-owned program/cwd/args/env override remains authoritative.
- [x] Hide internal function-breakpoint responses from the client.
- [x] Exercise a source breakpoint, readable stack trace, continue/exit and
  disconnect termination through the
  [client-contract probe](../../tests/harness/debug_client_contract_tests.py).

### Phase 1 — Extension skeleton and language basics (complete)

- [x] Add the minimal VS Code extension under `editors/vscode`.
- [x] Add `.meo` language configuration for comments and brackets.
- [x] Generate the `source.meo` TextMate grammar from the lexer token
  vocabulary and add a freshness test.

### Phase 2 — CLI workflow commands (complete)

- [x] Add create/build/run/debug commands that invoke `meo`, not duplicated
  build policy.
- [x] Discover the nearest `meo.toml` from the active source file and report
  CLI output/exit status.

### Phase 3 — Debug configuration (complete)

- [x] Add a `meo` launch configuration type that starts `meo debug --dap`
  with the resolved project working directory and compiler path.
- [x] Test source breakpoints, continue/exit, exception filters and
  missing-compiler/LLDB errors.

### Phase 4 — Status and error surface (complete)

- [x] Add an output channel and actionable messages for missing `meo`, LLDB,
  an active file outside a project, and CLI-reported unsupported targets.

### Phase 5 — Packaging and acceptance (complete)

- [x] Produce and install a `.vsix`, exercise the extension-host workflow and
  document editor setup.
- [x] Validate Windows, WSL/Linux and experimental macOS as applicable, plus
  architecture, docs and distribution checks.

LSP is separate work. Reuse the analysis API for diagnostics, go-to-definition
and hover later; do not block the debugger on the language server. The
[language server architecture and implementation plan](lsp-roadmap.md) now
records its boundaries, scope and delivery order.

**Gate:** a user can install the extension, open a created CLI project, set a
breakpoint in the editor, launch the debugger and stop on a Meo line without
editing generated C.

**Debugger host acceptance passed on all three hosts in 13.11A.**
The installed `meo-lang.meo@0.1.0` VSIX stopped in `editor_host.touch`,
showed exception-frame values and weak state above 32 controls, read
`w_badge?.v_number` in Watch and hover, stepped and terminated.
The hosts were Windows x64, native Linux VS Code under WSLg x64 and
experimental macOS arm64.

## Later milestones

### Read-only debugger hover and watch

Editor hover uses static LSP information. While paused, Variables, Watch
and debug hover use the selected DAP frame and the same Meo value renderer.
[The view](../../driver/debug/debug_view.c) issues session-unique handles
for each pause. A resume, invalidation, new stop or disconnect invalidates
them. Responses are matched by request sequence and generation, including
the child and memory reads used for previews. A new stack trace is required
after invalidation. A local becomes visible after its declaration through
the end of the enclosing statement sequence. Parameters and captures are
available at entry. The adapter uses the mapped source line and rejects
unresolved locations.

[The path parser](../../driver/debug/debug_evaluate.c) validates a local or
parameter and up to six fields against the compiler's bounded field table.
Nested names are relative to the local. For a member of an erased embedded
object the sidecar records the concrete generated C tag before the generated
member name, separated by `:`. The adapter checks both identifiers, then
checks each pointer parent for null before continuing. Only compiler-derived
accesses reach LLDB. Calls, getters, assignments, operators, pointer syntax
and arbitrary expressions remain unavailable. See [ownership inspection](#ownership-aware-inspection)
for optional and weak paths. A missing read does not establish expiration.

- Scalars, enums, flags, nullable primitives, strings and nullable strings
  share the Variables presentation. UTF-8 previews show the original byte
  count and mark truncation at a scalar boundary within 4,096 bytes.
- Expandable aggregates expose mapped fields. The adapter limits each
  result to 128 children and concurrent preview batches to 32. Input paths
  are limited to 512 bytes after trimming. References share the adapter's
  [pause budget](#read-budgets-and-invalidation).
- `s_items[1]` reads a strong local `List<int64>` only. Decimal indices are
  limited to 0–4095. The reader checks element width, count, capacity,
  storage and address arithmetic before reading one eight-byte element.
  Reserved slots are inaccessible. Other collection layouts are deferred.

[The project regression](../../tests/harness/debug_evaluate_tests.py)
compares Variables, Watch and hover, rejects stale and mutating requests,
and uses a test-only native allocator ledger around each stop. The program
must print `COUNTER=11` and exit with no outstanding allocations.
[The tracked adapter probe](../../tests/fixtures/debug_handlers_probe.c)
interrupts reads and verifies cleanup on disconnect and short responses.
[The installed extension test](../../tests/vscode/extension_host_test.js)
compares simultaneous hover and Watch responses with Variables.

### Advanced synchronous constructs

Extend source maps and frame presentation to constructors/destructors,
overloaded operators, generic specializations, callbacks and closures. Verify
that specialization frames show both the generic declaration origin and
concrete type arguments.

### Async tasks and isolates

Set `meo.debugTasks` in VS Code or start `meo debug --dap` with
`MEO_DEBUG_TASKS=1`. Launch a new session and stop at a Meo source
breakpoint. Expand **Variables → Meo tasks**. Native threads and the
ordinary Call Stack retain their usual meaning. The new scope cannot
select a task for execution or evaluate an expression on a parked stack.
Raw C mode bypasses it.

The [runtime](../../runtime/concurrency/task_runtime/01_meo_debug_task_runtime.inc)
uses the [observation rules](../language/async-runtime.md#debugger-observation).
It samples at existing statement boundaries in instrumented task programs.
Each root task's process-unique ID identifies its isolate. Other rows show
their spawning parent, wait target or wait kind, readiness and cancellation
state. A child isolate is represented by a parent-owned proxy until collection.
Select a source stop in the child to see its local tasks. No child stack
or remote heap is traversed. Native pauses may affect wall-clock timing.

Expand **[more]** to request another page of tasks, frames, locals,
fields or collection entries. The page size is 16. A stop on the child
isolate is required to read its parked frames. Mapped frames of the running
task can also expose live slots in this scope. Ordinary Locals and Watch
keep their separate mappings and expression limits. A completed or cancelled
task exposes no saved stack. The last terminal notice retains only IDs
and state.

#### Parked storage and lifetime

The opt-in [runtime index](../../runtime/concurrency/task_runtime/00_meo_task_runtime.inc)
links existing tasks without allocating a second set of owners. Queue,
park, resume, cancellation and retirement update the affected row. The
current statement publishes a versioned 21-word descriptor. Four words
locate the two immutable graph tables and specify their record counts.
Exception frames link to callers by depth, skipping internal handlers.
An existing implicit poll can precede the next mapped statement.
Unproven storage stays unavailable.

[Compiler instrumentation](../../compiler/src/codegen/c/emit_c_debug.c)
emits a four-word slot record per binding. It names the source-map local,
its address, the preceding live slot and a one-based graph node ID. The C
compiler computes storage sizes and field offsets. A mapped statement
selects the head for the current lexical scope. Loop tests restore their
own head on re-entry. These records use debug-only stack space. They
neither own nor copy the referenced values. The public ABI is unchanged.

The [adapter](../../driver/debug/task_snapshot.h) reads live slots only
while paused. It checks source stamps, frame depth,
local IDs, scope and storage representation. It can display numbers,
booleans, character codes, enums, nullable values, strings and structs.
Expand a long string to continue at the displayed byte offset. Each page
reads at most 4,096 bytes and advances by the number actually rendered, so
a UTF-8 scalar spanning two reads appears exactly once. Invalid bytes are
escaped. Managed values require a validated ownership registry from
the same pause and isolate. Strong roots, weak
controls and embedded parent links are checked before expanding fields.
An expired weak control shows `<expired>`. A missing proof shows
`<unavailable>`. Enabling task inspection enables registry validation in
instrumented task programs even when ordinary ownership display is off.

#### Task type graph

The [compiler](../../compiler/src/codegen/c/emit_c_task_graph.h) registers
a shape before visiting its children. Recursive fields can refer to that
same shape. The [private record format](../../compiler/src/debug/task_layout.h)
uses seven words per node and eight per edge. Shapes describe storage,
nullable payloads, concrete type tags and ranges of children. Each child
records its name, type, ownership and target-computed offset. A page
follows only the requested edges. The six-level and 128-field limits of
the legacy expression sidecar do not apply to this graph.

- Lists check their count, capacity, storage stride and weak entry links.
  Nested collections use the same child lookup as scalar elements.
- Maps and sets use the live insertion-order array. A map row expands into
  `key` and `value`. Sets show each element directly. The adapter checks
  the concrete map descriptor, entry size, index, construction state,
  embedded parent and weak back-links. It never hashes or compares keys.
- A callable's control must resolve to a live target. A matching generated
  environment tag is required to expand captures. Embedded callables must
  also match the owner's environment slot. Free functions and ordinary
  bound methods expose no capture storage. Inspection never invokes them.
- A validated `NativeResource` shows its open or closed state, ownership,
  parent and provider IDs, dependent count and view epoch. A provider must
  be a live sibling resource. The debugger never follows or displays the
  native handle, calls a release operation or reads foreign storage.
  Borrowed native arguments and unrecognized layouts remain unavailable.

#### Read budgets and invalidation

The adapter keeps up to eight native-frame descriptors per pause. It
issues at most 128 memory requests per task page, retaining up to 128 KiB
of task read data. Adjacent records share a 512-byte window, or 4 KiB
for frames. An unreadable window can be retried at the exact requested
range. Partial or inconsistent records fail the request. Source text and
read windows expire with the page. Large ownership registries use the
separate [ownership path](#ownership-aware-inspection).

The [adapter](../../driver/debug/debug_view.c) indexes repeated handles
by their paused storage and path. IDs resolve directly within the current
pause. Handle and index capacity grows in powers of two within 32 MiB.
The adapter rejects an expansion when it cannot allocate the next block
or represent another DAP ID. An incomplete page rolls back unpublished
IDs and index entries. A published ID is never rebound to new storage.
Continue, a new stop, invalidation, exit and detach discard references.
These budgets leave task admission, scheduling and ownership unchanged.

Run [the lifecycle regression](../../tests/harness/debug_tasks_tests.py)
and [the page regression](../../tests/harness/debug_task_pages_tests.py)
with `--compiler` and optionally `--lldb-dap`. The first also accepts
`--profile` or `--compare` with an earlier 13.14 executable.

### Ownership-aware inspection

Set `MEO_DEBUG_OWNERSHIP=1` in the environment that starts the debugger
and target. Leave it unset for ordinary debugging. This is an inspection
option, with no change to [Meo ownership rules](../language/ownership.md).
`MEO_DEBUG_RAW_C` bypasses Meo presentation.

The [runtime](../../runtime/memory/object_runtime/01_meo_object_runtime.inc)
uses its validation registries. Each isolate reserves 196 native-endian
64-bit words in validation builds. Before mapped statements the runtime
refreshes the export when enabled. Changes to registration, parent links or
subtree validity invalidate it. The target does no extra heap allocation for
the snapshot. The debugger never calls a target function, acquires a weak
control or stores a managed reference in the target.

The first four words contain a version tag and counts of live objects,
weak controls and weak collection entries. These are live counts, not
byte totals or peaks. Through 32 objects and 32 controls the export
contains the rows inline. Above either threshold the same export
describes the isolate's existing validation lists and native field offsets.

On a stack request the [adapter](../../driver/debug/debug_view.c) reads
the export from the first mapped frame. Small registries are validated
inline. For larger ones it retains a 120-byte descriptor including counts
and registry offsets. A stack, scope summary or scalar read does not walk
either list. Variables containing managed references, Watch and hover can
each trigger the first full walk, even before the user opens Locals.
An editor that opens Locals automatically may trigger the walk immediately.

The debugger defers the original response. Each in-flight walk can use
four 1 KiB aligned windows in a FIFO cache (4,136 bytes including metadata
on these hosts). Only validated registry links select records. Records
crossing a window boundary use an exact read. If LLDB reports an unreadable
window the adapter retries the record alone. If cache allocation fails,
the adapter uses exact reads throughout. Short, mismatched and malformed
replies never populate the cache. Raw window contents stay inside the
adapter and are discarded when the walk ends. The target allocates nothing
for the cache. Sparse heaps can require more bytes than exact reads.

The [adapter table](../../driver/debug/ownership_snapshot.h) checks lengths,
reverse links, pending state, termination, duplicate identities, parent
chains and both directions of weak links. It never follows a parent
address into target memory. Incomplete tables cannot authorize traversal
or establish expiry. Later lookups use binary search on the validated
table. Up to eight frame tables are cached per pause. Cancellation stops
a pending detail walk on reply. Resume, invalidation and disconnect retire
the generation and prevent stale replies from publishing. Outstanding
buffers are released on reply or session teardown.

The compiler records the actual `meo_frame_` member for parameters and
locals moved to exception storage. Locals requests fetch children of
`meo_exception_state` and filter by function and source scope. Evaluation
uses the same member mapping without evaluating user code. Missing
native debug information still prevents inspection.

Variables includes an `[isolate]` summary. DAP `meoOwnership` reports the
compiler role and `meoIsolate` on Locals carries the counts. A copied child
has a separate identity and parent. Native resources are opaque. Watch
and hover accept paths such as `this?.v_x` and `w_leaf?.v_x` after checking
the control and reverse link. An absent handle shows `null`. A registered
control whose target has been cleared shows `<expired>` and cannot be
traversed. Missing, foreign or incomplete records yield `<unavailable>`.
IDs are local to an isolate and a registration, never durable handles.

[The regression](../../tests/harness/debug_ownership_tests.py) runs a real
CLI project twice, comparing weak expiry, resource release order, allocator
events and the shutdown ledger with inspection disabled and enabled.
[The adapter probe](../../tests/fixtures/debug_handlers_probe.c) covers
malformed relationships, interrupted reads and allocation failure. The
paired project keeps 34 extra objects and weak controls live through an
exception and checks both ends of the registry.

### Postmortem/tracing fallback

For future TCC, embedded or bare-metal profiles without DWARF, consider opt-in
source-mapped tracepoints using the same sidecar schema. This is a separate
backend workstream, not a requirement for the Clang/LLDB MVP.

## Suggested delivery slices

| Slice | Deliverable | Primary proof |
| --- | --- | --- |
| 0 | LLDB DAP spike and provisioning decision | Engine debug of generated C |
| 1 | `build --debug`, separate artifact | Created-project debug build tests |
| 2 | Versioned debug map and canonical source IDs | Deterministic map fixtures |
| 3 | `#line` emission and DWARF line-table validation | Breakpoint line mapping |
| 4 | `meo debug --dap` launch path | Headless DAP session |
| 5 | Readable frames and scalar locals | DAP frame/variable assertions |
| 6 | Stepping policy across control flow | Stepping fixture matrix |
| 7 | Exception stops and trace agreement | Caught/uncaught tests |
| 8 | VS Code extension and syntax grammar | Editor breakpoint workflow |
| 9 (13.10) | Read-only hover/watch evaluation of scoped values, nested fields and checked list indices | Scripted and extension-host paused-value tests |
| 13.11 | Opt-in ownership and weak inspection | Paired project runs and registry validation |
| 13.11A | Larger registries and exception-frame locals | Paired runs and installed VSIX |
| 13.11B | Lazy registry reads and bounded caching | Five-stop profile, fault probes and installed VSIX |
| later | Tasks/isolates, other backends | Scoped design and tests |

## Verification principles

- Every user-facing milestone adds or updates a regression test that starts
  from `meo create cli <name>` as required by `AGENTS.md`.
- Keep the low-level emitter/source-map tests where raw generated C is the
  subject; they are required in addition to, not instead of, the CLI-project
  test.
- Run the lightweight tier after each slice and the relevant platform tests
  sequentially on Windows, WSL/Linux and macOS.
- Test failed debug build, failed map publication, missing debugger and
  malformed map; preserve the previous executable.
- Normal builds, package locking, failed-build preservation and allocation
  cleanup must remain unchanged. Debug sessions must not leak compiler-owned
  allocations across invocations.
- Record unsupported constructs and missing platform evidence explicitly.
- Debugger hover/watch evaluation is strictly read-only; rejected expressions
  and paused inspection must not alter target values, ownership or allocation.

## MVP definition of done

A developer can create a CLI project, compile it in the debug profile, launch
the debugger from VS Code, set a line breakpoint on ordinary synchronous Meo
code, step over/in/out, see a readable call stack and inspect primitive
arguments/locals, all on the chosen primary host, without exposing generated C
or breaking ownership/cleanup semantics.
