# Implementation status

> **Status:** current · **Authority:** current implementation status · **Owner:** language implementation

**Current entry point for implementation status.** The design documents
describe intended rules and limits; the compiler and tests establish current
behavior. See the [V1 specification guide](../language/specification.md) for
rule precedence and the [test inventory](../../tests/test_inventory.json) for
verification.
The latest stabilization candidate, its exact identity and unverified
exclusions are recorded in [stabilization verification](stabilization.md).

Vo4 is an experimental language compiled to C99 by a C compiler written in C.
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
- developer entry commands `vo4c create cli <name>` and `vo4c run` over the
  existing package build and publication path. Debug builds, `debug` and
  `check` commands and source-location metadata are not implemented yet.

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
