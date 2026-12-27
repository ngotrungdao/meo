# Phase 15.2I — Desktop release review

> **Historical record.** See [platform support](../../architecture/platform-support.md)
> and [installation](../../guides/installation.md) for current guidance.

## Candidate defined before verification

Only the relocated bundled arm64 install on macOS 27.2.1 build 26B131
with Apple Clang 21.0.0, SDK 27.2, 11.0 provider deployment floor and
the external Xcode LLDB DAP is a Mac promotion candidate. The 11.0
floor describes the libraries, without a runtime claim for older systems.
Apple Swift 6.4.2 and the full SDK are author prerequisites. Compare
the external SDK through the framework test only. The Windows x64 and
WSL Linux x64 extracted installations are regression controls.

Require the quick tier, offline CLI including LSP, tests, debugging and
an exported C library, SDK framework and archive fixtures, converted
bitcode, original and generated Objective-C, Swift C exports and a
desktop window. Require clean retries, tracked memory, ownership and
process cleanup, and focused drawing, input, resize and reopening in
both build modes. A missing focus or cleanup result blocks promotion.
Keep Intel Macs, iOS, cross-compilation, arbitrary SDK layouts, direct
bitcode, LTO and direct Swift ABI calls outside this decision.

## Decision

**Keep macOS arm64 experimental.** The test Mac remained locked.
A hidden AppKit window passed the injected sequence. A focused, visible
window was not observed in release or debug. Leave 15.2H.4 open and
require that result before promotion. Software controls cannot close
the desktop gate.

| Configuration | Tested outcome | Scope decision |
| --- | --- | --- |
| Windows x64, bundled LLVM 23.1.5 and MinGW-w64 | Passed the existing release path, portable C provider and software window | Retain the current Windows scope |
| WSL Linux x64, Ubuntu Clang 21.1.8, host LLDB 21 | Passed the extracted toolchain, portable and software controls | Retain experimental WSL scope |
| macOS arm64, bundled Apple Clang and SDK | Passed the noninteractive checks, Swift, AppKit offscreen and Apple M4 Metal | Experimental, focused UI outstanding |
| macOS arm64 with external Clang and SDK | Framework widget, SDK diagnostics and repair passed | Comparison only, no broader release claim |

The [three-host evidence](release-review.json) records archive, compiler,
tool, debugger, provider and source hashes, per-suite timings, counts
and recovery results. Each test payload was staged, archived and
extracted afresh. The tar sizes below are uncompressed. Installed size
sums the files visible under the installation, including linked aliases.
The Windows staging directory contains the complete LLVM and MinGW
trees. These are test payloads, without a new public release number.

| Host | Tar bytes | Installed file bytes | Reuse peak B | Swift trial sites | Window sites |
| --- | --- | --- | --- | --- | --- |
| Windows | 767,956,480 | 758,060,988 | 180,224 | 5 | 45 |
| WSL | 328,069,120 | 326,716,416 | 180,224 | 5 | 45 |
| Mac | 1,164,332,544 | 1,631,514,771 | 180,224 | 5 | 45 |

