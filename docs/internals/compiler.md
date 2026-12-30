# Compiler pipeline and source map

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

The [final evaluator](../../compiler/src/sema/sema_finals.c) resolves
module values through the existing function index and caches checked
values on invocation-owned declarations. An internal zero-argument body
retains ordinary import, reachability and type analysis. Scalar reads can
lower directly to literals. [Class constructor analysis](../../compiler/src/sema/sema_validation.c)
joins possible initialization states and marks permitted first writes.
Managed values reuse the normal owner and exception paths.

The [declaration parser](../../compiler/src/frontend/parser_declarations.c)
rejects ordinary Meo struct declarations. The compiler checks each
`record` for direct or nested use in a channel, C export or ordered
reply text row. Header-backed `extern "C" struct` declarations keep their
own layout and field checks for the [native boundary](../interop/README.md).
Application types use [classes](../language/classes.md).
The [migration guide](../guides/migration.md) covers result ownership,
copying and the standard package API changes.

**Scope:** compiler structure, runtime fragments, builds, tests, and platform
work. This guide describes where to investigate, not a guarantee of
cross-platform support or memory safety.

## Design and status

- [Semantic analysis](semantic-analysis.md) and [rule precedence](../language/principles.md).
- [Implementation roadmap](../roadmap.md) and [platform support](platforms.md).
- [Runtime memory and verification](runtime.md).
- [Installation, build and test commands](../getting-started/installation.md).

## Source map

Use the [rule and test map](semantic-analysis.md#rule-and-test-map) to trace an individual diagnostic.

- [Compiler frontend](../../compiler/src/frontend),
  [semantic analysis](../../compiler/src/sema),
  [C code generation](../../compiler/src/codegen/c), and
  [command-line and package driver](../../driver).
- [Emitted runtime fragments](../../runtime),
  [compiler build script](../../scripts/build.py), and
  [shared compiler source lists](../../scripts/compiler_sources.py).
- [Regression harness](../../tests/infrastructure/run.py),
  [allocation and cleanup probes](../../tests/compiler/probes/run_probes.py), and
  [ASan runner](../../tests/memory/allocations/run_asan_tests.py).

The primary verified host targets Windows x64; Linux x86-64/arm64 and macOS
arm64 have experimental driver paths and focused evidence. Native
interoperability and other platform backends still require platform-specific
work and validation.
Allocation-failure and sanitizer tests are evidence, not formal proofs.

## Current architecture

The compiler is organized by responsibility at the top level:

```text
compiler/
  include/           public compiler API (limits, source/project entry points,
                     reusable analysis API)
  src/core/          compilation coordinator/context, module loading,
                     reusable analysis and the embedded standard snapshot
  src/core/context/  per-invocation CompilerContext
  src/source/        source identity and byte ranges
  src/frontend/      lexer, parser and generic instance discovery
  src/sema/          validation, capabilities, specialization, types and flow
  src/symbols/       resolved lookup
  src/types/         type semantics and storage tags
  src/ownership/     resource-flow decisions independent of the C writer
  src/effects/       effect discovery and resolved-program projection
  src/lowering/      typed C lowering (bindings, statements, construction, ...)
  src/codegen/c/     C declarations, class layout/dispatch, runtime selection,
                     exports, and emitted ABI helpers
driver/
  cli/               platform entry points and shared option definitions
  common/            package plans/compile sequencing, manifests, lock logic,
                     source build, native symbols and CLI option table
  host/windows|linux|macos/
                     filesystem paths, locks, temporary files, native processes
  target/            target metadata and selection
  toolchain/         host compiler discovery and command construction
  native/            PE, ELF64 and Mach-O/archive inspection
runtime/
  memory, exceptions, collections, concurrency, async, platform/
                     readable fragments; generated headers sit with each family
scripts/             build, source lists, code generators, distribution manifest
tests/               test inventory, harnesses and fixtures
```

Each compiler invocation creates a fresh `CompilerContext`; its arena,
diagnostics and package/module bindings are not reused across invocations.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
