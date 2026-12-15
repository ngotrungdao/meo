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

## Driver layout

The driver is being organized around separate host, target, toolchain, and
native-format responsibilities:

```text
driver/
  cli/                 Command-line entry points
  common/              Shared package, symbol, and build coordination
  host/
    windows/           Windows filesystem, processes, and build integration
    linux/             Linux filesystem, processes, and build integration
  target/              Windows x86-64 and Linux x86-64/ARM64 target descriptions
  toolchain/           Host C-backend discovery and command construction
  native/
    archive/           Archive inspection
    elf64/             ELF64 inspection and verification
    pe-x64/            Current x86-64 PE inspection and verification
```

Only directories with existing implementations are created. Mach-O and targets
such as ESP32, Raspberry Pi Pico, Android, iOS, and macOS are future work, not
supported merely because they fit this layout. A compiler's host and output
target are separate choices; for example, an embedded target may have no OS or
dynamic loader and may require its board SDK.

This is an incremental reorganization, not a finished portability abstraction.
The CLI retains platform-specific argument handling, while source build
orchestration, loading, and path handling reside in the host implementations.
The archive parser delegates member inspection to the target; the existing
targets select ELF64 members matching their architecture. PE parsing is host-independent;
Windows performs DLL provider-name matching using its native path and encoding
APIs. Shared package code uses host-native path types: Windows keeps wide
paths and Linux keeps validated UTF-8 paths. Extract shared
interfaces only as their behavior is verified on existing hosts. Preserve
Windows Unicode paths, Linux snapshot and provider semantics, failure cleanup,
and existing executables on failed builds.
Package graph preparation, source and package build sequencing, generation
coordination, collision checking, and lockfile format and comparison are
shared; temporary file ownership, lockfile filesystem operations, output
publication, and native process execution remain host-specific. Linux source
loading, native validation, generated-file publication, and backend invocation
live under the Linux host implementation.

The existing target descriptions identify OS, CPU, ABI, executable image format
and suffix, and select native-library and object inspection and native executable
verification where implemented. Linux source and package builds can select
`linux-x86_64` or `linux-arm64` with `--target`; the compiler's build
architecture remains the default. Cross-target builds require a separately
configured matching C backend and sysroot. Toolchain descriptions centralize C-backend discovery, C standard
selection, executable and header commands, Linux native-link commands, and
Windows runtime file selection. Future SDK integration still needs design and
implementation.

### Migration order

1. Preserve existing behavior with Windows/Linux regression and cleanup tests.
2. Extract host operations, retaining Windows Unicode-path handling. Source
   builds, loading, paths, filesystem and process operations are host-specific;
   CLI entry points retain platform-specific argument handling.
3. Share the duplicated build orchestration. **In progress:** graph preparation
   and source and package compilation sequencing are shared; host-specific
   locking, staging, linking execution, and publication remain.
4. Introduce target and toolchain descriptions using the **existing** targets
   first. **In progress:** target metadata, native inspection, backend discovery,
   the C standard, native and ordinary commands, and Windows runtime file
   selection are described; future SDK integration remains.
5. Move native-format logic behind those boundaries, preserving static-provider
   verification and normal Linux shared-library behavior. Library and object
   inspection, Linux provider witness generation, and executable provider and
   dependency verification are routed through targets. Archive parsing is
   independent of member format, and PE inspection delegates Windows
   provider-name matching to the host. Native-link orchestration remains in
   the Linux host linking flow.
6. Add new targets one at a time, with their SDK, runtime profile, and hardware
   or emulator tests. Experimental Linux ARM64 is tested under QEMU and on a
   native ARM64 CI runner with GCC; ARM64 TinyCC source builds also pass there.
   Other future targets remain.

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

