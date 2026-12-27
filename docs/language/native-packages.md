# Native packages — compiler, runtime and package boundaries

> **Status:** current · **Authority:** normative language design · **Owner:** native packages

See the [Phase 10 contract](#phase-10-native-package-contract) for current placement, ownership and package acceptance rules.

**8.3.14.2 design decision · 2026-12-22 UTC**

This is the target architecture for Phase 8. The [revision 9 audit](../records/audits/native-package-audit.md)
records what ships today. This decision adds no syntax, manifest keys,
runtime exports or ABI changes. Existing [language guarantees](core-library-boundary.md)
apply throughout migration.

## Placement rule

Ask what must still work if an application imports none of the standard
packages. The compiler must still check every language rule. The runtime
must still support the operations needed by that program. A package owns
the meaning of its API, its platform calls and its choice of dependencies.

| Layer | Responsibilities | Boundary |
| --- | --- | --- |
| Compiler | Resolve types, visibility, ownership, lifetimes, generic calls, suspension and unsafe operations. Lower ordinary calls and check C signatures. | A module name cannot grant a new parameter type, ownership privilege or exception layout. |
| Driver and resolver | Locate the distribution, resolve canonical modules, check revisions and target support, prepare native inputs, invoke Clang and publish successful builds. | Package discovery may know standard names. Operation names and platform implementations belong to packages. |
| Core runtime | Maintain owner records, embedded identity, weak expiry, value storage, exception unwinding, isolate state, scheduling, cancellation and final release. | Expose documented, general operations. Private runtime layouts, owner stacks and scheduler internals stay private. |
| Package Meo | Define public types, overloads, validation, limits, errors, conversions and resource wrappers. Choose when to publish results. | Use ordinary language rules across imports, closures, generics and callable references. Keep native calls behind a small audited surface. |
| Package C | Implement host calls, platform conventions, temporary native storage and handle release routines. Return documented status and outputs. | Keep C pointers within their agreed lifetime. Never retain an unregistered managed pointer, construct compiler-private objects or jump across Meo cleanup. |

A replacement implementation must work with the same compiler executable.
Rebuilding the consuming application is expected. Standard and third-party
packages use the same documented interop capabilities. A renamed copy has
its own module identity and its own exception types.

## Ownership and failure rules

The [ownership model](ownership.md) and [native interoperability rules](io-and-native.md)
govern both sides of the boundary.

1. **One owner.** Strong managed roots live in function scope or approved
   isolate-owned class statics, subject to each type's restrictions.
   Embedded fields and collection elements belong to their owning tree.
   Weak references never extend lifetime. A C global cannot keep a Meo
   object alive. Static storage cannot bypass a local-only restriction.
2. **Borrow for a bounded call.** Validate identity, capacity, offset,
   length and mutability before access. A synchronous native borrow ends
   on return. C must respect the supplied bounds and cannot free or retain
   the borrowed storage. Use a length-delimited span for data containing
   NUL. Validate terminated paths and reject embedded NUL before host use.
3. **Acquire before publishing.** Each successfully acquired handle needs
   one responsible owner and a matching release contract. Until a transfer
   succeeds the producer must clean up on failure. After transfer only the
   receiving owner releases it. Keep existing owners valid until successful
   replacement where the operation promises that guarantee.
4. **Unwind deterministically.** On every supported exit, including early
   return, failed construction, exceptions, cancellation and fatal unwind,
   run registered cleanup in the language-defined order. Mandatory cleanup
   must work without fresh allocations. Preserve failure priority and report
   secondary close errors separately. Never retry release of an already
   consumed handle.
5. **Keep unsafe promises explicit.** The compiler checks the call site
   and declared types. Native code remains responsible for bounds, release,
   callback retirement and thread behavior. `atomic_safe` is a native
   promise. A synchronous host call may block. Atomic blocks provide no
   rollback, and a blocked native call can delay cleanup.

## How results cross the boundary

| Case | Required behavior |
| --- | --- |
| Binary read or write | Borrow the caller's permitted storage or use bounded staging. Validate returned counts. Preserve documented short transfers and partial effects. |
| Owned text | Keep input bytes under an owner while validating and decoding. Publish a completed Meo string once. Release staging on encoding errors and allocation failure. Preserve EOF separately from an empty result. |
| List output | Build a temporary owned result. Validate limits, finish enumeration and close the search handle before replacing the destination. Preserve the old list on failure. |
| Native error | Capture the primary operation and host code before cleanup can overwrite them. Return secondary close details separately. Construct the package's typed exception in Meo after native cleanup is secured. |
| Committed external effect | Document the point of commitment. For example, a successful file replacement remains committed if printing confirmation later fails. |

The [filesystem contract](../records/audits/filesystem-audit.md) is the reference for these
distinctions. Revision 9 grants selected filesystem functions special
buffer parameters and constructs managed results in generated C. These
are migration gaps. If ordinary interop cannot preserve a guarantee, keep
the working path until a general capability has been specified and tested.
Do not expose a raw managed layout or add a package-name exception.

## Asynchronous operations

Use the existing [package operation contract](async-runtime.md#package-operations-789)
first. `NativeBuffer.runAsync` supports scoped blocking work on staged bytes
with optional read-only local resources and separate error storage. It suspends through wrappers,
so it cannot be reached from atomic blocks or cleanup. The existing
[byteops example](../../tests/fixtures/modules/byteops/byteops.meo) is a
reference for this path.

| Stage | Runtime responsibility | Package responsibility |
| --- | --- | --- |
| Admission | Check capacity, isolate, owner identity and resource availability. Establish operation lifetime before submission. | Validate request semantics, encode bounded inputs and identify the required resource. |
| Execution | Schedule work and enforce deadline, cancellation and delivery rules. | Use only admitted storage and permitted handles. Report completion and actual byte counts. |
| Cancellation or close | Revoke delivery when required. Reject new work on a logically closed resource. Keep storage live until final access is acknowledged. | Stop platform work where supported. Acknowledge only after the last possible native access. |
| Completion and shutdown | Validate destination identity and epoch before committing bytes. Retire operations once, drain pending access and release deferred handles. | Dispose unclaimed native results, translate delivered statuses and close platform-specific resources exactly once. |

Timeout or cancellation alone cannot prove the worker has stopped. The
runtime may need to retain operation storage after the caller unwinds.
Readiness watches, variable-length file results and child pipes require
separate evaluation. The private file and TCP registrations found in the
audit do not constitute a public backend ABI. Keep registration, shutdown
and delivery rules common across providers. Package-specific worker and
readiness code belongs with the provider.

## Dependency and compatibility policy

- Standard packages may import one another. Resolve dependencies once by
  canonical identity, including native inputs. Reject cycles and escapes
  from the distribution. A standard package cannot depend on its caller.
- Imports remain lexical. Transitive dependencies do not grant access to
  private declarations or inject names into the caller. Current CLI
  `std.*` and legacy `builtin.*` spellings share a provider. Preserve
  compiler-only legacy hosts separately during migration.
- Follow [existing package resolution](core-packages.md). A standard
  import already contributes a resolver edge. Declare additional manifest
  dependencies only when required. Share utilities through explicit APIs.
  Libraries report errors to callers without forcing console output.
- Keep existing C and C++ ABI contracts, target gates, diagnostic behavior
  and public call forms. Revision 9 `native.source` inserts one source
  into generated C. It shares the translation unit and carries no isolation
  guarantee against unsafe C. Evaluate mixed source and archive validation,
  multiple sources and target selection before extending the manifest.

## Migration decisions by package

| Area | Keep in core | Package work and prerequisite |
| --- | --- | --- |
| Native and text | Pointer and release checks, string representation, value lifetime and ABI encoding | Move decoder policy, error declarations and reusable conversions only after implicit `writeUtf8`, `copyUtf8Z` and generic native uses retain correct exception identity without adding user imports. |
| Console | General buffer and C call support | Keep I/O and formatting in the package. Recheck its native dependency after decoder extraction. |
| Filesystem | General borrowing, transfer, unwinding and operation lifetime | Move paths, handles, metadata, directory staging, file workers and `FileError` translation. Preserve callable behavior and close-error priority. |
| Process | Startup argument storage, final exit handoff and generic resource lifetime | Move argument access, status validation, child launch, wait, pipes and platform cleanup. Preserve startup without a process import. |
| Network | Generic suspension, deadlines and deferred release | Revision 16 moves socket operations and `NetworkError` to [std.net](#network-readiness). |
| Collections | Embedded identity, weak expiry, destruction and mutation safety | Evaluate utility extraction per operation in 8.7. Require equivalent failure behavior before removing intrinsics. |

## 8.3.14.3 Common package layout

Use the same source layout for standard and ordinary libraries. The
installed standard distribution adds catalog naming and revision checks.
This section defines where to put new files. Existing packages and shared
tests can migrate incrementally.

### Source tree

The example uses [console](../../stdlib/console) as a working package.
The `tests/` subtree illustrates the convention for new package-local tests.

```text
stdlib/console/
  meo.toml
  src/
    console/
      console.meo
      api.meo
  native/
    console.h
  tests/
    client/
      meo.toml
      src/client/main.meo
    native/
      console_probe.c
    fixtures/
    README.md
```

| Path | Rule |
| --- | --- |
| `meo.toml` | One manifest per package root. A test client has its own application root outside the shipped sources. |
| `src/<name>/*.meo` | Required entry module. Match the lowercase catalog name, directory, `package.name` and `module <name>;` exactly. Use `std.<name>` at the import site. |
| `src/<name>/<name>.meo` | Conventional module anchor. A module-only file is sufficient when the implementation lives in `api.meo`. The filename has no special loader semantics. |
| `src/<name>/api.meo` | Public declarations and wrappers, private C declarations and any helpers required by the legacy fallback. Keep `unsafe` calls small and private. |
| `src/<helper>/*.meo` | Optional sibling module for shared implementation. Declare and import it explicitly. Use language visibility for access control. A directory name alone grants no privacy. |
| `native/` | Optional package-owned implementation and declared native inputs. Keep test code, generated programs and build scratch files elsewhere. |
| `tests/` | Optional repository-only client, probes, data and instructions. Create subdirectories only as needed. |

The [distribution builder](../../scripts/build.py) stages `meo.toml`,
`src/*/*.meo` and eligible files recursively under `native/` beside the
compiler. A nested source such as `src/console/internal/io.meo` is skipped.
Keep test packages, lockfiles and outputs out of the distribution. Edit the
repository copy. Publishing a new toolchain replaces its staged library.

**Legacy hosts.** The [fallback generator](../../scripts/embed_basic.py)
reads only `src/<name>/api.meo` for each standard entry module. Splitting
required code across files or importing an unavailable helper can break
resolver-free builds even if CLI builds pass. Keep the fallback complete
and verify both paths before such a split. Refresh generated declarations
when changing fallback inputs. Changing only the C implementation at its
existing path requires rebuilding the consumer, with no compiler rebuild.

### Manifest and dependencies

The following is the [shipped console manifest](../../stdlib/console/meo.toml).

```toml
[package]
name = "console"
kind = "library"
stdlib_revision = 30

[native]
source = "native/console.h"
```

- Use `kind = "library"` and omit `package.entry`. Standard packages and
  their installed library dependencies must match the compiler revision.
  Optional `version` metadata does not override this check. Omit
  `stdlib_revision` when testing an ordinary third-party copy.
- Omit `[native]` for pure Meo. Omit empty `[dependencies]` tables.
  Place package metadata before either table. The
  [manifest reader](../../driver/common/package_manifest.c)
  rejects unknown keys.
- Import the standard APIs a module uses. Console already imports
  `builtin.native` without a manifest dependency. Use the existing
  [package rules](core-packages.md) for declared dependencies. Resolve
  local paths relative to the declaring manifest. Installed standard
  dependencies must stay inside the distribution. Never make a shipped
  library depend on its test client.
- Keep implementation dependencies private to the consuming module.
  Preserve canonical type identity across standard and legacy imports.
  Test a renamed ordinary package through a local path dependency and
  an ordinary import, without adding a standard catalog entry.

### Native inputs after R8

The package driver accepts the same native inputs for ordinary and standard
providers. Use `source` for a single file or `sources` for ordered fragments.

```toml
[native]
sources = ["native/common.h", "native/{os}/io.h", "native/{target}/abi.h"]
```

For a Linux ARM64 target the last two paths resolve to `native/linux/io.h`
and `native/linux-arm64/abi.h`. Each source, header or library path accepts
one optional placeholder. `{os}` selects the first target component and
`{target}` selects the [full driver target](core-packages.md#native-adapters-in-826).
Selection follows the build target, including cross builds. There is no
host fallback. The compiler validates package containment after expansion.
Repeated or mixed placeholders, duplicate canonical source paths, empty
sources, embedded NULs and missing inputs fail before publication.

The driver inserts fragments into one C translation unit, separated by a
newline. Use unique static names, put shared declarations first and finish
each fragment with a complete C line. A source list must be nonempty.
The same readiness and linked symbol rules apply to both spellings.

### Native notifications and immediate replies

Choose the boundary by asking when the native caller needs its answer.

| Provider requirement | Package implementation | Release point |
| --- | --- | --- |
| Report an integer event for later dispatch | Use [`NativeCallback`](syntax.md#retained-native-callbacks) with an explicit `s_` owner and a named handler. | Close revokes delivery. Keep the registration and its queue charged through final native acknowledgement. |
| Return the number of bytes accepted before C continues | Use a [fixed-signature C adapter](../../tests/fixtures/curl146/adapter.c) and a private, bounded C buffer. | Keep callback data alive through handle cleanup. Publish only the completed result. |
| Decide in Meo whether to request another row | Use a [pull loop](../../tests/fixtures/replies1510/api.meo). Call the predicate on an independent value after the native call returns. | Copy each column before advancing. Finalize the statement before closing its database. |
| Compute a scalar while a provider is running | Use [`c_reply<Input, Output>`](syntax.md#synchronous-scalar-replies) with the exact callback and ticket ABI. The provider supplies the writable result slot. | Stop on status 1 and release all native state before returning. |
| Compare values, transform records, copy text or observe a snapshot during a call | Use [ordered replies](syntax.md#ordered-synchronous-replies) with [reviewed slot contracts](../guides/native-review.md#generate-an-ordered-synchronous-reply). | Discard dispatch scratch after each answer. Expire every ID and ticket before returning to Meo. |
| Run blocking work or wait for readiness | Use [staging and leases](native-results.md#36-async-completion). Keep native work off the managed heap. | Cancellation revokes delivery. Wait for final native access or disarm before releasing the lease. |

A successful integer post copies eight payload bytes into one of four
slots. It cannot report the result of running a handler. Treat full as
backpressure, and closed as terminal. Never spin on a full queue or wait
for a Meo task from the stop function. On failed start, quiesce every post
before returning null. After successful start, stop is a request. Signal
`done` once all posts have returned and no future access is possible.
An early, missing or repeated acknowledgement violates the unsafe provider
contract. The runtime cannot prove quiescence for a third-party library.

[Generated event bindings](../guides/native-review.md#generate-bounded-events)
use this same integer API. A private package queue holds the reviewed
fields. Only an integer ticket crosses the runtime boundary. The owning
task checks readiness before dispatch and the adapter validates object
identity immediately before calling a named Meo handler. Use this
executable-only profile when the provider can defer delivery, stop
without blocking and acknowledge its last use.

The [copied-event experiment](../../tests/fixtures/retained_callback_probe.h)
is test-only. Four prepaid slots each hold 0–256 bytes plus a length.
The caller owns the source and lends it only until post returns. A null
source requires zero length. Admission copies counted bytes, including NUL,
without retaining a pointer or allocating per post. Full, closed and invalid
posts consume no slot and copy nothing. The caller decides whether to retry
a full queue later. Failed start refunds the reservation. Close discards
pending data and final acknowledgement releases the storage. Wider payloads
and a public byte callback API still require a separate design decision.

The [offline libcurl example](../../tests/harness/native_curl_tests.py)
uses a five-byte sink to make short writes observable. Its C writer checks
multiplication and capacity before copying, returns exactly the accepted
byte count, and keeps a failed prefix private. Cancellation before transfer,
during a write or after completion suppresses publication. The application
receives a count or failure after native cleanup. The sample owns libcurl
initialization in a single-threaded test process. A shared package must
coordinate global lifetime across users and keep any blocking transfer
off the scheduler. Never let a Meo exception cross a C callback frame.

### Offline package review and delivery

Phase 14.4 supplies repository tools for trusted local desktop projects.
They add no manifest keys, compiler commands, LSP actions or automatic
downloads. The [example writer](../../tests/harness/native_delivery_tests.py)
creates complete consumer and library packages with the installed compiler.
Use an unused output directory. Substitute the installed `meo.exe` on Windows.

```sh
python tests/harness/native_delivery_tests.py --compiler dist/meo --examples demo
```

| Directory under `demo` | Provider in `adder` |
| --- | --- |
| `inline` | An inline adapter from `source`. Ordered `sources` is its multi-file form. |
| `unit` | A declaration header plus independent `add.c`. |
| `prebuilt` | A header and a target-built archive or macOS dylib. |
| `mixed` | A linked `simple_add` with a private inline `local_zero`. |
| `shared` | A target-built DLL, shared object or dylib for explicit deployment. |

Run `meo update` from the example's `addapp` directory first. Return to
the repository root. Substitute the correct installed compiler throughout.

```sh
meo-bind --root demo/unit pin addapp native.json
meo-bind --root demo/unit build addapp native.json
meo-bind --root demo/unit inspect adder/add.h report.json --provider-version-file adder/VERSION --symbols simple_add
```

The [installed C author](../guides/native-review.md#installed-c-author-workflow)
uses the matching compiler beside it. The Python reference remains
available for comparisons. Use a common workspace root
containing the project and all local path dependencies. Keep pins and review
files under version control. Use `verify` in place of `build` to compare
without building. A pin covers manifests, declared native files, transitive
Clang dependencies, target triple, compiler, Clang wrapper and available
Clang and LLD binaries. Project paths are relative. A relocated project may
need `meo update` to refresh its ordinary graph lock. Review intentional
changes before replacing the pin. Normal `--locked` still permits source edits.

For an [indexed thin archive](#portable-archive-inputs), `thin_members`
maps its path to the ordered list of referenced paths relative to the
review root, including nested containers. Each archive hash also covers
the member offsets and index order. `inputs` records the SHA-256 of the archive and of every referenced
object, including unused ones. The tool follows the target placeholders
for the review host. Changing only a member invalidates the pin even when
the archive bytes and `meo.lock` stay unchanged. Review and repin older
inventories that omitted these objects. Review checks the member list and
bytes. The package driver verifies the object target and definitions.

This prototype inventories all declared files in the local graph, including
unused inputs. It handles literal paths and the desktop target placeholders.
Use self-contained translation units and headers. The scan preprocesses
each inline file independently. It cannot model macros supplied by generated
C or earlier inline fragments. For `native.select` it records all candidates
and their presence or absence. Unknown settings fail closed. The inventory does not snapshot the OS, every toolchain
dependency or runtime loader state. Use a stable, trusted checkout. This is
a drift check, not protection against simultaneous edits. Clear `MEO_CLANG`.
The tool clears ambient C include and library search overrides, including
Xcode's injected `CPATH`. Only the existing driver builds with `--locked`.

**Configured C discovery.** The entry header is public. Add a workspace-relative
`--public-root` for each package directory whose reached declarations should
also be public. Review a specific set of names with `--symbols`. For example,
given an entry header that includes `api/sum.h`, run

```text
meo-bind --root . inspect adder/add.h api.json --public-root adder/api --symbols simple_add "struct Row" LIMIT --constants LIMIT
```

The installed target Clang preprocesses the entry as a C99 include, using
the nearest package's ordered `include_dirs` and integer `defines`. Public
roots filter the result. They never change the include search path or load
unreferenced files. Keep private headers outside those roots. Private and
system inputs remain hashed dependencies. Only active public declarations
and macros enter the API. Requesting a private integer constant fails.

Read `discovery.requested` for each outcome and `discovery.api` for details.
Use `struct Row`, `union Row` or `enum Row` for a tag that shares its spelling
with a function or typedef. Compatible declarations share an entry with
all source sites, documentation and separate macro spelling locations.
Byte offsets are zero-based, lines and byte columns start at one, and range
ends are exclusive. Macro expansion coordinates refer to the invoking token.
For absent names the tool reports private origins or matching public source
lines with enclosing conditions where available. These textual hints cannot
identify names constructed only in a disabled macro expansion.

The report records C ranks, typedefs, qualifier depth, callback prototypes,
array bounds before parameter adjustment and target record layouts in bits.
Named enums include their compatible integer type, size and alignment in
bytes. An anonymous enum without a typedef exposes its enumerators only.
Function-like macros require adapters. Target measurements use the frontend
without linking or running vendor code. See the [discovery record](../records/phase-15/configured-headers.md).

**Scalar fragments.** Inspection uses the installed Clang AST. Only direct
ordinary C prototypes with supported scalar parameters and scalar or `void`
results are candidates. A `void` parameter list expresses zero arguments.
C integer ranks retain their `c_` aliases. Standard fixed-width types use
the matching Meo width. The supported size, difference, pointer-sized and
maximum-width integer typedefs retain their `c_` aliases. C `_Bool`, `float`
and `double` map to `bool`, `float32` and `float64`.
The separate [package generator](../guides/native-review.md#generate-a-package)
can emit reviewed C adapters and selected pointer bindings.
[Resource generation](../guides/native-review.md#generate-resource-owners)
uses existing field dependencies, transfer predicates and scoped buffer
borrows. Its child registry and retained byte store are package-private C
helpers. They add no compiler or runtime lifetime guarantees for foreign code.
Inspect the original
header alongside the unsupported list, which covers skipped declarations
and direct macro definitions. Follow the [versioned review guide](../guides/native-review.md)
to supply an explicit contract or exclusion for each selection and read
the expanded result before generation. The old five header-wide answers
cannot establish per-parameter ownership. Inspect again with a provider
version and review each binding before generating new files. Existing
published fragments continue to build.

**Integer constants.** Request named enumerators and simple object-like
integer macros from the selected target. For example, run these commands
from a workspace with a package called `adder`.

```text
meo-bind --root . inspect adder/add.h report.json --constants LOW READ_BIT MASK
meo-bind --root . verify-constants adder/add.h report.json --assertions constants.h
```

The report records expression width, signedness and value using target
Clang. Enumerator expression types may differ from the compatible integer
type of the enum. Keep the [integer alias](syntax.md#c-enum-calls-through-integer-aliases)
for the ABI and explicitly map values to Meo enums or flags. Review per
target. Include the resulting assertions after the vendor header in the C
adapter to check drift during ordinary builds. No vendor program runs
during extraction. Use an adapter for function-like macros.

For [aliased imports](syntax.md#explicit-c-binding-names), `linked_symbols`
and `native.select` refer to the C spelling. For example, use
`"vendor_read"` for `readPoint(...) as "vendor_read"`. A tag selector
uses the tag identifier alone, without the `struct` keyword.

For a generated binding library with local dependencies, use the
[locked workspace publisher](../guides/native-review.md#deliver-a-locked-native-workspace).
It ships an offline application project with its data, notices, native
provider graph and an independently verifiable receipt. The flat staging
workflow below remains available for an already built executable.

**Deployment.** Pin `demo/shared` separately after updating its application.
Use `--ship` once per redistributable shared library after verifying its
license. For example, on Linux use the following commands.

```sh
meo-bind --root demo/shared pin addapp shared.json
meo-bind --root demo/shared stage addapp shared.json delivery --ship adder/libadder.so
```

The prototype copies the program and explicitly authorized declared files
into one flat image. Duplicate basenames, absent inputs, undeclared files
and omitted conventional shared libraries fail staging. It compares hashes
and atomically replaces `current.json` with the image directory and program
name. Launch the indicated executable. Keep old images until readers finish.
A successful copy cannot guarantee runtime compatibility. Inventory and
test any additional loader dependencies separately.

| Host | Verified build inputs | Clean launch |
| --- | --- | --- |
| Windows x64 | Indexed COFF archive or direct DLL. The generated import `.lib` was rejected. | Ship `adder.dll` beside the executable. |
| Linux x64 | Indexed ELF archive or shared object with SONAME. | Point a child-only `LD_LIBRARY_PATH` at the absolute image directory. |
| Experimental macOS arm64 | [Indexed Mach-O archive](#static-archives-on-macos-arm64) or dylib with deferred binding. | Ship only the dynamic providers, using an install name such as `@loader_path/libadder.dylib`. |

### Objective-C behind a C interface

A Mac package author can keep Foundation code in a prebuilt arm64 dylib.
The [badge example](../../tests/fixtures/objc152f/badge.meo) exposes
`snapshot(string v_label, int64 v_value)`. It creates a native badge, sets
its number, copies it and closes the original before reading the copy.
The example accepts nonnegative values that fit a C `int`. A negative
result identifies a native error. Meo checks the conversion before the call.

For the example, run this in [the fixture directory](../../tests/fixtures/objc152f)
on an arm64 Mac with Apple developer tools installed.

```sh
/usr/bin/clang -std=c17 -arch arm64 -mmacosx-version-min=11.0 \
  -fvisibility=hidden -DBADGE_BUILD -dynamiclib \
  -install_name @loader_path/libbadge.dylib badge.c apple.m \
  -fobjc-arc -fobjc-arc-exceptions -fblocks -framework Foundation \
  -o libbadge.dylib
```

Use this layout in the package. The author keeps the C and Objective-C
sources. The consumer receives the Meo wrapper and the native pair.

```text
badge/
  meo.toml
  badge.h
  libbadge.dylib
  src/badge/main.meo     (badge.meo)
```

```toml
[package]
name = "badge"
kind = "library"

[native]
headers = ["badge.h"]
libraries = ["libbadge.dylib"]
```

With a local dependency named `badge`, the application can use the wrapper
from its entry thread.

```meo
module addapp;
import std.console { print };
import badge;

void main() {
    print(badge.snapshot("Meo", 7));
}
```

Place `libbadge.dylib` next to the executable before launch, including
the debug executable when applicable. The install name resolves relative
to the loading image. Check the dylib's exported C names and deployment
dependencies when preparing each release. Frameworks required only by the
dylib stay out of the application's manifest.

Each successful factory returns one owner. The [private C declarations](../../tests/fixtures/objc152f/badge.h)
use synchronous borrows. The adapter copies the label before returning,
dispatches its own native block on the entry thread and revokes its event
ticket before releasing the payload. Only a number can survive close.
Handle errors and Objective-C exceptions inside the adapter. Never unwind
an exception through Meo or retain a managed pointer.

The [verification record](../records/phase-15/objc-adapter.md) covers the
test-only counters and injected failures. These hooks belong to this
example. Omit them from a production adapter. Direct Objective-C calls,
background event delivery and a window loop are outside this example.

#### Private typed dispatch trial

The [experimental package test](../../tests/harness/native_objc_dispatch_tests.py)
uses the same `headers` and `libraries` settings. On macOS arm64 an
author can compile the [private dispatch library](../../scripts/objc/dispatch.m)
into the provider with hidden visibility, manual reference counting and
Objective-C exceptions enabled. The consumer sees the package's
[C interface](../../tests/fixtures/objc152fb/trial.h) and
[Meo wrapper](../../tests/fixtures/objc152fb/trial.meo). Only the author
needs the Objective-C sources. The sample includes test-only fault inputs.

The [dispatch interface](../../scripts/objc/dispatch.h) requires a reviewed
fixed scalar or void signature, a sealed receiver with stable methods and
main-thread use. Bind only package constants. Keep entries within the
native owner's lifetime and keep the provider loaded. Runtime encodings
cannot establish ownership, deployment availability or the absence of
variadic arguments. A match alone never authorizes a new selector.
The trial exposes only copied scalar results. See the [verification record](../records/phase-15/objc-dispatch.md)
for the six signatures, rejected cases and the two guarded calls.

#### Generate reviewed Objective-C bindings

Use [native_review.py](../../scripts/native_review.py) on the author's
Mac. The two Objective-C commands are separate from C inspection and
generation. They require a trusted local input tree and a selected Apple
developer toolchain. The experimental profile targets macOS arm64 with a
deployment minimum of 11.0. No package build hook runs the generator.

Start with the [author configuration](../../tests/fixtures/objc152fc/config.json).
`headers` lists the declaration headers in import order. `include_dirs`
lists package-local paths in search order and `defines` maps macro names
to integer values. `module` names the Meo library. Use `wrapper` for
the handwritten Meo module, `support` for its self-contained C declarations
and `implementation` for the author's Objective-C code. These paths
are relative to the review root. Keep the native implementation and its
dependencies under source control. The optional `control` file is for
portable testing. These settings belong to the author file, outside
`meo.toml`.

For the [sample](../../tests/fixtures/objc152fc), run the inspection from
the repository root. Give each inspection a fresh output name.

```text
python -B scripts/native_review.py --compiler <meo> --root tests/fixtures/objc152fc inspect-objc config.json draft.json
```

1. Save a copy of `draft.json` as `review.json`. Keep `inventory` intact.
   Locate each method by its `id` in `inventory.declarations`. Review the
   original source, expanded types, method family, attributes, receiver,
   lifetime, thread, error handling and target availability.
2. Set every decision's `action` to `bind` or `exclude` and supply a
   nonempty `reason`. A binding accepts the complete proposed `contract`.
   Exclude a method if its inputs, result or behavior need another
   contract. A method with blockers cannot be enabled through the file.
   Resolve conflicting declarations in the selected headers first.
3. The sample implements the six approved operations on `DemoButton`.
   Bind `+defaultValue`, `-value`, `-setValue:`, `-add:to:`,
   `-matchesNumber:` and `-scale:by:`. Exclude all other methods.
   Generated names include the class, `c` or `i` and every selector
   component. For example, `-add:to:` becomes `mb_DemoButton_i_add_to_`.
   Choose distinct `mb_` names in `binding` if normalized names collide.
   Keep the [Meo wrapper](../../tests/fixtures/objc152fc/buttons.meo) in
   sync with the chosen names.

```text
python -B scripts/native_review.py --compiler <meo> --root tests/fixtures/objc152fc generate-objc config.json releases --review review.json
```

The [generated calls](../../scripts/objc/bindings.py) use the private
dispatch trial above. For each scalar-only session class, supply an internal
`void *mb_borrow_ClassName(void *session)` function as in the
[sample provider](../../tests/fixtures/objc152fc/button.m). It borrows
the exact live receiver from a package-owned session for one synchronous
call. Keep the matching acquisition and release private to the package.
Use a strong `NativeResource` in Meo, pass it only inside `unsafe` and
check `MbAnswer.v_status` before reading the copied integer or floating
result. This scalar profile never returns a native object to Meo.

Read `releases/current.json` once and open the named `image`. Its
`author/` directory contains the generated Objective-C source, the
complete review and the mapping from generated lines to header spans.
Ship only the module directory, `buttons/` in this example. It contains
ordinary Meo sources, C headers, a native library and a package manifest.
Place the matching dylib beside each executable as in the badge example.
New generations leave earlier images intact. Keep an earlier image
until its consumers have switched. Reinspect and review changed inputs.

Windows and Linux can inspect freestanding headers with the bundled
Clang frontend. They require `--portable-control` for generation and
link the explicitly provided C control. Those results cannot validate
Apple dispatch. See the [verification record](../records/phase-15/objc-bindings.md)
for platform coverage and failure cases.

#### Review Objective-C object ownership

The optional `owners` entry in the [author JSON](../../tests/fixtures/objc152fd/config.json)
enables typed owner generation. It leaves the package manifest unchanged.
For the [ticket example](../../tests/fixtures/objc152fd/ticket.h), bind the
twelve `DemoTicket` methods and exclude the four `UnknownTicket` methods.
The same inspection, review and generation commands apply.

```json
{
  "owners": {
    "DemoTicket": {"release": "release", "snapshot": ["bytes", "length"]}
  }
}
```

For an ordinary object, select a sealed direct subclass of `NSObject`.
The generator checks the
declared method family, ownership attributes, explicit nullability, exact
receiver and target method encoding. It accepts same-class factories,
fresh allocation plus initialization, independent copies, explicit
retention and a class method taking one consumed object and returning
a C `int`. Object producers accept zero arguments or one `long` where
supported. Exclude uncertain ownership, weak results, custom releases,
unverified exceptions or lifetime rules and unreviewed signatures.

Prepare a closed [typed resource](syntax.md#native-resource-ownership)
before calling a factory. A nonzero status leaves it closed. A successful
nullable factory can also leave it closed. Check both conditions.

```meo
unsafe {
    NativeResource s_item = new NativeResource(null, mb_release_DemoTicket);
    NativeResource s_alias = new NativeResource(null, mb_release_DemoTicket);
    if (mb_DemoTicket_c_newTicket_(7, s_item) == 0 && s_item.isOpen()) {
        if (mb_retain_DemoTicket_i_alias(s_item, s_alias) == 0 && s_alias.isOpen()) {
            s_item.close();
            MbAnswer v_result = mb_DemoTicket_i_value(s_alias);
            if (v_result.v_status == 0) { print(v_result.v_integer); }
        }
    }
}
```

- Each published handle owns one native obligation. Its typed release
  consumes that handle exactly once, including a reported close failure.
  The alias above shares identity. Use `mb_DemoTicket_i_copyTicket` for
  independent state. Review copy semantics even when the returned address
  differs. The generator rejects a copy that returns the original object.
- A reviewed `mb_retain_` operation retains a borrowed or autoreleased
  object inside the pool. Never use this for a weak reference. A fresh
  initializer consumes its allocated receiver even on nil, replacement
  or exception. Only its returned object can be published.
- `mb_DemoTicket_c_accept_(transfer s_item)` returns `-4294967296` on
  rejection before dispatch. The source stays open. After native entry
  the callee owns the obligation whatever the result. A normal return
  preserves the full C `int` value. `-4294967295` means a consumed
  exception. Both reserved values fit `int64` and lie outside C `int`.
- The optional `snapshot` pair requires a stable unsigned-long length
  followed by a borrowed byte pointer. Approve both selectors. Only
  the copy operation is exposed. Prepare an owner with `mb_free_bytes`
  and use `mb_byte_count` before making a [view](syntax.md#bounded-native-views).
  The writable copy preserves embedded zeros and outlives the pool.
  Never construct a byte view over an object handle.
- Review stable classes, main-thread calls and cleanup, ordinary
  nonthrowing retain, release and pool drainage, and consumption on all
  native exits. Native methods may not retain unowned arguments or call
  back into Meo. Break native strong cycles explicitly. Use
  [resource dependencies](syntax.md#resource-dependencies) where one
  handle requires another to remain open. These are provider promises
  that header inspection alone cannot establish.

See the [Meo wrapper](../../tests/fixtures/objc152fd/tokens.meo) and
[ownership evidence](../records/phase-15/objc-ownership.md).

#### Bind an inherited method or native delegate

The [panel example](../../tests/fixtures/objc152fe/config.json) adds two
optional entries to a reviewed owner in the author JSON. This example
shows the entry for one class.

```json
{
  "owners": {
    "StrongPanel": {
      "release": "release",
      "superclass": "PanelBase",
      "delegate": {
        "protocol": "MEOListener",
        "attach": "install:",
        "detach": "remove:",
        "retention": "retained",
        "reply": 42
      }
    }
  }
}
```

Select the [declaration header](../../tests/fixtures/objc152fe/panel.h)
containing the superclass and sealed subclass. One reviewed superclass
between the subclass and `NSObject` is supported. Review each inherited
fixed-signature instance method on the subclass, including property
accessors. Exclude standalone base and protocol entries. The generated
calls borrow the subclass's existing typed owner. The runtime checks
the superclass relationship and both signatures, then dispatches to the
actual receiver. A subclass override can call its superclass as usual.

For delegates, declare one required `void` notification taking a `long`
and one optional zero-argument `int` reply. Write the protocol in the
literal form shown in the header. Unsupported protocol inheritance,
macros between declarations, uncertain optionality and mismatched
signatures stop generation. The generator checks the runtime protocol,
conformance and required implementation before registration. A numeric
`reply` supplies a native constant. Use `null` to omit the optional
selector. The provider must check availability before sending it.

The box owns the generated delegate. Specify `weak` for a non-owning
provider or `retained` for an additional provider reference released
during removal. Bind both registration methods. The class must provide
a fresh exclusive instance and permit a staged registration alongside
the old one. A failed attachment must leave the old one intact and
retain no access to the candidate. Each successful attachment can be
replaced by another call.

```meo
unsafe {
    NativeResource s_panel = new NativeResource(null, mb_release_StrongPanel);
    if (mb_StrongPanel_c_newWithValue_(7, s_panel) == 0 && s_panel.isOpen()) {
        if (mb_StrongPanel_i_install_(s_panel) == 0) {
            MbAnswer v_answer = mb_StrongPanel_i_emit(s_panel);
            if (v_answer.v_status == 0) { print(v_answer.v_integer); }
        }
    }
}
```

Callbacks can start inside the attach method. The candidate stays
inactive until attachment succeeds and the previous delegate has been
revoked and removed. The active delegate stores a copied integer in
native memory. Inactive delegates ignore notifications and return zero
for an implemented reply. Removal is synchronous, nonthrowing and
allocation-free. Call `mb_StrongPanel_i_remove_` for early removal.
Closing or unwinding the resource removes any remaining registration.
Queued native work must hold its own reference until its last use and
release it even when delivery has been revoked.

Keep calls, notification delivery and cleanup on the entry thread.
These private delegates never enter Meo. Packages requiring background
delivery, synchronous Meo replies, or asynchronous removal need another
contract. See the [delegate verification record](../records/phase-15/objc-delegates.md).

#### Bridge a reviewed block

Use the same inspection and generation commands with the
[notification fixture](../../tests/fixtures/objc152ff/config.json).
The author's JSON describes class methods. Add a `blocks` entry for
each provider with the exact Objective-C selectors, including colons.

```json
{
  "blocks": {
    "Feed": {
      "reply:":   {"kind":"sync","response":42},
      "newOnce:": {"kind":"once","cancel":"invalidate","last_use":"final-copy-release"},
      "newFeed:": {"kind":"repeated","cancel":"invalidate","last_use":"final-copy-release"}
    }
  }
}
```

The supported signature is one non-null `int (^)(long)` block on a
sealed direct subclass of `NSObject`. A synchronous class method returns an `int` and must use
the block only during the call. Its reply is a reviewed native C integer
constant. For an escaping block, require a nullable `new` family result
with one owned provider reference and a private, parameterless `void`
disarm method. Check these promises in the implementation before
accepting the generated contract. The header alone cannot prove them.

The generator emits a start and stop pair for the existing executable
[NativeCallback contract](syntax.md#retained-native-callbacks).
Keep both private. The [Meo wrapper](../../tests/fixtures/objc152ff/notices.meo)
can use a noncapturing handler inside an unsafe boundary.

```meo
unsafe {
    NativeCallback s_once = new NativeCallback(
        mb_Feed_c_newOnce_, mb_Feed_c_newOnce__stop, receiveValue);
    if (!s_once.isOpen() || !s_once.dispatchAsync()) { return -2; }
    s_once.close();
}
```

- Start, synchronous replies, disarm and provider release run on the
  entry thread. Keep the callback on its owning task. Never reenter the
  bridge during registration or disarm. A worker can post a copied
  integer. Only the owning task runs the handler.
- Each escaping user must own a block copy until its final invocation
  returns. Capture only native-owned state and the opaque runtime
  callback token. The four pending slots preserve order. Handle accepted
  (0), full (1) and closed (2) immediately. A one-shot operation spends
  its single attempt even if delivery fails.
- A failed start must synchronously abandon every copy and possible
  post. There is no stop or acknowledgement after failure. Successful
  starts may post during registration. Close revokes delivery first.
  Stop must disarm without waiting, allocating, throwing or needing a
  free queue slot. It drops the owned provider reference. Final capture
  destruction acknowledges last use once, even if the block never ran.
  An in-flight copy can delay acknowledgement after close.
- Reject APIs that need an immediate Meo reply, arbitrary captures,
  unchecked payloads, a throwing release or an unbounded last use.
  Never transfer a scoped byte pointer into asynchronous storage.

See the [block and cancellation checks](../records/phase-15/objc-blocks.md)
and [thread checks](../records/phase-15/objc-affinity.md).

#### Select Apple framework providers

The [desktop example](../../tests/fixtures/objc152fh/config.json) adds
`"frameworks":["AppKit","Metal"]` to the author's configuration.
Foundation is linked by default. Only those two optional names are
accepted, once each. The author builds the library on macOS arm64.
Ship only the generated Meo package, C headers and library. Consumers
use the ordinary package path. The provider still needs the relevant
system frameworks, hardware and session on the target Mac.

The [framework checks](../records/phase-15/objc-frameworks.md) use
handwritten native code for multi-step UI and GPU work. The [ordinary example](../../tests/fixtures/objc152fi/ordinary.meo)
uses generated entry points for all eleven reviewed operations.
A nullable byte input is a presence flag and a copied byte valid
only during the call. For a reviewed borrowed result the adapter tests
for nil or identity with the receiver before its pool drains. It
rejects a distinct object. Neither case exposes an unowned pointer.
Review the [verification and rollback record](../records/phase-15/objc-verification.md)
before publishing an update.

### Swift through a C provider

The [Meter example](../../tests/fixtures/swift152g) uses the Apple Swift
compiler on the author's Mac. The author emits private `@c` declarations
and a Clang header. A small [C facade](../../tests/fixtures/swift152g/bridge.c)
includes that generated header and the reviewed header. A symbol list
limits the library to four C names. The Swift object, Swift symbol
names, throwing functions and ARC operations stay private.

| Public C entry | Contract |
| --- | --- |
| `meter_open` | Return one retained opaque owner or null. A failed initialization publishes nothing |
| `meter_write` | Synchronously borrow both owner and output. Supply the actual writable byte capacity. Return UTF-8 byte count, including any embedded NUL, without appending a terminator. Failure returns a negative result and preserves the output |
| `meter_take` | The only rejection code is -4, which leaves the owner open. Success consumes and releases exactly one retained reference |
| `meter_close` | Release the remaining reference on the entry thread. Meo handles repeated close of its wrapper |

The Meo package uses an incomplete external struct, `c_owned`,
`c_inout`, `nativebuffer`, `c_take_if_ne(-4)` and explicit `transfer`.
The [wrapper](../../tests/fixtures/swift152g/meter.meo) tests the transfer
status and owner state before reusing a handle. Keep the status contract
exact. Any additional failure code would require review of the transfer
predicate. A non-owning Swift back reference prevents a cycle. Bytes
belong to the caller and stay valid after the Swift object is released.
A Meo view into the output expires on a size-changing resize.

Use [the author build](../../tests/harness/native_desktop_tests.py) with
Apple Swift 6.4.2 and the macOS SDK. Target arm64, set a relative
`@loader_path/libbindings.dylib` identity and check the Swift runtime
dependencies before publishing. Deliver `meo.toml`, the two Meo sources,
the public `bindings.h` and the dylib as one package. Keep the generated
Swift header, Swift and C sources, object files and audit build at the
author. A consumer needs compatible system Swift libraries and the
installed Meo toolchain. The test builds with an empty tool PATH.
A missing runtime must be repaired on the target, or the author must
supply a provider built for that system. No direct Swift ABI is exposed.

### Window provider lifecycle

The [widget package](../../tests/fixtures/window152h) uses the same
Objective-C author review for an AppKit window, a software control and
a Meo resource owner. Construct the owner on the entry thread. Draw
synchronously. Poll one copied integer at a time after native dispatch.
The provider handles immediate UI actions itself and admits at most
four pending values. A full queue preserves earlier values and reports
overflow after draining. Closing revokes the current identity, clears
queued work and detaches the observer and target. Drawing cannot
reenter polling. A cancellation during drawing defers detach until
the native drawing frame exits.

Use the [candidate record](../records/phase-15/release-review.md) to
distinguish software, offscreen and focused checks. The desktop test
opens visible windows in the active session and injects an action and
a key event within the application. It needs an unlocked test Mac.
A locked or unavailable session leaves that check open. The sample
does not implement a general desktop event loop.

### Static archives on macOS arm64

For an ordinary C library built for the Mac, use an indexed BSD-format
archive with a compatible arm64 Mach-O slice. An archive can also call
functions from a second archive. List both in the existing manifest.

```toml
[native]
headers = ["native/api.h"]
libraries = ["native/top.a", "native/leaf.a"]
```

Keep each imported C function's private `extern "C"` declaration and the
usual `unsafe` boundary. The same rule applies when an independent C unit
is the only caller. Use `linked_symbols` when mixing source and prebuilt
providers as in the [adapter example](#calling-a-linked-function-from-an-independent-unit).

The linker selects the needed members. Distribute the executable or
exported library without the `.a` files. If the build also uses a vendor
dylib, ship it at its runtime install name. System libraries remain dynamic.
The driver rejects a missing, incompatible or competing declared provider.
It checks header types and the origin of linked symbols before publication.

### Preparing LLVM bitcode offline

Package authors can convert a small subset of ordinary C bitcode to a
self-contained static archive for a supported desktop target. Use the [author command](../../scripts/prepare_bitcode.py)
in the source checkout, Python 3.9 or newer and an installed Meo
toolchain. Use trusted inputs. A matching producer string and IR profile
cannot authenticate the source, the original options or its safety.

For example, put the following in `step.c` and its prototype
`int step(int x);` on a line by itself in `step.h`.

```c
int step(int x) { return x + 1; }
```

With `MEO_CLANG` unset, use the same installed Clang to produce and
prepare the input. Create the parent `native` directory first. Use
`meo.exe` and `clang.exe` in a Windows installation.

```sh
dist/llvm/bin/clang -target arm64-apple-macos11 -std=c17 -O0 -ffp-contract=off -emit-llvm -c step.c -o step.bc
python3 -B scripts/prepare_bitcode.py --compiler dist/meo --input step.bc --header step.h --export step --output native/step-v1
```

Use a fresh version directory for each publication. The command captures
the header and input once, checks the original module metadata, decodes
and checks the IR, then compiles each captured module independently.
It rechecks object definitions, imports, relocations and the rebuilt
index. After writing and reading back all three files it publishes the
directory in one rename. A failed conversion leaves prior versions alone.

Select the **author tool** target explicitly when preparing a non-Mac
library. The default stays `macos-arm64` for existing packages.

| Author option | Clang input target | Published objects |
| --- | --- | --- |
| `--target windows-x86_64` | `x86_64-w64-windows-gnu` | x64 COFF |
| `--target linux-x86_64` | `x86_64-unknown-linux-gnu` | x64 ELF |
| `--target macos-arm64` | `arm64-apple-macos11` | arm64 Mach-O |

Use that exact target with the installed Clang and the same C and
floating-point settings shown above. The verified route builds each
target on its own host. For example, on Linux run the following commands.

```sh
dist/llvm/bin/clang --no-default-config -target x86_64-unknown-linux-gnu -std=c17 -O0 -ffp-contract=off -emit-llvm -c step.c -o step.bc
python3 -B scripts/prepare_bitcode.py --target linux-x86_64 --compiler dist/meo --input step.bc --header step.h --export step --output native/step-linux-v1
```

For mixed inputs, verify the native members' prototypes, calling convention,
target and lifetime contracts against the original C source. Only then
pass `--reviewed-native` to the author tool. An object symbol cannot prove
its C signature. The converter preserves each approved native member
byte for byte and compiles only the bitcode. A missing review, conflicting
definition, unlisted import or foreign object fails preparation.

Review `preparation.json` before distributing `api.h` and `library.a`.
It contains the input, tool and output hashes, fixed compiler arguments,
target, data layout, signatures and per-member imports and definitions.
Keep it as author evidence. Only the native pair goes in the package.

```toml
[native]
headers = ["native/step-v1/api.h"]
libraries = ["native/step-v1/library.a"]
```

Keep the C declaration private, call it inside `unsafe` and check the
argument range before a call that can overflow in C. The usual Meo
checked arithmetic rules apply to Meo expressions. C retains its own
semantics. The ordinary package driver checks headers, target, symbol
providers and the linked image. Consumers need neither Python nor the
bitcode. Installing a package, `check`, LSP and ordinary builds never
run this converter.

| Input | Accepted author profile |
| --- | --- |
| Compiler | The same installed Clang producer, bitstream identifier, default CPU attributes and data layout as a fresh reference module. The tool recognizes the tested Clang 21 and 23 families. |
| Target | Use the table above. The Mac module must report `arm64-apple-macosx11.0.0`. The final image also depends on the consumer's SDK and deployment settings. |
| Container | Single bare or Darwin-wrapped module, or a [supported indexed archive](#portable-archive-inputs) containing at least one module. Each member needs a unique name and exact indexed definitions. |
| C interface | One plain prototype per line with `int`, `long long`, `float` or `double` parameters and result. Use `(void)` for no arguments. Repeat `--export` for every definition, including helpers shared between members. The prototypes, IR signatures and exported set must agree. |
| Code | Straight-line unoptimized scalar C with ordinary stack locals, basic arithmetic and direct calls within the supplied input. All imports must resolve there. No extra runtime library is introduced by the converted objects. |
| Outside this profile | Unreviewed native members or imports, global data, pointer interfaces, inline assembly, optimized and fast-math IR, ThinLTO and full LTO. Direct bitcode linking remains unsupported. |

Use `-emit-llvm -c` without `-flto`. The converter rejects LTO markers
and summaries. At `-O0`, some Clang builds emit the same unmarked IR
even when passed `-flto=full`. The command cannot infer a flag that left
no identifying metadata. It always compiles modules individually and never
performs whole-program optimization.

For larger libraries keep using native object builds from reviewed C
source or a compatible prebuilt archive. See the [three-host evidence](../records/phase-15/archive-expansion.md)
for the tested profiles and the [original bitcode record](../records/phase-15/bitcode.md)
for the producer restrictions.

### Portable archive inputs

Windows x64, Linux x64 and experimental macOS arm64 can consume an indexed
GNU thin archive containing native objects for that host. List the archive
in `native.libraries`. Keep the package directory intact when moving it.
For standalone `--native-lib`, including `--emit-c`, the explicit library's
canonical parent directory is the root. Changing the caller's working
directory never changes how member names resolve.

- Use a GNU `/` or `/SYM64/` symbol index, followed by the `//` UTF-8 name
  table for thin files. Use `/offset` for an external object or
  `/offset:header` for a specific member of an external indexed archive.
  Each offset is in bytes. The size must match the selected member.
- Use relative paths with forward slashes. Empty components, `.`, `..`,
  absolute paths, backslashes, colons, controls, symlinks, Windows reparse
  points and multiple hard links are rejected. A referenced archive may
  supply several distinct members. A repeated object or cycle is invalid.
- Regular nested archives must have an exact parent index. GNU 32/64-bit
  and little-endian BSD `__.SYMDEF` and `__.SYMDEF_64` indexes are checked
  before repacking. Embedded thin files lack a directory and are rejected.
  Use unique exported C functions. Supply native objects for a single
  target. Prepare bitcode separately using the author tool above.
- The extended profile allows 16 levels including the root, 4,096 visited
  members, 8,192 indexed symbols across visits and 64 MiB each for captured
  input and private output per library. A selected nested archive counts
  again on each visit. Keep paths below 4,096 UTF-8 bytes. The author tool
  applies the capture limit to its inputs. Existing ordinary native archives
  continue through the target readers.
- Wide **input** indexes do not imply multi-gigabyte linking. The private
  writer checks that all offsets fit the host's 32-bit link index. It
  leaves the input unchanged. If a library exceeds the profile, publish
  smaller, independently indexed native archives with distinct providers.

Use [offline review](#offline-package-review-and-delivery) to pin the
ordered input graph. Analysis and LSP never open external objects. A
consumer needs only the native files listed in the package and the
external files named by its thin archives.

### Thin archives in macOS packages

A thin archive stores an index and paths to external object files. On
experimental macOS arm64, declare the `.a` in `native.libraries` just as
above. Keep the paths relative to the directory containing the archive.
For example, if `top.a` names `objects/add.o` and `objects/unused.o`,
ship this whole tree with the package, alongside its Meo source and
manifest.

```text
native/
  api.h
  top.a
  objects/
    add.o
    unused.o
  leaf.a
```

List only the two archives as libraries. Keep the external files even
when a particular program never calls their functions. If you have
LLVM's archive writer, you can create this layout from `native/` with
`llvm-ar --format=gnu rcsT top.a objects/add.o objects/unused.o`.
Authors may also ship a self-contained indexed BSD archive to avoid
distributing loose objects. Consumers need no archive writer.

Follow the [portable path and index rules](#portable-archive-inputs).
On macOS the driver builds a private indexed BSD archive and passes it
through the existing descriptor path. The linker selects only needed
members. Ship the linked product and any required dynamic libraries to
end users. The `.a` and `.o` files are build inputs.

### Combining archives and SDK frameworks

A package can call a public macOS framework through C code in a static
archive. For example, a drawing library can use CoreGraphics and a vendor
dylib in the same build. List the SDK names under the existing platform
setting. Only include the dylib if the package actually uses it.

```toml
[native]
headers = ["native/widget.h"]
libraries = ["native/widget.a", "native/libpalette.dylib"]

[native.platform.macos]
frameworks = ["CoreGraphics", "CoreFoundation"]
```

This example is for a Mac package. For a portable package, select the
appropriate libraries per platform. Other hosts ignore the framework list
after checking its syntax. Frameworks can also come from another selected
package. The Mac supplies them at runtime. Ship the vendor dylib alongside
the product as required by its install name.

With an archive present, the installed Clang wrapper uses Meo's bundled
SDK. For external Apple Clang, select an absolute SDK directory with
`SDKROOT` or leave it unset to use `xcrun --show-sdk-path`. For example,
run the following from the project directory on a Mac with a second SDK.

```sh
MEO_CLANG=/usr/bin/clang SDKROOT=/path/to/MacOSX.sdk meo build
```

The driver follows declared reexports and supplies one checked list of
ordinary C exports per requested framework. For instance, AppKit can
provide a CoreFoundation function through Foundation. Accelerate can
provide a vector operation through vecLib and its embedded library
documents. Those nested declarations must come from the same SDK stub.
The driver verifies the linked image's dependency
names, versions and symbol bindings before replacing the previous
product. `meo check` and the language server only validate the plan.
The build checks whether the SDK actually supplies those frameworks.

The experimental arm64 path requires Apple Clang, indexed archives with
supported object metadata, and TAPI v4 stubs with an embedded libSystem
export list. Framework lookup supports a public `Name.framework/Name.tbd`,
`Versions/Current/Name.tbd` or one unambiguous version directory inside
the SDK. The system stub can be `usr/lib/libSystem.tbd` or, if that alias
is absent, `usr/lib/libSystem.B.tbd`. A broken alias, cycle, incompatible
target or invalid stub fails the build. For a framework error, start at
the indicated `meo.toml` line and follow the reported reexport chain.
Check the [SDK compatibility table](../records/phase-15/sdk-compatibility.md)
and [widget example](../records/phase-15/framework-archives.md).

Direct LLVM bitcode linking, arbitrary framework search paths, weak
imports and direct Objective-C or Swift bindings remain outside this
archive path. Dylib-only and source-only framework builds keep their
existing behavior. The strict `--require-pinned-native-libraries` option
still refuses native library inputs. The checks do not guarantee the
identity of dylibs at launch.

### Package C settings

Phase 14.4A adds three optional settings. This example uses all three.

```toml
[native]
source = "bridge.h"
headers = ["api.h"]
units = ["adapter.c"]
include_dirs = ["native/include", "vendor/include"]
defines = { FEATURE = 1, BUFFER_SIZE = 4096 }

[native.platform.macos]
frameworks = ["CoreFoundation", "CoreGraphics"]
```

- `include_dirs` is a nonempty ordered array of package-relative
  subdirectories. Canonical directories must exist inside the package.
  Duplicate roots, absolute paths and escapes are errors. Use ordinary
  directory names without target placeholders. Quoted includes search
  the including file's directory first. Clang searches the configured
  roots in order before its system directories. Each independent unit uses
  its package's roots. For packages with `include_dirs` or `defines`, Clang
  preprocesses selected validation headers and inline source together in
  package order before combining providers. Dependencies can reuse a private
  `config.h` and its include guard. Shared C declarations must still have
  compatible types and distinct implementation names. Use independent units
  for private C symbols or SDK configuration that must affect system headers.
  Native C remains trusted code.
- `defines` is a nonempty table of signed 32-bit integers. Names start
  with an uppercase ASCII letter and contain only uppercase ASCII letters,
  digits and underscores. The `MEO_` prefix is reserved. Each value becomes
  a parenthesized integer expression. Definitions apply to that package's
  validation headers, inline source and independent units. Keep public
  declarations self-contained.
- `native.platform.macos.frameworks` accepts a nonempty list of unique SDK
  framework names. Start with an ASCII letter and use only ASCII letters,
  digits and underscores. The bundled desktop toolchain requires the
  corresponding public SDK framework stub. Builds with static archives use
  [verified SDK inputs](#combining-archives-and-sdk-frameworks). Other builds
  use the platform linker. Other hosts validate the spelling and
  skip the framework. Guard platform calls in C. No arbitrary flags, user
  framework search paths, build scripts or automatic downloads are supported.

The offline review tool reads these settings from the declaring package.
For `inspect` and `generate` it uses the nearest enclosing `meo.toml` within
the review root. Changes to that manifest invalidate earlier reviews.
For private headers in distinct packages, use the same names in independent
units only. The [delivery fixture](../../tests/harness/native_delivery_tests.py)
checks two such units using different values of `FEATURE`.

### Independent C units and embedded providers

Use `units` for independently compiled C implementations. Keep the C
declarations visible to generated code in `source` or `sources`.

```toml
[native]
source = "native/api.h"
units = ["native/common.c", "native/{os}/io.c", "native/{target}/abi.c"]
```

Each unit has its own macros, file-local names and quoted include search
relative to its file. Share declarations in a header and provide one
definition per external symbol. Keep helpers that require private generated
runtime definitions inline. Use ordinary C types and the public ABI in units.

[Phase 14.2](../roadmap.md#142--check-declarations-against-c-definitions)
adds a build check for reachable Meo imports backed by independent units.
The compiler produces the C prototypes for the selected package. The
driver stages a private translation unit for each selected `.c` file with
those prototypes, standard integer and size declarations, and an absolute
include of the original file. Clang checks the definition even when the
implementation leaves out `#include "api.h"`. A missing or duplicate
external definition can also fail at link time. The original files remain
unchanged. Keep the explicit include for C consumers and for declarations
shared only between C files.

For packages with `units`, a reachable source binding reserves its external
C name across the selected independent units. Define it in its own package.
A dependency may declare or call it, or use the same spelling for a
file-local helper. A dependency may not provide an external definition,
even with the same signature. Give shared APIs a single package owner.

When a unit could provide another package's source binding, or its package
also lists linked functions, the driver asks Clang to emit LLVM IR for that
unit. It checks externally visible function and data definitions after
macro expansion, then passes the same module to Clang for linking. A unit
cannot define one of its own package's linked functions. Other units can
use the ordinary C path. This check covers ordinary C identifiers in selected units.
It does not inspect inline assembly, linker aliases or the implementation
of prebuilt libraries. Keep the header and binary in sync.

When migrating, match the return type, parameter types, pointed-to
qualifiers and calling convention to the Meo declaration. For example,
`c_int` requires a compatible C `int`, even if a platform happens to
pass another type in the same register. Give private helpers distinct
names from the package's external bindings. File-local helpers with the
same name in different units remain independent. A native failure lists
the selected original inputs after the tool's diagnostic.

Selection still applies before staging. The driver checks that canonical
paths stay within the package and rejects empty lists, duplicate files
and other extensions. It retains original paths and temporary files
through linking, then removes them on both success and failure. Only
declared units are compiled. The distribution stages C files alongside
headers. C-only dependencies have no Meo prototypes to check.

For a prebuilt library the toolchain checks the target, symbol provider
and selected header separately. A symbol table cannot establish parameter
types or ownership. The supplier must provide the matching binary and
headers and honor the documented lifetimes and release obligations.
The compiler never runs the library to discover its contract. Existing
target and simulator restrictions still apply.

R8.2 reads the standard manifests as TOML when refreshing the source-only
snapshot. Ordered includes and target-dependent includes use the same
module source field and emission path as installed providers. The emitted
preprocessor branches select the target when compiling the generated C.
Installed provider errors still fail without consulting the snapshot.
Use Python 3.11 or newer or provide `tomli` for snapshot generation.
C embedders can use the checked-in snapshot without Python.

When using `--emit-c` or an embedded compiler that only writes C, the
calling build system supplies the selected units and libraries at link
time. For example, for the manifest above on Linux x86-64, add
`native/common.c native/linux/io.c native/linux-x86_64/abi.c` to the C
compiler invocation. Resolver-free hosts also need `-I stdlib`.

**Provider responsibility.** Validate lengths and overflow before accessing
a buffer. Treat borrowed pointers as valid only during the declared call.
Publish owned outputs only after success. Release partially initialized
resources on every failure, withdraw pending native access before freeing
storage and pair each transfer with one owner and one release operation.
No fragment boundary extends a borrow. The compiler checks declarations
and paths but cannot verify arbitrary C implementations.

### Native inputs in revision 9

The following evaluations record the original baseline. The R8 rules above
supersede their single-source and standard-only path restrictions.


Choose the smallest supported arrangement that meets the API contract.

| Arrangement | Files and handling |
| --- | --- |
| Single source | Use `source = "native/<name>.h"` on its own line with this exact spacing for the current fallback generator. The driver inserts one self-contained C implementation into generated C for the same-named module. Use static definitions, package-specific symbol prefixes, include guards and system headers. Keep platform branches inside this file. |
| Header and library | Use `headers` and `libraries` arrays of package-relative paths for existing prebuilt providers. Standard adapter paths may use one `{target}` placeholder per path, for example `native/{target}/codec.a`. Ordinary packages use literal paths. Keep archive declarations in a separate module from source-backed externs. |

[Source loading](../../driver/common/package_graph.c) and
[archive path resolution](../../driver/common/package_native.c)
check canonical containment. Use literal paths for `native.source`.
The distribution stages `.h`, `.inc`, `.a`, `.lib`, `.dll`, `.so` and
`.dylib` files. Staging a file does not compile, link or load it.
Loose `.c` files are skipped. Do not rely on sibling includes resolving
relative to the source header after insertion. Multiple source files,
`sources` arrays and platform-specific TOML tables remain outside this
contract. See the evaluation below and the platform review in 8.3.14.5.

Keep the package's ownership contract beside each private declaration or
in its adapter documentation. State who owns each allocation and handle,
the permitted byte range and borrow duration, the result on failure,
the release routine and any asynchronous acknowledgement requirement.
Test probes must use those same rules. File placement grants no exemption
from the [ownership and failure rules](#ownership-and-failure-rules).

### Tests and distribution checks

| Location | Coverage |
| --- | --- |
| `tests/client/` | Build a separate consumer using only public APIs. Cover ordinary calls, callable references where supported, visibility, error identity and dependencies. Run standard and renamed package variants in isolated temporary projects. |
| `tests/native/` | Exercise C adapters directly where possible. Check lengths, invalid input, host failures, partial acquisition, exactly-once release and late completion where applicable. Keep fault injection out of production code. |
| `tests/fixtures/` | Store deterministic inputs and expected results. Copy mutable data to a temporary directory per run. |
| `tests/README.md` | Record how to run each test, required targets, expected results, unsupported cases and the shared harness that invokes it. |

Register tests explicitly with the repository harness. Directory placement
does not run them automatically. Keep reusable allocation, handle and
sanitizer probes in [shared fixtures](../../tests/fixtures). Existing
[console tests](../../tests/fixtures/console_input_tests.py) demonstrate
replacement with an unchanged compiler. The [distribution suite](../../tests/harness/stdlib_distribution.py)
checks staging, import selection and publication rollback. Test the staged
copy as well as the checkout so missing files cannot be hidden by local
paths. Record results in the refactor log.

## 8.3.14.4 Multiple native sources

This section records the earlier experiment. See the current
[independent units](#independent-c-units-and-embedded-providers) and
[examples](#offline-package-review-and-delivery) for current guidance.

**Decision for revision 9.** Keep `native.source` as one self-contained
implementation. Use the existing `headers` and `libraries` route when a
package needs separately compiled C files. Defer a `native.sources` key.
The console comparison found no need for a new language feature or a
compiler revision change. Revisit this decision if a source-only package
requires separate compilation without an external build step.

### Comparison against the console baseline

On 2026-12-22 UTC a temporary application imported a local `myconsole`
copy of [console](../../stdlib/console) using a path dependency. The copy
kept the same Meo declarations and ordinary C interop. Each variant used
the same compiler executable on its host. This was a package build
experiment, independent of the installed standard package name.

| Input to `meo build` | Windows | Linux WSL | macOS |
| --- | --- | --- | --- |
| Original `source = "native/console.h"` | Pass | Pass | Pass |
| Single header including two sibling `.inc` files by quoted name | Missing include | Missing include | Missing include |
| `sources` array under `[native]` | Unknown key | Unknown key | Unknown key |
| Two fragments assembled into one header before the build | Pass | Pass | Pass |
| Edit output fragment, reassemble, rebuild only the consumer | Changed output | Changed output | Changed output |
| Two C objects in one static `.a` plus a declaration header | Pass | Pass | Static archive linking rejected |
| Same two objects in a `.dylib` plus a declaration header | Untested | Untested | Pass |

To reproduce the comparison, use the renamed client pattern in the
[console tests](../../tests/fixtures/console_input_tests.py). Have the
client write `readLine() ?? "EOF"` to stdout and `"err"` to stderr.
Check a CRLF-terminated line containing an embedded NUL, a UTF-8 line
containing an accent and a supplementary character, and empty input.
Compare both output streams byte for byte and require exit status zero.

Split `meoConsoleWrite` from input state, input
helpers and `meoConsoleRead`. For the assembled variant, place the common
preamble first, then the output and input fragments, then the closing
guard. Change just the stdout implementation to return the bytes `new`
and repeat all three cases. For separate objects, restore the original
behavior, declare both entry points in a shared header and give them
external linkage. Compile each unit with Clang `-std=c99 -c` and package
the two objects for the host. Declare only the shared header and built
library in the manifest. This exercise did not measure speed, executable
size, leak rates or cross-target compatibility.

### Choosing a build arrangement

| Requirement | Approach | Cost and guardrails |
| --- | --- | --- |
| Ship source and keep generated C self-contained for CLI builds | One `native.source` | Lowest build complexity. Prefix static symbols and macros because the package shares the generated translation unit. |
| Organize a larger implementation into reviewable fragments while retaining the same CLI output | Assemble before packaging, if necessary | Still one translation unit. The package author must define deterministic order, track inputs and verify the shipped header is current. No automatic assembly step exists today. |
| Isolate private helpers, compile files separately or reuse a native library | Build the library separately and declare `headers` and `libraries` | One deliverable per supported target and ABI. Give entry points unique external names, keep helpers private, and account for linker inputs and dynamic library deployment. |

The [manifest parser](../../driver/common/package_manifest.c)
reads a single string. [Source loading](../../driver/common/package_graph.c)
reads that file and [C emission](../../compiler/src/codegen/c/emit_c_runtime.c)
copies its contents into generated C. Quoted includes then resolve from
the generated file's context. Staging a sibling header does not put its
directory on the compiler's include path. Adding a source array and
concatenating files would retain shared macro and static-name scope.
It would not provide separate translation units.

Library-backed externs participate in [native declaration and symbol checks](../../compiler/src/codegen/c/emit_c.c).
Source-backed externs are classified per module. Avoid mixing the two
routes in that module. [Legacy fallback generation](../../scripts/embed_basic.py)
records a single include path. The [distribution builder](../../scripts/build.py)
does not ship loose C compilation units. The [macOS library reader](../../driver/host/macos/native_macos_libraries.c)
rejected archives in this experiment. Current builds also accept
[checked archives](#static-archives-on-macos-arm64).

### Ownership and future acceptance criteria

Moving a function between files never transfers ownership. Keep one
release contract per acquisition, share explicit state through bounded
arguments, and avoid duplicate mutable state in headers. A borrowed
pointer expires at the documented boundary even across C units. Pending
operations still require acknowledgement before final release. No build
arrangement permits direct access to private managed layouts. In
particular, splitting filesystem C does not solve managed list output,
exception identity or scheduler integration.

Before adding compiler-managed multiple sources, require a concrete
consumer and specify separate compilation versus assembly, canonical
package-local paths, duplicate handling, deterministic dependency order,
symbol validation, target flags and failed-build cleanup. Define how
`--emit-c`, library consumers and legacy hosts obtain every required
artifact. Verify unused packages, transitive dependencies, replacement,
allocation failures and handle accounting before adoption. The platform
selection decision follows below.

## 8.3.14.5 Platform selection

**Revision 9 decision.** Keep one public Meo API per package. Select
platform code inside a self-contained `native.source` for portable source
distribution. For prebuilt providers in the installed standard library,
use `{target}` in `native.headers` and `native.libraries` paths. Keep
ordinary dependencies on literal paths. Defer platform-specific TOML
tables and new compiler switches. Clang remains the default.

### Selection rules

| Input | Selection point | Authoring rule |
| --- | --- | --- |
| Meo API | Module resolution | Keep public types, ownership, suspension and exception identity consistent across targets. Preserve existing target gates. |
| `native.source` | Driver loads one literal path. The C preprocessor chooses the branch when compiling generated C. | Use target macros and explicit unsupported-target diagnostics. Do not interpolate `{target}` in the source path. |
| Standard `native.headers` and `native.libraries` | Driver resolves each path against the selected target before validation and linking. | Use zero or one `{target}` per path. All listed inputs are required. A missing input fails the build without searching other targets. |
| Ordinary dependency | Driver treats paths literally. | Use a portable source or prepare a target-specific manifest with concrete paths before the build. Retest renamed packages without the standard resolver privilege. |

The [manifest reader](../../driver/common/package_manifest.c)
accepts `source`, `headers` and `libraries` under `[native]`. The
[source loader](../../driver/common/package_graph.c) and
[adapter resolver](../../driver/common/package_native.c)
check containment inside the owning package. The resolver deduplicates
canonical paths. Copying a package cannot grant special language rules.

For portable source, test the specific target before a broader family.
For example, distinguish `__ANDROID__` before `__linux__` and the
driver's `MEO_IOS_APP` before `__APPLE__`. Use `_WIN32` for Windows.
Check the architecture separately for ABI-dependent code. A program
built from `--emit-c` needs a C toolchain configured for the intended
target. Runtime host detection cannot correct a mismatched ABI.

For prebuilt inputs, a standard package can use the following pattern.

```toml
[native]
headers = ["native/{target}/api.h"]
libraries = ["native/{target}/provider.a"]
```

The placeholder changes only the directory component shown here. It
cannot change the filename or select a different list of inputs. The
example assumes a compatible file at that exact path. A suffix alone
does not establish the library format. Prefer portable source when a
single prebuilt manifest cannot cover the required targets. Keep native
ABI validation, dynamic library deployment and target restrictions intact.

### Target coverage

| Driver target | Evidence from 2026-12-22 UTC | Limit |
| --- | --- | --- |
| `windows-x86_64` | Windows package and standalone execution | COFF static archive |
| `linux-x86_64` | Linux WSL package and standalone execution | ELF static archive |
| `macos-arm64` | macOS package and standalone execution | Mach-O dynamic library in this run. See [later archive support](#static-archives-on-macos-arm64). |
| `linux-arm64`, `android-x86_64`, `android-arm64` | Linux `--target` and `--emit-c` path selection | Missing target library diagnosed despite an available host library. No cross-target linking or execution. |
| `ios-arm64-simulator` | macOS standalone driver selected the simulator directory | Missing library diagnosed first. With a file present, the driver rejected native library inputs before linking. No simulator execution. |

Driver references include the [Windows package build](../../driver/host/windows/package_build.c),
[Windows source build](../../driver/host/windows/driver_compile.c),
[Linux and Android target mapping](../../driver/target/target.h),
[Linux CLI](../../driver/cli/main_linux.c),
[macOS package build](../../driver/host/macos/package_macos.c),
[macOS CLI](../../driver/cli/main_macos.c) and
[simulator input check](../../driver/common/source_build.c).

### Experiment and acceptance limits

1. Copy the toolchain and installed providers into a temporary test area.
   Add a private `extern "C"` function returning 45 and a Meo wrapper to
   the process provider. Put its header and library under the selected
   target directory. Use the same relative library filename on each host.
   The macOS probe deliberately used dynamic library contents at the
   `probe.a` path to exercise identical manifest spelling.
2. Build and run a package client and a standalone source client on each
   desktop host. Both printed 45. Replace the implementation with a single
   source header using C target macros. Both clients reported the expected
   host-specific value.
3. Remove a required input from the selection by naming an absent header
   or library. Also try a repeated placeholder, a placeholder in
   `native.source` with only the expanded file present, and an unknown
   `[native.windows]` table. Each failed and left the previous package
   executable byte-for-byte unchanged on all three hosts.
4. Copy the provider to an ordinary dependency. Placeholder paths failed
   when only target-named directories existed. Substituting the literal
   directory in the manifest allowed the build on all three hosts.

The probes used temporary packages and a scalar return. They establish
selection behavior. Leak coverage and full ABI compatibility remain separate checks. Every
platform implementation must still preserve single ownership, borrowed
buffer bounds, exactly-once release, error priority and acknowledgement
before asynchronous storage is freed. Unsupported targets must never
silently use another platform's handle or release routine.

Reopen manifest design if an actual provider requires different library
names, link sets or per-target source files that cannot be handled by
these arrangements. Require equivalent ordinary-package support, explicit
precedence and missing-target diagnostics, distribution and legacy-host
coverage, and negative tests before adopting an extension.

## 8.3.14.6 Borrowed string and buffer lifetimes

**Revision 9 package contract.** A borrow gives temporary access to a
specified range. The owner keeps responsibility for releasing storage.
This contract uses existing [C interop](io-and-native.md) and
[ownership rules](ownership.md). It introduces no new parameter forms,
ownership transfers or ABI changes. Apply it equally to standard and
third-party packages.

### Choose the representation

| Boundary | Storage and permitted use | End of access |
| --- | --- | --- |
| Meo `string` passed as `cstring` | Meo prepares a terminated copy for C `const char *`. Empty text supplies a terminator. Embedded NUL triggers fatal cleanup before native entry. | C may read the copy only during the call. Meo cleans up the temporary, including if later argument evaluation fails. |
| `c_in string` | A non-null scalar passed by value as `struct meo_utf8_view { const char *bytes; size_t length; }`. Read exactly the byte length, including embedded NUL. Empty views require no dereference. | The synchronous callee must never write, free or retain the view or derived pointers. |
| `c_in cstring[]` or `c_in string[]` | Temporary read-only copies. The former uses terminated strings. The latter uses length-bearing UTF-8 views, including supported nested dimensions. Supply the outer count. | The vector, views and all derived pointers expire together at return. |
| [`c_out string` result](#managed-string-results) | A synchronous C provider builds a managed UTF-8 result using an opaque context and callbacks. | The sink and workspace expire when the call returns. Meo publishes the validated result. |
| C `cstring` result or field | A nullable `NativeConstPtr` borrows C storage. Reading the pointer neither copies bytes nor acquires ownership. | The provider defines validity, possibly only until its next call or owner close. Copy before invalidation if Meo needs to keep the text. |
| `const nativebuffer` | A strong local `NativeBuffer` lends its bytes directly as `const void *`. No write through any alias during the borrow. | Synchronous call only. |
| `nativebuffer` | The same local lends writable bytes as `void *`. The adapter contract specifies the allowed range and whether it reads, writes or both. | Synchronous call only. Writes can remain visible on failure. |
| `NativeView` | A checked, non-owning range with weak backing identity and a storage epoch. It cannot substitute for a strong buffer argument. | Access requires live, unchanged backing and appropriate permissions at every use. |
| `NativeBuffer.runAsync` | The worker receives operation-owned staging bytes. The original buffer stays with its Meo owner. | Worker access ends at adapter return. The runtime retains pending storage through acknowledgement and validates delivery separately. |

For a synchronous call, neither the base pointer nor a derived slice may
escape through a return value, output slot, callback, global, saved
context or background job. C must never free, replace or resize borrowed
storage. A provider returning a borrowed string must have an independently
valid backing lifetime. Returning an input `cstring` temporary is invalid.
A provider that needs longer access must first make a separately owned
copy with a documented release path, or use a supported scoped operation.

### Managed string results

An ordinary package can construct one string through the
[public C header](../../compiler/include/meo_string_sink.h). A standalone
C translation unit includes this header. Inline package sources receive
the declarations from the compiler.

```meo
extern "C" c_out string exampleCopy(c_in string v_input);

public string copy(string v_input) {
    unsafe { return exampleCopy(v_input); }
}
```

```c
void exampleCopy(const struct meo_string_sink *out, struct meo_utf8_view input) {
    if (!out->reserve(out->context, input.length)) return;
    if (!out->append(out->context, input.bytes, input.length)) return;
}
```

The first C argument is implicit in Meo. The provider returns void.
Pass the context unchanged. Never inspect it, release it, store it or
send it to another thread. All callbacks are synchronous.

- `reserve(context, total)` ensures capacity for at least that many bytes
  in total. It preserves the prefix and never reduces length.
- `append(context, bytes, length)` copies exactly the requested bytes.
  The provider must supply a readable range. A null pointer is permitted
  only for zero bytes. Appends may split a UTF-8 scalar or contain NUL.
- `scratch(context, count, width)` lends a writable buffer for that many
  elements. The runtime checks multiplication before allocating. Treat
  contents as uninitialized and discard all views on the next scratch
  request or return. Zero bytes grant no readable or writable range.

On zero from reserve or append, or NULL from scratch, release any
provider-owned resources and return. Failure is sticky. Allocation failure
and size overflow raise `OutOfMemoryException` after C returns. A null
nonempty input or invalid completed UTF-8 invokes fatal cleanup with
`MEO invalid native UTF-8 string result`. Validate untrusted bytes in the
package before publishing them when the API needs recoverable errors.

Meo registers the empty result before argument evaluation. The argument
cleanup boundary separates the result from temporary inputs and the
tracked workspace. The runtime validates the complete output before
publication. No appends produce an empty string. A successful return
keeps the single managed result and releases the workspace. On failure
the partial result unwinds with the temporaries and an assignment keeps
its previous value.

### Text conversion

- Use `cstring` only for a terminated API whose input excludes NUL. If a
  wrapper promises a catchable path error, validate before conversion.
  [The C string conversion](../../runtime/memory/string_runtime.h) treats
  embedded NUL as fatal. Silently truncating at the first zero changes
  the path or payload.
- For arbitrary bytes or text containing NUL, pass a buffer and explicit
  byte count. `writeUtf8` copies up to the available space and returns
  the copied byte count. A partial copy can split a UTF-8 sequence.
  Consume only the initialized range. Use a streaming decoder across
  chunks and finish it at the logical end of input.
- For [borrowed native strings](syntax.md#borrowed-native-strings), call
  `copyUtf8Z` inside `unsafe` while the provider still guarantees a
  readable range. The positive byte bound must include room for the
  terminator. Handle null, invalid bound, missing terminator and invalid
  UTF-8 through `NativeStringError`. An invented bound cannot make an
  expired pointer safe. A successful copy is an independent Meo value.
- Keep ownership of an acquired C string separate from conversion. A
  successful copy does not discharge a native release obligation.
  Conversion failure must still unwind the owner.

### Synchronous buffer checklist

1. Finish expressions that can mutate the buffer. Then read its current
   byte count, compute offsets and lengths, and make the call without
   intervening mutation. [Argument lowering](../../compiler/src/lowering/emit_c_construction.c)
   resolves the address at call time. It cannot repair a previously
   evaluated length if a later argument resizes the buffer.
2. Require `0 <= offset <= capacity` and
   `0 <= length <= capacity - offset` before pointer arithmetic or
   narrowing to a host size. Pass the count explicitly. For these buffer
   parameters a present empty buffer has a non-null address and zero
   accessible bytes. Never infer capacity from pointer presence.
3. Keep the owner alive and stable until return. Do not rely on exclusive
   access being inferred from `unsafe`. Reject unsupported overlap or
   stage the inputs. A read-only borrow rules out concurrent writes even
   through another argument. Prevent reentrant mutation during the call.
4. Interpret status before using a returned count. For a transfer of at
   most `length` bytes, require a successful count in `0..length`.
   For an adapter returning an absolute end offset, check the end against
   the starting offset and capacity instead. Never decode or publish
   bytes outside the validated result.
5. Document partial effects. Direct writes are visible immediately.
   If an API promises an unchanged destination on error, use an owned
   temporary and commit only after validation and required cleanup succeed.
   Release temporary storage on every supported exit.

For example, [console output](../../stdlib/console/src/console/api.meo)
allocates a local buffer of `v_text.byteLength()`, fills it from offset
zero and lends it read-only. Its C function returns a status. Console
input instead appends into a writable buffer and returns an absolute
end offset or negative error. It resizes only between calls. Neither
operation needs another managed root.

### Invalidation and suspension

[Buffer resizing and view checks](../../runtime/collections/embedded_runtime.h)
preserve the storage epoch on a same-size resize or allocation failure.
A successful size change invalidates every earlier view, even after a
resize back to the original length. Destruction expires weak backing.
Resource-backed views additionally require an open handle and matching
epoch. Cached C addresses have no runtime view checks. Obtain a fresh
borrow for each call.

A synchronous pointer cannot cross a suspension point. For
[scoped blocking work](async-runtime.md#package-operations-789), use a
strong local buffer, which may be empty. The [library backend](../../runtime/async/async_library_runtime.h)
copies the input into staging before submission. Only a valid completed
prefix may be copied back, after destination identity, epoch and bounds
checks. An oversized result is invalid. A lost destination cannot receive
stale bytes. Timeout or cancellation revokes delivery and does not prove
that native access has ended. Retire staging and any deferred handle only
after final access is acknowledged. Suspension restrictions apply through
wrappers, including calls from cleanup and atomic blocks.

### Enforcement and migration checks

The compiler checks parameter forms and unsafe context. The runtime
checks managed operations and registered cleanup. C authors must uphold
the supplied extent, aliasing, non-retention and provider lifetime
promises. An `atomic_safe` declaration confers no extra pointer lifetime.
Ordinary packages must not assume the filesystem provider's privileged
`NativeBuffer` parameter rules. Preserve the existing path until a
general mechanism can express its public contract.

For each adapter record the owner, direction, byte extent, validity end,
failure effects and cleanup path. Exercise empty and embedded-NUL input,
malformed and truncated UTF-8, later-argument failure or resize, aliasing,
short and oversized results, view invalidation, allocation failure and
late completion as applicable. Start with the existing
[string](../../tests/fixtures/native_string_tests.py),
[buffer](../../tests/fixtures/native_buffer_tests.py) and
[view](../../tests/fixtures/native_view_tests.py) suites. Test expiry
through checked operations. Never dereference stale C pointers.

## 8.3.14.7 Native resource acquisition and release

Use the existing [native resource ownership rules](syntax.md#native-resource-ownership).
The package defines which host result means success, which handle it owns
and which binding consumes it. The compiler checks the declared contract.
The runtime tracks the owner and arranges cleanup. C must supply unique
owned results and obey the release contract on every return.

### Acquisition and handoff

| Transition | Package obligation | Failure behavior |
| --- | --- | --- |
| Factory to owner | Match the handle type, constness and release binding. Prepare a tracked closed owner before calling C. Register a returned handle before fallible work. | Null leaves the owner closed. If C fails before handoff it cleans up its own partial acquisitions. |
| Owned output slot | Use a matching initially closed owner for each `c_owned_out`. Apply each declared predicate independently. Register every eligible distinct result before translating errors. | An unconditional output can carry ownership even on a failed call. C remains responsible for ineligible outputs. Never return the same owned handle twice. |
| Synchronous use | Validate the live, idle owner after evaluating arguments. A weak observation or a borrowed C pointer cannot release the handle. | Failed argument evaluation must leave uncommitted transfers with their original owners. |
| Meo move or replacement | Prepare the destination and any required closed replacement first. Move the wrapper, release contract and source view identity together. Reject self-transfer and overlapping owners. | Before commitment preserve the old owner. After commitment the source is closed and the displaced handle is retired once. Its old views expire. |
| Transfer to C | Apply the binding's transfer predicate to the native result. On acceptance invalidate the Meo owner and views without calling its release routine. | If the predicate fails, Meo retains responsibility. Do not infer transfer from a generic success code. |
| Return or publication | Keep a pending result rooted across finalizers. Keep embedded resources in the owning tree and release dependents before providers. | If construction or a finalizer fails, unwind every acquired resource whose ownership has not been delivered. |

A handle used entirely inside one C call may stay local to that call.
Provide cleanup on every return path. A handle that survives the call
needs a supported owner. An address in a global, callback context or
ordinary pointer field cannot substitute for that owner. A factory with a
non-null failure sentinel must normalize it before ownership registration.

### One close decision per handle generation

1. Check liveness and dependencies. A rejected close leaves the handle
   usable. A repeated close on a closed owner performs no host call.
2. On commitment, invalidate the handle and its views before invoking
   the release routine. Reopening creates a fresh generation. Old views
   cannot observe it.
3. Release immediately when eligible. For a registered operation still
   using the handle, defer physical release until final access has been
   acknowledged. The original isolate performs release. No worker gains
   ownership and no new operation may start on the closed owner.
4. A void binding supplies no result. With a status binding, an immediate
   explicit close returns the signed C status. A nullable result can be
   absent when already closed or when physical release was deferred.
   Absence gives no evidence of host success. A deferred error follows
   automatic cleanup reporting. Never retry a consumed handle.

The release binding must consume the handle even on error, return normally
and avoid suspension, reentry or nonlocal exit. Mandatory cleanup must
remain allocation-free. Existing automatic release diagnostics preserve
the primary outcome. See [release priority](ownership.md#release-and-failure-priority),
[output and transfer lowering](../../compiler/src/lowering/emit_c_construction.c)
and [owner operations](../../runtime/collections/embedded_runtime.h).

For extraction, document the acquisition sentinel, eligibility predicate,
release binding, dependency order and close commit point. Check null and
partial results, failed later arguments, replacement, finalizer failure,
double close, stale views and outstanding operations using the
[resource tests](../../tests/fixtures/native_resource_tests.py) and
[flow tests](../../tests/fixtures/native_resource_flow_tests.py).

## 8.3.14.8 Asynchronous completion and acknowledgement

**Delivery** decides whether the caller may receive a result.
**Acknowledgement** establishes that native code has finished accessing
the operation's storage and handles. Cancellation can revoke delivery
while native access continues. Reclaiming storage requires proof of final
access and disposal of any unclaimed result.

### Ordinary package path

Use [scoped package operations](async-runtime.md#package-operations-789)
for bounded blocking work. A strong local `NativeBuffer` supplies
the request. The direct C adapter takes `c_inout uint8` and `int64` length
and returns `int64`. Each `c_in T` argument requires a distinct
live strong local owner in the same isolate. The
current resource path excludes dependency-linked handles and concurrent
reuse. The call requires `unsafe` and may suspend through wrappers.
Never reach it from atomic blocks or cleanup.

The runtime reserves capacity and copies input to staging before handoff.
The adapter finishes all native access before returning. It cannot retain
the staging pointer or launch work that outlives the call. The runtime
publishes completion for it. Ordinary packages need no private backend
registration. The owner validates identity, epoch and range before copying
a successful prefix. Commit and count publication must not suspend or
allocate. A failed or revoked delivery leaves the destination unchanged.
Effects already performed by the host, such as a transmitted prefix,
can persist.

### Races and shutdown

| Event | Required outcome |
| --- | --- |
| Admission or submission fails | Unwind partial reservations. A rejecting provider retains no access. |
| Completion arrives before parking | Record readiness so the caller cannot miss the wakeup. Accept at most one result for the operation identity. |
| Queued work is withdrawn | Remove under the queue lock. Once execution is impossible the remover can dispose of the record. |
| Running work loses its waiter | Revoke delivery, request cancellation once and retain storage. Discard late output after final access. A cancellation hook may acknowledge synchronously. |
| Ready result loses its waiter | Dispose of the unclaimed result once. Ignore duplicate or stale notifications. |
| Readiness watch is withdrawn | Unregister before local acknowledgement. Later events may carry only a stale operation ID. |
| Owner closes or unwinds | Block new uses. Keep the retired handle until the last dependent operation is disposed of, then release on the original isolate. |
| Runtime shuts down | Stop admission, unwind waiting tasks, request provider stops before draining and joining workers, and finish deferred releases. Never free live worker storage to meet a timeout. |

A worker blocked in native code can delay shutdown. Preserve the existing
fail-stop safeguards if safe retirement cannot be established. See
[cancellation and shutdown](async-runtime.md#cancellation-and-shutdown-785),
[operation accounting](../../runtime/async/async_operation_runtime.h)
and [scoped worker execution](../../runtime/async/async_library_runtime.h).

Exercise early completion, rejection, timeout, cancellation before and
after worker start, late completion, invalidated destinations and shutdown.
Check outstanding jobs, reserved bytes, handles and release counts. The
[package fixture](../../tests/fixtures/modules/async_library/main.meo)
and [backend probe](../../tests/fixtures/async_backend_probe.h) cover
different layers. Internal backend hooks remain private.

## 8.3.14.9 Error translation and remaining gaps

Capture the primary operation and native code immediately, before another
host call can overwrite them. Record ownership changes and secure cleanup
before allocating error text or throwing. Translate once in the package's
Meo wrapper using its public exception type. Preserve the same identity
through standard and legacy imports. Leave user-facing output to callers.

| Outcome | Translation rule |
| --- | --- |
| Success, empty result, EOF or short transfer | Apply the API's success contract. An empty console line is a string. EOF before any input is null. A short byte count can be successful. |
| Invalid text or path | Preserve byte offsets and operation labels. Validate input before a fatal interop conversion when the public API promises a catchable error. |
| Host failure followed by close failure | Keep the first operation and code. For `FileError`, set `v_closeFailed` and `v_closeCode` separately. A close-only failure reports `close` and also sets the close fields. |
| Explicit release failure | Return or translate the documented status once. The handle remains consumed. |
| Mandatory or deferred release failure | Report once through the existing best-effort diagnostic path. Continue cleanup without changing a successful return, pending exception, cancellation, fatal outcome or C library result. |
| Cancellation, fatal unwind or allocation failure | Preserve the existing runtime path and failure priority. Do not fabricate an OS code, replace cancellation with a package error or allocate during mandatory cleanup. |

For example, a failed read followed by a failed close reports the read
code plus the secondary close code. If a staged save has already replaced
a file, a later failure printing confirmation cannot restore its previous
contents. Preserve the [filesystem failure guarantees](../records/audits/filesystem-audit.md)
and [console wrapper behavior](../../stdlib/console/src/console/api.meo).

### Scoped worker results

The following values apply only to `runAsync`. Other APIs retain their
own conventions. A timeout of `-1` waits indefinitely, zero expires
without submission and positive values are cooperative milliseconds.

| Result | Meaning for the wrapper |
| --- | --- |
| `0` through the supplied length | Valid completed prefix. Interpret zero according to the operation. |
| `-1` | Capacity or resource busy. |
| `-2` | Timeout. Delivery expired. |
| `-3` | Closed resource or lost delivery. |
| `-4` | Invalid request, oversized count or reserved negative adapter result. |
| `-5` | Worker submission failure. |
| `-6` or lower | Package-defined native failure. Document the mapping and avoid collisions with reserved values. |

The adapter must not return `-1` through `-5` as package codes. The
runtime maps those adapter returns to `-4`. A negative result does not
copy the primary buffer back. A separate error buffer receives package
failure bytes or a worker creation code as specified in the
[worker contract](async-runtime.md#package-operations-789). Task cancellation unwinds the caller independently
of this status table.

### Scoped outputs and streaming workers

[Filesystem adapters](../architecture/filesystem-adapters.md) use scoped list parameters
and `swapContents` to commit staged names. A streaming `runAsync` adapter
accepts a third `void *sink` argument. Its first slot holds a callback of
type `int (*)(void *, const void *, size_t)`. Pass the sink as the first
argument. The callback copies each append into charged private storage and returns zero on failure.
Use `append(sink, NULL, 0)` to check whether the request is still active
between bounded calls. Stop on zero. Neither request nor sink may escape the call. Return zero to publish the
updated request prefix and streamed bytes together. The prefix can carry
both primary and close errors. The isolate receives the appended length.
No managed layout or change to the exported C ABI is required.

### Process startup and adapter selection

Revision 15 implements [child ownership](../records/audits/console-process-audit.md#child-ownership-and-readiness)
through an ordinary typed resource. The package can be renamed and replaced.
Its host callbacks report allocation and release failures. Native buffers
are borrowed only for synchronous transfer or immediate state checks.
Revision 19 adds [event-driven waits](#local-readiness-registrations).


[Section 7](../records/audits/console-process-audit.md#section-7-process-startup) separates the
runtime startup handoff from ordinary argument and status calls. A module
with `native.source` treats all its external declarations as source-provided.
Use a separate module for linked symbols. The package independence suite
tests inline replacement and a linked provider separately.

### Gaps before extraction

| Existing dependency | What an ordinary package still needs to demonstrate |
| --- | --- |
| TCP readiness, event-driven child watches and retained callbacks | Demonstrate nonblocking wakeup, stop acknowledgement, deadlines and final-access accounting. A blocking worker call alone does not establish these properties. |
| Native errors, startup and package identity | Preserve implicit native string errors, process startup and exit handoff, typed diagnostics and callable compatibility without package-specific compiler bindings. |

These are extraction prerequisites. Keep existing implementations until
equivalent behavior is verified. No new syntax, public runtime ABI or
privileged package access is authorized by this design.

## 8.3.14.10 Dependency resolution

An explicit `import std.process as dep;` selects the installed provider.
A standard package or an ordinary library using that import needs no
duplicate `[dependencies]` entry for process. Declare ordinary local
dependencies by path in `meo.toml`. An explicit sibling path inside the
distribution can coexist with a standard import. It grants no extra
visibility. Installed providers stay out of application and library locks.

The [independence fixture](../../tests/fixtures/package_independence_tests.py)
adds a console → process edge in a temporary distribution. Process supplies
a target-specific header and library returning 42. This graph exercises
resolution only. Shipped console still imports `builtin.native`.

| Build | Evidence |
| --- | --- |
| Standalone source | Both console spellings emit one console implementation. A legacy call throws an error caught as `std.console.ConsoleError`. Its code plus the indirect result prints 84. Removing imports drops both native calls from generated C. |
| Locked application | Two local libraries use different spellings for console. Both reach process through console and together return 84. |
| Locked library | A C client creates a context, checks the same result through the exported function and destroys the context. |

A missing header, missing library or incompatible transitive revision
must fail C emission and both locked builds. The application also rejects
private selection, implicit re-export, an undeclared bare module, manifest
and import cycles, and a path back into the application. Compare previous
outputs and locks byte for byte after these failures.

## 8.3.14.11 Package independence

Run the fixture against a compiler with its adjacent distribution.

```sh
python tests/fixtures/package_independence_tests.py --compiler <meo> --cc <clang>
```

Copy the provider under an ordinary module name, preserve its imports
and native inputs, and consume it through a locked path dependency.
With the same compiler, verify the baseline, replace only the local
native implementation, rebuild the installed client separately, then
restore the local source and verify the baseline again. The console
case expects `42`, `replacement` and `42` locally while the installed
client continues to print `84`.

Reuse this sequence for each extraction with its own observable result.
Keep ownership, cleanup and suspension rules identical across both
identities. This fixture checks resolution and replacement. Each package
still needs its own failure, lifetime and ABI evidence.

## Section 3 — Native interoperability

The [native API](../../stdlib/native/src/native/api.meo) owns
`NativeStringError(string v_reason, int64 v_offset)`. Both import
spellings select the same type. A renamed package owns a distinct
exception even when its fields match. This declaration needs no C
adapter, allocation, retained pointer, handle or background work.

Implicit conversions still work without a user import. After imports
resolve, [typed discovery](#96-typed-native-conversions) reuses the explicit
or transitive provider. A specialized generic follows the same rule.
The [package error adapter](#package-error-adapters-r4) constructs
the exception for buffer, resource and pointer failures.

### Streaming decoder extraction in 3.8

The [ordinary Meo class](../../stdlib/native/src/native/native.meo)
owns a private value containing a count and up to three copied bytes.
The [package adapter](../../stdlib/native/native/stream.h) identifies
a possible incomplete suffix and copies a slice when joining chunks.
Both calls are synchronous, allocation-free and retain no pointer.
The [manifest](../../stdlib/native/meo.toml) selects the header.

The common path reads the complete prefix directly. With pending bytes,
a scoped buffer joins them to just enough bytes to complete one scalar. Checked `readUtf8` validates
the prefix and creates independent managed storage before the decoder
commits a new tail. Malformed input reaches the same validator with the
original combined byte positions. Failed finish leaves the tail available
for retry. No decoder-specific runtime layout or method dispatch remains.

The decoder now follows concrete class ownership. A local or an embedded
field can own it. Weak references observe the same state and expire with
the owner. Use separate instances for independent streams. The earlier
strong-local-only restriction is retired by design. The buffer itself
still cannot escape the call.

Core keeps checked byte ranges, managed string validation and copying,
pointer bounds, object lifetime and intrinsic exception identity. Implicit
conversion alone needs only the exception declaration. Explicit imports
load the entire package, including when console imports it transitively.
Source-only hosts without installed package resolution use generated Meo
snapshots for legacy imports and include the package header from the
standard library include path. The CLI loads installed package sources.

The [3.9 replacement matrix](../records/audits/c-interop-plan.md#39-prove-independent-replacement)
checks both directions of isolation. Give independently replaceable
packages unique C identifiers and header guards when their adapters can
appear together in generated C.

## Section 4 — Shared UTF-8 conversions

[`std.text`](core-packages.md#shared-utf-8-conversions) is a pure Meo
package. Console uses it for complete input lines and output strings.
Both packages import the same native error declaration. The installed
resolver deduplicates these edges. No C code or new runtime operation is
needed for this layer. The replacement test changes Meo source in an
ordinary copy and keeps the installed package and compiler fixed.
Version 10 retains the revision 9 native source rules.

## Completion criteria

Use the [per-package acceptance gate](../history/urgent-refactor-limitations.md#acceptance-gate-for-each-extracted-package).
A package is independent when a renamed ordinary dependency works with
its transitive dependencies, swapping native code changes behavior with
the same compiler, and unused packages contribute no implementation.
Verify both import spellings, failure injection, resource accounting,
cancellation, shutdown and ABI compatibility on the specified platforms.
Record evidence before removing each old binding.

Sections 1 and 2 cover design and dependency verification. The
[8.3.14.12 console review](../records/audits/console-process-audit.md#831412-console-dependency-review)
verifies the real native and text dependencies under revision 10.

## Local readiness registrations

In an unsafe block, a strong local `NativeResource` owning a uint8
registration can call `s_watch.waitReady(adapter, timeoutMs)`. This
suspending call is forbidden during atomic execution and cleanup.
The adapter signature is `extern "C" int64 adapter(c_inout uint8 v_state, uint64 v_id)`.
It runs synchronously on the isolate. A nonzero ID arms the watch and
zero requests withdrawal, even after partial registration. Return zero
on success or a negative adapter error. Withdrawal must finish all
access before returning. The adapter may publish readiness from another
thread using `meo_ready_notify(id)`. Never pass a managed receiver or
borrowed Meo data to that thread.

The runtime installs cleanup before arming, uses the same operation
budget and deadline queue as the network provider and abandons the ID
after withdrawal. A wake returns 1, a timeout returns 0 and an invalid
timeout below -1 or admission refusal returns -1. The calling package
rechecks actual state on wake and translates errors. The
[child adapter](../../stdlib/process/native/process.h) detaches all
registrations before closing watched handles, including when the owner
expires before a waiting task resumes.

Revision 21 adds internal one-shot OS watches. A provider owns stable,
zeroed `MeoEventWatch` storage per handle and calls
`meo_event_arm(watch, id, handle, events)`. Several handles may share an
operation ID. On Windows the handle must support thread-pool waits and
events is zero. On POSIX pass a descriptor and poll interests. Both arm
and `meo_event_disarm(watch)` return zero or an OS error code. Withdraw
every successful arm, including the successful prefix on setup failure,
before reusing storage or closing a handle. The POSIX loop acknowledges
removal under the scheduler lock. Windows drains in-flight callbacks.
No callback runs provider I/O or touches managed state. The shared POSIX
wake pipe and poll storage are released when the runtime joins the loop.

Revision 20 adds three internal helpers for native readiness providers.
`meo_ready_reserve(id, bytes)` charges extra staging to a live registration.
Withdrawal refunds its operation charge. `meo_ready_cleanup(entry, release)`
registers a static entry once, without allocating. The runtime calls
`release` after joining scheduler workers and before final heap accounting.
Only package-owned native state may survive to this point. Withdraw
all jobs before teardown. A reusable pool must synchronously join its
workers in the cleanup hook. No managed pointer or borrowed buffer may
survive withdrawal, and no live thread may survive cleanup. Report allocation
failure on the calling isolate with `meo_ready_oom()`, never from the
background thread. The [console](../records/audits/console-process-audit.md#cancellation-and-input-recovery-r71)
uses this contract to join its pool and release unclaimed input.

## Network readiness

Revision 18 moves the public owners, operations and reactor into the
[network package](../../stdlib/net/meo.toml). The compiler has no TCP type
tags or operation names. The CLI reads the contract at build time.
Revision 47 puts the [TCP contract](../../stdlib/net/src/net/ready.meo)
in source. Resolver-free embedders use the generated snapshot of both
source units and the native include fallback. Revision 48 selects
[ordered TCP inputs](../records/phase-10/phase-10-tcp-native.md) from the same manifest
for both paths. Select socket and reactor headers using the C target.
Keep registration, withdrawal, drain and release reachable together.

### Package readiness declarations

See the [readiness migration guide](../records/phase-10/phase-10-readiness-migration.md) for the mapping from V1 manifests to source, mixed distributions and compatibility checks.

Since 10.5 a named module can declare the same contract in a
[Meo source block](syntax.md#native-readiness-declarations). Choose one
source block or one manifest declaration per provider module. Keep inline
C input paths in the manifest. Both forms use the same operation checks,
selection and runtime. See the [memory gate](../records/phase-10/phase-10-readiness-implementation.md#1055-hard-memory-gate).

An ordinary package can use `native.readiness` with `native.source` in
its entry module. The string declares a native provider, any number of
distinct owner types and their operations. For example, a subset of
the legacy contract with an ordinary package header is

```toml
[native]
source = "native/adapter.h"
readiness = """
provider meoNet;
owner TcpListener;
owner TcpStream;
open TcpListener listen meoNetListen;
derive TcpListener acceptAsync TcpStream meoNetAccept;
query TcpListener localPort meoNetPort;
read TcpStream readAsync meoNetRead;
close TcpListener close;
"""
```

The first name after an operation kind denotes the created owner for
factories and the receiver for methods. Next comes the public Meo name.
A derive operation adds the created type. The final name is the C step
function except for close, which uses the provider release callback.

| Kind | Arguments in Meo | Result | Can suspend |
| --- | --- | --- | --- |
| `open` | string, int64 | Fresh owner | No |
| `openWait` | string, int64, optional timeout | Fresh owner | Yes |
| `derive` | Optional timeout | Fresh owner | Yes |
| `query` | None | int64 | No |
| `close` | None | void | No |
| `read` | Mutable buffer, offset, length, optional timeout | int64 | Yes |
| `write` | Read-only buffer, offset, length, optional timeout | int64 | Yes |

Each owner belongs to the declaring module and requires a direct strong
local initializer. No copying, weakening, capturing, embedding or generic
storage is allowed. A renamed copy has distinct types even when it uses
identical native code. All failures use the module's private
[error adapter](#package-error-adapters-r4). Declaration names must be
public and C symbols must be portable. Identical providers can share one
native implementation. Different implementations in one program require
distinct C names and provider symbols. Only reachable owners require
their adapter. Existing source syntax and the public C ABI are unchanged.

### Typed opening factories (9.9)

A package can put a positional type list after an `open` or `openWait`
factory name in `native.readiness`. This is manifest metadata. The Meo
caller uses an ordinary direct initializer.

```text
provider signal_provider;
owner Signal;
open Signal empty() signal_empty;
openWait Signal waitFor(int64, bool, string) signal_create;
query Signal value signal_value;
close Signal close;
```

An omitted list keeps the original string and int64 signature. An empty
list means zero arguments. Typed factories accept any ordering of
`int64`, `bool` and `string`. The optional final `openWait` timeout is
separate from that list. The compiler evaluates operands once from left
to right. A step receives the list through `MeoReadyCall.arguments` and
`argument_count`. The tags `MEO_READY_INT64`, `MEO_READY_BOOL` and
`MEO_READY_STRING` select `value.number`, `value.boolean` and
`value.text` respectively. Text is a counted bytes/length pair. Zero
arguments use NULL and count zero. The pointers are borrowed for the
current step only. Do not retain them or give them to worker threads.
The runtime provides the values again on retry. Original factories
continue to use `text`, `size` and `number`.

The same strong-local, suspension, cancellation and cleanup rules apply.
See the [host review](../records/phase-9/phase-9-host-services.md) and the
[non-network provider](../../tests/fixtures/ready_signal.h).

### Readiness provider contract

The [runtime](../../runtime/async/readiness_runtime.h) emits the
internal adapter types before including native source. A
`MeoReadyProvider` supplies an invalid handle sentinel, error codes,
a cleanup diagnostic label, release, arm, disarm and drain callbacks.
A `MeoReadyStep` is a synchronous nonblocking call. It can inspect the
handle, counted input or scoped output only for that call. Set `created`
for every acquired output handle, including on partial failure. The
runtime installs cleanup before the first step. Return a static operation
label and code for failure, or a value on success. Native code must never
retain argument pointers, access managed objects or unwind through Meo.

A nonzero interest requests a wait and retry. Phase zero starts an
operation. Setting `arm` also requests a phase-one call immediately after
registration. Phase two follows readiness. The armed case keeps the watch
through its completion step so Windows can consume the connect event.
A transfer can request another write step after positive progress.
A read commits its successful prefix once. Retries share one deadline.
A watch stores an integer handle and a unique operation ID. The reactor
publishes only the ID via `meo_ready_notify` outside the scheduler lock.
Disarm synchronously removes the registration. Closing a watched owner
defers physical release until disarm. Shutdown drains each provider once.

The [std.net adapter](../records/phase-10/phase-10-tcp-native.md) owns address parsing,
Winsock startup, platform event handling, socket calls, the 64 KiB receive
cap and short-send policy. The scheduler owns cancellation, ID validation,
deadlines and [buffer leases](async-runtime.md#exclusive-buffer-leases-r32).
Readiness is a retry signal. Native code must honor bounds, acknowledge
withdrawal and avoid blocking. Child-process readiness remains separate.

## R1 mixed native providers

A module with both inline C and separately linked functions must identify
the linked functions in `meo.toml`. The list contains the exact external
function names from the package entry module, including declarations split
across multiple Meo files.

```toml
[native]
source = "native/adapter.h"
headers = ["native/{target}/answer.h"]
libraries = ["native/{target}/answer.a"]
linked_symbols = ["package_answer"]
```

Use a target-compatible COFF, ELF or Mach-O archive for the example above.

```meo
extern "C" int64 inline_value();
extern "C" int64 package_answer();

public int64 total() {
    unsafe { return inline_value() + package_answer(); }
}
```

Here `inline_value` is defined by the self-contained adapter.
`package_answer` uses the normal linked header, signature and provider
checks. Existing ownership annotations, borrow duration, transfers,
cleanup and suspension checks apply to both. Listing a symbol grants
no safety exemption. The compiler stores a flag on the current function
and retains no manifest pointers.

| Inputs | Rule |
| --- | --- |
| Source only | Omit `linked_symbols`. The adapter defines the entry module's externs. |
| Headers without source | Omit `linked_symbols`. Normal linked validation applies. |
| Source plus headers, without libraries or `linked_symbols` | Use the headers for validation. All entry module externs remain source-backed. |
| Source plus headers and linked libraries | Supply a nonempty `linked_symbols` array. The remaining entry module externs use the adapter. |

### Calling a linked function from an independent unit

Keep the private `extern "C"` declaration for every listed C name, even
when the only caller is an independent C unit. For example, in a package
whose entry module is `adder`, use the following manifest section for a
supported archive, including an [arm64 macOS archive](#static-archives-on-macos-arm64).

```toml
[native]
source = "bridge.h"
units = ["bridge.c"]
headers = ["add.h"]
libraries = ["provider.a"]
linked_symbols = ["simple_add"]
```

```meo
module adder;
extern "C" c_int simple_add(c_int v_a, c_int v_b);
extern "C" c_int bridge_sum(c_int v_a, c_int v_b);

public int64 sum() {
    unsafe { return bridge_sum(4, 5); }
}
```

`bridge.h` declares `int bridge_sum(int, int);`. The provider's `add.h`
declares `int simple_add(int, int);`. Only `bridge.c` calls the provider.

```c
#include "add.h"
int bridge_sum(int a, int b) { return simple_add(a, b); }
```

`meo check` and the language server check the manifest names against the
Meo declarations without running Clang. During a build, the driver checks
the selected units against the package prototypes. A reference in a unit
activates the linked function's header, signature and binary provider
checks. Taking the address of the function also counts. A prototype alone
does not require its binary. No placeholder call is needed in Meo.

An independent C unit can also call a native helper supplied by a
transitive package. Keep that package in the dependency graph and
declare the helper in C. On Linux, the [final link](../../driver/toolchain/clang_linux.c)
retains the sealed static archives for those references whenever the
build includes independent units. The earlier partial link and provider
checks for direct Meo imports still apply.

### Source-only validation headers

Phase 14.2 permits a source provider to share type declarations without
a dummy library. Both `source` and `sources` support this arrangement.

```toml
[native]
source = "native/bridge.h"
headers = ["native/types.h"]
units = ["native/measure.c"]
```

Use self-contained, include-guarded headers. The driver makes the selected
headers available before the inline adapter and in that package's selected
units, including a unit that omits its own include. Meo compares complete
record layouts against the header. Opaque tags remain incomplete. Put
record definitions in one header to avoid duplicate definitions.
A source-only package omits `linked_symbols`. An empty array is invalid.
The existing rules still apply to mixed providers. Duplicate, missing,
non-external and cross-module names are errors. Other modules and
dependencies keep their own bindings.
Do not list a provider that only exists in a transitive dependency.
No runtime allocation, language syntax or C ABI change is needed.

## Package error adapters (R4)

Revision 17 requires a private Meo function in the API source of
[std.native](../../stdlib/native/src/native/api.meo) and
[std.net](../../stdlib/net/src/net/api.meo). Both receive a string and
an int64 from their intrinsic failure path. For example, std.net defines

```meo
void raiseRuntimeError(string v_label, int64 v_detail) {
    throw NetworkError(v_label, v_detail);
}
```

The body is one direct throw with parameters or literal arguments.
This prevents reentry and suspension during error translation. The
ordinary constructor checker enforces the package's field types.
The compiler knows neither field names nor their positions. Preserve
public exception names and fields for source compatibility. Only test
providers should change them without a separate migration plan.

The [shared emitter](../../compiler/src/lowering/emit_c_builtin_receiver.c)
records an ordinary call edge and calls the function only on failure.
The package receives a literal label with no owned backing allocation.
Normal Meo string copies, throw storage and unwinding govern the payload.
The private adapter is skipped in the trace so the user sees the failing
intrinsic and its line. The external C ABI is unchanged.

### UTF-8 lowering review

Keep `readUtf8` and `writeUtf8` as bounded operations on runtime storage.
A read must materialize independent managed text before the mutable
buffer changes. A write copies only the available byte prefix.
`copyUtf8Z` retains unsafe pointer checks, the resource open check,
the caller's scan bound and an independent copy before native release.
All three use the same package adapter for errors. A shared UTF-8 scan
reports the start of a malformed scalar for bounded C strings and the
offending continuation byte for counted spans. Streaming decoding and
text policy remain package code. No managed layout crosses the C ABI.

## 8.6.8 streaming UTF-8

[Step 3.8](#streaming-decoder-extraction-in-38) already moved streaming
policy into [std.native.Utf8Decoder](../../stdlib/native/src/native/native.meo).
The public type and `NativeStringError` remain in that package so existing
imports, embedded owners and weak observers retain their identity.
`std.text` provides whole-range conversions. No compiler intrinsic,
native ABI change or standard library revision change was needed.

A decoder holds up to three copied bytes between calls. When a scalar
crosses a chunk boundary, its leading byte determines how many more
bytes are needed. A local NativeBuffer joins at most four bytes. The
decoder reads the rest directly from the caller's slice. Neither the
buffer nor its address escapes. Managed output and temporary strings
still scale with the amount decoded. The four-byte bound applies only
to the native scratch payload.

If the remaining slice contains malformed UTF-8, the reported offset
includes the completed scalar's width. Range errors retain offset -1.
Malformed input and a failed `finish()` leave the previous tail available
for retry. A successful call can immediately leave a new incomplete suffix.

The [64 KiB regression](../../tests/fixtures/utf8_split.meo) checks
one-byte splits, zero-length input, a nonzero offset, malformed input
after a completed scalar, retry, embedded zeros and the next pending
scalar. Its allocation probe rejects a second large native buffer.
Windows, Linux WSL and macOS passed the [streaming suite](../../tests/fixtures/utf8_streaming_tests.py),
including 46 split-path allocation positions with single and persistent
failures, 10,000 split iterations and embedded owner expiration. All
three passed frozen C and C++ clients. WSL ran address, undefined behavior
and leak checks. Four macOS leak probes reported zero leaked bytes.

## Selective inline sources

An ordinary package can opt in to the same selection as `std.text`.

```toml
[native]
sources = ["native/common.h", "native/read.h", "native/write.h"]

[native.select]
"native/read.h" = ["readBytes", "readLine"]
"native/write.h" = ["writeBytes"]
```

### L1 and L2 native selection

Use the exact manifest path before target expansion. A rule can name
a `source`, an entry in `sources`, a C file in `units`, a header in
`headers` or a binary in `libraries`. A name matches a reachable external
function in the owning package or a native struct whose layout requires
validation. Any match selects the input. Existing rules for inline and
linked declarations, target expansion and package isolation still apply.

```toml
[native]
source = "adapter.h"
units = ["read.c", "write.c"]
headers = ["native/{target}/clock.h"]
libraries = ["native/{target}/clock.a"]
linked_symbols = ["clockTicks"]

[native.select]
"read.c" = ["readBytes", "readLine"]
"write.c" = ["writeBytes"]
"native/{target}/clock.h" = ["clockTicks"]
"native/{target}/clock.a" = ["clockTicks"]
```

Unlisted files remain unconditional within their active input group.
The loader filters before opening files and preserves manifest order.
A missing selected file fails compilation. Unused conditional files may
be absent. For a [mixed package](#calling-a-linked-function-from-an-independent-unit),
select sources and units from Meo reachability first. A reference from
a selected unit to a listed linked name can then select headers and
libraries under that name. It cannot activate another source or unit.
Use the actual C spelling for an aliased binding. A live native link or independent unit may call C code from
declared dependencies directly, so those transitive inputs are retained
conservatively even without a matching Meo call.

For installed or ordinary packages with a `[native.select]` table, a
selected inline source can also mark independent blocks. The following
example places a shared declaration and two wrappers in `adapter.h`.

```c
// meo:begin readBytes readLine
int64_t read_impl(int64_t line);
// meo:end
// meo:begin readBytes
static int64_t readBytes(void) { return read_impl(0); }
// meo:end
// meo:begin readLine
static int64_t readLine(void) { return read_impl(1); }
// meo:end
```

Use standalone marker lines with space-separated names. Blocks cannot
nest. Unknown directives, unmatched markers and empty trigger lists fail
the build. Leave shared prerequisites outside blocks or list every caller.
This is a line filter before C preprocessing. Avoid marker lines inside
comments, continued macros and string literals. The compiler does not
infer a C call graph. A block cannot bring back a file omitted by its
manifest rule. Independent translation units are selected whole.

The filter preserves line breaks and compacts the package-owned buffer
in place. No pointer into the buffer escapes to the program. Packages
without selection rules keep their existing behavior. The embedded
source-only fallback still uses generated include directives and does
not filter inside external headers.

### L3 standard adapter selection

Revision 27 allows `select = {}` under `[native]` when a package supplies
inline C. This enables block selection without a redundant list of every
function in the file. Omitting `select` keeps the full inline source.

| Package | Selection boundary |
| --- | --- |
| `std.console` | Synchronous read, synchronous write and the asynchronous job implementation. A job needs both directions for dispatch and cleanup. |
| `std.process` | Argument access, exit code, encoding diagnostics and child management. Child operations retain their common cleanup and wait machinery. |
| `std.filesystem` | Binary transfer, creation, truncation, metadata, text reads, writes, saves, paths, renames, directory traversal and worker entry points. Shared error constants stay outside conditional code. |
| `std.native` | UTF-8 prefix detection and tail append. Streaming decoding can need both. |
| `std.net` | Listen, connect, port query, accept, read and write callbacks. Release and reactor support remain shared. |

The compiler records readiness callback symbols during lowering and checks
caller reachability before selecting blocks. Copies sharing a readiness
provider use the union of their live callbacks before source comparison.
The same helper tracking covers numeric conversions. There is no new Meo
syntax or change to ownership, cleanup or the public C ABI.

### L4 automatic inline dependencies

Revision 28 supports `// meo:auto` inside selected inline sources.
Keep `select = {}` under `[native]` to enable block selection without
file rules. Suppose the owning module declares `answer` as an external
function. Calling it keeps both blocks below.

```c
// meo:auto
static int64_t base(void) { return 40; }
// meo:end

// meo:auto
static int64_t answer(void) { return base() + 2; }
// meo:end
```

Start each function head on its own line with `static `. Put the name and
opening parenthesis on that line. Group functions that must travel together.
An automatic block without a recognizable head fails compilation. Keep
markers on separate lines within a single file. Blocks cannot nest.

The loader indexes all selected files before discarding any block.
Reachable external names, readiness callbacks and intrinsic text helpers
activate their blocks. Unmarked code and selected explicit blocks also
supply references. The loader follows whole identifiers until no further
automatic block becomes live, including backward references, identifiers
used as function pointers and references across files. Original order
and line breaks survive compaction. Block offsets survive source buffer growth.

### L8.2 helper index lifetime

After assembly, the loader builds a temporary index for one provider's
selected inline sources. Entries borrow names from the stable source and
point into the completed block array. Bucket links are one-based indices
so growing the helper array cannot invalidate links. A hash match alone
never activates a block. Length and bytes must match, and multiple
definitions of the same name can activate together.

Each live block enters a worklist once. Scanning its identifiers can add
newly live blocks, including earlier blocks in other files. Cycles with
no live root remain unreachable. The loader frees the helper index before
compacting the source or returning an error. No borrowed pointer survives
the selection pass or crosses a provider or compilation boundary.

This scan runs before C preprocessing. Comments, strings, declarations
and inactive platform branches may keep extra blocks. Use explicit
`// meo:begin name` rules or unconditional code for generated names,
unusual declarators, macros and data-only prerequisites. Keep prerequisites
in selected files. Discovery cannot reopen files excluded by the manifest,
inspect binary libraries or follow C calls across independent units.

Manifest parsing checks listed paths, ASCII identifier syntax and duplicate
triggers within a rule. When a rule is evaluated against an ordinary
package, every named trigger must resolve to an external function, native
struct or readiness operation in scope, even if another trigger matched.
A declared but unreachable function is valid. Unloaded inputs and implicit
text helpers have no complete declaration catalog. The string method tests
compile each method separately to catch omissions masked by other
calls. Source-only hosts retain the include fallback.

## 9.6 typed native conversions

Revision 39 pairs the compiler and standard library. The
[package contract](../../stdlib/native/conversions.toml) supplies the public
method spellings and error reasons. Run `scripts/embed_basic.py` and rebuild
after changing it. This metadata is fixed at build time. The selected
provider supplies the private error adapter and `NativeStringError`.

A method name schedules a semantic visit. Only a resolved `NativeBuffer`
read or write, or a bounded copy on a native pointer or resource, requests
the adapter. [Resolution](../../compiler/src/core/compiler_modules.c) reuses
explicit, legacy and transitive imports before falling back to the embedded
API. It binds the exception before flow analysis and keeps the source
location of the call. Uninstantiated generics request nothing. Reachable
operations select the bounded C helpers.

Core enforces bounds, writable access, unsafe pointer access, leases and
weak resource revalidation. Reads materialize independent strings.
`writeUtf8` copies as many bytes as fit, including a possible scalar prefix.
`std.text.encodeUtf8` checks capacity before changing the destination.
Streaming decoder state and recovery remain in the package.

### Revision 39 verification

Windows, Linux WSL and macOS passed the following checks with matched builds.

- [Resolution controls](../../tests/fixtures/native_conversion_resolution.py)
  checked emitted C and execution with the library removed. User methods
  and dormant generics omitted the provider. Specialized buffer and pointer
  calls selected it. The pointer failure retained line 4.
  `package_independence_tests.py --native-only` and `embedded_native_tests.py`
  checked replacement, identity, transitive loading and fallback.
- `native_resource_flow_tests.py` checked 89 diagnostics and 46 accepted
  cases, including output preservation. `native_owner_returns_tests.py`
  covered 450 owner allocation failures and 55 rejections.
  `native_resource_alias_library_tests.py` checked exactly-once release.
  Native string and borrowed string tests covered closed handles and copies.
- `utf8_streaming_tests.py` covered split input and weak expiry.
  [native_conversion_policy](../../tests/fixtures/native_conversion_policy.meo)
  checked invalid offsets, unchanged output on short whole writes, partial
  writes, malformed input and decoder retry. The runtime harness passed 36
  single and 36 persistent allocation failures on each host.
- Run `run_runtime_cases.py --async-audit --test-case async_provider async_stream retained_callback`
  for cancellation and delayed acknowledgement. The ordinary callback run
  now counts allocations too. The previous diagnostic filter rejected valid
  allocation failures even on revision 38. Both modes exercised 46 callback
  positions with single and persistent failures and checked final cleanup.
- The compiler cleanup probe used the implicit generic buffer program from
  `native_conversion_resolution.py` on all three hosts. It passed diagnostics,
  666 allocation failures and execution of resolver-free generated C.

WSL also passed the resolution, streaming and owner-return suites with
an instrumented compiler. Streaming and owner-return probes used `--asan`.
The ordinary runs covered cancellation separately.

## Phase 10 native package contract

This is the placement decision for 10.2. It applies equally to ordinary and
installed packages. The [revision 45 audit](../records/phase-10/phase-10-native-audit.md)
records current behavior. The source requirements below guide migration.
V1 syntax, legacy imports, supported readiness manifests and the public C
ABI stay compatible. [Section 17](../history/legacy-roadmap.md#17-open-issues-and-approval-gates)
governs any new syntax or capability. The [approved 10.4 design](../records/phase-10/phase-10-readiness.md) is [implemented in 10.5](../records/phase-10/phase-10-readiness-implementation.md).

### 10.2.1 Placement

| Responsibility | Authority | Review check |
| --- | --- | --- |
| Public names, signatures, overloads, defaults, validation and error translation | Package Meo source | Follow an import to the declaration and a failure to the package exception. Preserve argument order, byte offsets, partial counts, EOF and error identity. |
| Private calls and resource pairing | Package Meo source | Declare checked externs, delimit unsafe access, pair acquisition with cleanup and validate before publishing a result. |
| Host work and private algorithms | Package C and data | Implement OS calls, platform conversion, Unicode tables, bounded steps and cleanup. Validate native ranges and status at the boundary. Return data or status without unwinding through Meo. |
| Types, effects and ownership | Shared compiler | Check signatures, unsafe and atomic restrictions, suspension, aliasing, escape and direct construction. Lower checked contracts independently of the provider name. |
| Storage, scheduling and cleanup enforcement | Shared runtime | Track managed values, leases, admission, deadlines, cancellation, final access and deterministic unwind. The provider performs the underlying stop, disarm and release. |
| Discovery and build inputs | Resolver and manifest | Resolve identity, dependencies, target files and selection. Preserve the existing metadata exceptions below until their replacement passes compatibility tests. |

### 10.2.2 Binding classification

Use the [source inventory](../records/phase-10/phase-10-inventory.md) as the row-by-row map.
Classify the **invocation**, then its private components. A synchronous
callback may participate in a suspending operation. Apply the following
specific rows first, then the residual rules. An Async suffix alone proves
nothing.

| Binding set | Classification | V1 mechanism and limit |
| --- | --- | --- |
| Both filesystem readTextAsync overloads and meoFsWorker | Scoped worker | `NativeBuffer.runAsync` scopes worker state and output. Blocking host work can delay final acknowledgement. |
| Console readLineAsync, writeAsync, writeErrorAsync and printAsync | Event-driven wait with package workers | A job owns copies. `NativeResource.waitReady` invokes meoConsoleArm for registration and withdrawal. Worker execution stays in the package. |
| ChildProcess.waitAsync | Event-driven operation | meoWatchPrepare and meoWatchArm register child interests through waitReady. Recheck state with the remaining deadline. ChildProcess.wait stays synchronous. |
| All eight [network bindings](../records/phase-10/phase-10-native-audit.md#1013-tcp-trace) and corresponding third-party shapes | Event-driven provider family | openWait, derive, read and write can suspend. open, query and both close entries are synchronous lifecycle calls. No ordinary extern describes the full protocol. |
| Remaining private externs, including create, drop, prepare, close, staging, scalar formatting, template, join and Unicode entries | Ordinary checked extern | Each declaration in the inventory gives the exact ABI, access and atomic annotations. Calls are synchronous. Release and arm callbacks are invoked only under their checked protocol. |
| Tables, internal helpers, platform reactors, worker bodies behind adapters and generated data | Private implementation input | Select through the owning provider. Only documented callback slots and checked entry points cross the boundary. |

All remaining public functions compose these calls or use ordinary Meo and
storage operations. Classes and exceptions describe data and ownership.
The three [bounded conversions](#96-typed-native-conversions) remain
synchronous runtime storage operations with package metadata and error
translation. They have no package C extern to classify. Preserve
[default bindings](../../stdlib/default-bindings.toml) as lookup and role
metadata. The checked text declarations own the signatures.

### 10.2.3 Source discovery and callback map

For each callable expose its module, visibility, receiver, parameter names,
order, types, defaults, generic constraints, mutability, result and
nullability. Make suspension, blocking potential, unsafe access, atomic
eligibility, errors, timeout units, partial progress and cancellation
observable through the declaration, checked body and adjacent documentation.
Identify each borrowed view's last valid access, whether a result is a
copy or fresh owner, its release operation and allowed storage. Follow
[syntax](syntax.md), [ownership](ownership.md) and
[native results](native-results.md). Do not infer atomic safety from a
synchronous implementation.

For ordinary calls follow the inventory's private declaration and provider
links. Include release-only and failure-only edges in reachability. For
indirect calls use these additional edges.

| Source or contract | Native entry and last access |
| --- | --- |
| [Filesystem](../../stdlib/filesystem/src/filesystem/api.meo) | meoFsWorker uses the scoped state and sink until worker return. meoFsCloseText and meoFsDirClose consume their respective acquisitions. |
| [Console](../../stdlib/console/src/console/api.meo) | meoConsoleCreate pairs with meoConsoleDrop. meoConsoleArm receives a nonzero ID to arm and zero to stop. Commit input only after successful conversion. |
| [Process](../../stdlib/process/src/process/api.meo) | meoChildCreate pairs with meoChildDrop. meoWatchCreate pairs with meoWatchDrop. Withdraw meoWatchArm before dropping the watch. |
| [Network declarations](../../stdlib/net/src/net/ready.meo) | meoNetListen, meoNetConnect, meoNetAccept, meoNetPort, meoNetRead and meoNetWrite are nonblocking steps. Both closes share meoNetRelease. [meoNet](../../stdlib/net/native/provider.h) supplies meo_tcp_register, meo_tcp_unregister and meo_tcp_drain. |
| [Signal example](../../tests/fixtures/ready_signal.h) | The [fixture contract](../../tests/harness/check_ready_factory.py) binds signal_empty, signal_create and signal_value to signal_provider. signal_arm, signal_disarm, signal_release and signal_drain check one live owner and balanced registrations. |

The [TCP declarations](../../stdlib/net/src/net/ready.meo) and legacy
[native.readiness](#package-readiness-declarations) contracts preserve direct strong initialization, distinct owner
types, all forbidden escapes, one deadline and final-access safety.
Replacing a suspended call with a blocking extern loses those guarantees.
Keep typed factories and manifest consumers working during migration.

### 10.2.4 Ownership and failure protocol

1. Evaluate arguments once in language order. Check bounds and owner
   liveness before borrowing. Reserve admission and install cleanup before
   exposing work. On rejection undo partial reservations without submission.
2. Record every successful acquisition immediately, including a readiness
   step's created handle on error. Keep it under one guard until the
   result transfers to a valid destination. Roll back unpublished state
   on allocation failure, bad status or expiration.
3. While pending, retain the resources below. A wake permits a retry.
   Validate the ID, phase, deadline and destination before committing.
   Publish a successful read prefix once. Preserve documented short writes
   and confirmed progress. Never replay uncertain host effects.
4. On timeout, cancellation, close or unwind, revoke delivery and withdraw
   work. Unlink queued work before disposal. For started work wait for
   final access even if the caller already resumed. A late completion
   cannot publish into a reused destination. Keep charges until the
   corresponding access ends.
5. Disarm before physical release. Closing a watched owner defers release
   until disarm. Consume each handle once even on release failure. Translate
   explicit failure once, preserve primary and secondary file errors and
   report mandatory cleanup failure without allocating or replacing the
   pending outcome. Drain providers and join workers at shutdown.

| Resource | Accounting and retention | Final action |
| --- | --- | --- |
| Managed strings, NativeBuffer and output sinks | Runtime tracks storage. Callers retain inputs. C borrows only for the checked call or step. Track a sink before the first write. | Publish the completed value or unwind its initialized portion. Never keep a view across suspension. |
| Worker state, stream staging and leased buffers | Scheduler charges request slots and bytes to shared and isolate budgets. Keep immutable inputs stable and writable access exclusive. Workers own private staging until acknowledgement. | Revalidate the destination, transfer storage and charge together on successful handoff or free staging on rollback. Release leases and request charges after final access. |
| Console job and pending input | Package owns the job and staged bytes. Its arm callback reserves applicable bytes against the operation ID. The runtime owns admission. | Stop and acknowledge the worker, preserve uncommitted input, then drop the job and free its output. |
| File, directory and child handles | Native owner records acquisition. Package tracks physical handles and any deferred reaping obligation independently of runtime heap bytes. | Close on every exit. Detach child interests first and keep reaping responsibility through completion. |
| TCP owner, watch and reactor | Provider accounts for sockets. Runtime owns operation ID, deadline and scoped buffer access. Provider owns OS registrations and publishes IDs only. | Synchronously unregister, release the owner after its last watch and drain once. No live socket may remain. |
| Local waitReady registration | A strong local owns stable native state. Runtime charges the operation. Adapter owns all partial registrations. | Withdraw with ID zero even after partial arm. Finish access before returning, abandon the ID and drop the resource. |

Use the [async lifecycle](async-runtime.md), [local registrations](#local-readiness-registrations),
[readiness contract](#readiness-provider-contract) and
[filesystem guarantees](../records/audits/filesystem-audit.md) for operation-specific rules.
A handle count and an allocation count measure different resources.

### 10.2.5 Manifest and identity

- Resolve declared dependencies and lock entries by canonical package and
  module identity. Aliases and supported legacy imports preserve identity.
  A renamed copy has distinct types even with identical C. Local namesakes
  gain no standard bindings. Validate explicit imports even when unused.
- Use `[dependencies]` for package edges. Keep paths inside the owning
  package after `{target}` expansion. Use `[native]` for `source` or
  `sources`, `units`, `headers`, `libraries` and `linked_symbols`. Preserve
  declared order for inline sources, independent units, headers and
  libraries. Check linked symbols and mixed provider conflicts. Identical
  readiness implementations may share C. Distinct implementations need
  separate provider symbols and C namespaces.
- Apply `[native.select]` [file selection](#l1-and-l2-native-selection) before opening inputs.
  Keep unlisted inputs within active groups, reachable helper dependencies,
  callbacks and shared cleanup. Declare macro dependencies explicitly.
  Retain conservative transitive inputs for independent C callers. Reject
  missing selected inputs before replacing output or lock data.
- For resolver-free hosts regenerate the [embedded snapshot](../../scripts/embed_basic.py)
  from the same revision and verify parity for its supported surface.
  Do not add filesystem discovery to a resolver-free host. Preserve its
  unsupported-import diagnostics. Test installed and embedded paths separately.

### 10.2.6 Ordinary package acceptance exercise

Run [package_independence_tests.py](../../tests/fixtures/package_independence_tests.py)
with `--readiness-only --compiler <frozen compiler> --cc <clang>`. Use a
temporary installation and retain one compiler digest throughout.

1. In an ordinary path dependency named transport, rename both owners and
   factories. Import it beside aliased std.net. Update once and build locked.
   Transfer byte 73 over loopback and verify the standard listener still works.
2. Reject conflicting implementations, malformed owner declarations, cross-package
   initialization and copying. Give transport a separate C namespace and
   provider. Add a query named tag using the existing manifest mechanism.
3. Change only the local callback result from 42 to 87 and restore 42.
   Keep the caller, compiler and lock unchanged. Require 73 and true to
   remain stable around the changed tag on every run.
4. Break the query owner. Require rejection, byte-identical prior executable
   and lock, and successful execution of that saved program. Restore the
   original package and caller, rebuild and require the original output.
5. Run [check_ready_factory.py](../../tests/harness/check_ready_factory.py)
   with the same flags except `--readiness-only`. Check non-network typed
   arguments, cleanup, timeout and cancellation. This staged standard fixture
   complements the ordinary dependency proof. Repeat both exercises when
   source declarations become available.

### 10.2 verification

Windows x64, Linux WSL x64 and macOS ARM64 used the unchanged
[10.1 compiler and library pairs](../records/phase-10/phase-10-native-audit.md#1011-frozen-pairs).
The existing full package independence suite passed. The extended
`--readiness-only` exercise passed separately on each host, including
42 to 87 to 42, invalid owner rejection and restoration. Signal passed
100 single and 100 persistent fault positions per host.

The [baseline harness](../../tests/harness/phase10_baseline.py) with
`--audit-saved` verified the six C digests per host. In each failure mode
console passed 9 positions, Unicode 4, Signal 100 and TCP 189 on Windows,
194 on WSL and 224 on macOS. Empty and storage had no allocation sites.
Validation required zero live sockets and zero Signal handles and watches
at drain. Windows used allocation accounting and emitted the existing
Winsock include-order warning.

All six saved ASan/UBSan programs passed again on both POSIX hosts.
WSL enabled leak detection with the known context-switch instrumentation
warning. Separate macOS `leaks --atExit` runs passed with restricted
process inspection. These checks cover the saved programs. The ordinary
transport exercise checked behavior and artifacts without instrumentation.
No shipped binary, manifest, lock format or ABI changed. Temporary package
edits are scoped to the fixture. To roll back the exercise use the original
fixture from 940f92b and the same frozen pairs.
