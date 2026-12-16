# Platform support

Experimental Linux ARM64 builds have been exercised with GCC under QEMU
user-mode emulation and with GCC and TinyCC on a native ARM64 CI runner,
including source and package builds, ARM64 static and shared providers, loader
interposition, and injected cleanup failures. Linux source
and package builds can select `--target linux-x86_64` or `--target linux-arm64`;
the default is the compiler's build architecture. A matching backend and
target sysroot are the user's responsibility. See the
[ARM64 test command](../../README.md#experimental-linux-source-builds).

The primary Vo4 build and executable pipeline target Windows. Experimental
Linux and macOS drivers do not establish full platform support.

The LLVM migration is in progress. Windows native-header object inspection can
recognize x86-64 COFF declarations as well as the current TinyCC ELF objects.
The Windows build script compiles Vo4 itself with a supplied LLVM/MinGW
bundle. Windows source and application package builds without native headers or
libraries use Clang, as do native-free library packages with ASCII names.
Source `--emit-c` with headers and no native libraries also validates with
Clang. Windows source and application package builds with COFF archives or DLL
providers also link with Clang. ASCII-named library packages link with Clang
when their providers are Clang-compatible COFF archives or DLLs. Windows
linking rejects legacy ELF native archives; emit-C-only validation can still
inspect them. Library packages with non-ASCII names still use TinyCC.
A separately tested COFF archive inspector handles GNU and Microsoft linker
indexes, counts supported weak function aliases as providers, and rejects
embedded linker directives. An experimental generated-COFF object check rejects
native-symbol shadowing and permits only explicitly allowlisted DLL export
directives. Clang-native header validation includes Unicode paths, struct
layout checks, and fixed-arity validation. COFF/DLL provider accounting
is connected to production source and application-package builds. Windows Clang command construction has been tested
with bundled LLD and a MinGW sysroot, including paths with spaces and Unicode.
An isolated child environment excludes compiler search-path variables.
Separate generated-object and native-link commands have also been exercised
with real executable and DLL outputs. Export isolation has been checked against
a real Clang DLL, including removal of an unlisted ordinal export. A private
Clang DLL builder now compiles generated Vo4 library C, links supported native
provider snapshots, checks its object,
isolates exports to the generated header, and preserves the final DLL name for
linked consumers. It has passed dynamic, threaded, and directly linked C
consumer tests and allocation-failure sweeps. ASCII-named library packages
with no native providers or supported COFF/DLL providers use private staging
and inherit normal output-directory permissions when published. Non-ASCII
library package names still use TinyCC. Unicode-named DLLs load by wide path, but an
LLD-linked consumer failed to load one on a Windows system using code page 1252;
the generated import name was UTF-8. Direct DLL
linking and import-provider matching have also been exercised with LLD; import
matching alone does not establish that every call uses the expected provider.
The DLL witness checks that the linked function thunk
targets the import slot for the expected DLL and symbol; tests include a
shadowed function under forced duplicate-symbol resolution whose import table
alone still looks correct, protected DLL snapshots, mixed static/DLL witnesses,
malformed images, and allocation failures.
Supplied headers and their transitive relative includes are still reopened by
path rather than protected across validation and generated-C compilation, so
the production native-link path is not yet safe against concurrent header
replacement. The tested Windows LLD 23.1.5 rejects relocatable
`-r` links, so the Linux partial-link provider witness cannot be reused directly.
COFF object aliases and PE witness checks have been tested with strong and weak
providers, including weak-provider substitution. Archive rewriting preserves
the original index entries and adds witness aliases. Marked snapshots remain
write-locked while Clang links, and failure cleanup has been tested. A private
Windows staging helper atomically creates a
user-restricted directory, locks its resolved ancestors against replacement,
and removes the directory by handle; restricted-token and cleanup probes pass.
It protects ordinary source and application package executable staging and
Clang native snapshots. COMDAT provider sections are currently rejected by the
marker.

## macOS TinyCC feasibility probe

The manually dispatched macOS TinyCC feasibility workflow builds TinyCC and
the experimental source-file compiler on Apple Silicon and Intel runners. It
tests source builds, module loading, output preservation and allocation-failure
cleanup, validates emitted C against native headers, then runs interoperability
probes. The driver accepts `--emit-c`, `--c-header`, `--native-lib`, source
files, local application package builds, and the weak-collection feature flags. Source-file native builds require
matching headers and explicit dylib providers; `--emit-c` validates supplied
headers and, when provided, libraries without linking. Application packages use
manifest-declared native inputs and local source dependencies; standalone library
package outputs are not yet supported.
Filesystem and process support are not established. Set `VO4_TCC` to the
backend path, or put `tcc` on `PATH`. Build a separate compiler with:

```sh
python3 scripts/build.py --tcc /path/to/tcc --output /path/to/vo4c
```

The driver stages backend output under a safe fixed-prefix `/tmp` directory:
the tested TinyCC invokes its macOS signing command through a shell without
quoting the output path. It validates the resulting native Mach-O and copies
it to a staged destination before publishing it. The source loader and temporary stream helpers
are reused from the POSIX-compatible Linux implementation. Neither this driver
nor the C-only probes establish Apple SDK or iOS support.

On macOS 15 Apple Silicon and Intel runners, TinyCC built and ran generated
Vo4 C with a scalar provider, and its self-compiled C struct probe passed.
Apple Clang's self-compiled struct probe also passed. Cross-compiler tests
failed at object linking in both directions: Apple's linker rejected the
TinyCC object and TinyCC rejected the Clang object. On both architectures, a
separate scalar probe reproduced this: TinyCC produced ELF objects, while
Clang produced Mach-O objects. A separate scalar test using Mach-O shared
libraries passed across TinyCC and Apple Clang in both directions on both
architectures. On Intel, the shared-library mixed `int64_t`/`double` struct
probe failed across the two compilers in both directions; both same-compiler
combinations passed. The same shared struct probe passed all four compiler
pairings on Apple Silicon. On both architectures, a separate C-only pointer
bridge around the mixed struct call passed both cross-compiler shared-library
directions, including aliased pointers. These checks do not establish Vo4 struct
interop, general shared-library compatibility, or Apple ABI compatibility. The
initial workflow dispatch was cancelled because its `macos-14` runner was
no longer supported.

The [iOS SDK probe](../../tests/harness/run_ios_sdk_probe.py) cross-builds an
ARM64 iOS reference library with Apple Clang and checks its Mach-O platform
metadata. On an Apple Silicon Mac with Xcode 27.2 and iOS SDK 27.2, the tested
TinyCC rejects `-target`, `-isysroot` and `--sysroot`, produces macOS images,
and emits ELF objects that Apple's iOS linker rejects. Apple Clang compiled and
linked generated Vo4 C as an iOS ARM64 executable; TinyCC failed to compile it with iOS-only headers,
even with experimental compatibility feature macros. A CoreFoundation header
also failed; TinyCC rejects the framework search option `-F`.

TinyCC can read iOS SDK text stubs, but its tested parser accepted an
x86-64 macOS-only stub for an ARM64 build; Apple Clang's iOS linker rejected
the same stub. Its symbol list parsing does not filter stub target entries.
Do not treat these stubs as verified iOS providers without target-aware
validation. An isolated experiment changed the upstream TinyCC image platform
and version constants and linked a small C program against the iOS libSystem
stub. It produced an iOS-labeled, ad-hoc-signed image, but failed on generated
Vo4 C with iOS-only headers. Changing metadata alone is not an iOS toolchain.
The experiment was not integrated into Vo4. No TinyCC-generated iOS image has
been device-signed, installed, or executed.

An iOS backend needs explicit device/simulator targets, SDK header compatibility,
target-aware stub and native-provider validation, correct ABI and runtime tests,
and a tested signing and deployment workflow. An isolated Apple Silicon
prototype combined Vo4, patched TinyCC, Clang and LLD 23.1.5, Clang headers,
and the upstream Apple-platform runtime files. It measured 392.1 MB uncompressed
and 118.6 MB as a gzip archive, excluding the separately installed Apple SDK.
The relocated bundle built and ran a macOS Vo4 program and linked generated Vo4
C to an iOS ARM64 executable with bundled Clang and LLD. The iOS executable was
not signed for a device or run. The prototype supports neither iOS native
declarations nor package builds, and is not a complete or supported iOS
toolchain; the tested upstream distribution did not include iOS sanitizer
runtimes. It did not change Vo4's default backend. Apple SDK and signing
requirements are separate from whether Vo4 bundles its C compiler.

Header validation checks declarations, types, scoped
struct layout, external linkage, fixed arity, and the generated C using the
selected native TinyCC. Its compile-only ELF object uses the macOS symbol prefix
and host architecture; it is not linked with Apple Mach-O objects. Manual
linking is outside the driver's provider checks and leaves library selection
and deployment to the user. The driver checks host-architecture macOS
dylibs without loading them, rejects re-exported dylibs, and requires one
externally exported code definition for each declared function. Standard
universal dylibs are supported when they have one compatible host slice; the
driver snapshots that slice. Fat-64 containers and static archives are not yet
supported.

For executable builds, the driver links unlinked, private shared-memory
snapshots of the inspected inputs and checks the resulting Mach-O dependencies
and actual chained imports before publishing the executable. This requires the
Vo4 snapshot-input patch applied by `scripts/build_tinycc.py`; an unpatched
TinyCC cannot perform these builds. Distinct libraries with the same install
name and the system runtime install name are rejected. Deploy the original
dylibs separately using their install names. The inspected TinyCC source at revision
`6b8bc7fc03fc49d4bbf85bf675b17a3eba4ff634` emits flat-namespace bindings for
ordinary dynamic imports, so validating an input dylib cannot by itself
guarantee the function selected by the runtime loader. Its dylib reader also
follows re-exports; an untrusted input must be validated before handing it to
that reader. The snapshot-input path rejects re-exports instead.

The native driver and pointer bridge have been exercised on an Apple Silicon
Mac; the Intel native-linking path still needs its matrix run. This does not
establish general ABI compatibility. An iOS target additionally needs verified
target selection, SDK and Mach-O platform settings, and a supported signing
and deployment workflow; a successful macOS build is not sufficient.

## Linux x86-64 C struct ABI probe

On Ubuntu WSL2 x86-64, TinyCC 0.9.28rc `mob@6b8bc7f` and GCC 15.2.0
each passed the C-only struct probe when used for both caller and provider.
However, passing a struct containing `int64_t` and `double` by value failed
when the caller and provider used different compilers, in both directions.
An isolated probe observed the TinyCC provider receiving the wrong floating
field from a GCC caller. This is a demonstrated blocker for that by-value
interop combination, not proof that TinyCC is unsuitable for all targets.

The [probe](../../tests/harness/run_apple_tcc_smoke.py) also checks struct
alignment, pointer aliasing, and other by-value layouts; it tests C callers and
providers, not Vo4 struct interop. Vo4 does not currently expose structs by
value, so this finding is not a regression in the supported FFI. Investigate a
TinyCC fix or another bundled backend before enabling the affected ABI. Apple
architectures and compilers require separate testing.

The checked-out current upstream revision was `6b8bc7f`, the same TinyCC
revision used in the test. Its x86-64 System V argument classifier merges the
classes of all struct fields into one class, rather than representing the two
eightbyte classes independently. A correct fix needs to account for mixed
register classes in arguments, returns, register exhaustion, and variadic
calls; fixing only the tested round trip would not establish ABI correctness.
The probe separately checks arguments and results as well as round trips.

## Experimental Android targets

Android is not a production-supported target. The Linux-hosted experimental
driver accepts `--target android-x86_64` and `--target android-arm64` for
source, local application packages, and experimental standalone library package
builds. Set `VO4_TCC` to the corresponding
Linux NDK wrapper `x86_64-linux-android35-clang` or
`aarch64-linux-android35-clang`. API 35 is currently required. The driver
checks the generated executable's architecture and Android interpreter, and
rejects an incompatible backend without replacing the existing executable.
Library packages produce shared objects and C headers, not APKs.

The NDK uses Clang with an Android target
triple and minimum API level; Android's ARM64 ABI uses ELF but reserves register
x18. See the [NDK toolchain guide](https://developer.android.com/ndk/guides/other_build_systems)
and [ABI reference](https://developer.android.com/ndk/guides/abis).

The experimental driver builds both architectures with static and shared
native providers; source and package executables and C library consumers have run on an x86-64
emulator. A disposable Android application has also loaded a standalone Vo4
library through JNI and called numeric, string, buffer, and error-reporting
exports on that emulator.
Provider-linked standalone libraries have also been cross-built for x86-64 and
ARM64, and both provider kinds have run on an x86-64 emulator. This does not
establish their behavior on an ARM64 device. Provider-linked outputs disable the NDK's default packed
dynamic relocations so the existing origin verifier can inspect them.
The [stock example](../../examples/95_stock_library/) has also run through JNI
on an x86-64 emulator, both natively and through its ARM64 translation bridge,
using NDK-built generated C. That is not native ARM64 device validation.
Shared providers still use normal dynamic-loader resolution and must be
deployed separately; validation does not prevent runtime interposition.
Run the driver tests on a Linux host with:

```sh
python3 tests/harness/run_android_driver_tests.py --compiler /path/to/vo4c --ndk /path/to/linux-ndk
```

Add `--adb /path/to/adb --serial DEVICE` to execute target binaries on a
connected Android device or emulator.

The Android feasibility workflow has compiled generated C with the NDK for
API 35 ARM64 and x86-64, including static and shared C providers. An x86-64
emulator ran both provider variants and a filesystem read/write example.
It also ran child-process launch, error, descriptor-isolation and cleanup
probes as the adb shell user.
Separately, a disposable x86-64 emulator app loaded generated Vo4 code through
a test-only JNI wrapper, exercised its private filesystem and launched a child.
The same app also passed with an ARM64 library through the emulator's native
translation bridge. This is translated execution on an x86-64 Android OS, not
an ARM64 device or an ARM64 operating system. This wrapper
calls the generated executable entry point once; it is not a Vo4 C export or a
supported reusable library interface. Neither probe establishes production
Android support or native ARM64 device behavior.

The existing Linux driver seals snapshots with `memfd_create` and passes
`/proc/self/fd` paths to its linker; these are host-side requirements and must
be evaluated independently for each future compiler host. Generated Linux
process code for non-Android Linux requires `posix_spawn_file_actions_addclosefrom_np`
and reports a platform error if unavailable. Android API levels, app sandbox and
linker behavior, executable and shared-library packaging, native-provider
verification, and cleanup need further testing across Android devices.

Android's `POSIX_SPAWN_CLOEXEC_DEFAULT` is not a drop-in replacement for the
existing isolation contract: Bionic's fallback on kernels without
`close_range` can miss descriptors above a lowered file-descriptor limit.
Bionic also reports some child setup and exec failures as exit status 127
rather than a launch error. The generated Android process code uses a
close-on-exec error pipe and `close_range` instead; syscall errors are reported.
A sandbox that terminates the child for a forbidden syscall can instead expose
a signal exit status. The x86-64 emulator tests cover
descriptors above a lowered limit and injected setup and allocation failures.
They do not establish support on all Android kernels or devices.
See the [Android 15 Bionic spawn implementation](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/libc/bionic/spawn.cpp).

## Linux

- Linux x86-64 on Ubuntu WSL2 has exercised source-file compilation with local
  modules, the compiler API, generated C, allocation accounting, runtime
  allocation failures, and compiler arena cleanup. The Linux filesystem backend
  supports file and directory operations, including staged saves. No-replace
  rename requires kernel and filesystem support for `renameat2`; otherwise it
  reports an error without a non-atomic fallback. Filesystem functions with
  value-only signatures can be used as callables. Process arguments, exit
  status, and child streams have been exercised on Ubuntu WSL2. Child launch
  requires `posix_spawn_file_actions_addclosefrom_np` and reports a platform
  error if unavailable. Local application package builds support scoped
  dependencies, lockfiles, `update`, `--locked`, and `--offline`. Git
  dependencies and targeted updates remain unsupported. On Linux x86-64,
  `--emit-c --c-header` validates native declarations for separate C
  compilation, and optional `--native-lib` inputs can inspect ELF shared-object
  providers without loading them. Source-file and local package executable builds
  can link indexed x86-64 ELF static archives and shared objects, requiring
  exactly one explicit provider per declaration. The driver links sealed
  snapshots. For static providers it checks final addresses, rejecting startup
  or runtime overrides. Shared providers instead use normal Linux dynamic-loader
  search and interposition, so the runtime library can differ from the inspected
  snapshot. Deploy each shared object under its SONAME, or under its input
  basename if it has no SONAME. Distinct shared inputs cannot use the same
  dependency name. GCC and TinyCC have been tested. Linking requires
  `memfd_create` sealing, `/proc/self/fd`, a backend supporting relocatable links
  and assembler input, and supported ELF dynamic relocations; unsupported formats,
  including RELR, fail validation. Final executable dependency names are checked
  for malformed entries and `/proc/self/fd/` or `/dev/fd/` paths. These checks do
  not establish which shared object provides a symbol at runtime.
  Linux TinyCC standalone libraries use a pthread key for per-thread active
  contexts, released when the library is unloaded. Tests exercise pre-existing
  threads, key and activation failures, and repeated load/unload cycles.
  Ubuntu TinyCC 0.9.27 can emit shared providers with local-only symbol version
  entries, which the provider verifier rejects. Build those providers with a
  backend that emits valid exported version metadata, such as GCC or current
  upstream TinyCC. The older TinyCC also cannot link unnamed shared providers
  because it lacks the required `-l:` option; use a provider with a SONAME or
  a newer backend.
  When a backend ignores strict shared-link undefined-symbol checks, native
  library builds additionally require a successful non-executed dependency
  check; backends without the required options fail instead of publishing an
  unchecked library. Unresolved dynamic-symbol warnings in that check are
  treated as errors, even when a transitive runtime dependency might resolve
  them.
  Run the tests with an independently installed Linux TinyCC
  (or GCC for the native tests):

  ```sh
  python3 tests/harness/run_linux_cli_tests.py --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_package_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_core_tests.py --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_filesystem_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_process_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_archive_tests.py --cc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_origin_tests.py --cc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_shared_tests.py --cc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_header_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_library_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  ```

  GCC's `--asan` option on the package, native archive, shared, origin, and library test
  harnesses enables AddressSanitizer for their respective probes.
  The TinyCC builder requires a new, explicit output directory on Linux, so
  the Windows `tiny/` distribution need not be replaced. The Linux compiler
  build requires an explicit output outside `dist/` and `tiny/`.
- [Experimental Linux build commands](../../README.md#experimental-linux-source-builds).
- [Build and test commands](../../README.md#build-on-windows).
- [Planned cross-platform work](../roadmap.md#16-implementation-roadmap):
  TinyCC, compiler and tooling, filesystem, process, native interop, and
  runtime validation all require platform-specific work and verification.
- [Compiler and tooling](compiler.md) and [runtime and verification](runtime.md).
