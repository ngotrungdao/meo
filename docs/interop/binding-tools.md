# Review and generate C bindings

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Port binding-tool option state without changing generated pointer contracts or provider selection. The earlier examples below describe the Phase 47 baseline.

Use the installed [offline inspector](#installed-c-author-workflow)
on trusted local sources. These files stay with the package author.
`meo.toml`, `meo build`, `meo check` and the language server do not read
review decisions. The [language specification](../language/principles.md#which-rule-governs)
and [native ownership rules](native-resources.md#native-resource-ownership) still govern calls.

## Installed C author workflow

New builds use the Meo implementation. Existing review IDs include the
author executable digest. After changing executables, inspect again,
compare the report and explicitly review any updated decisions. Keep a
copy of the prior installation to reproduce older approvals. See
[installation](../getting-started/installation.md) and [verification](../internals/verification.md#meo-author-verification).

The standalone `meo-bind` program uses the compiler beside it and the
current working directory by default. `--compiler <meo>` and `--root <dir>`
override those locations. Header, version, project and shipment names
are relative to the workspace root. JSON filenames and output paths
are relative to the working directory. Run `meo-bind --help` for the
command list. Use trusted local sources. Inspections preprocess and
measure C declarations with Clang. Package generation compiles and
links a disposable consumer with the ordinary driver.

To start a sample offline, place the matching pinned inputs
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
See the implementation and rollback record.

## Build a published sample

Use the ZIP for the installed compiler's host from the
verification record. Compare its
SHA-256 digest with the published measurements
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
pinned inputs under `dist`. Supply
`phase15.1/inputs/nuklear.h`, `phase15.1/upstream/lvgl.tar.gz` and
`sqlite-amalgamation-3550000.zip` there. The
[publication harness](../../tests/interop/projects/native_publication_tests.py)
requires the author tools, Python, a matching extracted compiler and
`llvm-ar.exe` on Windows or Clang and `ar` on POSIX. Use a fresh output
directory. It publishes only after the requested checks pass.

```text
python -B tests/interop/projects/native_publication_tests.py --compiler <meo> --inputs dist --output <new-directory>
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
`public final int32 HIGH = 3;`. Add it after your module and imports.
Choose a new file path. Publication requires hard links and refuses
overwrite. Use `--assertions` separately for C assertions. Existing
package generation is unchanged.

## Generate a package

Use `generate-package` for a **self-contained library** with an author-written
public API. The [created-project fixture](../../tests/interop/bindings/native_generation_tests.py)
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
[fixed call shape](binding-adapters.md#generate-records-and-checked-accessors) fail validation.
Use an explicit exclusion or a separately maintained manual
adapter for that selection. Use [resource generation](binding-adapters.md#generate-resource-owners)
for supported owner groups and byte transforms. Keep native calls inside
`unsafe`, keep dependent owners alive and release them in order. For a fixed void notification, see
[bounded events](binding-adapters.md#generate-bounded-events).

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
provider changes. See the SQLite verification record.

## Deliver a locked native workspace

Use the same binding template in a local dependency of a CLI application.
Keep the application, binding library and its local dependencies in sibling
directories named for their packages. Use `path="../name"` dependencies.
Run `meo update` from the application first. The generation step checks
the existing lock with `meo build --locked --offline` in a disposable copy.
It also links the all-symbol probe. Neither step runs the provider.

The [example project](../../tests/interop/projects/native_bundle_tests.py) uses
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

The [publisher](../../tools/bind/src/bindtool/publish.meo) preserves relative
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

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
