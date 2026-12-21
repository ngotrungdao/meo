# Core packages in Vo4

**Phase 8 design proposal.** The [8.3.8 console decision](#printing-after-838)
is approved and awaiting implementation. Today the compiler accepts
`builtin.console`, `builtin.process`, `builtin.filesystem`, `builtin.net` and
`builtin.native`. The examples using `std.` describe the proposed interface
after extraction. They require compiler work before they can run.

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

### Single file

Save this as `main.vo4`. A standalone file needs no `vo4.toml`. The existing
rule requiring a module declaration for imports still applies.

```vo4
module app;
import std.console;

void main() {
    console.write("Hello from Vo4\n");
}
```

Compile with `vo4c main.vo4`. To use this example with the current compiler,
change the import to `import builtin.console;`.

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

### Mixing standard and local libraries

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

For example, a project with its own `console` module may write both
`import console as ui;` and `import std.console as terminal;`. Using the
same local qualifier twice remains an error.

## What ships with Vo4

| Surface | Recommended destination | Compatibility condition |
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

Use the existing package format. Resolve the standard library relative to
the installed toolchain, independently of the working directory. For the
first implementation, distribute a matching library tree for each supported
target. The diagram shows a possible Windows installation.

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
      native/filesystem.h
      native/filesystem.a
```

Use one public entry module per standard package initially. Resolve
`std.filesystem` to `stdlib/filesystem/vo4.toml` and the module
`src/filesystem/`. Require matching package and module names for this
convention. Other modules in that package remain ordinary implementation
dependencies. Existing application and third-party layouts are unaffected.

An illustrative **provider** manifest for a package that needs native code
follows. The illustrated archive would contain target-compatible objects.

```toml
[package]
name = "filesystem"
kind = "library"

[native]
headers = ["native/filesystem.h"]
libraries = ["native/filesystem.a"]
```

Omit `[native]` for a pure Vo4 package. The provider owns its platform
adapter declarations. Consumers supply no paths for that adapter. A library
used as a source dependency does not need to expose its Vo4 API as C exports.
Keep standalone C bundle generation and explicit `export "C"` separate.

Reuse strict manifest validation, package-scoped modules, relative local
dependencies and existing native provider checks. Keep the application's
local dependency lockfile independent of installation paths. Pin the Vo4
distribution for reproducibility. The existing optional package `version`
is metadata. It does not enforce compiler compatibility. Before distributing
separate library updates, define a toolchain compatibility check in 8.2.7.

## Compiler and build audit

The following observations describe the code before extraction.

| Current code | Consequence for the design |
| --- | --- |
| [Import parser](../../compiler/src/frontend/parser_headers.c) recognizes `builtin.` and binds the last name, an alias or selected symbols. | Reuse the binding logic. Add the import origin to resolution. Preserve the distinction between `std` and `std.name`. |
| [Module registry](../../compiler/src/compiler_modules.c) keys modules by package identity and name. The five built-ins have distinct registry addresses, installers and platform gates. | Resolve both spellings to one canonical identity before loading. Do not create a second exception type or static owner for an alias. |
| [Built-in declarations](../../compiler/src/compiler_builtins.c) install synthetic types and operation metadata. [Generic parsing](../../compiler/src/frontend/parser_generics.c) and [expression parsing](../../compiler/src/frontend/parser_expressions.c) can request native support implicitly. | Route implicit requests through the same identity. Switch providers one module at a time. Avoid installing duplicate declarations when a module is only partly extracted. |
| [Manifest parser](../../compiler/src/driver/common/package_manifest.c) validates package, dependency and native tables. [Package graph](../../compiler/src/driver/common/package_graph.c) resolves the current package and direct dependencies and rejects visible name collisions. | Use a separate lookup origin for standard imports. Adding all standard packages as ordinary dependencies would break valid user module names. |
| [Package compilation](../../compiler/src/driver/common/package_compile.c) collects native paths and prepares the build before the compiler discovers source imports. [Native path ordering](../../compiler/src/driver/common/package_native.c) walks dependencies from the root. | Loading a standard module during parsing alone would discover its native files too late. Integrate reachable providers before native preparation and preserve dependency order. |
| [Standalone compilation](../../compiler/src/driver/common/source_build.c) uses a different loader from scoped application and library builds. | Make one standard-module resolver available to both paths. Test standalone sources separately, including C emission. |
| [Runtime generation](../../compiler/src/codegen/c/emit_c_runtime.c) selects some fragments from installed functions and emits string and Unicode support unconditionally. | Import resolution alone cannot ensure a smaller executable. Measure generated C and linked output before retiring each built-in. |

### Proposed build sequence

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

For an initial syntax rollout, `std.console` can resolve to today's console
installer. This lets callers adopt the syntax before extraction. Keep
`builtin.console` resolving to that same provider. When the implementation
moves, change both at once. Repeat per module. Do not introduce a general
extension-method feature just to preserve existing method calls.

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
Add dual-spelling and standalone cases before moving the first provider.

## Remaining decisions to approve

1. Adopt `std.<module>` with the existing alias and selective import rules.
2. Ship a matched library tree with Vo4, using ordinary `vo4.toml` library
   manifests. Keep standard imports out of application dependency tables.
3. Support both spellings throughout Phase 8. Decide deprecation timing
   separately after compatibility verification.
4. Keep existing language-visible methods available without new imports.
   Evaluate extraction of their implementations individually.
