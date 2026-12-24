# Historical compiler/driver layout migration

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../guides/installation.md); current language rules start at the [language specification](../language/specification.md). Paths or commands below are historical.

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
supported merely because they fit this layout. A [Pico 2 RP2350 build and
inconclusive USB-serial hardware experiment](platform-support.md#pico-2-rp2350-feasibility-experiments)
is documented, but does not implement or establish a supported Pico target. A
compiler's host and output target are separate choices; for example, an
embedded target may have no OS or dynamic loader and may require its board SDK.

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
   or emulator tests. Experimental Linux ARM64 is being migrated to Clang, with
   cross-target and native-runner validation. Other future targets remain.
