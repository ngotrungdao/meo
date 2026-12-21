# Core packages in Vo4

**Package and standalone builds support standard imports.** You can
use `std.console`, `std.process`, `std.filesystem`, `std.net` and `std.native`.
Existing `builtin.*` imports remain supported. The
[8.3.8 console decision](#printing-after-838) is awaiting implementation.
For now, keep using the existing unqualified `print` function.

## What an application author does

Install Vo4 with its matching standard library. Declare the source module
and import the standard modules the file uses. Build as usual. No separate
package installation, dependency entry, native library flag or network
access is needed for a standard import on a supported target.

| What you need | What you write | Project manifest |
| --- | --- | --- |
| Language types, ownership, control flow, tasks and channels | Use them directly | No package entry for these features |
| Print a value with a newline | `import std.console { print };` then `print(42);` | No dependency entry |
| Installed standard library | `import std.console;` | No dependency entry |
| Another module in the same project | `import helpers;` | No dependency entry |
| A module from a local library | `import mathlib;` | Declare the library under `[dependencies]` |

### Standalone imports

Save this as `app/main.vo4` so the directory matches the module name. A standalone file needs no `vo4.toml`. The existing
rule requiring a module declaration for imports still applies.

```vo4
module app;
import std.console;

void main() {
    console.write("Hello from Vo4\n");
}
```

Compile with `vo4c app/main.vo4` or emit C with
`vo4c --emit-c app/main.vo4 main.c`. Neither command creates a lockfile.

In 8.2.4 the standalone driver uses the same installed package resolver as
`vo4c build` for `std.*`. Ordinary imports in your own files still use
local module directories. Imports inside an installed provider stay in its
package scope. The driver releases the package graph after generation,
including on failure, before saving output or linking.

### Printing after 8.3.8

**Approved design (Option C).** Move `print` into `std.console` and remove
the compiler's special handling of unqualified calls. Choose one of these
forms in each source file that uses the standard function.

```vo4
module app;
import std.console;

void main() {
    console.write("Answer = ");
    console.print(42);
}
```

To keep existing calls unchanged, import the function by name.

```vo4
module app;
import std.console { print };

void main() {
    print(42);
    print(true);
}
```

`print(value)` formats one supported value and appends a newline.
`write(string)` writes the supplied text without adding a newline.
Preserve existing formatting for strings, interpolation, numbers, booleans,
characters and supported nullable values, including `null`. Keep
`writeError` and `readLine` for error output and input.

**Migration.** The current compiler still provides implicit `print`.
Removing it is a source compatibility change. Add a module declaration
to files that lack one, then add the selective import or qualify the calls.
Where a local name conflicts, use `import std.console as io;` and
`io.print(value)`. After migration, an unqualified `print` follows ordinary
name lookup. If unresolved, the diagnostic should suggest the import.
No application TOML edit is needed.

Before retiring the special case, migrate examples, tests and documentation.
Verify single evaluation, formatting, newline behavior and temporary cleanup
on success and failure. Share the console output path where possible.
Explicitly test and document any change to flushing or catchable output
errors because the current output paths differ.

### Application package

Place `vo4.toml` at the project root and the source below in
`src/app/main.vo4`. Run `vo4c build` from the root.

```toml
[package]
name = "app"
kind = "application"
```

```vo4
module app;
import std.console;
import std.filesystem as fs;
import std.process { setExitCode };

void main() {
    try {
        string v_text = fs.readText("message.txt");
        console.write(v_text);
    } catch (fs.FileError v_error) {
        console.writeError("Could not read message.txt\n");
        setExitCode(1);
    }
}
```

Only the name `fs` qualifies filesystem declarations here. Only
`setExitCode` enters the file from the process module. Importing a module
does not initialize its statics or open a file.

### Mixing standard and local libraries after 8.3.8

To add the existing [mathlib example](../../examples/53_local_packages/app/vo4.toml),
put the library beside the application directory and append this table to
the application manifest.

```toml
[dependencies]
mathlib = { path = "../mathlib" }
```

The following file can replace the previous `main.vo4`.

```vo4
module app;
import std.console;
import mathlib;

void main() {
    console.write("Answer = ");
    console.print(mathlib.doubleValue(21));
}
```

The dependency key matches the library's package name. The identifier in
an ordinary import names a visible **module**. These names happen to match
in this example. The library may itself import standard modules without
its consumers repeating those imports or editing their manifests.

## Import syntax and name resolution

Keep the current three import forms. Add `std.` only in the import path.
The parser already handles an analogous two-part path for `builtin.`.

| Form | Visible names |
| --- | --- |
| `import std.filesystem;` | `filesystem.readText`, `filesystem.FileError`, etc. |
| `import std.filesystem as fs;` | `fs.readText`, `fs.FileError`, etc. |
| `import std.filesystem { readText, FileError };` | `readText` and `FileError` |

1. Treat `std` as a qualifier only when followed by a dot in an import.
   Keep `import std;` available for an ordinary module named `std`. Keep
   existing single-identifier module declarations such as `module console;`.
2. Resolve `std.name` only in the installed standard library. Never fall
   back to a project or dependency with the same name. Ordinary imports
   retain their existing lookup rules. Do not inject every standard module
   into every package's visible dependencies.
3. Bind names per source file. Preserve public visibility, duplicate binding
   errors, import-cycle rejection and the absence of transitive re-exports.
   Keep aliases and selective imports separate. Defer wildcard imports,
   arbitrary dotted module hierarchies and new declaration syntax.
4. Compare resolved identities for self-imports. A user module named
   `process` may import `std.process as cli`. A standard module cannot
   import itself through a compatibility alias.

In 8.2.5, when a provider declares another installed package as a
dependency, importing its entry module through that dependency and through
`std.*` selects the same module in either order. This requires a match
on the installed directory, manifest and entry name. Helper modules and
same-named project dependencies retain their own identities.

An alias applies only to the first name in an expression. Given
`import std.console as io;` and `import std.process as cli;`, write
`cli.argumentCount()`. Writing `io.cli.argumentCount()` cannot use the
file's `cli` alias to skip the lookup of `cli` inside `io`.

For example, a project with its own `console` module may write both
`import console as ui;` and `import std.console as terminal;`. Using the
same local qualifier twice remains an error.

## What ships with Vo4

| Surface | Destination | Compatibility condition |
| --- | --- | --- |
| Fundamental types, existing collection operations, concurrency and ownership | Available without imports | Preserve existing source behavior. |
| Console input, output, `print` and errors | `std.console` | Apply the 8.3.8 import migration. Preserve nullable EOF, Unicode handling and existing console error types. |
| Arguments, exit status, child processes and streams | `std.process` | Move basic functions first. Keep child lifetime and readiness behavior until 8.5 parity. |
| File and directory APIs | `std.filesystem` | Preserve overloads, byte limits, save guarantees, error fields and async behavior. |
| Listener, stream and network errors | `std.net` | Preserve typed owners, cancellation, deadlines and deferred close. |
| Native conversion errors and streaming UTF-8 decoder | `std.native` initially | Keep existing qualified type identities. Evaluate codec implementation in 8.6. |
| `NativeResource`, `NativeBuffer`, `NativeView`, `NativeCallback` | Existing language-visible names | Keep their storage, transfer and unsafe restrictions. |
| Additional text or collection utilities | Evaluate `std.text` and `std.collections` | Existing methods must keep working without new imports. Decide each extraction separately. |

Only the five existing built-in module names need a migration path. Future
library names and new methods require separate decisions. The
[type classification audit](type-classification.md) and
[library boundary](core-library-boundary.md) define the limits of extraction.

## Package layout and authorship

### 8.2.1 naming contract

Each standard package provides one public entry module. Use the exact
lowercase name in the [package catalog](../../compiler/src/standard_packages.h)
for the package directory, TOML `package.name`, source directory and
`module` declaration. The import qualifier is separate from the name.
For example, `std.console` names package `console`, declared as
`module console;`. Files within the entry module may have different names.

| Target import | Manifest relative to the toolchain | Public sources relative to the package |
| --- | --- | --- |
| `std.console` | `stdlib/console/vo4.toml` | `src/console/*.vo4` |
| `std.process` | `stdlib/process/vo4.toml` | `src/process/*.vo4` |
| `std.filesystem` | `stdlib/filesystem/vo4.toml` | `src/filesystem/*.vo4` |
| `std.net` | `stdlib/net/vo4.toml` | `src/net/*.vo4` |
| `std.native` | `stdlib/native/vo4.toml` | `src/native/*.vo4` |

### Distribution directory in 8.2.2

The toolchain root is the directory containing the installed compiler.
The [build script](../../scripts/build.py) stages the repository's
[standard packages](../../stdlib/) beside the compiler. For example,
the Windows installation includes these files among the five packages.

```text
vo4/
  vo4c.exe
  stdlib/
    console/
      vo4.toml
      src/console/console.vo4
    filesystem/
      vo4.toml
      src/filesystem/filesystem.vo4
```

Build from a clean checkout or rebuild with the existing toolchain.
The build copies each package manifest, Vo4 files in `src/<module>/` and
adapter inputs under `native/`. Supported adapter file extensions are `.h`,
`.inc`, `.a`, `.lib`, `.dll`, `.so` and `.dylib`. Keep unrelated artifacts
outside that directory. The build does not compile adapter C sources or
ship lockfiles. Move the entire
`stdlib/` directory with the compiler when relocating an installation.

Edit the source packages in the repository. The installed copy carries
a `.vo4-stdlib` marker and is replaced on rebuild. A pre-existing unmarked
directory is left alone and the build reports a conflict. If publishing
the compiler fails, the build restores the previous library directory.
A compiler built in the repository root uses the source tree directly.

The package skeletons declare no functions, types, static owners or native
resources. The compiler still installs each built-in provider exactly once.
No consumer manifest changes are needed. The
[distribution test](../../tests/harness/stdlib_distribution.py) also
checks that ordinary explicit dependencies retain their existing behavior.

### Package discovery in 8.2.3

The compiler requests a standard package only when it encounters a reachable
`std.<name>` import. The scoped resolver receives the qualified name and
returns the installed package identity. The module loader receives the bare
entry name. The current installer supplies the API and the compiler parses
the package sources once, even if a built-in import appeared first.

The [package graph](../../compiler/src/driver/common/package_graph.c)
locates `stdlib` relative to the compiler executable. It validates the
catalog name, library manifest, source directory and entry module. Ordinary
imports in a provider see its own modules and declared dependencies.
Provider dependencies must stay inside the installed library tree. The
application lockfile contains no installation paths. A missing or invalid
provider fails at the import site and leaves previous build output intact.

The [Windows regression suite](../../tests/fixtures/standard_package_tests.py)
checks relocation, aliasing, helper isolation, locked builds, missing and
invalid providers, and allocation failure cleanup.

Use the existing library manifest format. For a pure Vo4 console provider
the minimum manifest is

```toml
[package]
name = "console"
kind = "library"
stdlib_revision = 1
```

Library manifests omit `package.entry`. Keep helper modules in their own
`src/<module>/` directories within the package. They gain no public `std.`
path. Ordinary imports, visibility, ownership and cleanup rules still apply.

Resolve a standard name by exact catalog lookup before constructing a
path, even on case-insensitive filesystems. Reject unknown names, extra
components, a mismatched manifest, an application manifest or a missing
entry module. No alias or project search may redirect a standard lookup.
Ordinary packages retain their existing naming rules. Neither a local
`std` module nor a project called `console` claims a standard identity.

The catalog contains immutable names. Its indices select compiler providers
and must never appear in a lockfile or public ABI. A provider change must
preserve package identity across aliases and both import spellings.

### Native adapters in 8.2.6

Use the existing `[native]` table in the installed provider's `vo4.toml`.
A shared header can use a literal path. For platform-specific inputs, use
one `{target}` placeholder per path. For example, a provider can declare

```toml
[native]
headers = ["native/filesystem.h"]
libraries = ["native/{target}/filesystem.a"]
```

On Windows x64 that archive resolves to
`native/windows-x86_64/filesystem.a` inside the installed package. The other
target names are `linux-x86_64`, `linux-arm64`, `android-x86_64`,
`android-arm64`, `macos-arm64` and `ios-arm64-simulator`. Target-specific
restrictions still apply, including the iOS simulator library restriction.
Ordinary project and dependency manifests retain literal paths.

The driver parses reachable modules once, then prepares the build with
the resolved headers and libraries. Standard import edges affect native
link order only. The driver keeps ordinary lookup and the lockfile separate,
orders consumers before providers, and deduplicates canonical package paths.
Standalone builds retain explicit native flags ahead of provider inputs.
A missing adapter fails the build before publication. C emission validates
the inputs but does not embed a native archive in generated C.

The [Windows tests](../../tests/fixtures/standard_package_tests.py) use a
temporary provider. The five shipped modules still use their existing
installers. Both explicit import spellings load any declared adapter.

Omit `[native]` for a pure Vo4 package. The provider owns its platform
adapter declarations. Consumers supply no paths for that adapter. A library
used as a source dependency does not need to expose its Vo4 API as C exports.
Keep standalone C bundle generation and explicit `export "C"` separate.

Reuse strict manifest validation, package-scoped modules, relative local
dependencies and existing native provider checks. Keep the application's
local dependency lockfile independent of installation paths. Pin the Vo4
distribution for reproducibility.

### Compiler compatibility in 8.2.7

The compiler and installed standard library share a positive integer
revision. The initial revision is **1**. Every installed provider and
its library dependencies must declare `stdlib_revision = 1` under
`[package]`. The compiler checks for an exact match when it loads each
manifest, before reading that package's sources or preparing native inputs.
A missing, malformed, older or newer revision fails the import. Restore the
`stdlib/` directory shipped with the compiler or rebuild the pair together.

Ordinary applications omit this library-only field. A library's declaration
does not grant standard package identity. The resolver applies the revision
check only to packages loaded through the installed standard library.
An unused provider needs no check. Standalone compilation, C emission,
application builds and library builds use the same resolver, including
under `--locked`. The revision adds no dependency or lockfile entry.

Keep the revision for compatible fixes. When a change requires a coordinated
compiler and provider update, bump `VO4_STDLIB_REVISION` in
[standard_packages.h](../../compiler/src/standard_packages.h) and update
the shipped manifests together. Examples include a change to the ownership
contract of a compiler-provided operation or the adapter calling convention.
The optional `package.version` remains release metadata. The
[exported C ABI](io-and-native.md#abi-v2-compatibility-baseline) and native
target validation have separate checks. The revision records a compatibility
claim and cannot detect edited sources with an unchanged declaration.

### Legacy imports in 8.2.8

In command-line builds, `builtin.console`, `builtin.process`,
`builtin.filesystem`, `builtin.net` and `builtin.native` resolve to the
corresponding `std.*` provider. Existing source files can keep their
imports. Use `std.*` for new code. The following two imports share one
provider and one set of types, declarations and native inputs.

```vo4
module app;
import builtin.console as old;
import std.console as current;

void main() {
    old.write("Hello ");
    current.write("world");
}
```

Each spelling keeps its own file-local binding. Both use the same access
checks and require the same installed revision. Missing or incompatible
providers fail the build, even if a local module has the same name.
No migration warning or automatic source rewrite is introduced.

The public compiler C API preserves compiler-supplied `builtin.*` declarations
for hosts with no installed library or their own resolver. Compiler-internal
requests for runtime support also retain their existing behavior. They
share the provider identity without adding an import to the user's file.

### Application and library dependencies in 8.2.9

Run `vo4c build` in an application or library as usual. A local library
can import `std.process` without adding it to `[dependencies]`. An application
that uses that library lists only the local dependency. It needs its own
`std.process` import only to use the module directly.

Each build owns one package graph. The driver resolves each installed
provider once and records which packages import it. These references are
separate from the manifest dependency list. They participate in native
link ordering and never add names to ordinary lookup or entries to
`vo4.lock`. Use `vo4c build --locked` with the same project lockfile.

For example, one local library can call `std.console` which itself imports
`std.process`, while another imports `builtin.process` directly. Both reach
one process provider and share its adapter. A library bundle exposes only
the root library's explicit C exports and ABI support functions.

The [Windows integration tests](../../tests/fixtures/standard_package_tests.py)
exercise this arrangement with a temporary native adapter, an application
and a C client of the generated DLL. Missing adapter files fail the build
before the driver replaces previous outputs.

### Package isolation and cleanup verification in 8.2.10

The [Windows package suite](../../tests/fixtures/standard_package_tests.py)
uses a private toolchain copy. It checks that an installed provider cannot
import project modules or declare a dependency outside the installed tree.
It also rejects manifest cycles, module cycles and private selections. A
failed build preserves existing outputs and the project lockfile.

The [cleanup probe](../../tests/fixtures/standard_package_probe.c) compiles
with the real parser, package resolver and C generator in one process.
It tracks the compiler arena, TOML storage, module sources, graph and
native path arrays. It fails each tracked allocation in turn, checks for
live blocks and invalid frees, and compares Windows process handle counts
before and after each sweep. The probe also compiles valid input again
after a rejected selection and after a native validation callback fails.

The Windows run covered 768 allocation points for compatible packages and
152 for a revision mismatch. The probe discovers those counts at runtime.
Validation and publication callbacks are test doubles in this probe.
Separate integration tests link and run an application and an external
C client against a generated DLL.

## Compiler and build audit

The following observations describe the code before extraction.

| Current code | Consequence for the design |
| --- | --- |
| [Import parser](../../compiler/src/frontend/parser_headers.c) recognizes `builtin.` and binds the last name, an alias or selected symbols. | Reuse the binding logic. Add the import origin to resolution. Preserve the distinction between `std` and `std.name`. |
| [Module registry](../../compiler/src/compiler_modules.c) keys modules by package identity and name. The five built-ins have distinct registry addresses, installers and platform gates. | Resolve both spellings to one canonical identity before loading. Do not create a second exception type or static owner for an alias. |
| [Built-in declarations](../../compiler/src/compiler_builtins.c) install synthetic types and operation metadata. [Generic parsing](../../compiler/src/frontend/parser_generics.c) and [expression parsing](../../compiler/src/frontend/parser_expressions.c) can request native support implicitly. | Route implicit requests through the same identity. Switch providers one module at a time. Avoid installing duplicate declarations when a module is only partly extracted. |
| [Manifest parser](../../compiler/src/driver/common/package_manifest.c) validates package, dependency and native tables. [Package graph](../../compiler/src/driver/common/package_graph.c) resolves the current package and direct dependencies and rejects visible name collisions. | Use a separate lookup origin for standard imports. Adding all standard packages as ordinary dependencies would break valid user module names. |
| [Package compilation](../../compiler/src/driver/common/package_compile.c) collects native paths and prepares the build before the compiler discovers source imports. [Native path ordering](../../compiler/src/driver/common/package_native.c) walks dependencies from the root. | Loading a standard module during parsing alone would discover its native files too late. Integrate reachable providers before native preparation and preserve dependency order. |
| [Standalone compilation](../../compiler/src/driver/common/source_build.c) retains its local loader. | Both paths share standard discovery. Test executable builds and C emission separately. |
| [Runtime generation](../../compiler/src/codegen/c/emit_c_runtime.c) selects some fragments from installed functions and emits string and Unicode support unconditionally. | Import resolution alone cannot ensure a smaller executable. Measure generated C and linked output before retiring each built-in. |

### Build sequence

1. Resolve ordinary packages and their lockfile as today. For a standalone
   source, retain the existing local source loader. A program that never
   requests a standard module must not require every standard package.
2. Discover reachable imports with the same header grammar used by the
   compiler. Reuse its parsed results where practical. Include implicit
   native support when required. Avoid a separate textual import scanner.
3. Resolve each standard request to the active provider for that module.
   During migration this may be the existing installer. For package-backed
   modules, load the manifest and sources once per canonical identity.
   Include dependencies requested by imported modules, detect cycles and
   preserve platform restrictions. Never load project modules as part of
   a standard package's own lookup scope.
4. Include reachable standard providers in native dependency ordering
   without exposing them through ordinary imports. Deduplicate shared
   providers. Finalize native paths before target preparation, validation
   and linking. Preserve explicit user native inputs and their diagnostics.
5. Generate the application or library with the same resolved identities.
   Retain all source and manifest data until compilation finishes. Free
   build-owned metadata on success and failure. A failed build must leave
   existing outputs intact.

## Lifetime and compatibility guarantees

* Imports bind names. They must not allocate managed application roots,
  initialize static properties eagerly, start workers or acquire handles.
  A standard package has the same ownership and visibility rules as user code.
* Preserve one managed owner, deterministic scope cleanup, embedded
  ownership and weak observations. Keep the existing isolate-local
  class-static exception. Library code gains no extra strong storage.
* Preserve resource release contracts, native buffer bounds, callback
  acknowledgement and suspension checks through wrappers. Keep live native
  storage until the provider ends access, even after cancellation.
* A standard import never grants the caller an unsafe context. Preserve
  native header validation, platform availability, C signatures and the
  [frozen ABI checks](io-and-native.md#abi-v2-compatibility-baseline).
* A package wrapper may be unable to express an existing intrinsic's
  signature, ownership or effects. Keep that operation intrinsic until
  equivalent behavior is demonstrated. Do not relax safety to finish an
  extraction.

## Acceptance criteria for 8.2 and later extractions

| Scenario | Required result |
| --- | --- |
| Standalone file, application, local dependency and exported library | All resolve the same supported standard import with no consumer manifest changes. |
| Plain, aliased and selective imports | Default qualifier is the final name. Duplicate bindings, private selections, self-imports and cycles fail with source locations. |
| Project module named `console` or `std` | Ordinary lookup still works. Explicit standard lookup selects only the installed provider. |
| One file imports `builtin.filesystem as old` and another imports `std.filesystem as fs` | Exceptions are catchable across spellings. Types, initialization and native dependencies are shared. |
| Missing package, wrong module, invalid manifest, incompatible target or disabled feature | Report the failing import and cause. Do not fall back to a local namesake or silently change targets. |
| Multiple dependencies use the same standard module | One provider and one native dependency entry per identity. No duplicate symbols or additional user-visible imports. |
| Build from a different working directory or under locked dependency resolution | Same provider for a given toolchain. No absolute installation paths added to project lockfiles. |
| Allocation failure, partial construction, exception, cancellation and shutdown | Preserve ownership diagnostics, cleanup order, handle counts and prior build outputs. Run the [V1 verification matrix](v1-specification.md#windows-verification-at-7910). |

Start with the [module identity fixture](../../tests/fixtures/modules/process/main.vo4),
[package tests](../../tests/fixtures/package_build_tests.py) and
[library compatibility tests](../../tests/fixtures/library_package_tests.py).
Keep [dual-spelling and standalone coverage](../../tests/fixtures/standard_package_tests.py) when moving providers.

## Follow-up decisions

Deprecation timing and any additional standard modules remain open.
