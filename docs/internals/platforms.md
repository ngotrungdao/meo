# Platform support

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

Use the [installation guide](../getting-started/installation.md) for current build requirements.

The [Meo C author tool](../interop/binding-tools.md) builds through the same
locked driver on Windows x64, Linux x64 and experimental macOS arm64.
The host support and debugger requirements below still apply. The Windows
database and widgets samples currently use C:/Windows/System32/tar.exe.
Linux samples use /usr/bin/tar and /usr/bin/gzip. Scripted rendering tests
do not establish interactive window support.

## Current platform matrix

| Target | Current status | Limits |
| --- | --- | --- |
| Windows x64 | Primary verified host; source, package, native-library and native-provider paths | Bundled LLVM/MinGW toolchain; provider validation remains an explicit unsafe boundary |
| WSL/Linux x64 | Experimental source/package and native-library paths | Source builds require compatible Clang/LLD and host libraries; release archives bundle Clang/LLD and an x86_64 sysroot; not general Linux support |
| Linux arm64 | Experimental target with cross/QEMU and native-runner CI evidence | Requires a matching cross compiler/sysroot for cross builds |
| macOS arm64 | Experimental source/package and native-header/library paths | Apple Clang and macOS SDK. Supports deferred dylib bindings, [package-local thin archives](../interop/native-archives.md#thin-archives-in-macos-packages) and [indexed C archives with public frameworks](../interop/native-archives.md#combining-archives-and-sdk-frameworks) within the tested TAPI v4 SDK subset. |
| Android x86_64 / arm64 | [API 35 shared library and JNI](../../meow/docs/guides/mobile.md) on API 37 x86_64 Emulator | ARM64 link and APK only. Linux task stack API unavailable in the NDK |
| iOS arm64 | [UIKit, Swift and Objective-C feasibility](../../meow/docs/guides/mobile.md) on Simulator | Test-only XCFramework slices. Device link only, no provisioning or execution evidence |
| Pico 2 / RP2350 | Feasibility experiments only | No validated target support |

### HTTP package availability

[Revision 64 networking](../stdlib/networking.md#http-client) uses
`new http.Client()`. The HTTP package has no native sources. TCP, TLS,
hashing and secure randomness still depend on lower-level host services.

| Host | Deployment evidence |
| --- | --- |
| WSL Linux x64 | HTTP, HTTPS, WebSocket and unrelated CLI binaries ran in a minimal filesystem without libcurl. This OpenSSL 3 build also required zlib and zstd. |
| Experimental macOS arm64 | No direct libcurl link. The system Network.framework control itself loaded Apple's libcurl image. A process free of that image is unverified. |
| Windows x64 | Revision 64 [offline and loopback retry](../roadmap.md#open-work-and-approval-gates) passed with Defender active. The earlier finding remains a release blocker. |

The [ordered callback ABI](../interop/callbacks.md#ordered-reply-abi)
uses each host's Clang record layout and calling convention. The
[callback regression](../../tests/interop/replies/native_ordered_reply_tests.py)
covers Windows x64, WSL Linux x64 and experimental macOS arm64.
The [advanced regression](../../tests/interop/replies/native_advanced_reply_tests.py)
measures Clang frames and exercises copied collections and staged outputs.
The [text-record project](../../tests/interop/replies/native_reply_text_tests.py)
checks the flat UTF-8 view ABI and cleanup after partial construction.
The 8 KiB direct record and 20 KiB aggregate bounds apply on all three
desktop targets. No mobile or embedded callback support is implied.

[Installed tooling verification](verification.md#tests) has separate
CLI/LSP, native LLDB DAP and desktop VS Code results. Windows uses the
full bundled debugger. Linux and experimental macOS require a host adapter.
A WSLg run exercises native Linux VS Code, without testing Remote WSL or
changing the supported targets.

The [C package author](../interop/binding-tools.md#installed-c-author-workflow)
is a separate host executable. Windows x64 uses the installed LLVM tools
and system tar. WSL Linux x64 uses libcrypto 3, libstdc++, system tar,
gzip, ar and readelf. Experimental macOS arm64 uses the installed SDK
profile, system tar, ar, otool and nm. Archive tools and metadata readers
depend on the selected provider. The offline results
cover the three pinned C samples and a locked local graph. They do not
extend the supported targets or cover interactive windows.

Cross-target builds require a separately configured matching C compiler and
sysroot; the target selector does not install a toolchain. Allocation-failure
and sanitizer evidence is regression evidence for the exercised paths, not a
formal memory-safety proof or a general platform claim.

## Current boundaries

- Linux package/source builds use Clang/LLD and select `linux-x86_64` or
  `linux-arm64`; the default is the compiler's build architecture.
- Windows x64, Linux x64 and experimental macOS arm64 accept
  [bounded thin, nested and wide-index inputs](../interop/native-archives.md#portable-archive-inputs).
  The [offline bitcode author tool](../interop/native-archives.md#preparing-llvm-bitcode-offline)
  prepares reviewed scalar C inputs for each host's native archive format.
  See the three-host evidence.
  Direct bitcode linking, LTO and multi-gigabyte archives remain outside
  this profile.
- macOS native libraries use validated deferred bindings. The old
  `--allow-unsafe-macos-native-snapshots` option warns and uses the same path;
  the vulnerable snapshot linker has been removed. `--require-pinned-native-libraries`
  is a source/package filter, not runtime pinning.
- The [Mac Objective-C adapter](../interop/apple-providers.md#objective-c-behind-a-c-interface)
  uses a package-owned arm64 dylib with a C interface. Windows x64 and
  Linux x64 exercised the portable C control. Only macOS arm64 ran
  the six typed Objective-C calls. See the adapter record
  and dispatch evidence.
  The binding generation record
  covers freestanding inspection on Windows and Linux and compilation
  of generated Objective-C on the Mac. The ownership record
  distinguishes portable owner and buffer checks from native retain,
  initializer, exception and autorelease-pool checks on macOS arm64.
  The delegate record covers
  native superclass lookup, protocol checks and zeroing weak references
  on the Mac and registration lifecycle controls on Windows and WSL.
  [Reviewed blocks](../interop/apple-providers.md#bridge-a-reviewed-block)
  support fixed native replies and copied integer notifications.
  Framework evidence covers
  Foundation, offscreen AppKit and hardware Metal on one Mac arm64.
  Windows and WSL run portable C controls. The
  extracted distribution checks
  cover all three hosts.
- The desktop release review
  separates Apple Swift provider authoring from consuming a C library,
  and software or offscreen checks from a focused AppKit window. Keep
  macOS arm64 experimental. No Swift ABI or other Apple target is covered.
- Android development requires the Android NDK for Meo's C compiler/sysroot.
  Android Studio is an IDE, not a compiler/toolchain.
- Native calls cross an unsafe boundary: header checks and declared contracts
  do not prove actual memory lifetime, pointer provenance or concurrency
  safety.

## Historical platform evidence

- Coroutine platform feasibility
- Native runtime, cleanup and ABI evidence
- Pico 2 RP2350 feasibility experiments
- macOS backend and linker evidence
- Linux and Android platform evidence

The current architecture is described in [compiler](compiler.md) and
[runtime](runtime.md). Current test tiers are in the
[verification guide](verification.md).

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
