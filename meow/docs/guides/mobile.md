# Mobile libraries

> **Status:** current · **Authority:** usage guide · **Owner:** applications

The [shared library](../../applications/shared_library/src/shared/api.meo) uses
the existing [C ABI](../../../docs/interop/c-export.md#c-library-exports). It validates a
label, copies an embedded object's numeric field into a list of records,
checks weak expiry and returns JSON. The same UTF-8 input `Méo` yields
`["M\u00e9o",42]`. A label containing `!` must raise `InvalidRecord`.
This is a library integration experiment. The host owns application startup,
the UI event loop, sandbox paths and final teardown.

## Mobile verification scope

The [work order](../../../docs/roadmap.md#open-work-and-approval-gates)
has one deferred item, 25B.5.4. The same revision 65 sources ran on three desktops, an Android
emulator and an iOS simulator. Physical device execution is unverified.
The shared fixture has no graphics dependency.

| Target | Build and link | Launch and interaction | Teardown |
| --- | --- | --- | --- |
| Windows x64 | Clang/LLD 23.1.5, MinGW, 282624-byte DLL | CLI and independent C client twice | Two contexts released per process, project ledgers zero |
| WSL Ubuntu x86_64 | Clang 21.1.8, 246664-byte shared object | Same CLI and C client | ASan/UBSan and allocation sweep |
| Experimental macOS arm64 | Xcode 27.2, 216480-byte dylib | Same CLI and C client | ASan/UBSan and allocation sweep, no LSan |
| Android x86_64 | NDK 28.2.13676358, x86_64-linux-android35, 248856-byte shared object and 7472-byte JNI bridge | API 37 emulator, Java and Kotlin, invalid labels, embedded NUL and UTF-8, Unicode file read across activity recreation | Pending Handler callback removed, file deleted, sample uninstalled, separate shell ledger zero |
| Android arm64-v8a | aarch64-linux-android35, 204712-byte shared object and 7672-byte JNI bridge | Packaged only, no ARM translation or physical run | Unverified |
| iOS Simulator arm64 | iOS 27.2 SDK, arm64-apple-ios15.0-simulator, 242848-byte archive | UIKit smoke, Swift and Objective-C, exception, Unicode file, background, resume and fresh launch | Outputs and contexts released, simulator ledger zero, app uninstalled and simulator shut down |
| iOS device arm64 | iOS 27.2 SDK, arm64-apple-ios15.0, 243136-byte archive and linked app executable | No valid signing identity, provisioning and installation unverified | Unverified |

Windows had about 202 GiB free disk, 15 GiB free RAM and 18 GiB free
commit at the emulator check. WHPX was available. Android Studio supplied
OpenJDK 25.0.4.1. The SDK had platforms 35, 36 and 37.0, emulator 37.3.10
and platform tools 37.0.3. WSL supplied the Linux NDK. The Mac had 32 GiB
RAM, 91% system-wide free memory, 313 GiB free disk and iOS 18.6, 26.3
and 27.2 simulator runtimes. The iPhone 17 Pro run used iOS 26.3.

The C client checks independent static sequences, a rejected call with an
unchanged output, `InvalidRecord` at `api.meo` line 20, recovery and a
fresh process. The desktop harness also compiles the calculator and stock
clients separately as C99 and C++17. The frozen ABI suite checks incompatible
versions, additive upgrades and wrong-library search. A broken collection
project must preserve both the prior header and its loadable library.
The compiler still publishes shared libraries only. The test archive and
generated C are private diagnostic inputs.

Both apps made their own `résumé.json` read-only, verified that opening it
for writing failed, checked the original contents and removed the file.
The log markers and file operations use the native host APIs. Mobile
coverage of Meo's logging and filesystem packages remains limited.

### Measurements

The C client measured elapsed microseconds in one process per target.
Initialization includes the ABI check and two context creations. The scalar
column averages 32 calls. One report includes validation, JSON generation,
the output copy and a byte comparison. These samples include host clock
resolution and scheduling effects. They do not isolate copy bandwidth.

| Host | Initialization (µs) | Scalar (µs) | Report (µs) |
| --- | ---: | ---: | ---: |
| Windows x64 | 25.50 | 0.178 | 71.40 |
| WSL Ubuntu x86_64 | 12.65 | 0.240 | 54.79 |
| macOS arm64 | 119.00 | 3.062 | 176.00 |
| Android Emulator x86_64 | 52.50 | 1.275 | 91.80 |
| iOS Simulator arm64 | 1.00 | 0.594 | 72.00 |

The [fault harness](../../../tests/integration/mobile/mobile_faults.py) injects one-shot
and persistent failure at each of 82 allocations, starting with context
creation. It checks output slots, disposes failed contexts, joins the
exclusion worker, checks reentry and requires a clean retry. Windows
recorded a 4881-byte peak, Linux and Android 4913 bytes, macOS and
Simulator 4937 bytes. All five runs ended every case with zero tracked
blocks and bytes. The Windows sweep compiled the portable Linux fixture
with Windows Clang after matching its header to the native Windows build.
The ordinary Windows consumer tested the actual DLL.

The mobile sweeps run in separate processes. Each mobile app also ran
twice through its lifecycle checks, once with the ordinary library and
once with [in-app counters](../../../tests/integration/mobile/providers/shared_ui_ledger.c).
The diagnostic library requires at least one tracked allocation, balanced
allocation and free counts, and zero live blocks and bytes at each context
destruction. This relies on the examples using one context at a time on
the UI thread. It covers exception cleanup, activity recreation, background
and resume, and fresh launch across the two apps. Host UI, VM, SDK and
unwrapped provider allocations are outside the Meo counters. Windows and
mobile ran without sanitizers.

### First failures and repairs

The original Windows installation lacked `std.regex`. An isolated build
supplied the revision 65 packages. Exporting nested string collections
exposed a C name collision between a view type and a runtime function.
Renaming the private type preserved the published header.

The Simulator cancellation fixture first accessed a static during cleanup.
It now initializes the static before launching the task. A later UIKit
callback crashed in `meo_task_check_stack` after the launch task had exited.
The callback regression below covers the repaired synchronous path.

The iOS [process adapter](../../../stdlib/process/native/process.h) returns
`-1` from its deadline clock when child processes are unavailable. The
[capture wrapper](../../../stdlib/process/src/process/api.meo) used to report
`clock` before reaching the unsupported child operation. It now returns
the same `ProcessError("unsupported", 0)` as direct creation. A failed
clock read still reports `clock`. The desktop project uses an absolute
missing executable and checks for `start`. Both tests seed the stdout
and stderr buffers and verify their contents after rejection.

The installed Windows host test hit its five-second child deadline once
and passed on retry with the same deadline. The macOS stream probe once
reported `MEO child cleanup: group termination failed (code 1)` despite
zero final tracked bytes. No test child was visible before or after the
isolated rerun, which passed without the warning. The cause remains
unconfirmed. A clean allocation ledger alone cannot establish child reaping.

## Mobile package matrix

All 27 installed package imports compiled and linked for Android x86_64
and iOS Simulator arm64. The [matrix probe](../../../tests/integration/mobile/mobile_matrix.py)
prints direct standard imports for each node. Follow those edges to the
provider groups below. An unused import can be eliminated, so only executed
operations qualify as usable. Other mobile architectures have build evidence
only for the libraries above.

| Packages | Android emulator | iOS Simulator | Dependency or limit |
| --- | --- | --- | --- |
| bytes, encoding, math, time, random | Usable for tested vectors | Usable for tested vectors | Numeric boundaries, codecs, host clock, deterministic generator and secure bytes |
| text, regex, json, toml, order | Usable for tested vectors | Usable for tested vectors | Text tables and UTF-8, bounded matches, JSON ordering and native tomlc17 |
| console, native | Restricted | Restricted | Shell or simulator console, native stream adapters depend on host handles |
| http, io | Restricted | Restricted | Offline parsing, framing, buffer bounds and rejection. No live client or server |
| hash | OpenSSL 3 unavailable on test image | Restricted to tested handshake | Android rejects unavailable SHA-1 without changing output. Apple uses CommonCrypto |
| tls | OpenSSL 3 unavailable on test image | macOS provider unsupported | Offline initialization and SDK checks below |
| net, address | Unverified live services | Unverified live services | Socket, resolver and reactor dependencies |
| filesystem, paths, log | Restricted | Restricted | Host-selected app directories and host log markers. Full package semantics unverified |
| process, cli | Restricted, shell privileges differ | Child launch unsupported | Capture and direct child creation report `unsupported` on iOS. Capture preserves both output buffers |
| builder, format, testing, zip | Import only | Import only | Formatting provider, math and paths, bytes and hash dependencies require separate execution |

### Native package dependencies

These are the revision 65 packages with a `[native]` manifest section
reachable through each package's standard imports, including itself.
The table lists possible providers before unused code is removed.

| Starting packages | Reachable native packages |
| --- | --- |
| native, order | native |
| builder, bytes, encoding, json, regex, text | native, text |
| address, console, filesystem, format, process, random, time | native, text and the starting package |
| math, net | The starting package only |
| cli | native, process, text |
| hash, zip | filesystem, hash, native, text |
| http | address, filesystem, hash, native, process, random, text, time, tls |
| io | filesystem, native, process, text |
| log | console, filesystem, native, text, time |
| paths | filesystem, native, paths, text |
| testing | filesystem, math, native, paths, text |
| tls | filesystem, native, process, text, tls |
| toml | math, native, text, toml |

The [offline provider probe](../../../tests/integration/mobile/providers/mobile_trust.c) checks the
[Linux TLS adapter](../../../stdlib/tls/native/linux/provider.h) before any
socket is opened. WSL initialized default roots and rejected a missing
custom CA file. Android rejected both options because `libssl.so.3` could
not be loaded. Each run released two channels and opened zero connections.
The [Apple adapter](../../../stdlib/tls/native/macos/provider.h) uses Network
and Security on macOS. The macOS probe checked option storage and a missing
CA file. Both iOS SDKs rejected `SecExternalFormat` and `SecItemImport`
in the custom root loader. An unused TLS import can still link.

The matrix runs the offline HTTP vector with ASan and UBSan on each POSIX
build host, including allocation failures at attempts 1, 5 and 12. Both
hosts measured a 3712-byte peak and zero final tracked bytes. The
emulator and simulator execute the portable protocol checks separately.
No live TCP or certificate exchange ran. Successful mobile TLS trust
selection remains unverified.

The [task runtime](../../../runtime/concurrency/task_runtime/00_meo_task_runtime.inc)
uses guarded stacks. The NDK lacks the Linux `getcontext`, `makecontext`
and `swapcontext` functions. The matrix reports that failure separately.
Android task cancellation and timers require an approved stack implementation.
The Kotlin pending callback test covers host teardown only. On Simulator the
Apple arm64 stack path ran the delayed cancellation and cleanup fixture.

## Ownership and portability

[Export generation](../../../compiler/src/codegen/c/emit_c_library.c) writes
package-prefixed functions and a header. Check the library ABI version
before creating a context. ABI compatibility does not verify individual
function signatures. Use the matching header from each successful build.
A context owns statics. The [runtime](../../../runtime/platform/library_runtime/00_meo_library_runtime.inc)
uses thread-local activation and host locks. Concurrent calls to one
context return busy and recursive entry fails. Stop new calls and join
outstanding work before disposal. A fatal context must be destroyed.
After an exception inspect error details before another call.
The generated wrapper validates borrowed spans, enters the context, stages
copies and commits result slots only on success. The exporting allocator
owns returned bytes until the caller invokes the matching release function.
Native resizes in task programs keep the same charge header as allocation
and free. Failed growth must refund both heap reservations.

UIKit calls lifecycle hooks synchronously on its main thread after launch.
Once the launch task is gone, the wrapper saves and restores callback-local
exception state. Host frames have no scheduler stack or cancellation budget.
The [regression](../../../tests/interop/callbacks/providers/mobile_callback.c) invokes the bridge
twice with a list, exception and finally block, checking live allocations
after each call. Suspending, launching tasks or starting new statics after
scheduler shutdown is outside the verified hook surface.

| Boundary | Ownership and validation |
| --- | --- |
| [C](../../applications/shared_library/consumer.c) | Borrow input bytes for one call. Check status and leave result slots unchanged on failure. Release output through the exporting library before destroying each context. |
| [JNI](../../applications/android_consumer/bridge.c) | Java encodes standard UTF-8. Copy at most 256 input bytes into local storage and copy successful output into a fresh Java byte array. No pinned arrays or global references. Each call ends before activity recreation. |
| [Swift](../../applications/ios_consumer/Consumer.swift) | Keep UTF-8 storage alive through the call. Copy output into a Swift string before deferred release and context disposal. [Objective-C](../../applications/ios_consumer/Check.m) checks the ABI, scalar call, exception details and successful retry before release. |
| Native providers | Use target headers, allocator, thread library and SDK at link time. Desktop paths, process launch privileges, native library discovery and certificate stores cannot be assumed on mobile. |

## Reproduction

Use the [installation guide](../../../docs/getting-started/installation.md) for the current driver. Start
with a fresh checkout or an isolated build directory. Run one target at a
time. Use the appropriate installed executable for `COMPILER`.

```sh
python3 tests/integration/mobile/mobile.py --compiler "$COMPILER"
python3 tests/interop/abi/abi_upgrade_tests.py --compiler "$COMPILER" --cc /usr/bin/clang
python3 tests/integration/mobile/mobile_faults.py --compiler "$COMPILER"
```

On Windows use bundled Clang with `--sysroot` pointing to the matching MinGW
tree for the ABI test. On Linux and macOS the third command captures the
temporary generated library translation unit through a test Clang launcher,
then links an instrumented archive with separate consumers. The launcher
forwards the unmodified build to Apple or Linux Clang. This diagnostic
technique is private to the tests. There is no public static export command.
Cross-compiling captured C is only evidence for this fixture with compatible
source selections. Do not carry host-specific layouts or providers into arbitrary SDKs.

For the Windows sweep, add `--stage transfer` to the Linux fault command.
Copy the resulting directory to Windows and run the following using the
matching Windows installation.

```powershell
python tests/integration/mobile/mobile_faults.py --compiler $COMPILER --unit transfer
```

### Android

Linux NDK r28c, API 35, x86_64 and arm64-v8a. Point `NDK` to the extracted
Linux package. Use new destination directories. The first command exercises
the driver and the next two stage the app libraries and extra shell clients.

```sh
python3 tests/platform/android/run_android_driver_tests.py --compiler "$COMPILER" --ndk "$NDK"
python3 tests/integration/mobile/mobile_android.py --compiler "$COMPILER" --ndk "$NDK" --output libs
python3 tests/integration/mobile/mobile_android_vectors.py --compiler "$COMPILER" --ndk "$NDK" --output vectors
python3 tests/integration/mobile/mobile_matrix.py --compiler "$COMPILER" --ndk "$NDK"
```

Transfer only the output directories to the Gradle host as needed. Set
`JAVA_HOME` and `ANDROID_HOME`. Use SDK 37, Gradle 9.6.0 and Android Gradle
plugin 9.5.3. The [Gradle consumer](../../applications/android_consumer/build.gradle)
uses the existing calculator wrapper. On Windows use `gradlew.bat`.

```sh
sh examples/94_android_calculator/gradlew -p meow/applications/android_consumer -PmeoBundles="$PWD/libs" assembleDebug
python3 tests/integration/mobile/mobile_emulator.py --sdk "$ANDROID_HOME" --avd "$AVD" --vectors vectors --apk meow/applications/android_consumer/build/outputs/apk/debug/SharedConsumer-debug.apk
```

Use an available x86_64 test AVD with sufficient physical and commit headroom.
By default the harness reserves emulator port 5580 and stops its own read-only
cold boot. To borrow a running test emulator, add `--serial emulator-5554`
with its actual serial. The recorded run borrowed the matching AVD after a
second launch was refused. The harness checks the AVD name and package
absence, verifies APK members, removes the sample and test data and leaves
a borrowed emulator running. Shell vectors have different
permissions from the installed app. Neither proves physical ARM64 support.

To check allocations inside the app, repeat the library staging command
with `--ledger --output tracked-libs` in place of `--output libs`. Rebuild
with `-PmeoBundles` pointing to that directory. Repeat the emulator command
with `--ledger`. The harness checks the instrumentation marker in both APK
slices before installing. Keep these diagnostic libraries out of release builds.

For the [calculator](../../../examples/94_android_calculator/README.md), run
the same wrapper with `-p examples/94_android_calculator`, the installed
`-PmeoNdk` path and `assembleDebug`. Pair `-PmeoAbi=x86_64` with
`-PmeoBundle=$PWD/vectors/calculator` and `-PmeoAbi=arm64-v8a` with
`-PmeoBundle=$PWD/vectors/calculator-arm64`. Inspect each APK before
the next build. Both contained libcalculator.so and libmeoexample.so for
the selected ABI.

### Apple SDKs

Run on an Apple Silicon Mac with Xcode, the iPhoneOS and iPhoneSimulator
SDKs and an available disposable iPhone simulator. The deployment floor
for this experiment is iOS 15.0.

```sh
python3 tests/platform/apple/run_ios_simulator_tests.py --compiler "$COMPILER" --clang /usr/bin/clang
python3 tests/integration/mobile/mobile_ios.py --compiler "$COMPILER"
python3 tests/integration/mobile/mobile_vectors.py --compiler "$COMPILER" --clang /usr/bin/clang
python3 tests/integration/mobile/mobile_matrix.py --compiler "$COMPILER"
```

The [SDK probe](../../../tests/integration/mobile/mobile_ios.py) compiles a separate object
for each target, packages an XCFramework, selects its headers and archive by
platform metadata, links Swift and Objective-C, and rejects the device archive
in a simulator link. It launches only the simulator app, then repeats the
run with the allocation counters linked into that app. The temporary archive
is not a release artifact. Physical provisioning, signing and installation are
separate tasks.

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
