# Platform support

Linux source and package builds use Clang/LLD, including native-library
validation and linking. Linux source and package builds can select
`--target linux-x86_64` or `--target linux-arm64`; the default is the
compiler's build architecture. A matching Clang toolchain and target sysroot
are the user's responsibility. See the
[ARM64 test command](../../README.md#experimental-linux-source-builds).

The primary Vo4 build and executable pipeline target Windows. Experimental
Linux and macOS drivers do not establish full platform support.

Windows native-header object inspection can
recognize x86-64 COFF declarations as well as legacy ELF objects.
The Windows build script compiles Vo4 itself with a supplied LLVM/MinGW
bundle. Windows source, application-package, and library-package builds use
Clang, including packages with non-ASCII names, with supported COFF archives
or DLL providers. Source `--emit-c` with headers also validates with Clang.
Windows linking rejects legacy ELF native archives; emit-C-only validation can
still inspect them.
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
consumer tests and allocation-failure sweeps. Library packages with no native
providers or supported COFF/DLL providers use private staging and inherit
normal output-directory permissions when published. Unicode package DLL names
must be representable in the active Windows code page for implicit linking;
unrepresentable names are rejected. Published DLLs load by wide path. Direct DLL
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

## Experimental macOS Clang backend

The experimental macOS source-file and package driver uses Clang.
It accepts `--emit-c`, `--c-header`, `--native-lib`, source files, local
package builds, and the weak-collection feature flags. Native
executable builds require matching headers and explicit dylib providers;
`--emit-c` validates supplied headers and, when provided, libraries without
linking. Packages use manifest-declared native inputs and local source
dependencies. Standalone library packages publish a generated C header and a
shared dylib together in a new `.vo4lib` directory, preserving older bundles.
Their exported functions are checked against the generated header, and the
dylib's install name is `@rpath/lib<package>.dylib`.
Filesystem and process support are not established. Set `VO4_CLANG` to the
backend path, or put `clang` on `PATH`. Build with:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /path/to/vo4c
```

The driver stages backend output under a fixed-prefix `/tmp` directory,
validates the resulting native Mach-O, and publishes it only after validation.
By default, the native-library linker does not pass dylib snapshots to Clang:
it binds deferred imports to inspected provider identities after linking. The
linked image's dependencies and chained imports are checked before publication.
Native source, package, and standalone library builds have passed local Apple
Silicon tests; the latest committed snapshot-based driver also passed the
Apple Silicon workflow.
The source loader and temporary stream helpers are reused
from the POSIX-compatible Linux implementation. Apple Silicon is the current
macOS target.
Intel macOS is deferred to day-two development. The source driver also has an
experimental `--target ios-arm64-simulator` path. It links an arm64 executable
against the iOS Simulator SDK and packages it as an unsigned `.app` with an
iOS 15.0 deployment floor. Set `VO4_IOS_SIMULATOR_SDK` to the output of
`xcrun --sdk iphonesimulator --show-sdk-path`; the macOS regression workflow
ad-hoc signs, installs, and launches a smoke app in an available iPhone
simulator. UIKit invokes Vo4 `main()` during launch and can dispatch the
optional entry-module hooks `application_did_become_active`,
`application_will_resign_active`, `application_did_enter_background`,
`application_will_enter_foreground`, and `application_will_terminate`.
Each hook must be a non-generic top-level `void` function with no parameters;
callbacks run synchronously on UIKit's main thread. Bundle identifiers are
generated as `com.vo4.<sanitized-source-basename>`.
For example, the Vo4 program can call UIKit through a C-compatible shim:

`UIKitBridge.h`:

```c
#include <stdint.h>

int64_t vo4_uikit_probe(void);
```

`UIKitBridge.m`:

```objc
#import <UIKit/UIKit.h>
#include "UIKitBridge.h"

int64_t vo4_uikit_probe(void) {
    return [UIApplication class] ? 42 : 0;
}
```

`main.vo4`:

```vo4
extern "C" int64 vo4_uikit_probe();

void main() {
    unsafe {
        print(vo4_uikit_probe());
    }
}

void application_did_become_active() {
    print(7);
}
```

Build from macOS with:

```sh
VO4_IOS_SIMULATOR_SDK="$(xcrun --sdk iphonesimulator --show-sdk-path)" \
  VO4_CLANG="$(xcrun --find clang)" \
  vo4c --target ios-arm64-simulator \
    --c-header UIKitBridge.h --native-source UIKitBridge.m main.vo4
```

The app prints `42` from the shim call and `7` when UIKit reports that it
became active. The iOS host line-buffers standard output so completed lines
are visible while the app remains running.
The C-compatible header is validated against Vo4 external declarations, and
the Objective-C shim source is compiled into the app with UIKit and Foundation.
This permits C ABI wrappers around UIKit; Vo4 does not call Objective-C methods
directly. Native libraries, package builds, arbitrary retained callbacks,
device targets, and device signing remain unsupported, so this is not a
production support claim.
The smoke test passed on an Apple Silicon Mac with an iOS 26.3 iPhone Simulator,
including the shim call and active lifecycle hook. The macOS workflow has not
yet completed successfully on its Apple Silicon runner.

### Historical TinyCC interoperability findings

The following observations describe earlier TinyCC experiments, not the
current production backend. On macOS 15 Apple Silicon and Intel runners, TinyCC built and ran generated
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

The historical iOS SDK experiment cross-built an ARM64 reference library with
Apple Clang and checked its Mach-O platform metadata. Its temporary probe has
been removed; the findings are retained here. On an Apple Silicon Mac with
Xcode 27.2 and iOS SDK 27.2, the tested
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

The current driver now includes an experimental arm64 iOS Simulator source
target; the latest committed version passed its Apple Silicon workflow. Device targets,
SDK header compatibility, target-aware stub and native-provider validation,
broader ABI/runtime tests, and device signing remain future work. An isolated
Apple Silicon prototype combined Vo4, patched TinyCC, Clang and LLD 23.1.5, Clang headers,
and the upstream Apple-platform runtime files. It measured 392.1 MB uncompressed
and 118.6 MB as a gzip archive, excluding the separately installed Apple SDK.
The relocated bundle built and ran a macOS Vo4 program and linked generated Vo4
C to an iOS ARM64 executable with bundled Clang and LLD. The iOS executable was
not signed for a device or run. The prototype supports neither iOS native
declarations nor package builds, and is not a complete or supported iOS
toolchain; the tested upstream distribution did not include iOS sanitizer
runtimes. It did not change Vo4's default backend. Apple SDK and signing
requirements are separate from whether Vo4 bundles its C compiler.

Header validation checks declarations, types, scoped struct layout, external
linkage, fixed arity, and generated C using Clang. Manual linking is outside
the driver's provider checks and leaves library selection and deployment to
the user. The driver checks host-architecture macOS
dylibs without loading them, rejects re-exported dylibs, and requires one
externally exported code definition for each declared function. Standard
universal dylibs are supported when they have one compatible host slice; the
driver inspects that slice. For `--emit-c`, the driver can also inspect indexed
BSD-format macOS static archives, including supported universal slices, without
linking them. Thin archives, Fat-64 containers, and archive linking are not yet
supported. Static archive linking is rejected: safe archive staging and
final static-provider origin verification remain
unimplemented. On a local Apple Silicon Mac, Clang linked a regular archive
through `/dev/fd`, but its linker rejected an unlinked POSIX shared-memory
archive through `/dev/fd`, rejected an anonymous pipe because it could not
be memory-mapped, and rejected an archive on standard input. These
observations do not establish behavior for other linkers or macOS versions.
An isolated LLVM 21.1.8 `ld64.lld` probe linked two archives larger than 1 MiB
each through concurrent inherited pipes, and the resulting dylib returned the
expected result. The probe used a minimal system stub because that linker
rejected the tested macOS SDK's `arm64e.x1` architecture. A separate probe with
LLVM 23.1.5 linked the same two streamed archives against the installed SDK
and ran the resulting dylib successfully.

An isolated Mach-O object rewriting experiment added an alternate-entry
symbol at the archive provider's address, adjusted an external relocation,
and rebuilt the archive index. LLVM 23.1.5 linked it correctly; the alternate
entry and provider had the same final address. When a competing strong
definition replaced the archive's weak provider, their addresses differed.
An internal archive rewriter now inserts alternate-entry witnesses, adjusts
external relocations for a checked subset of Mach-O objects, and rebuilds the
BSD archive index; unsupported metadata is rejected. A regression using LLVM
23.1.5 streamed two rewritten archives larger than 1 MiB concurrently and
checked provider and witness addresses. A private-witness variant keeps marker
names out of linker arguments and survived dead stripping in tested Apple and
LLVM links. Its final-image checker requires each witness to remain a local
code symbol at its provider's address. A separate checker detects name
collisions in inspected Mach-O objects and archives. These checks do not yet
establish uniqueness across every linker input or prove origin by themselves.
An internal streaming runner
feeds multiple archives concurrently, checks complete consumption, and tests
early linker exits, interrupted builds, and resource cleanup. An internal
compiler runner also captures Clang object output in memory; a test checks the
object's symbol names and streams the same bytes to LLVM. Internal validation
can retain the inspected archive slice and track static and dylib providers
separately; mixed-image tests cover deferred dylib binding and reject static
providers resolved as imports. An internal preparer generates private
witnesses, checks object and archive snapshots for collisions, rewrites the
selected archives, and verifies the resulting image. Tests stream multiple
prepared archives through LLVM and reject competing providers and collisions.
The preparer also discovers strong references in inspected object snapshots;
weak-only and indirect references without an already-selected provider fail
closed rather than forcing extraction.
An archive scanner reports references across all members, but those results
cannot determine which members the linker will extract and are not used to
force providers. A member-specific query can instead inspect references from
the unique indexed member defining a selected provider, without considering
unused members. Transitive archive dependencies still need extraction and
provider verification. An experimental streaming path can capture an LLVM link
map through a bounded pipe alongside archive streams and report their descriptor
numbers. A test observes a transitive member in the map without extracting an
unused member. An internal archive rewrite also assigns unique, index-based
member names while preserving object bytes and index bindings; tests cover
duplicate and hostile original names. References can also be inspected by
original member index, including after witness rewriting. Map text alone is
not trusted as extraction proof. An internal parser checks the object table
against supplied input identities and rejects unknown paths, malformed records,
ambiguous member names, and omitted streamed ordinary objects or required
dynamic descriptors. Other allowlisted paths remain optional. Its callers must
still validate every allowed input and use the exact streamed bytes. An internal
collector checks archive identities and gathers references only from members
listed as extracted, without changing the called symbols or forcing unused
members. A two-link experiment uses these
references to add private witnesses for transitive providers, streams the same
captured object and system SDK stub bytes into both links, verifies that reported
archive selection is unchanged, checks their final addresses, and publishes the
staged test image only after verification. The experiment
disables Clang's implicit standard libraries, checks the streamed stub's
descriptor exactly once in the map and observes the system import in the final
image; LLVM also reports an explicitly supplied but unused stub. It
also succeeds after the original stub copy is removed or replaced between
links. On the tested Apple Silicon Mac, LLVM 23.1.5 also
accepted the system stub via an unlinked temporary file descriptor and via a
pipe, and both resulting executables ran. These observations do not validate
the stub's embedded reexports or establish that all indirect inputs are
controlled. The experiment is not yet integrated into production or sufficient
without controlling every linker input.
In particular, on that Mac the SDK's `libSystem.tbd` has 40 TAPI documents,
but an LLVM 23.1.5 `-t` link using the SDK as `-syslibroot` reported opening
39 separate `usr/lib/system/*.tbd` files for the reexports, before using the
embedded documents. With `-Z` and an empty temporary `-syslibroot`, the same
probe reported the embedded documents instead and its executable ran. This is
not a closure validation: missing embedded documents can still cause path
searches, and hostile documents, target mismatches, cycles, and alternative
search paths remain unchecked. LLVM's linker searches library and framework
paths and system roots before embedded documents, so merely snapshotting
`libSystem.tbd` or checking its link-map entry does not capture those external
inputs. In a separate probe, deleting one embedded install-name match caused a
missing-reexport error; adding `-L` let an external stub override a matching
embedded document, and an incompatible replacement failed the link.
Production must not rely on the experiment as proof of input identity.
An executable [LLD trace audit](macos-lld-trace-audit.md) now reproduces a
stronger blocker on that installed linker: an additional symlink reexport to
the same stub (not an embedded replacement) appears with its full bytes in
LLD's reproducer, while both `-t` and the link map remain byte-for-byte
identical to a link without that reexport. This and the linker's read-before-cache
behavior indicate a read without a trace/map record, not general reproducer
completeness.
Descriptor inputs also collapse all embedded document names to one repeated
trace line, and hostile install names can inject unescaped trace lines.
Consequently, a trace/map allowlist is not a fail-closed input-open control;
no production trace validator or static source integration is enabled.
These primitives are not yet connected to library builds. Global witness
uniqueness, including implicit linker inputs, end-to-end integration, and mixed
builds remain unimplemented. In particular, the tested Apple Clang invocation
implicitly links `libclang_rt.osx.a`; its universal archive contains multiple
subtypes for the host CPU. An internal capture path selects and inspects the
exact host slice, including macOS/Mac Catalyst multi-platform and empty
symbol-free objects. A test
disables implicit runtime linking, checks the captured archive for witness
collisions, streams it to LLVM, and executes code extracted from it. Production
linking does not yet use this path or control all other implicit inputs.
The system SDK stub is a dynamic-import source, not a Mach-O object whose
local symbols can supply witnesses. It can nevertheless compete with archive
providers: an LLVM `ld64.lld` regression runs both input orders, checks the
selected `getpid` against the archive's sentinel `-1` or the positive kernel
PID, rejects the opposite execution check, and checks the exact member in the
link maps. On the tested Apple Silicon Mac, the strong archive provider wins
when the archive precedes `-lSystem`; the system
import wins and the member is not extracted when `-lSystem` comes first. A
pathname allowlist for the stub therefore does not establish provider identity. A
production integration still needs to capture and validate the exact SDK
inputs (including any indirect inputs), explicitly control linker selection
and implicit inputs, and verify both archive witnesses and final imports
before publication. The existing map and witness routines alone cannot
establish that boundary.

For executable and standalone library builds, the default path inspects the
dylib in memory and asks Clang to leave declared native calls unresolved. It
inserts the validated provider install names and versions into the resulting
Mach-O and binds each
called symbol to its provider's two-level ordinal. The driver ad-hoc signs
the modified image with `/usr/bin/codesign` and verifies its chained
imports and dependencies before publication. This avoids staging dylib bytes
for Clang and therefore avoids the old snapshot race. It requires a compatible
Apple linker and chained-fixup format, and fails closed if they differ.
The driver emits import anchors for called native functions so that it can
verify their bindings even when the linker discards an unexported caller.
It also rejects a native call if the linker has already resolved that symbol
instead of leaving the requested deferred import.
It does not protect all other build files against a malicious same-user process.

The earlier linker used unlinked read-only regular-file snapshots through
`/dev/fd`; a same-user process could acquire a writable descriptor during
named-file setup and tamper with the snapshot after unlink. That path has been
removed. The compatibility flag `--allow-unsafe-macos-native-snapshots` warns
and uses deferred native linking instead; it no longer enables snapshots.
Distinct libraries with the same install name, the system runtime install
name, and a standalone output library's own install name are rejected. Deploy
the original dylibs separately using their install names; validating a link
does not pin the runtime file or prevent loader
interposition. On a local Apple Silicon Mac, a separate Clang-built probe
returned `7` from its original dylib, `9` after that dylib was replaced at the
same install name, and `11` with a `DYLD_INSERT_LIBRARIES` interposer. This
demonstrates loader behavior, not every signing policy. An ad-hoc
hardened-runtime executable in the same experiment could not load even the
ad-hoc-signed original dylib, so ad-hoc signing is not a drop-in solution.
Exact runtime identity requires a separately designed and validated
OS-enforced deployment policy; a same-user process able to replace the
executable itself is outside ordinary filesystem-permission protection.
Source and package builds can opt into `--require-pinned-native-libraries`.
It rejects every build declaring a native library until provider pinning is
implemented; builds without such libraries remain allowed. It does not claim
to pin system libraries or protect other build inputs. The option cannot be
combined with `--emit-c` or the iOS Simulator target. Ordinary builds continue
to use the unpinned runtime behavior above.

The local staging investigation also found that macOS `F_SETLEASE` failed with
`EPERM` without Apple's private file-lease entitlement. Neither this facility
nor advisory file locks are a generally available snapshot seal.
The inspected TinyCC source at revision
`6b8bc7fc03fc49d4bbf85bf675b17a3eba4ff634` emits flat-namespace bindings for
ordinary dynamic imports, so validating an input dylib cannot by itself
guarantee the function selected by the runtime loader. Its dylib reader also
follows re-exports; an untrusted input must be validated before handing it to
that reader. The snapshot-input path rejects re-exports instead.

The earlier TinyCC native driver and pointer bridge were exercised on Apple
Silicon; both Clang native-linking paths have passed local Apple Silicon source
and package tests. This does not establish
general ABI compatibility. The experimental iOS Simulator path
does not yet validate native providers or device signing; a successful macOS
build alone is not sufficient to claim iOS support.

## Linux x86-64 C struct ABI probe

On Ubuntu WSL2 x86-64, TinyCC 0.9.28rc `mob@6b8bc7f` and GCC 15.2.0
each passed the C-only struct probe when used for both caller and provider.
However, passing a struct containing `int64_t` and `double` by value failed
when the caller and provider used different compilers, in both directions.
An isolated probe observed the TinyCC provider receiving the wrong floating
field from a GCC caller. This is a demonstrated blocker for that by-value
interop combination, not proof that TinyCC is unsuitable for all targets.

The historical [probe](../../tests/harness/run_apple_clang_smoke.py) also checks struct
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
builds. Set `VO4_CLANG` to the corresponding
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
  dependency name. Clang/LLD is the production backend. Linking requires
  `memfd_create` sealing, `/proc/self/fd`, a backend supporting relocatable links
  and assembler input, and supported ELF dynamic relocations; unsupported formats,
  including RELR, fail validation. Final executable dependency names are checked
  for malformed entries and `/proc/self/fd/` or `/dev/fd/` paths. These checks do
  not establish which shared object provides a symbol at runtime.
  Earlier TinyCC experiments covered per-thread library state and exposed
  backend-specific limitations in symbol-version metadata and unnamed shared
  library linking. These are historical findings, not requirements of the
  Clang/LLD path.
  When a backend ignores strict shared-link undefined-symbol checks, native
  library builds additionally require a successful non-executed dependency
  check; backends without the required options fail instead of publishing an
  unchecked library. Unresolved dynamic-symbol warnings in that check are
  treated as errors, even when a transitive runtime dependency might resolve
  them.
  Run the tests with Clang/LLD as the backend and GCC for auxiliary C probes:

  ```sh
  python3 tests/harness/run_linux_cli_tests.py --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_package_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_core_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_filesystem_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_process_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_archive_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_origin_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_shared_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_header_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_library_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  ```

  GCC's `--asan` option on the package, native archive, shared, origin, and library test
  harnesses enables AddressSanitizer for their respective probes.
  The Linux compiler build requires an explicit output outside `dist/` and
  `tiny/`.
- [Experimental Linux build commands](../../README.md#experimental-linux-source-builds).
- [Build and test commands](../../README.md#build-on-windows).
- [Planned cross-platform work](../roadmap.md#16-implementation-roadmap):
  compiler and tooling, filesystem, process, native interop, and
  runtime validation all require platform-specific work and verification.
- [Compiler and tooling](compiler.md) and [runtime and verification](runtime.md).
