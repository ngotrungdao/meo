# Implementation and tooling

**Scope:** compiler structure, runtime fragments, builds, tests, and platform
work. This guide describes where to investigate, not a guarantee of
cross-platform support or memory safety.

## Design and status

- [Compiler, runtime, and tooling decisions](#15-compiler-runtime-and-tooling-decisions).
- [Implementation roadmap and portability follow-up](../roadmap.md#16-implementation-roadmap).
- [Runtime memory and verification](runtime.md#14-runtime-memory-and-verification).
- [Build, regression, focused tests, and ASan commands](../../README.md#build-on-windows).

## Source map

- [Compiler frontend](../../compiler/src/frontend),
  [semantic analysis](../../compiler/src/sema),
  [C code generation](../../compiler/src/codegen/c), and
  [command-line and package driver](../../compiler/src/driver).
- [Emitted runtime fragments](../../compiler/runtime),
  [compiler build script](../../scripts/build.py), and
  [shared compiler source lists](../../scripts/compiler_sources.py).
- [Regression harness](../../tests/harness/run.py),
  [allocation and cleanup probes](../../tests/harness/run_probes.py), and
  [ASan runner](../../tests/harness/run_asan_tests.py).

The primary build targets Windows; an experimental Linux driver supports source
files and local application packages. Native interoperability and other platform
backends still require platform-specific work and validation.
Allocation-failure and sanitizer tests are evidence, not formal proofs.

## 15. Compiler, runtime and tooling decisions

### 15.1 Required compiler backend: TCC, not LLVM

The designer selected **Tiny C Compiler (TCC)** in the original design. The language compiler generates C source (C99 as the baseline) and invokes TCC or its `libtcc` library to compile/link native code. Bundle TCC for both development and release; neither release builds nor normal execution require LLVM. The compiler must support compiling and running programs. Native executable output and shared-library/DLL output through the C ABI are intended capabilities, subject to platform and linking verification.

```text
Language source files
    -> lexer
    -> recursive-descent parser / AST
    -> name resolution and type checking
    -> ownership, lifetime and effect validation
    -> typed intermediate representation / cleanup lowering
    -> generated C99 + calls to runtime APIs
    -> Tiny C Compiler (TCC / libtcc)
    -> native executable or shared library (target permitting)
```

- TCC is the primary compilation backend in development and release. A separate LLVM backend is not selected. An alternative optimizing backend is not needed for V1 and would require a separate decision before adoption.
- Use a small native runtime and C-compatible interfaces. The earlier design discussed implementing the language compiler in C; C is the initial implementation direction, rather than introducing a required C++/LLVM dependency. Keep platform-specific runtime components behind a C interface.
- Handwritten recursive-descent parser, typed IR with explicit cleanup operations, generic monomorphization, native debug information where supported. These are internal engineering defaults, not extra syntax.
- Emit explicit checked arithmetic and safe conversions. Do not rely on undefined C signed overflow, unspecified argument evaluation order, uninitialized memory, or implementation-defined layout without target validation. Lower evaluation order, cleanup, exception paths and weak validation explicitly.
- Runtime APIs implement control blocks, embedded cleanup, allocation, channels, scheduling and platform operations. Precompile/bundle runtime pieces where necessary rather than expecting TCC to implement unsupported platform primitives or advanced optimizer features. TCC-specific architecture and OS support, native linking and debug capabilities must be tested; do not promise unverified target parity.
- Fast compile/run and small distribution are design goals. Generated native performance must be measured. Safety checks cannot be dropped merely because TCC has a simpler optimization pipeline.

### 15.2 Runtime and developer tools

- Start with the system allocator and heap class allocation. Keep isolate-local ownership bookkeeping non-atomic. Defer advanced allocator optimization, compact headers, stack allocation optimization, work stealing and aggressive optimizations until correctness and benchmarks justify them.
- Compiler-generated deterministic cleanup, stackful coroutines, isolates, C ABI, automatic scope unwinding and built-in memory verification.
- Incremental compilation/dependency tracking, TOML package manifests/versioned dependencies, Linux/Windows/macOS intended initially (subject to TCC/runtime feasibility); reduced embedded runtime profile later.
- All engineering defaults are subordinate to the original design. They do not authorize new syntax or a new ownership/concurrency mechanism.

