# Platform support

> **Status:** current · **Authority:** current architecture · **Owner:** platforms

This page is the current platform-scope summary. For current setup and build
commands use the [installation guide](../guides/installation.md). Historical
platform evidence is preserved under
[`records/platform/`](../records/platform) and is not current setup
instruction.

## Current platform matrix

| Target | Current status | Limits |
| --- | --- | --- |
| Windows x64 | Primary verified host; source, package, native-library and native-provider paths | Bundled LLVM/MinGW toolchain; provider validation remains an explicit unsafe boundary |
| WSL/Linux x64 | Experimental source/package and native-library paths | Source builds require compatible Clang/LLD and host libraries; release archives bundle Clang/LLD and an x86_64 sysroot; not general Linux support |
| Linux arm64 | Experimental target with cross/QEMU and native-runner CI evidence | Requires a matching cross compiler/sysroot for cross builds |
| macOS arm64 | Experimental source/package and native-header/library paths | Source builds use Apple Clang; release archives bundle Apple Clang and the macOS SDK; deferred native-library bindings, not full macOS/iOS support |
| Android x86_64 / arm64 | Feasibility targets through Android NDK Clang and sysroot | Not a general product-support claim; emulator/ARM translation availability varies |
| iOS simulator / Apple clang smoke | Feasibility smoke path | Limited CI smoke coverage only |
| Pico 2 / RP2350 | Feasibility experiments only | No validated target support |

[Installed tooling verification](../guides/installation.md#tests) has separate
CLI/LSP, native LLDB DAP and desktop VS Code results. Windows uses the
full bundled debugger. Linux and experimental macOS require a host adapter.
A WSLg run exercises native Linux VS Code, without testing Remote WSL or
changing the supported targets.

Cross-target builds require a separately configured matching C compiler and
sysroot; the target selector does not install a toolchain. Allocation-failure
and sanitizer evidence is regression evidence for the exercised paths, not a
formal memory-safety proof or a general platform claim.

## Current boundaries

- Linux package/source builds use Clang/LLD and select `linux-x86_64` or
  `linux-arm64`; the default is the compiler's build architecture.
- macOS native libraries use validated deferred bindings. The old
  `--allow-unsafe-macos-native-snapshots` option warns and uses the same path;
  the vulnerable snapshot linker has been removed. `--require-pinned-native-libraries`
  is a source/package filter, not runtime pinning.
- Android development requires the Android NDK for Meo's C compiler/sysroot.
  Android Studio is an IDE, not a compiler/toolchain.
- Native calls cross an unsafe boundary: header checks and declared contracts
  do not prove actual memory lifetime, pointer provenance or concurrency
  safety.

## Historical platform evidence

- [Coroutine platform feasibility](../records/platform/coroutine-platform.md)
- [Native runtime, cleanup and ABI evidence](../records/platform/native-runtime-and-abi.md)
- [Pico 2 RP2350 feasibility experiments](../records/platform/pico-rp2350.md)
- [macOS backend and linker evidence](../records/platform/macos-backend-and-linker.md)
- [Linux and Android platform evidence](../records/platform/linux-and-android.md)

The current architecture is described in [compiler](compiler.md) and
[runtime](runtime.md). Current test tiers are in the
[verification guide](../guides/verification.md).
