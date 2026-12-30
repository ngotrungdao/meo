# Implementation and tooling

> **Status:** current · **Authority:** current architecture · **Owner:** compiler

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
own layout and field checks for the [native boundary](../language/io-and-native.md).
Application types use [classes](../language/classes-and-modules.md).
The [migration guide](../guides/class-migration.md) covers result ownership,
copying and the standard package API changes.

**Scope:** compiler structure, runtime fragments, builds, tests, and platform
work. This guide describes where to investigate, not a guarantee of
cross-platform support or memory safety.

## Design and status

- [Compiler, runtime, and tooling decisions](#15-compiler-runtime-and-tooling-decisions).
- [Implementation roadmap and portability follow-up](../history/legacy-roadmap.md#16-implementation-roadmap).
- [Runtime memory and verification](runtime.md#14-runtime-memory-and-verification).
- [Installation, build and test commands](../guides/installation.md).

## Source map

- [Compiler frontend](../../compiler/src/frontend),
  [semantic analysis](../../compiler/src/sema),
  [C code generation](../../compiler/src/codegen/c), and
  [command-line and package driver](../../driver).
- [Emitted runtime fragments](../../runtime),
  [compiler build script](../../scripts/build.py), and
  [shared compiler source lists](../../scripts/compiler_sources.py).
- [Regression harness](../../tests/harness/run.py),
  [allocation and cleanup probes](../../tests/harness/run_probes.py), and
  [ASan runner](../../tests/harness/run_asan_tests.py).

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
The state-free call boundary is documented in
[analysis](../records/phase-11/phase-11-analysis.md). Resource decisions stay in
`ownership/sema_resource_flow.c` and do not depend on the C writer. Generated
runtime text is emitted from readable fragments; the backend stays a C
emitter separate from host process/path operations.

The driver now has one shared CLI spelling table and a host-independent
package build plan. The three hosts retain their path, lock, staging,
process and publication behavior. See
[driver infrastructure](../records/phase-11/phase-11-driver.md) and
[distribution](../records/phase-11/phase-11-distribution.md). The pre-11.15 layout narrative is
preserved as [historical migration notes](../history/compiler-layout-migration.md).

## 15. Compiler, runtime and tooling decisions

### 15.1 Current compiler backend: Clang/LLVM

The original design selected Tiny C Compiler (TCC), but the implementation has
moved to Clang/LLVM on Windows, Linux, and macOS. The language compiler still
lowers to C99; Clang compiles that generated C. Windows and Linux use LLD;
macOS uses its platform linker. The Windows distribution does not include
TinyCC. The test harnesses now use Clang/LLVM for their C probes too.

```text
Language source files
    -> lexer
    -> recursive-descent parser / AST
    -> name resolution and type checking
    -> ownership, lifetime and effect validation
    -> typed intermediate representation / cleanup lowering
    -> generated C99 + calls to runtime APIs
    -> Clang/LLVM toolchain
    -> native executable or shared library (target permitting)
```

- Clang/LLVM is the production C backend on Windows, Linux, and macOS; the language compiler does not yet emit LLVM IR directly. Linux and macOS remain experimental targets.
- Use a small native runtime and C-compatible interfaces. The earlier design discussed implementing the language compiler in C; C is the initial implementation direction, rather than introducing a required C++/LLVM dependency. Keep platform-specific runtime components behind a C interface.
- Handwritten recursive-descent parser, typed IR with explicit cleanup operations, generic monomorphization, native debug information where supported. These are internal engineering defaults, not extra syntax.
- Emit explicit checked arithmetic and safe conversions. Do not rely on undefined C signed overflow, unspecified argument evaluation order, uninitialized memory, or implementation-defined layout without target validation. Lower evaluation order, cleanup, exception paths and weak validation explicitly.
- Runtime APIs implement control blocks, embedded cleanup, allocation, channels, scheduling and platform operations. Keep platform-specific runtime components behind a C interface and verify each target's native linking and debug capabilities.
- Fast compile/run and a portable distribution are design goals. Generated native performance must be measured, and safety checks must not be dropped for backend convenience.

### 15.2 Runtime and developer tools

- Start with the system allocator and heap class allocation. Keep isolate-local ownership bookkeeping non-atomic. Defer advanced allocator optimization, compact headers, stack allocation optimization, work stealing and aggressive optimizations until correctness and benchmarks justify them.
- Compiler-generated deterministic cleanup, stackful coroutines, isolates, C ABI, automatic scope unwinding and built-in memory verification.
- Incremental compilation/dependency tracking, TOML package manifests/versioned dependencies, Linux/Windows/macOS intended initially (subject to target/runtime feasibility); reduced embedded runtime profile later.
- All engineering defaults are subordinate to the original design. They do not authorize new syntax or a new ownership/concurrency mechanism.
