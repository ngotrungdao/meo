# macOS backend and linker evidence

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Experimental macOS Clang backend

The experimental macOS source-file and package driver uses Clang.
It accepts `--emit-c`, `--c-header`, `--native-lib`, source files, local
package builds, and the weak-collection feature flags. Native
executable builds require matching headers and explicit dylib providers;
`--emit-c` validates supplied headers and, when provided, libraries without
linking. Packages use manifest-declared native inputs and local source
dependencies. Standalone library packages publish a generated C header and a
shared dylib together in a new `.meolib` directory, preserving older bundles.
Their exported functions are checked against the generated header, and the
dylib's install name is `@rpath/lib<package>.dylib`.
The linked export-consumer test in the package harness supplies an explicit
`-rpath` to the generated bundle to resolve that install name; the harness
passed with `DYLD_LIBRARY_PATH` and `DYLD_FALLBACK_LIBRARY_PATH` unset. This
test setup does not guarantee that an arbitrary consumer or deployment has a
suitable runtime search path.
Process argument access and exit status are supported for ordinary and
scheduled macOS executables. Filesystem and child-process support are not
established. Set `MEO_CLANG` to the
backend path, or put `clang` on `PATH`. Build with:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /path/to/meoc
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
iOS 15.0 deployment floor. Set `MEO_IOS_SIMULATOR_SDK` to the output of
`xcrun --sdk iphonesimulator --show-sdk-path`; the macOS regression workflow
ad-hoc signs, installs, and launches a smoke app in an available iPhone
simulator. UIKit invokes Meo `main()` during launch and can dispatch the
optional entry-module hooks `application_did_become_active`,
`application_will_resign_active`, `application_did_enter_background`,
`application_will_enter_foreground`, and `application_will_terminate`.
Each hook must be a non-generic top-level `void` function with no parameters;
callbacks run synchronously on UIKit's main thread. Bundle identifiers are
generated as `com.meo.<sanitized-source-basename>`.
For example, the Meo program can call UIKit through a C-compatible shim:

`UIKitBridge.h`:

```c
#include <stdint.h>

int64_t meo_uikit_probe(void);
```

`UIKitBridge.m`:

```objc
#import <UIKit/UIKit.h>
#include "UIKitBridge.h"

int64_t meo_uikit_probe(void) {
    return [UIApplication class] ? 42 : 0;
}
```

`main.meo`:

```meo
import std.console { print };
extern "C" int64 meo_uikit_probe();

void main() {
    unsafe {
        print(meo_uikit_probe());
    }
}

void application_did_become_active() {
    print(7);
}
```

Build from macOS with:

```sh
MEO_IOS_SIMULATOR_SDK="$(xcrun --sdk iphonesimulator --show-sdk-path)" \
  MEO_CLANG="$(xcrun --find clang)" \
  meoc --target ios-arm64-simulator \
    --c-header UIKitBridge.h --native-source UIKitBridge.m main.meo
```

The app prints `42` from the shim call and `7` when UIKit reports that it
became active. The iOS host line-buffers standard output so completed lines
are visible while the app remains running.
The C-compatible header is validated against Meo external declarations, and
the Objective-C shim source is compiled into the app with UIKit and Foundation.
This permits C ABI wrappers around UIKit; Meo does not call Objective-C methods
directly. Native libraries, package builds, arbitrary retained callbacks,
device targets, and device signing remain unsupported, so this is not a
production support claim.
The smoke test passed on an Apple Silicon Mac with an iOS 26.3 iPhone Simulator,
including the shim call and active lifecycle hook. The macOS workflow has not
yet completed successfully on its Apple Silicon runner.

### Historical TinyCC interoperability findings

The following observations describe earlier TinyCC experiments, not the
current production backend. On macOS 15 Apple Silicon and Intel runners, TinyCC built and ran generated
Meo C with a scalar provider, and its self-compiled C struct probe passed.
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
directions, including aliased pointers. These checks do not establish Meo struct
interop, general shared-library compatibility, or Apple ABI compatibility. The
initial workflow dispatch was cancelled because its `macos-14` runner was
no longer supported.

The historical iOS SDK experiment cross-built an ARM64 reference library with
Apple Clang and checked its Mach-O platform metadata. Its temporary probe has
been removed; the findings are retained here. On an Apple Silicon Mac with
Xcode 27.2 and iOS SDK 27.2, the tested
TinyCC rejects `-target`, `-isysroot` and `--sysroot`, produces macOS images,
and emits ELF objects that Apple's iOS linker rejects. Apple Clang compiled and
linked generated Meo C as an iOS ARM64 executable; TinyCC failed to compile it with iOS-only headers,
even with experimental compatibility feature macros. A CoreFoundation header
also failed; TinyCC rejects the framework search option `-F`.

TinyCC can read iOS SDK text stubs, but its tested parser accepted an
x86-64 macOS-only stub for an ARM64 build; Apple Clang's iOS linker rejected
the same stub. Its symbol list parsing does not filter stub target entries.
Do not treat these stubs as verified iOS providers without target-aware
validation. An isolated experiment changed the upstream TinyCC image platform
and version constants and linked a small C program against the iOS libSystem
stub. It produced an iOS-labeled, ad-hoc-signed image, but failed on generated
Meo C with iOS-only headers. Changing metadata alone is not an iOS toolchain.
The experiment was not integrated into Meo. No TinyCC-generated iOS image has
been device-signed, installed, or executed.

The current driver now includes an experimental arm64 iOS Simulator source
target; the latest committed version passed its Apple Silicon workflow. Device targets,
SDK header compatibility, target-aware stub and native-provider validation,
broader ABI/runtime tests, and device signing remain future work. An isolated
Apple Silicon prototype combined Meo, patched TinyCC, Clang and LLD 23.1.5, Clang headers,
and the upstream Apple-platform runtime files. It measured 392.1 MB uncompressed
and 118.6 MB as a gzip archive, excluding the separately installed Apple SDK.
The relocated bundle built and ran a macOS Meo program and linked generated Meo
C to an iOS ARM64 executable with bundled Clang and LLD. The iOS executable was
not signed for a device or run. The prototype supports neither iOS native
declarations nor package builds, and is not a complete or supported iOS
toolchain; the tested upstream distribution did not include iOS sanitizer
runtimes. It did not change Meo's default backend. Apple SDK and signing
requirements are separate from whether Meo bundles its C compiler.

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
An executable [LLD trace audit](../audits/macos-lld-trace-audit.md) now reproduces a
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
