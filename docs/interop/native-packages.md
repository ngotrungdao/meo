# Native package layout and delivery

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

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

The [ownership model](../memory/ownership.md) and [native interoperability rules](README.md)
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

The filesystem contract is the reference for these
distinctions. Revision 9 grants selected filesystem functions special
buffer parameters and constructs managed results in generated C. These
are migration gaps. If ordinary interop cannot preserve a guarantee, keep
the working path until a general capability has been specified and tested.
Do not expose a raw managed layout or add a package-name exception.

## Asynchronous operations

Use the existing [package operation contract](readiness.md#package-operations)
first. `NativeBuffer.runAsync` supports scoped blocking work on staged bytes
with optional read-only local resources and separate error storage. It suspends through wrappers,
so it cannot be reached from atomic blocks or cleanup. The existing
[byteops example](../../tests/language/modules/projects/byteops/byteops.meo) is a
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
- Follow [existing package resolution](../stdlib/packages.md). A standard
  import already contributes a resolver edge. Declare additional manifest
  dependencies only when required. Share utilities through explicit APIs.
  Libraries report errors to callers without forcing console output.
- Keep existing C and C++ ABI contracts, target gates, diagnostic behavior
  and public call forms. Revision 9 `native.source` inserts one source
  into generated C. It shares the translation unit and carries no isolation
  guarantee against unsafe C. Evaluate mixed source and archive validation,
  multiple sources and target selection before extending the manifest.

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
stdlib_revision = 74

[native]
select = {}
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
  `std.native` and `std.text` without manifest dependencies. Use the existing
  [package rules](../stdlib/packages.md) for declared dependencies. Resolve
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
`{target}` selects the [full driver target](../stdlib/packages.md).
Selection follows the build target, including cross builds. There is no
host fallback. The compiler validates package containment after expansion.
Repeated or mixed placeholders, duplicate canonical source paths, empty
sources, embedded NULs and missing inputs fail before publication.

The driver inserts fragments into one C translation unit, separated by a
newline. Use unique static names, put shared declarations first and finish
each fragment with a complete C line. A source list must be nonempty.
The same readiness and linked symbol rules apply to both spellings.

### Package C settings

Three settings are optional. This example uses all three.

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
  [verified SDK inputs](native-archives.md#combining-archives-and-sdk-frameworks). Other builds
  use the platform linker. Other hosts validate the spelling and
  skip the framework. Guard platform calls in C. No arbitrary flags, user
  framework search paths, build scripts or automatic downloads are supported.

The offline review tool reads these settings from the declaring package.
For `inspect` and `generate` it uses the nearest enclosing `meo.toml` within
the review root. Changes to that manifest invalidate earlier reviews.
For private headers in distinct packages, use the same names in independent
units only. The [delivery fixture](../../tests/interop/projects/native_delivery_tests.py)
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

[open work](../roadmap.md#open-work-and-approval-gates)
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

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