Only the Mac runs Swift and AppKit. All three use the same reviewed C
surface and Meo wrappers. The [Meter package](../../language/native-packages.md#swift-through-a-c-provider)
loads via `@loader_path/libbindings.dylib` with `/usr/lib/swift` as its
only runtime search path. The provider links system libSystem, libc++,
libobjc, libswiftCore and weak libswiftDarwin. The core load command
reports 0.0.0. The record identifies the actual Swift runtime by the
OS build and loaded image UUIDs from the independent C client.
Compiler version 6.4.2 describes the author toolchain.

## What passed

- **Swift C interface.** The [author](../../../tests/harness/native_desktop_tests.py)
  compiles [Swift](../../../tests/fixtures/swift152g/Meter.swift) with
  Apple Swift 6.4.2, emits a private Clang header and checks it against
  a small typed [C facade](../../../tests/fixtures/swift152g/bridge.c).
  The public header has one incomplete type. Only `meter_open`,
  `meter_write`, `meter_take` and `meter_close` are exported. The
  [independent C client](../../../tests/fixtures/swift152g/client.c)
  verifies pointer and integer widths, null inputs, exact and short
  capacities, negative length, empty input and eight UTF-8 bytes including
  a NUL. A thrown Swift error while staging a copy leaves every caller
  byte unchanged. A rejected transfer leaves the resource open.
  After successful consumption, the bytes remain usable and repeated
  wrapper close is harmless. The audit observes three initializations
  and three deinitializations, including a failed acquisition, and two
  retained references with two releases. A weak back reference breaks
  the potential owner cycle. Cancellation, a stale view after resize
  and shutdown each release the one remaining reference.
- **Publication and loading.** The Swift package is staged into a fresh
  directory. A wrong library digest must prevent publication and leave
  the first version byte-for-byte intact. Consumer analysis runs with
  the provider absent, then the relocated project builds locked and
  offline. Release, debug and `meo run` agree. A missing or incompatible
  provider preserves the executable and a repaired build succeeds.
  A separate damaged image requires a nonexistent `gone.dylib` and
  must identify it in the loader error. The tested Mac had Xcode
  installed. The clean consumer directory and empty PATH exercise
  tool independence on that machine. A second Mac without Xcode
  was not tested.
- **Window lifetime.** The [AppKit implementation](../../../tests/fixtures/window152h/desktop.m)
  uses the existing generated typed owner. Windows and WSL exercise
  the [software control](../../../tests/fixtures/window152h/control.c)
  behind the same [Meo module](../../../tests/fixtures/window152h/widget.meo).
  The four red cells match the original offscreen widget. A native
  action increments the count, a key delivers 65, a resize delivers 3,
  and redrawing observes the increment. Tests include wrong-thread
  rejection, reentry during drawing, four-slot overflow, stale identity,
  close during delivery, a throwing handler, cancellation during a
  draw, early task teardown, fatal bounds failure and shutdown. Five
  partial setup failures exercise release after acquiring state, window,
  canvas, button and observer. The counted windows, registrations,
  views and owners return to zero. No background window worker exists.
- **Toolchain and packages.** The quick tier and architecture and
  distribution checks passed. Each installed toolchain created, checked,
  built, ran and tested a project without developer tools on PATH.
  LLDB DAP stopped at `main.meo` line 7, continued and returned 7.
  LSP reuse, cancellation and project close passed. Native suites covered
  an exported library consumed from C, SDK and header diagnostics,
  ordinary, thin and nested archives, wide indexes, offline bitcode
  conversion, mixed archives, wrong providers, rollback and repair.
  The Mac additionally exercised the external SDK widget with four
  broken SDK configurations, the original handwritten Objective-C
  adapter, generated bindings, offscreen AppKit and real Metal.

## Cleanup, fixes and limits

Every measured Meo exit in the new lifetime probes finished at zero
tracked bytes. The compiler context probe compared output across a
rejection, nested use, allocation failure and a retry. The window and
Swift fixtures check their native balances at process exit, including
injected failures. The release runner verifies its descriptor snapshot
and waits for every fixture child. No candidate process or private
staging directory remained. Bitcode conversion faults also tracked
short writes, reaped children, closed streams and handle deltas.

- Windows used tracked allocation and native counters. The first
  runner gate rejected a change from 137 to 136 Windows handles.
  An independent Python control also fluctuated by one during idle
  time. The cause of the test process handle count change was not
  isolated to a particular object. Rechecks compared CRT file
  descriptors separately and required no net growth in the runner's
  OS handle count. The archive and adapter runner groups both finished
  with descriptors 0, 1 and 2 unchanged and one fewer process handle.
  The other two groups matched their initial counts.
- WSL used ASan, UBSan and LSan for applicable native probes. An
  initially missing debugger was resolved by extracting the Ubuntu
  LLDB 21.1.8 packages and dependencies into private scratch. The
  debugger is still an external prerequisite for Linux users.
- The Mac used Xcode LLDB DAP. ASan covered the Swift audit and ASan
  and UBSan covered the C facade, native window client and compiler
  reuse. LeakSanitizer was disabled on this Apple toolchain. Counts
  do not measure every internal allocation made by AppKit, Metal or
  the Swift runtime.
- The Windows control first exposed an import placement error, an
  unlinked probe selector and weak receiver access in the fixture.
  The revised probe selects the scenario in Meo source. The AppKit
  run found a POSIX name collision and a vertically reversed bitmap
  sample. The fixture now uses prefixed helpers and maps view points
  into bitmap scanlines. All affected noninteractive tests passed
  after correction.
- The [Objective-C performance findings](objc-verification.md#client-medians)
  still apply. The checked getter remains costly for tight loops.
  Manual code still owns multi-step framework operations. This is a
  small fixture with explicit failure inputs. It makes no general
  Swift, AppKit, desktop framework or driver leak guarantee.

**Skipped.** The visible Mac desktop gate and live human input were
not run. Stress and live TCP tests were excluded. No remaining
noninteractive failure is known. Direct Swift ABI, unsupported SDKs,
iOS, Intel Macs, direct bitcode and LTO were outside the matrix.

## Reproduction

Use an isolated toolchain staged by [the installation procedure](../../guides/installation.md)
and extract it to a new path before testing. Record the SHA-256 and byte
size of the archive before extraction. Replace `<meo>` and `<clang>` with
absolute paths into the extracted install. Use a fresh results folder
per host. Run the following commands sequentially.

```text
python -B scripts/distribution.py --verify <install> --source-root .
python -B tests/harness/run_quick.py --compiler <meo> --cc <clang>
python -B tests/harness/native_desktop_tests.py --compiler <meo> --suite swift --report swift.json
python -B tests/harness/native_desktop_tests.py --compiler <meo> --suite window --report window.json
python -B tests/harness/native_release_review.py --compiler <meo> --group reuse --report reuse.json
python -B tests/harness/native_release_review.py --compiler <meo> --group installation --report installation.json
python -B tests/harness/native_release_review.py --compiler <meo> --group packages --report packages.json
python -B tests/harness/native_release_review.py --compiler <meo> --group apple --report apple.json
```

Add `--sanitize` to both desktop fixtures on WSL and macOS. The review
groups select their own applicable sanitizers. On a Mac, add
`--package-output <new-directory>` to the Swift fixture to retain the
validated package. The author needs the full Xcode tools. The package
contains the C header, provider, manifest and Meo declarations and
wrapper. The generated Swift header is a private build input. Its
fingerprint and private C declarations are recorded separately.

Use only a focused Mac test desktop for the additional UI command.
It opens and closes real windows with application-injected input.

```text
python -B tests/harness/native_desktop_tests.py --compiler <meo> --suite focused --report focused.json
```

## Rollback

The previous local archive set is
[the verified 0.1.0 set](../../roadmap.md#135--make-the-debugger-available-after-installation).
All three archived files and the matching VSIX still match those
published SHA-256 values. The new tests exercised fresh extracted
payloads. They did not overwrite or republish the previous release.
Keep its compiler, standard library, tools and extension together.
If an update fails, restore the previous install path, extension and
matching package versions and locks. Verify `meo check`, `meo build --locked --offline` and `meo run` before retiring a candidate. The
older binaries predate these fixtures and have no promise of supporting
the newer examples.
