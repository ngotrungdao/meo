# Review C binding contracts

> **Status:** current · **Authority:** author tooling · **Owner:** native packages

Use the installed [offline inspector](../language/native-packages.md#offline-package-review-and-delivery)
on trusted local sources. These files stay with the package author.
`meo.toml`, `meo build`, `meo check` and the language server do not read
review decisions. The [language specification](../language/specification.md#which-rule-governs)
and [native ownership rules](../language/syntax.md#native-resource-ownership) still govern calls.

## Installed C author workflow

New builds use the Meo implementation. Existing review IDs include the
author executable digest. After changing executables, inspect again,
compare the report and explicitly review any updated decisions. Keep a
copy of the prior installation to reproduce older approvals. See
[installation](installation.md) and [verification](verification.md#meo-author-verification).

The standalone `meo-bind` program uses the compiler beside it and the
current working directory by default. `--compiler <meo>` and `--root <dir>`
override those locations. Header, version, project and shipment names
are relative to the workspace root. JSON filenames and output paths
are relative to the working directory. Run `meo-bind --help` for the
command list. Use trusted local sources. Inspections preprocess and
measure C declarations with Clang. Package generation compiles and
links a disposable consumer with the ordinary driver.

To start a sample offline, place the matching [pinned inputs](../records/phase-15/baseline.md)
on disk. Each command creates a new author workspace. Choose one.

```text
meo-bind sample database sqlite-amalgamation-3550000.zip sqlite-author
meo-bind sample canvas nuklear.h canvas-author
meo-bind sample widgets lvgl.tar.gz widgets-author
```

The sample step verifies the input digest, prepares the provider and
writes `inspect.json` and `decisions.json`. Read the decisions and
compare the target facts before approving. For example, from
`canvas-author` run the following commands.

```text
meo-bind review inspect.json approved.json --decisions decisions.json
meo-bind generate-package canvas/panel.h published --review approved.json
```

For SQLite use `database/sqlite3.h`. For LVGL use `widgets/tree.h`.
Read `published/current.json`, then take the named image's package
directory into the consumer. For your own package start with `inspect`
and explicit decisions. Use [workspace delivery](#deliver-a-locked-native-workspace)
for applications with a lock, providers, notices and assets.

The GUI recipes use headless providers. LVGL uses system tar and the
installed `llvm-ar.exe` on Windows or `/usr/bin/ar` on POSIX. Linux also
uses gzip. SQLite uses system tar on Windows and macOS, GNU gzip on
Linux and `ar` on POSIX. macOS requires its developer tools for these
archive and SDK operations. No vendor download runs during generation.

A review names its author implementation. Run `inspect` again after
switching from the Python reference or replacing the executable. Use
`review-diff` to compare old and new reports, revisit affected functions
and update the inspection digest in the decision file before running
`review`. Keep the previous release until the replacement passes.
The native ZIP uses uncompressed entries. Check the receipt and ZIP
digests for the specific publication.

Python remains a repository dependency for builds, comparison tests,
custom Python call-plan recipes, offline bitcode preparation and the
separate Objective-C commands. A package consumer needs none of these.
See the [implementation and rollback record](../records/phase-16/native-bind.md).

## Build a published sample

Use the ZIP for the installed compiler's host from the
[verification record](../records/phase-15/publication.md). Compare its
SHA-256 digest with the [published measurements](../records/phase-15/publication.json)
before building. Extract the entire archive to a new directory. Leave
the package and `consumer` directories side by side. From `consumer` run

```text
meo check
meo build --locked --offline
meo run
meo build --debug
meo test
```

The default build uses the installed Clang toolchain. No Python, SDK
setup script, generator, download or system compiler is needed on this
path. Remove any local `MEO_CLANG` override. Use a host-compatible
installation, including its standard library, sysroot and LLVM tools.

| Archive | Local dependency | Expected result |
| --- | --- | --- |
| `database.zip` | SQLite 3.55.0 | Counts, zero live SQLite bytes and a final answer of 42 |
| `canvas.zip` | Nuklear v4.13.4 | A 280 × 150 text PPM frame and a final counter of 1 |
| `widgets.zip` | LVGL v9.6.1 | A 320 × 240 text PPM frame and a final counter of 1 |

The GUI programs use scripted input. Redirect their large output to a
file if desired. The last line is a test result and must be removed
before using the preceding data as a standalone PPM. The optional test
presenter acknowledges the frame. Running the sample alone opens no window.

The package includes the reviewed declarations, C units, API and provider
inputs for its target. The root contains a decision file, binding map and
receipt. The receipt pins the reviewed provider version and file hashes.
The local `meo.lock` records the dependency graph. It does not authenticate
provider contents. Changing a version file alone does not change the
linked code. Treat the author review and ZIP digest as separate checks.

## Reproduce the sample archives

From a source checkout, stage the
[pinned inputs](../records/phase-15/baseline.md) under `dist`. Supply
`phase15.1/inputs/nuklear.h`, `phase15.1/upstream/lvgl.tar.gz` and
`sqlite-amalgamation-3550000.zip` there. The
[publication harness](../../tests/harness/native_publication_tests.py)
requires the author tools, Python, a matching extracted compiler and
`llvm-ar.exe` on Windows or Clang and `ar` on POSIX. Use a fresh output
directory. It publishes only after the requested checks pass.

```text
python -B tests/harness/native_publication_tests.py --compiler <meo> --inputs dist --output <new-directory>
```

Use `--sample database`, `--sample canvas` or `--sample widgets` for
one package. `--sample control` exercises review invalidation and
interrupted publication independently of all three providers. Add
`--sanitize` for POSIX GUI probes or `--desktop` for the brief external
presenters described below. Author tools stay outside the consumers.
Regenerate on provider, configuration, target or generator changes.

## From inspection to a scalar binding

Start with the `demo/unit` example in the offline guide. Use the installed
executable path in place of `<meo>`. Keep one small text file inside the
package containing a provider version such as `1.0`. The example writer
adds `adder/VERSION`. Update it when upgrading the provider, including a
binary-only upgrade. A version stamp records the author's assertion. Use
the separate package pin to verify actual libraries and provider inputs.

```text
meo-bind --root demo/unit inspect adder/add.h report.json --provider-version-file adder/VERSION --symbols simple_add
```

Read the selected declarations and the original API documentation.
Run the following from the same directory.

```text
meo-bind --root demo/unit draft report.json decisions.json
```

Draft replays inspection and fills the digest, function names and
recognizable scalar and void slots. It requires a new output path on a
filesystem supporting hard links. Replace each `?` using the provider
contract. An empty object needs a decision or explicit exclusion. For
`simple_add`, supply the three call policies in the example below.
A pointer alone cannot establish lifetime or ownership. An incomplete
draft fails review. On upgrade, inspect to a new path, run
`meo-bind review-diff old.json new.json` and draft a fresh file.
Check changed layouts, callback signatures and provider promises before
carrying forward any previously verified decisions. Keep the old file
until the replacement passes review and generation.

Each function needs a call contract,
one result and one decision per parameter in C order. Indices start at
zero. With `--symbols`, account for every named selection, including absent
names, types and macros. Without that option the scope is the scalar
candidate set. Use `{"exclude":"specific reason"}` for any selection
you are leaving out.

```json
{
  "schema": 1,
  "inspection": "replace with the inspection digest",
  "rules": {
    "local": {"errors": "none", "blocking": "never", "thread": "any"}
  },
  "functions": {
    "simple_add": {
      "call": {"use": "local"},
      "result": {"kind": "value"},
      "parameters": [{"kind": "value"}, {"kind": "value"}]
    }
  }
}
```

Run the review and read the expanded promises printed to the terminal
and stored under `contracts` in `approved.json`. Check them against the
provider before using the file for generation.

```text
meo-bind --root demo/unit review report.json approved.json --decisions decisions.json
meo-bind --root demo/unit generate adder/add.h fragment.meo --review approved.json
```

The `generate` command rechecks the inspection, decisions and expanded contracts.
It emits only reviewed scalar prototypes. A selected pointer or callback
binding blocks the scalar output unless explicitly excluded or assigned to a manual adapter.
Keep the prior fragment until the new review passes. Put the reviewed
fragment in a module and call through an explicit `unsafe` boundary.
Compile and test the package before shipping.

Older reviews with five free-text answers need a fresh inspection and
schema 1 decisions. Previously published source continues to build.
No tool can prove a provider obeys a declared promise or detect an
incorrect author classification from a pointer signature alone.

## Generate verified integer finals

```text
meo-bind verify-constants adder/add.h report.json --finals values.meo
```

Inspect the selected integer constants with `--constants` first.
Verification remeasures target, header, width, signedness and value.
The optional output is a declaration fragment such as
`public final int32 v_HIGH = 3;`. Add it after your module and imports.
Choose a new file path. Publication requires hard links and refuses
overwrite. Use `--assertions` separately for C assertions. Existing
package generation is unchanged.

## Generate a package

Use `generate-package` for a **self-contained library** with an author-written
public API. The [created-project fixture](../../tests/harness/native_generation_tests.py)
shows the complete workflow. This example expects `example/VERSION`,
`example/vendor.h`, `example/provider.c`, `example/src/example/api.meo`
and this `example/meo.toml` under the review root.

```toml
[package]
name = "example"
kind = "library"

[native]
source = "bindings.h"
headers = ["bindings.h"]
units = ["bindings.c", "provider.c"]
```

Reserve `bindings.h`, `bindings.c` and `src/example/bindings.meo` for the
generator. The template becomes buildable in the published copy. The
driver uses the narrow header for native declarations and target validation.
The independent C unit includes the original vendor header. Keep provider
units and their dependencies inside the package. Existing `defines` and
`include_dirs` are supported. You may also use `libraries` with regular
package-local `.a` archives and `linked_symbols` for direct provider calls.
The review pins each archive. Build a separate provider archive when a
vendor source file needs to define feature macros before system headers.
The normal driver still checks the target and linked symbols. Use a
[workspace release](#deliver-a-locked-native-workspace) for dynamic
libraries, thin archives, package dependencies and runtime assets.

For example, take a header with `static inline int double_it(int x)` and
a function-like macro `COMBINE(a,b)` returning C `int`. Run inspection
from the root containing `example`. Place the publication directory
outside the author package.

```text
meo-bind --root . inspect example/vendor.h api.json --provider-version-file example/VERSION --symbols double_it COMBINE
```

Use the schema 1 document above with the new inspection digest, retain
the `local` rule and replace `functions` with the following object.

```json
{
  "double_it": {
    "name": "twice", "call": {"use": "local"},
    "result": {"kind": "value"}, "parameters": [{"kind": "value"}]
  },
  "COMBINE": {
    "name": "combine", "call": {"use": "local"},
    "macro": {"result": "int", "parameters": ["int", "int"]},
    "result": {"kind": "value"}, "parameters": [{"kind": "value"}, {"kind": "value"}]
  }
}
```

```text
meo-bind --root . review api.json approved.json --decisions decisions.json
meo-bind --root . generate-package example/vendor.h releases --review approved.json
```

Read `contracts.<symbol>.binding` in the preview. An eligible declaration
uses an explicit C name and a private Meo name, optionally supplied as
`name`. Fixed-arity integer macros and inline functions use wrappers.
The caller evaluates each argument once before entering the wrapper.
Clang checks the macro result type. No arbitrary C expressions or C flags
are accepted in a decision.

| Review outcome | Publication |
| --- | --- |
| Direct binding | Emit a private `extern "C"` declaration and matching C prototype. |
| Generated adapter | Also emit the checked wrapper in `bindings.c`. |
| Manual adapter | `{"manual":"specific reason"}` reserves the work for the author. The generator emits no declaration for this selection. |
| Rejection | An explicit `exclude` records an omission. An unsupported request without that decision blocks generation. |

Unresolved pointer graphs and variadic prototypes without a reviewed
[fixed call shape](#generate-records-and-checked-accessors) fail validation.
Use an explicit exclusion or a separately maintained manual
adapter for that selection. Use [resource generation](#generate-resource-owners)
for supported owner groups and byte transforms. Keep native calls inside
`unsafe`, keep dependent owners alive and release them in order. For a fixed void notification, see
[bounded events](#generate-bounded-events).

Supported package contracts include the following forms.

- Named struct handles use the existing `c_in`, `c_inout`, `c_owned`,
  `c_owned_out` and status-release annotations. A `const struct T *`
  borrow needs `direction` set to `in`. A mutable pointer needs `inout`.
  Explicit `nullable` allows a null input. The generator accepts the
  reviewed copying UTF-8 temporary described below.
- `{"kind":"constant","value":-1}` supplies a checked fixed C `int`.
  `{"kind":"omit-output","nullable":true}` supplies NULL for an optional
  borrowed `const char **` result slot. Both remove a caller argument.
  The SQLite example uses both to bound the input at the terminator
  and prevent a pointer into temporary text from escaping.
- `{"kind":"output","nullable":false,"commit":"zero"}` stages a writable
  pointer to a supported scalar in the exact C type, for example
  `unsigned short *`. Its status must be a C `int`. Choose `zero`,
  `nonzero` or `always` to decide when to replace the Meo `c_inout`
  value. For a function with several successful C `int` statuses use,
  for example, `"errors":{"success":[100,101]}`. The author checks the
  returned status. It does not imply an ownership transfer.
- `{"kind":"tagged","tag":"kind","equals":1,"payload":"data","member":"code"}`
  reviews a by-value struct result with a named union payload. The tag
  and selected member must be C `int`. A matching tag writes the member to
  the appended output argument and returns 1. A mismatch returns 0 with
  the previous value intact. Target checks cover size, alignment and
  field offsets. Bitfields and anonymous members are excluded.

The tool validates a staged package through a temporary `meo create cli`
consumer and `meo build`. A validation-only reference to every selected
symbol catches missing definitions. Generation never runs the provider.
Read `releases/current.json` after success. The package is at
`releases/<image>/<module>`. Copy that directory into a clean consumer
and use an ordinary local package dependency. The sibling `bindings.json`
maps each outcome to the source, decision and applicable generated lines.
The prior image remains available for rollback. Failed validation leaves
the pointer and the author's files intact. Reinspect on tool, target or
provider changes. See the [SQLite verification record](../records/phase-15/generated-packages.md).

## Deliver a locked native workspace

Use the same binding template in a local dependency of a CLI application.
Keep the application, binding library and its local dependencies in sibling
directories named for their packages. Use `path="../name"` dependencies.
Run `meo update` from the application first. The generation step checks
the existing lock with `meo build --locked --offline` in a disposable copy.
It also links the all-symbol probe. Neither step runs the provider.

The [example project](../../tests/harness/native_bundle_tests.py) uses
`consumer`, `adapter` and `base`. Its `delivery.json` is author input,
separate from `meo.toml`. List only files approved for redistribution.
Paths are relative to the review root. Use empty arrays when appropriate.

```json
{
  "project": "consumer",
  "assets": ["consumer/data/answer.txt"],
  "notices": ["adapter/NOTICE", "base/NOTICE"]
}
```

```text
meo-bind --root . inspect adapter/api.h report.json --provider-version-file adapter/VERSION --delivery delivery.json --symbols bundle_answer front_amount
meo-bind --root . review report.json approved.json --decisions decisions.json
meo-bind --root . generate-package adapter/api.h releases --review approved.json
```

Prepare `decisions.json` with the new inspection digest as in
[scalar review](#from-inspection-to-a-scalar-binding). Review the target,
native inputs, imported libraries, symbols, assets and notices before
authorizing publication. Build once per target. A changed provider, lock,
source, header, archive member, reviewed tool or shipment requires review
again. The driver resolves existing manifests and keeps its normal package
lock and publication rules. Delivery introduces no build hooks.

The [publisher](../../tools/bind/publish.cpp) preserves relative
paths, the lock, package sources, private headers, active libraries and
all referenced thin archive members. `current.json` points to an immutable
workspace and `bundle.zip`. Both contain `receipt.json`. The pointer
records SHA-256 for the archive and receipt. Obtain expected digests from
a trusted release channel. The local lock pins graph edges. The receipt
identifies exact file contents and build inputs. Neither authenticates
the publisher. Anyone able to replace a ZIP can replace a digest beside it.

Check the archive digest before extracting. An author or distributor can
then check the **fresh**, unbuilt directory using the trusted receipt digest.

```text
meo-bind --root . verify-release <extracted> --digest <receipt-sha256>
```

The check rejects additional files, changed bytes, links, missing inputs
and a different target. Running the compiler creates build files, so
verify before building. Extract the whole workspace to a fresh directory
on each update. Keep the previous installation while anyone uses it.

| Target | Author metadata reader | Runtime lookup |
| --- | --- | --- |
| Windows x64 | Installed `llvm-objdump.exe` | Named x64 DLLs beside the executable. |
| Linux x64 | `/usr/bin/readelf` | Shared objects with matching SONAME. Set `LD_LIBRARY_PATH` only for the child using the absolute application build directory. |
| Experimental macOS arm64 | `/usr/bin/otool` and `/usr/bin/nm` | A dylib uses `@loader_path/<filename>` for its identity and sibling imports. |

The image includes checked copies of the declared dynamic providers in
`consumer/build` and `consumer/build/debug` for this example. Restore
them from a clean extraction if you delete those directories. Launch from
`consumer` so relative data paths resolve. No author tool, network or
ambient C compiler is needed by the application build.

```text
meo check
meo build --locked --offline
meo run
meo build --debug
meo test
```

For Linux use `LD_LIBRARY_PATH="$PWD/build" meo run` and
`LD_LIBRARY_PATH="$PWD/build" meo test`. When launching the debug program
directly, use `LD_LIBRARY_PATH="$PWD/build/debug"` for that process.

**Scope.** One reviewed binding package can depend on other buildable
local packages. Use explicit provider files, `{target}` or `{os}` paths
and package-local includes. Keep SDK frameworks in the existing macOS
platform table. Conditional `native.select` delivery, arbitrary plugin
discovery, search-path overrides, cross-target packaging and direct
bitcode/LTO are outside the supported profile. The loader inventory covers
declared named dependencies and a limited set of system libraries.
It cannot infer calls to `dlopen` or `LoadLibrary`. Keep author paths out
of sources and debug records. Check the complete image on its target.

## Generate records and checked accessors

See the [review decisions](../../tests/harness/native_types_tests.py),
[provider](../../tests/fixtures/types164/vendor.h) and
[Meo caller](../../tests/fixtures/types164/api.meo). The examples below
are offline author decisions. The consumer uses ordinary V1 imports.

- For a named, naturally laid out C struct passed or returned by value,
  use `{"kind":"record"}` and list the reviewed entry header before
  `bindings.h` in the template, for example
  `headers = ["vendor.h", "bindings.h"]`. Use a guarded header suitable
  for every selected C unit. The generator emits nested records before
  their parents, names `struct Point` as `Bound_Point` and maps `x` to
  `v_x`. Use supported scalars, complete named records or one-dimensional
  [fixed array fields](../language/syntax.md#fixed-arrays-in-c-records)
  of `uint8_t` or `int`. A record declaring an array uses a zero-argument
  constructor. Keep pointers, other arrays, packed records, unions and
  bitfields behind adapters. See [layout limits](../language/syntax.md#scoped-pointers-to-c-structs).
- For a call-scoped array use `kind` of `buffer`, `units` of `elements`,
  `storage` of `scoped`, `owner` of `caller`, `retention` of `borrow`,
  `release` of `return`, a direction, explicit nullability and a separate
  `capacity` such as `{"parameter":1}`. The original C parameter must be
  a scalar pointer or an unsized array. The generated declaration uses
  [typed array pointers](../language/syntax.md#typed-byte-array-pointers).
  The author must check that the supplied count fits the actual storage.
  The call cannot retain, resize or release the storage.
- For a function with a non-null mutable borrowed handle, an `accessors`
  list can expose named fields separately. Each entry names a zero-based
  handle parameter. Here are three entries for the sample.

```json
[
  {"parameter":0,"name":"readSlot","mode":"get","path":["part","slots"]},
  {"parameter":0,"name":"writeLevel","mode":"set","path":["part","level"]},
  {"parameter":0,"name":"readNumber","mode":"get","path":["data","number"],"tag":"kind","equals":2}
]
```

The private functions return 1 on success and 0 on rejection. Pass the
live owner, a `c_size_t` index for a fixed one-dimensional array, then
a mutable output for `get` or a value for `set`. Rejection preserves
the destination. Leaves are C `int` values or named `unsigned int`
bitfields of 1 through 32 bits on a 32-bit unsigned representation.
Bitfields use C field access, never an address or an assumed bit order.
A direct union member needs the outer C `int` discriminator and the
reviewed value that makes that member active. The provider must guarantee
that relationship and exclude concurrent mutation. No field pointer
escapes the call.

A function declared `int formatValue(const char *, ...)` may use a
`variadic` decision of
`{"format":"%d %u %.1f","arguments":["short","unsigned int","float"]}`.
Supply one `{"kind":"value"}` per listed argument and for the result.
The wrapper supplies the literal and promotes the arguments to `int`,
`unsigned int` and `double`. Only space-separated `%d` (signed char,
short or int), `%u` (unsigned int) and `%.1f` (float or double) are
available, with 1 to 16 arguments. Review the provider's actual format
semantics. Other formats and dynamically supplied call shapes require a
manual adapter.

## Generate resource owners

Use the [review decisions](../../tests/harness/native_resources_tests.py)
and [provider](../../tests/fixtures/resources156/vendor.h) as a complete
example. The author JSON is consumed offline. These options do not change
`meo.toml` or add language syntax.

For a group of resources with fixed dependencies, add the following
`owner` object to the root factory decision, here `functions.open_root`.

```json
{
  "class": "Session",
  "fields": [
    {"name": "e_root", "factory": "open_root"},
    {"name": "e_branch", "factory": "open_leaf", "parent": "e_root"},
    {"name": "e_tip", "factory": "open_leaf", "parent": "e_branch"}
  ]
}
```

Each factory returns C `int` with a nonzero error and takes one owned
output (transfer `always` or `zero`), optional C `int` arguments and at
most one non-null borrowed mutable parent. The output decision names
the parent parameter by zero-based index. The field names its matching
earlier owner. A factory can be used more than once. This form requires
a typed void release. Review which failures can leave a non-null handle
before selecting a transfer predicate.

The generator writes a private class with `NativeResource` fields and
[`dependsOn`](../language/syntax.md#resource-dependencies). Its `acquire`
method takes the remaining scalar arguments in field and parameter order.
It returns zero on success, the original C status on failure,
`-2147483649` for a missing successful output or `-2147483650` if any
field is already open. A failed attempt unwinds newly acquired fields
in reverse order in `finally`. An already-open group stays intact.
Call `close()` explicitly or let Meo destroy the owner. The
[example caller](../../tests/fixtures/resources156/api.meo) also tests
scope exit after an exception.

For independent owners, the existing `take` decision emits `c_take_always`
or the matching `c_take_if_…` predicate on a typed handle. Call explicitly
with `transfer s_item` inside `unsafe`. A rejected transfer leaves the original owner
responsible. On acceptance only C may release the item. The generator
never moves a dependent field out of its owner.

## Stage a synchronous byte transform

For a function of the following shape, add `"byte_adapter": {"alignment": 4}`
to its decision. Extra trailing C `int` arguments are optional.

```c
int transform(const unsigned char *src, int n, unsigned char *dst,
              int capacity, int *written, int mode);
```

Use non-null, caller-owned `buffer` decisions with units `bytes`,
storage `scoped`, retention `borrow` and release `return`. Set direction
to `in` and `out` respectively. Set their capacities to `{"parameter":1}`
and `{"parameter":3}`. Mark `written` as a non-null `output` with
`commit` set to `zero`. The function reports errors on nonzero. Choose
1, 2, 4, 8 or 16 for the required address alignment in bytes.

```meo
Result_transform v_result = transform(s_src, 4, 1, s_dst, 4, 2, 0);
```

The first two numbers specify source offset and byte count. The next
pair specifies destination offset and writable capacity. Only the scoped
helper should call the private raw binding. It passes both actual buffer
sizes after argument evaluation. Meo rejects conflicting scoped aliases.
The C adapter checks ranges by subtraction, C integer limits, overlap and
alignment before provider entry. Even an empty range has a non-null
address and zero available bytes. The provider must respect both bounds.
Nothing may retain, free or return a borrowed address.

Read `v_status` first. Zero publishes exactly `v_written` bytes. A native
error preserves its original status. The adapter returns `-2147483649` on
invalid input, `-2147483650` on staging allocation failure and `-2147483651`
on a missing or impossible count. On failure the result count is zero
and the destination stays unchanged. The temporary stage is always freed.

## Generate a deferred worker

Use [runAsync](../language/async-runtime.md) with an independent native
resource for each worker. The [example decisions](../../tests/harness/native_deferred_tests.py)
wrap [six fixed hooks](../../tests/fixtures/deferred165/provider.h). On
`reserveSlot` supply the following `worker` object. Each other hook needs
`{"worker_for":"reserveSlot"}`. Inspect all six in the same review.

```json
{
  "submit": "submitSlot", "step": "nextSlot", "cancel": "cancelSlot",
  "drain": "drainSlot", "retire": "retireSlot",
  "limit": 16, "alignment": 8, "steps": 4096,
  "final_access": "drain-return",
  "workers": {"work": "inout", "sendBytes": "in", "receiveBytes": "out", "nativeOnly": "native"}
}
```

Inside `unsafe` call `s_data.runAsync(work, s_port, -1)`. Use a strong
local buffer and a distinct open, independent resource. Set the byte
limit and step budget to positive integers and alignment to a power of
two. All three fit a positive signed 32-bit integer. The provider must
bound each step and guarantee that drain returns after the last access,
even after cancellation. A poll budget alone cannot enforce that promise.
An unsound C contract must be rejected during review.

| Direction sent to submit | Initial slot | Successful delivery |
| --- | --- | --- |
| 1, `in` | Copy the input snapshot | Return zero |
| 2, `out` | Clear the slot | Copy the reported prefix |
| 3, `inout` | Copy the input snapshot | Copy the reported prefix |
| 4, `native` | Provider-owned initialized storage of `limit` bytes | Require an empty receiver and return zero |

Reservation gives an exclusive writable range and a fresh nonzero ID.
Zero refuses the operation without retaining anything. Submission returns
zero only when no work started, one on success. Other statuses require
cancel and drain. Step returns zero for pending or one with a matching
ID and byte count. Stale IDs are ignored within the budget. Other statuses
or budget exhaustion request cancellation. Drain must tolerate inline
acknowledgement. Retire returns the reservation exactly once. The slot
stays valid through the copy after drain. Never retain the poll context,
a pointer to an output argument or an address from Meo. See the
[lifetime review](../records/phase-16/deferred-buffers.md).

## Generate private native helpers

Run this command **before inspection**. The generated header belongs
inside the package and is included by its independent C provider unit.
The ordinary review pins it as a transitive input. Regenerate it and
inspect again when the configuration changes.

```text
meo-bind --root . generate-support resources/support.h --prefix ui --slots 64
```

Use one prefix and one translation unit per registry domain. The example
uses the `meo_ui_` prefix. Keep both structures zero-initialized, at a
stable address, inside a native owner. Serialize all access on that owner.
Never copy a live structure or send it across threads. The helpers reject
copies at different addresses. Only the session counter is atomic.

- **Dynamic children.** Choose 1 through 65,536 slots. Call `start`, then
  `track` with the native child and a nonzero package type ID. Keep the
  returned key. On failure the parent still owes cleanup. `lookup` checks
  domain, session, type, slot and generation. The [native deletion hook](../../tests/fixtures/resources156/registry.h)
  calls `deleted` synchronously before freeing or reusing storage, even
  with event delivery disabled. A full registry refuses new keys.
  Exhausted slots stay retired for the session. Session exhaustion blocks
  fresh sessions. `stop` retires all keys before parent destruction.
  Only the native parent destroys the children.
- **Retained copies.** Use `init` with allocator, disposer, install and
  detach functions. `replace` allocates and copies the supplied bytes
  before installation. A successful install ends access to the old bytes.
  Failure must leave the old address installed and retain no new address.
  `access` permits one synchronous native operation. During that operation,
  cancellation requests `close`. New access and replacement are refused.
  On return, detach ends all outstanding use before the copy is freed.
  Detach and disposal must be allocation-free and cannot fail. Keep the
  enclosing owner alive until the outer call returns. [Example hooks](../../tests/fixtures/resources156/storage.h)
  cover failed replacement, embedded zeros and cancellation.

The author supplies the library-specific hooks. An ordinary Meo borrow
always expires on return. Only an independently allocated native copy
can be retained. These helpers do not authorize a direct call passing
temporary memory to a retaining function. Asynchronous access remains
outside this contract.

## Generate bounded events

Use this desktop executable profile for notifications that can wait
until the owning task polls. Keep decisions requiring an immediate
answer in C. The version 1 example below uses four integer snapshots.
For larger queues or counted data, see [version 2](#configure-a-larger-queue-or-a-counted-payload).
Both profiles use three ordinary C provider functions. See the [example header](../../tests/fixtures/events157/vendor.h).

```c
struct Stream;
struct Notice { int slot, generation, code, value; const char *temporary; };
typedef void (*Notify)(void *, const struct Notice *);
struct Stream *listen_events(Notify receive, void *context);
void detach_events(struct Stream *stream, void (*done)(void *), void *context);
int current_object(struct Stream *stream, int slot, int generation);
```

Inspect all three names together. In the schema 1 decisions, use this
`functions` object. These are author-tool settings. A standalone
`callback` lifetime review does not select an event adapter.

```json
{
  "listen_events": {
    "events": {
      "name": "Feed", "handler": "receive",
      "stop": "detach_events", "validate": "current_object",
      "identity": ["slot", "generation"], "fields": ["code", "value"],
      "thread": "main", "posts": "any", "delivery": "queued",
      "capacity": 4, "coalesce": "none", "overflow": "reject-new",
      "failure": "null-quiescent", "release": "stop-then-ack"
    }
  },
  "detach_events": {"event_for": "listen_events"},
  "current_object": {"event_for": "listen_events"}
}
```

Run `review` and `generate-package` as above. The tool checks the
signatures, context and callback types, provider handle and selected
record fields. Select at least two identity fields including generation,
followed by at least one payload field. In version 1, each is a distinct plain
C `int`. Field names and order come from the decision. The callback
copies only these fields. For example, `temporary` never enters the
queue. The provider must guarantee that the selected fields are
initialized and readable until its callback returns.

The package author writes a named Meo handler. The first parameter is
a token valid only during this dispatch. The remaining values follow
the identity and payload lists in order.

```meo
void receive(int64 v_turn, int64 v_slot, int64 v_generation,
             int64 v_code, int64 v_value) {
    if (v_code == 7) { unsafe { FeedCancel(v_turn); } }
}
```

Use the generated start, stop and dispatcher with a strong local
[`NativeCallback`](../language/syntax.md#retained-native-callbacks).
Keep it on the entry thread and owning task for the session. Use the
following pattern inside an `unsafe` block. The
[complete consumer](../../tests/fixtures/events157/api.meo) exercises
a throwing handler, a suspended handler and task cancellation.

```meo
NativeCallback s_feed = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (s_feed.isOpen()) {
    // Run the native operation, then poll once after it returns.
    if (FeedPending() == 1) { s_feed.dispatchAsync(); }
    s_feed.close();
}
```

- `FeedPending()` reads readiness without waiting. It returns 1 for a
  committed ticket, 0 for empty, -1 for wrong thread, reentry or an
  active handler and -2 for inactive delivery. Check it before each
  dispatch. Calling `dispatchAsync()` on an empty open callback waits.
  An accepted ticket can become stale, so a successful dispatch does
  not guarantee a handler ran. Only the generated dispatcher should
  consume tickets or use the private take and finish helpers.
- Each version 1 registration has four fixed snapshots. Admission order is FIFO.
  Each snapshot has a unique integer ticket in the existing four-slot
  runtime queue. There is no coalescing or overwrite. `FeedOverflow()`
  reports sticky bits for full or exhausted capacity (1) and a competing
  producer (2). Both reject the incoming event. Inspect the flags before
  closing. There is no retry loop or per-post allocation.
- Object deletion must invalidate the provider's identity immediately,
  independently of queue capacity. `current_object` must return exactly
  1 only for a live object belonging to the current registration with
  the expected generation and type. Registration, validation and detach
  run on the executable entry thread. The provider owns its deletion
  hook and registry. See [private native helpers](#generate-private-native-helpers).
- `FeedCancel(v_turn)` lets the current handler revoke delivery before
  it returns. The token is private to that invocation. Do not share it.
  A suspended handler keeps the dispatch turn. Reentry and overlapping
  turns are rejected. A throw consumes the current event. Close the
  callback owner to discard any remaining tickets and release its charge.
- A null start result promises all native access has ended. No stop or
  acknowledgement follows. Successful start permits immediate posts.
  Stop must revoke delivery and request unregistration without waiting
  or allocating. The provider calls `done(context)` exactly once after
  every post has returned and no future access is possible. It may call
  from a worker. The adapter waits for both stop and that final release
  before acknowledging the runtime. Missing acknowledgement prevents
  shutdown. Early acknowledgement violates the storage lifetime.
- Versions 1 and 2 permit one active registration per binding in an executable,
  including the interval awaiting final acknowledgement. Other bindings
  have independent queues. There is no managed closure, event address
  or provider object pointer in a queued snapshot. The public C ABI and
  the integer callback contract are unchanged.

### Configure a larger queue or a counted payload

Existing event decisions default to version 1. To select version 2,
keep the outer review schema at 1 and replace the `events` object.
This example uses the [counted notice](../../tests/fixtures/events161/vendor.h).
Keep the same `event_for` entries for detach and validation.

```json
{
  "version": 2, "name": "Feed", "handler": "receive",
  "stop": "detach_events", "validate": "current_object",
  "identity": ["slot", "generation"],
  "fields": [
    "code",
    {"name": "value", "type": "unsigned int"},
    {"name": "text", "type": "utf8", "length": "length", "max_bytes": 8}
  ],
  "thread": "main", "posts": "any", "delivery": "queued",
  "capacity": 8, "byte_budget": 1024, "overflow": "reject-new",
  "coalesce": {"field": "code", "equals": 2, "replaceable": true},
  "failure": "null-quiescent", "release": "stop-then-ack"
}
```

- Use `"coalesce": "none"` for ordinary notifications. The example
  explicitly declares code 2 to be replaceable state. It can replace
  only the last queued sample of that code with exactly the same identity
  and generation. No earlier event is moved. A different object or code
  starts a new entry. Never declare clicks, deletion or completion
  replaceable. The author must ensure keys stay unique across object
  lifetimes. Invalidate deleted keys immediately and check liveness
  again on the entry thread before delivery.
- Choose 1–1,024 snapshots and a per-binding `byte_budget` of 1–1,048,576
  bytes. The generator checks the charge and the target compiler verifies
  the layout. This example needs 1,024 bytes including a dispatch copy
  and alternate storage for merges. The runtime separately accounts for
  its ordinary [four-ticket queue](../language/syntax.md#retained-native-callbacks).
  A single outstanding ticket signals the front of the adapter queue.
  Check `FeedPending()` before each call to `dispatchAsync()` as above.
- Select at most 32 fields including the identity and optional final
  length. Identity and bare field names require C `int`. Typed scalar
  entries match a C base type of `int`, `unsigned int`, `short`,
  `unsigned short`, `signed char`, `unsigned char`, `_Bool` or `long long`.
  The generated dispatcher passes their values as Meo `int64`.
- The last field can be one counted `utf8` (`const char *`) or `bytes`
  (`const unsigned char *`) input with a separate signed C `int` length.
  Choose `max_bytes` from 1 through 4,096. A null pointer is valid only
  with length zero. Native code must provide that many stable readable
  bytes through callback return. Raw bytes may contain any value. UTF-8
  is validated over the exact length, including embedded zero bytes.
- The [handler](../../tests/fixtures/events161/api.meo) receives the
  length as its final argument. Inside `unsafe`, `FeedByte(v_turn, v_index)`
  reads a copied byte as 0–255. A wrong or expired turn, wrong thread or
  invalid index yields -1. Copy explicitly into owned storage for later
  use. No native payload address or managed reference crosses the queue.
- `FeedOverflow()` keeps the full or exhausted (1) and competing producer
  (2) bits. Version 2 adds invalid payload (4) and unexpected runtime
  wakeup failure (8). Check flags before closing. On a wakeup failure
  close the registration and report the fault. Only the generated
  dispatcher may consume its tickets. Admission does not guarantee delivery.
  Close discards pending snapshots. The provider must still acknowledge
  exactly once after final access, even when the queue is full.

Reinspect and review with the updated author tools before regenerating.
Previously generated packages remain usable. See the
[three-host checks](../records/phase-16/event-queues.md) for limits,
accounting and the LVGL burst example.

### Use independent registrations

For a provider that can hold several subscriptions, use version 3 of
the offline event decision. In the version 2 example above, change
`version` to 3, add `"registrations": 2` and set `capacity` to 4 and
`byte_budget` to 1232. The [sample provider](../../tests/fixtures/events162/provider.c)
uses the same object key on both streams. The provider must validate
each key against the supplied stream and keep each context separate.

`registrations` ranges from 2 to 1,024. The byte limit still applies to
the entire binding. It includes 24 bytes per table record plus every
configured channel, even though channels are allocated only on open.
The example needs two 592-byte channels and a 48-byte table. Each open
also consumes its own runtime request and 64 bytes of message capacity.
These limits exclude storage internal to the provider.

Keep the following pattern inside `unsafe` in a function returning
`int64`. Each callback is a strong local on its owning task.

```meo
NativeCallback s_a = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (!s_a.isOpen()) { return -1; }
int64 v_a = FeedClaim();
NativeCallback s_b = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (!s_b.isOpen()) { return -2; }
int64 v_b = FeedClaim();

if (FeedPending(v_a) == 1) { s_a.dispatchAsync(); }
if (FeedPending(v_b) == 1) { s_b.dispatchAsync(); }
s_b.close();
s_a.close();
return 0;
```

- Call `FeedClaim()` exactly once immediately after each successful
  open, before suspending, calling other code or opening another stream.
  It returns the new positive session key. It returns zero without an
  available handoff. A second open fails while a claim is outstanding.
  Closing an unclaimed callback still releases it. Keep the integer key
  with its local owner. It cannot extend the owner's lifetime.
- The named handler receives `int64 v_session` before `int64 v_turn`,
  then the same fields as version 2. Only the generated dispatcher may
  consume tickets. It checks the live session and head ticket, then
  validates the object with that stream's provider handle. A slot's
  generation and a channel's ticket sequence can exhaust. Neither wraps.
- Poll `FeedPending(v_session)` before dispatching on the matching owner.
  A closed or stale key gives -2. A busy turn gives -1 on that stream.
  `FeedOverflow(v_session)` reports only that stream's flags and returns
  -1 for inactive or invalid access. Give each ready owner one turn per
  round. A handler that suspends also suspends its polling task. Use
  separate owning tasks if the other handler must run during that wait.
- Use `FeedByte(v_session, v_turn, v_index)` and `FeedCancel(v_session,
  v_turn)` inside the handler. Cancellation revokes new delivery.
  The current copy remains valid until the turn ends. Close the owner
  after cancellation. Final native acknowledgement may arrive before
  or after close. A delayed acknowledgement keeps that slot and its
  charge reserved without blocking the other owners.

See the [two-owner Meo example](../../tests/fixtures/events162/api.meo)
and [verification record](../records/phase-16/registrations.md).
Generated dispatch requires an executable scheduler. Exporting a callback
owner across the C boundary remains unsupported.

## Generate private calls and child constructors

Use [reviewed_calls](../../scripts/native_bindings.py) in a local Python
author recipe. Supply a map of reviewed C prototypes for the selected
target and the names of all dependencies. Generate the private header
before inspecting and reviewing the public package surface. A source
package includes the header in the provider unit. A prebuilt package
compiles it into the target archive. Changes to author tools or native
inputs require a fresh inspection and review. Consumers still use the
normal package commands.

The [board recipe](../../tests/harness/native_call_plan_tests.py) binds an
independent C provider. Its constructor follows this pattern.

```python
plan = reviewed_calls(SIGNATURES, SIGNATURES)
params = [("board", "struct Board *", "receiver"),
          ("width", "int64_t", "value"),
          ("label", "const char *", "copy")]
plan.construct("stagedItem", params, ("createItem", []), [
    ("set", "setWidth", ["child", ("narrow", "width")]),
    ("set", "copyText", ["child", "label", ("length", "label", "bytes", 8)]),
    ("adopt", "adopt", ["board", "child"]),
    ("set", "seal", ["child"]),
], ownership="independent", release="releaseItem", rollback="detach")
header = plan.render()
```

Each entry in `params` names a parameter, its C type and its role.
A constructor accepts one optional non-null receiver, scalar values
and text that the provider copies before returning. Its factory must
return a new child or a quiescent null. Use `ownership="parent"` when
the parent acquires the child during creation. With independent ownership,
provide a non-failing release. The `adopt` operation must transfer only
on nonzero C `int` success. A failed adoption leaves the child independent.
After adoption any further fallible step requires a non-failing rollback
hook taking the parent and child. It must undo the attachment and dispose
of the child exactly once. A void setter promises success. An `int` setter
promises nonzero on success. None may reenter Meo, suspend or expose
partially initialized state. Only the successful result may be published.

The [shared projection rules](../../scripts/native_calls.py) also apply to
`plan.wrapper`. A direct wrapper can forward a call-duration `borrow`, a
native `provider` reference whose lifetime the provider already manages,
or a `consume` parameter for a void destruction call. A returned pointer
requires a reviewed `borrow`, `owned` or `parent` lifetime. These are
private C adapter decisions. The Meo boundary still requires explicit
native contracts, `unsafe` and the usual strong or embedded owners.

| Reviewed input | Checks and meaning |
| --- | --- |
| Parameter name | Must exist and match the target type. Meo evaluates arguments once in source order before native resource use. |
| Integer, `flags`, `literal` or `choose` | Checked constants, named C constants, restricted ASCII text or one of two named constants selected by a zero or one input. |
| `field` or `address` | Select one named receiver member or an element of a fixed array. Check the target type, extent and index. The storage must remain valid for every provider use. |
| `capacity` | Byte size of a fixed array that fits a C `int`. |
| `length` | Byte count of a non-null NUL-terminated input under an explicit maximum. No implicit character-count conversion. |
| `narrow` | Checked integer conversion before construction. A failed conversion publishes no child. |
| `omit` | Null only for an explicitly nullable pointer position. |
| `function` | A reviewed native function with a matching callback type. No Meo callback or captured environment is inferred. |

Clang checks fixed prototypes against the configured headers. The author
must review the semantics of typedefs, constants and lifetimes. Distinct
pointer inputs must be disjoint. The adapter checks equal addresses
and rejects ambiguous repeated field selections. It cannot prove the
absence of partial overlap in arbitrary native storage. Private direct
wrappers treat invalid native preconditions as contract violations.
Validate recoverable input errors in the package before those calls.
Use the [two GUI recipes](../records/phase-16/call-plans.md) for examples
of the boundary between generated calls and provider policy.

## Exercise an immediate-mode package

The [canvas example](../../tests/fixtures/nuklear158/api.meo) wraps a fixed
Nuklear v4.13.4 context. Start with the exact `nuklear.h` identified in
the [input record](../records/phase-15/baseline.md). The harness accepts
a local copy and performs no downloads. Use an installed Meo toolchain.

```text
python -B tests/harness/native_nuklear_tests.py --compiler <meo> --header <path-to-nuklear.h> --report <report.json>
```

The default run is headless. Add `--desktop` to display one frame while
the same Meo client holds its panel open. This needs Python with Tk on
Windows, a local true-color X11 display and libX11 on Linux, or AppKit
and system Clang on macOS. Add `--sanitize` on Linux or macOS to instrument
the separately compiled allocation probes. The test runs in a temporary
workspace and keeps the report if requested.

The [offline recipe](../../tests/fixtures/nuklear158/generate.py) selects
the vendor signatures, feature flags and arguments that point into the
panel. It emits narrow calls and feeds the resulting header through
`inspect`, `review` and `generate-package`. Only the implementation unit
includes the toolkit. The [Meo application](../../tests/fixtures/nuklear158/main.meo)
imports the resulting package and uses `Panel.frame`, `Panel.text` and
`Panel.writeFrame`. The package returns a copied string and publishes
RGB pixels after successful conversion. The demo accepts one pointer
snapshot and at most one Unicode scalar per frame. Its 16-byte editor
allows 15 bytes of text and rejects a scalar that would exceed that limit.

See the [verification record](../records/phase-15/nuklear.md) for native
ownership, what still requires manual work and the desktop test scope.

## Exercise a persistent object tree

The [widgets package](../../tests/fixtures/lvgl159/api.meo) uses a
host-local LVGL v9.6.1 archive, three child keys and a generated event
queue. Supply the original [pinned source tarball](../records/phase-15/baseline.md)
and an installed Meo compiler. The test harness never downloads code.

```text
python -B tests/harness/native_lvgl_tests.py --compiler <meo> --archive <lvgl.tar.gz> --report <report.json>
```

The offline author step checks the archive digest, builds the software
renderer with bundled Clang, and uses the bundled `llvm-ar.exe` on
Windows or `/usr/bin/ar` on POSIX. The [recipe](../../tests/fixtures/lvgl159/recipe.py)
checks signatures, generates the child registry, selects the copied
event fields and publishes the target-specific package. The
[client](../../tests/fixtures/lvgl159/main.meo) needs only the package
and installed toolchain. It supplies a Meo function for the counter.

The default test is headless. Use `--desktop` with the same prerequisites
as the [immediate-mode example](#exercise-an-immediate-mode-package).
The session stays open until the presenter acknowledges the frame.
On POSIX, `--sanitize` additionally rebuilds the vendor units with
system Clang for the instrumented probes. See the
[verification record](../records/phase-15/lvgl.md) for the ownership
contract and the limits of the tested backend.

## Choose where a callback gets its answer

Start with the provider's deadline and the lifetime of each argument.
A successful `NativeCallback` post means the queue accepted a ticket.
The handler runs later. Its result cannot decide how many bytes the
writer accepted or whether a visitor should stop.

- **The provider needs an answer now.** Use a fixed native rule or
  precompute a bounded input snapshot. For example, the LVGL input hook
  reads the last pointer state. Its flush hook acknowledges the buffer
  only after copying the last pixel. Neither hook waits for a Meo task.
- **Meo needs the data later.** Copy the validated fields before their
  borrow expires. Commit a complete result after success or use
  [bounded events](#generate-bounded-events) with explicit handling of
  full and closed queues. Never queue the address of a borrowed event.
- **Meo decides whether to continue.** Prefer a cursor or poll API.
  The [SQLite package](../../tests/fixtures/replies1510/api.meo) calls
  `sqlite3_step`, checks its status and copies one integer. Only then
  does it invoke the [client's predicate](../../tests/fixtures/replies1510/main.meo).
  Stopping at 5 leaves 7 unread. Returning or throwing releases the
  statement before its database. No callback enters Meo from C.

- **The provider supplies several inputs or copied data.** Use an
  [ordered reply](#generate-an-ordered-synchronous-reply) if every
  lifetime fits the synchronous call.

- **Meo must supply a scalar during the call.** Use the
  [reviewed reply form](#generate-a-synchronous-scalar-reply) only
  when the provider can stop and release its state synchronously.

If an API requires arbitrary Meo code to run before C can return and none
of these approaches preserves its semantics, that operation is
[unsupported](../language/io-and-native.md#synchronous-callback-feasibility).
Do not block a callback waiting for dispatch or use a default answer
that changes the operation.

To compare the approaches offline, supply the pinned SQLite 3.55.0
amalgamation and an installed compiler. The second command needs a
local libcurl with file support. It reads a temporary file only. The
third command compares handwritten and generated SQLite packages.

```text
python -B tests/harness/native_reply_tests.py --compiler <meo> --sqlite <sqlite-amalgamation-3550000.zip> --report <report.json>
python -B tests/harness/native_curl_tests.py --compiler <meo> --require-real
python -B tests/harness/native_sync_tests.py --compiler <meo> --sqlite <sqlite-amalgamation-3550000.zip> --report <sync.json>
```

The SQLite test uses Clang and `ar` on POSIX. Add `--sanitize` there to
instrument its runtime and native probes. See the
[callback review](../records/phase-15/replies.md) for the tested scope.

### Generate an ordered synchronous reply

For `"inputs":["borrow bytes"]` include this field in the reply object
only after confirming the [provider obligations](../language/io-and-native.md#ordered-reply-abi).

```json
{"borrow":{"access":"read","unit":"bytes","stable":true,"retain":false,"release":"after-dispatch"}}
```

The [project test](../../tests/harness/native_practical_tests.py) shows the
typed header, handler and independent consumer. A writable byte pointer
or a different count type requires a corrected declaration or adapter.


Use a fixed C prototype for a named handler or a scoped closure. The provider
can compute its inputs independently. For example, this review matches
the [two-input comparator](../../tests/fixtures/reply17/provider.h) whose
provider takes one seed and returns its own status.

```json
{
  "decide": {
    "reply": {
      "provider": ["int64"],
      "result": "int64",
      "inputs": ["int64", "int64"],
      "output": "bool",
      "lifetime": "call",
      "thread": "caller",
      "reentrant": false,
      "stop": 1,
      "cleanup": "before-return"
    }
  }
}
```

`provider` lists the native seeds or weak IDs. `inputs` describes one or
more logical handler parameters. Each C signature has 32 positions at most. Leave the
ticket, callback and output pointers out of both arrays. The author tool
checks every expanded C position against the [ordered ABI](../language/io-and-native.md#ordered-reply-abi).
Change the reviewed signature whenever a position or its meaning changes,
even when the C layout is identical. Reinspect changed headers and their
dependencies before publishing a replacement.

For a record, use the measured tag such as `"struct Box"`. The generator
declares `Bound_Box` with its nested dependencies in order. Include the
provider header before `bindings.h` in the package. Use a verified tagged
adapter for a type that cannot be identified by the generator. A
handwritten declaration can also use an explicit C typedef mapping.

Add the matching contract inside `reply` for each kind present. Omit
contracts for unused kinds. See [all example decisions](../../tests/harness/native_ordered_reply_tests.py)
and the [Meo handlers](../../tests/fixtures/reply17/main.meo).

| Slot spelling | Required review field and exact value |
| --- | --- |
| `copy string` | `"text": {"encoding":"UTF-8","unit":"bytes","limit":1048576,"input":"copy","output":"caller-buffer","capacity":"argument","retain":false,"release":"after-dispatch"}` |
| `copy List<int64>`, `copy Map<int64, int64>`, `copy Set<int64>` | `"snapshots": {"direction":"input","count":"per-array","order":"insertion","limit":1024,"duplicate":"reject","ownership":"copy","release":"after-dispatch"}` |
| `weak Item` | `"handles": {"owner":"caller","lifetime":"call","access":"weak-read","expired":"null","unknown":"stop","retain":false,"forward":false}` |

The [advanced decisions](../../tests/harness/native_advanced_reply_tests.py)
match the [tested declarations](../../tests/fixtures/reply18/main.meo).
Use `"limits":{"bytes":2048,"entries":1025}` inside `reply` to generate
`limits(2048, 1025)`. Match `text.limit` to the bytes and `snapshots.limit`
to the entries. Omit `limits` to preserve the original defaults.

Use the same snapshot fields for scalar collections, verified
`copy List<struct Point>`, `copy List<string>`, `copy List<weak Person>`
and `copy List<embed List<int64>>`. Include `text` for strings and `handles`
for IDs. Use snapshot direction `output` for a collection answer or `inout`
when both sides have collections. The private output remains independent
of every input. The handler takes a final weak destination and returns
a Boolean. Its success is distinct from the C entry status and provider
return. Review the [capacities and lifetime](../language/io-and-native.md#ordered-reply-abi)
before accepting a header.

For [lists of text records](../../tests/harness/native_reply_text_tests.py),
set `inputs` to `["copy List<Label>"]` and add
`"text_records":{"Label":["v_title","v_detail"]}` inside `reply`.
Keep the `text` and `snapshots` contracts. The generator emits
`record Label` once with non-null string fields in that exact
order. Every use of the same name must agree. The C count is the total
number of UTF-8 views.
For two records the order is title, detail, title, detail. Review provider
field order manually because the C prototype cannot distinguish them.

For weak IDs, provide the class in the same Meo module and list the
matching type in `provider`. The native parameter is an opaque integer
for this call. Review the actual provider implementation for range
validity, stop handling, ownership, thread affinity and retention.
Header inspection cannot establish those promises. Keep borrowed
strings, live container storage, callbacks that outlive the call and
object-valued answers behind separately reviewed APIs.

### Generate a synchronous scalar reply

Inspect the provider header and verify its behavior. Use this entry in
`functions` for a predicate with a signed 64-bit input and Boolean answer.

```json
{
  "scalar_accept": {
    "reply": {
      "input": "int64",
      "output": "bool",
      "lifetime": "call",
      "thread": "caller",
      "reentrant": false,
      "stop": 1,
      "cleanup": "before-return"
    }
  }
}
```

The [C prototype](../../tests/fixtures/scalar166a/scalar.h) must match
`_Bool scalar_accept(int64_t, int (*)(uint64_t, int64_t, _Bool *), uint64_t)`.
The generator emits a direct binding.

```meo
extern "C" bool scalar_accept(int64 v_seed, c_reply<int64, bool> v_policy);
```

Specify both `input` and `output` using the exact [Meo scalar
names](../language/syntax.md#synchronous-scalar-replies). Use `uint32` for
arbitrary bits and `char4` only when the provider promises Unicode scalars.
Both appear as `uint32_t` in C. Header inspection alone cannot tell them
apart. Review rejects incompatible signedness, width, pointer depth,
qualifiers and callback signatures. A provider that uses another convention
still needs its own native adapter.

Status 0 commits the output, including `false`. On status 1, leave the
output unread, stop and release the native state before returning. Ensure
the callback stays on the original thread and cannot be retained or invoked
recursively. These promises require a review of the provider implementation.

#### Generate a synchronous integer reply

Reviews omitting both type fields still select `c_reply_int64`. They
remain pinned to `int64` in both positions.


The [SQLite scalar function](../records/phase-16/synchronous-replies.md)
needs the customer's first answer to calculate its second input. The
[provider](../../tests/fixtures/sync166/provider.c) translates the
library's callback convention to this exact C prototype.

```c
int64_t query(int64_t, int (*)(uint64_t, int64_t, int64_t *), uint64_t);
```

Inspect that header, then supply this entry in the `functions` object
only after checking the provider implementation.

```json
{
  "query": {
    "reply": {
      "lifetime": "call",
      "thread": "caller",
      "reentrant": false,
      "stop": 1,
      "cleanup": "before-return"
    }
  }
}
```

This generates a private declaration matching the [handwritten
project](../../tests/fixtures/sync166/direct.meo). The compiler supplies
the callback and integer ticket. A handwritten native adapter is still
needed for a provider with a different ABI. Each invocation must end
before the next one begins. On status 0 consume the answer. On status 1
ignore the output, stop and complete cleanup before returning to Meo.
For example, the SQLite adapter aborts the query, finalizes the statement
and closes the private database even when the handler throws.

Review checks the exact prototype and requires all five promises. The
header alone cannot establish these lifetime and cleanup guarantees.
See [handler restrictions](../language/syntax.md#synchronous-scalar-replies)
before choosing this form. Never use it for deferred or foreign-thread
callbacks.

## Two identical signatures

For a C setter taking a label handle and `const char *`, these shared
rules assume that the label is borrowed for the call and the setter
copies the supplied bytes. Use them only after verifying those promises.

```json
{
  "label": {"kind": "borrow", "direction": "inout", "nullable": false, "owner": "caller"},
  "text": {
    "kind": "buffer", "direction": "in", "nullable": false, "units": "utf8",
    "capacity": "nul", "retention": "copy", "storage": "temporary",
    "owner": "caller", "release": "return"
  }
}
```

Place these entries in `rules`. The copying setter uses
`[{"use":"label"},{"use":"text"}]` as its parameters. The retaining
setter needs different storage. Its second parameter can explicitly
override the text rule as follows.

```json
{
  "use": "text",
  "reason": "the provider keeps this address while the label exists",
  "override": {
    "retention": "retain", "storage": "stable", "parent": 0,
    "release": "parent-close"
  }
}
```

The caller must keep the bytes stable until the parent closes and all
native access ends. Exclude this binding if the package cannot do that.
A [call-scoped string](../language/syntax.md) or a temporary buffer is
insufficient. The [LVGL test](../../tests/harness/native_author_tests.py)
restricts both setters to non-null text and omits the nullable refresh
operation. It inspects the real headers and runs an independent C control.

## Schema 1 decisions

Rules are named, non-recursive decision objects. Use `{"use":"name"}`
at a call, result or parameter. Changes require `override` and `reason`.
The preview identifies the rule, overridden fields, final values and source
location. Unknown fields, missing decisions, unused rules and duplicate
JSON keys fail review.

- **Call** requires `thread` (`any`, `owner` or `main`), `blocking`
  (`never` or `may-block`) and `errors`. Use `none` or a predicate
  on the exact C result. Boolean results allow `true` or `false`,
  integer results allow `zero` or `nonzero`, signed errors can use
  `negative`, and pointers allow `null` or `nonnull`. Transfers have
  their own predicate and may use `always`. A failure can still produce
  an owned output.
- **Slots** use `kind`. Use `void` for a void result and `value` for
  a scalar. Every pointer needs explicit boolean `nullable`. An unknown
  shape requires an exclusion or a separate adapter. The author is
  responsible for choosing a role for each pointer.
- **Borrow** uses `borrow` with `owner: "caller"` and `direction` of
  `in` or `inout` on input. The borrow ends at return. A borrowed result
  needs `owner: "parent"`, a `parent` index and `expiry` of `next-call`
  or `parent-close`. A parent must be a non-null borrowed input. Never
  release a borrowed result.
- **Buffer** uses `buffer` with the fields in the text rule above.
  Direction can be `in`, `out` or `inout`. Const data is input only.
  For `bytes` or `elements` give a positive `capacity` or
  `{"parameter":1}` naming an integer extent. UTF-8 uses `nul`.
  Call-scoped storage uses `scoped` and `release: "return"` with
  `borrow` or input-only `copy` retention. Only a copying non-null UTF-8
  `const char *` input permits `temporary`. Retention uses `retain`,
  `stable`, a parent and `parent-close`.
- **Acquisition** uses `owned` for a pointer result or double-pointer
  output. Give the name of the `release` function and an explicit
  `transfer` condition. A returned handle requires `nonnull`. An output
  slot may transfer conditionally or always. Specify `parent` for a
  dependent owner. Register eligible handles before error translation
  and retire dependents first.
- **Consumption** uses `take` for a non-null owned input with separate
  `transfer` and `release`. On a rejected transfer the original owner
  still owes cleanup. A release function must itself be selected, take
  one non-null `release` parameter matching the pointee and constness,
  and return void or C `int` with a nonzero error. A release consumes the
  handle once even on error. Check its thread restriction against every
  acquisition and transfer.
- **Callback** uses `callback` with `delivery: "queued"`, `thread`
  (`main`, `owner` or `foreign`) and `lifetime` (`call` or `registered`).
  The latter also needs a `parent` and `release: "unregister-and-drain"`.
  Only fixed void notifications are covered. Copy event data before
  native return. No managed callback may run directly on a foreign thread.

## Upgrades

Inspect the updated provider into a separate file and compare versions.

```text
meo-bind --root demo/unit review-diff report.json updated.json
```

Compare inspections for input and declaration changes or two expanded
reviews for changed decisions. Changes to the target, provider version,
headers, manifest configuration, compiler, Clang or review tools invalidate
the inspection. Even an unchanged spelling can refer to a modified type
or macro, so the affected set conservatively includes the whole selection
when the inspection changes. A release decision change also flags its
dependent functions. Review the differences before updating the decisions'
inspection digest. Review IDs check consistency within a trusted checkout.
They provide no authentication of the people or libraries involved.
