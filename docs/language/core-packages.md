# Core packages in Meo

> **Status:** current · **Authority:** normative language design · **Owner:** standard packages

**Package and standalone builds support standard imports.** You can
use `std.console`, `std.process`, `std.filesystem`, `std.net`, `std.native` and `std.text`.
Existing `builtin.*` imports remain supported. [Printing](#printing-after-838)
requires an explicit import from `std.console`.

See [Phase 9 distribution, extension and rollback](../records/phase-9/phase-9-verification.md) for the revision 45 installation and default method rules.
For current setup and build commands use the [installation guide](../guides/installation.md).

## What an application author does

Install Meo with its matching standard library. Declare the source module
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

Save this as `app/main.meo` so the directory matches the module name. A standalone file needs no `meo.toml`. An unnamed source can import `std.*` directly. Project and legacy imports still require a module declaration.

```meo
module app;
import std.console;

void main() {
    console.write("Hello from Meo\n");
}
```

Compile with `meo app/main.meo` or emit C with
`meo --emit-c app/main.meo main.c`. Neither command creates a lockfile.

In 8.2.4 the standalone driver uses the same installed package resolver as
`meo build` for `std.*`. Ordinary imports in your own files still use
local module directories. Imports inside an installed provider stay in its
package scope. The driver releases the package graph after generation,
including on failure, before saving output or linking.

### Console declarations in 8.3.3

[api.meo](../../stdlib/console/src/console/api.meo) declares the public
`ConsoleError` exception and the three synchronous functions `readLine`,
`write` and `writeError`. Both CLI import spellings resolve to this source.
Read returns `string?` and transfers present text to the caller. Each
writer accepts one positional string for the duration of the call.

### Console operations in 8.3.4 and 8.3.13

The package implements `print`, `write`, `writeError`, `readLine` and their
[suspending counterparts](../records/audits/console-process-audit.md#asynchronous-console-operations-r7) in Meo. Its [manifest](../../stdlib/console/meo.toml) supplies ordinary C
source for the private `extern "C"` functions. See the
[buffer and lifetime contract](../records/audits/console-process-audit.md#8313-independent-console-package).
Changing the implementation requires rebuilding the application only.
See the [dependency and failure review](../records/audits/console-process-audit.md#831412-console-dependency-review)
for the shared text and native providers.

### Process arguments and exit status in 8.3.5

[The process provider](../../stdlib/process/src/process/api.meo) owns
`ProcessError`, `argumentCount()`, `argumentAt(int64)` and `setExitCode(int64)`.
Import `std.process` or the compatible `builtin.process`. Both spellings share
one exception identity, including errors raised by child operations.
`StreamReady` and [`ChildProcess`](../records/audits/console-process-audit.md#child-ownership-and-readiness) are declared in Meo.
The [argument adapter](../../stdlib/process/native/process.h) works in a
renamed ordinary dependency with the same host startup handoff.

| Private operation | Contract |
| --- | --- |
| `int64 _argumentCount()` | Count arguments after the program name. |
| `string? _argumentAt(int64 v_index)` | Return null outside the argument range. Transfer present text, including an empty argument, to the caller. |
| `void _setExitCode(uint32 v_code)` | Store an already checked status in the active runtime. No allocation or termination. |

Meo checks `v_code.tryToUInt32() ?? throw ProcessError("exitCode", 0)`
before calling the setter. Failure preserves the last valid status. A
finally block can still replace it. The package decodes arguments into owned strings.
The runtime captures POSIX startup inputs and hands back the final status.
On Windows the executable driver uses `wmain` with wildcard expansion
disabled. The argument adapter borrows the read-only CRT vector before
the scheduler starts. It converts each requested argument independently.
For ambiguous quoting and unusual executable prefixes it invokes
`CommandLineToArgvW` on demand and releases the result after each read.
Standalone emitted C compiled without the driver's wide entry point keeps
the original shell snapshot. These are host details and do not change
the caller's ownership of returned strings.
Revision 14 removes the private signature table and special call lowering.
The package translates child errors in Meo. See the
[handoff contract](../records/audits/console-process-audit.md#section-7-process-startup).

### Console compatibility in 8.3.6

The [console tests](../../tests/fixtures/console_input_tests.py) exercise
the public Meo functions through redirected streams and a Windows
pseudo-console. A [scripted probe](../../tests/fixtures/console_boundary_probe.c)
also supplies malformed UTF-16, short writes and failed flushes that real
terminals can normalize or make difficult to reproduce.

- Read a blank line as a present empty string. Return an unterminated
  final line once and then null. Redirected input preserves embedded NUL,
  Ctrl+Z and a final bare CR. Windows terminal Ctrl+Z latches EOF.
- Report invalid text with operation `encoding`, code zero and a UTF-8
  byte offset. An unmatched high surrogate immediately before CRLF
  consumes the entire terminator so the next read starts on the next line.
- A failed Windows terminal read without a host code uses `ERROR_READ_FAULT`.
  A successful write reporting zero progress uses `ERROR_WRITE_FAULT`.
  Continue confirmed short writes. Submit redirected output directly and make
  prompts visible before reading. Failure can leave a partial write.
- Track the line buffer during growth and release it on success, EOF
  and error. The returned string owns a copy. The Windows adapter uses
  `WideCharToMultiByte` to convert UTF-16 input to UTF-8.

The process tests retain independent checks for malformed Windows arguments,
Unicode and quoting. This step leaves the public API and library revision
unchanged.

### Function references in 8.3.7

Qualified and selective imports through either `std.*` or `builtin.*` bind
the same public functions. Use the exact declared signature when storing,
passing or returning a reference.

| Function | Alias signature |
| --- | --- |
| `console.readLine` | `string? Function()` |
| `console.write`, `console.writeError` | `void Function(string)` |
| `process.argumentCount` | `int64 Function()` |
| `process.argumentAt` | `string? Function(int64)` |
| `process.setExitCode` | `void Function(int64)` |

These references have no captured environment. Copying a `v_` handle or
reassigning the original introduces no strong root. Normal callable rules
apply. Arguments are positional. A call through a handle that may be empty
or expired can yield null, so a stored count reference still has signature
`int64 Function()` even though a caller can use `v_count() ?? 0`. A
nullable result uses its own presence flag. An empty line remains distinct
from EOF. The five private runtime operations stay module-private.

The [reference fixture](../../tests/fixtures/standard_callables.meo) covers
generic aliases, fields, copies, returned functions, exceptions and finally.
The [console suite](../../tests/fixtures/console_input_tests.py) checks
signature and access diagnostics, allocation failure cleanup and uncaught
errors. With default trace settings the provider frame identifies the
operation and the next frame identifies the application call site.

### macOS process arguments in 8.3.7.1

Linux and macOS executables borrow the host argument vector in the active
runtime at entry, before starting the scheduler when tasks are enabled.
The program name is excluded. Lookup validates only the requested argument
and copies nonempty UTF-8 text into an independently owned result. Invalid
bytes raise `ProcessError` with operation `encoding` and code `EILSEQ`.
No argument list, task-global copy or cleanup of host memory is needed.

[Shared CLI tests](../../tests/harness/posix_process_arguments.py) exercise
the same behavior on both systems. Windows retains its UTF-16 backend.
The iOS application launcher keeps its no-argument entry point. This change
does not add macOS child-process support or change the standard library revision.

### Printing after 8.3.8

The [8.3.1 audit](../records/audits/console-process-audit.md) records current formatting, flushing and error behavior.

`print` is an ordinary public generic function in `std.console`. Choose one of these
forms in each source file that uses the standard function.

```meo
module app;
import std.console;

void main() {
    console.write("Answer = ");
    console.print(42);
}
```

To keep existing calls unchanged, import the function by name.

```meo
module app;
import std.console { print };

void main() {
    print(42);
    print(true);
}
```

`print(value)` formats one supported value and appends a newline.
`write(string)` writes the supplied text without adding a newline.
The signature is `public void print<T : value>(T? v_value)`. The argument
is evaluated once. Interpolation formats text, integers, floats, booleans,
characters and nullable values. A missing value prints `null`. For a bare
null literal, supply a type as in `print<string>(null)`. The literal alone
does not determine `T`. As with other functions, a named argument uses
`v_value = ...`.

The console writes the complete line through the same primitive as `write`.
This flushes stdout on each call and reports output failures through
`ConsoleError`. Formatting uses a temporary string with ordinary scope
cleanup, so it can fail on allocation. Fatal runtime reporting remains
independent of the console package.

**Migration.** Import `print` in every file that uses it. A local function
can now use the name `print`. To call both, use `import std.console as io;`
and `io.print(value)` for standard output. No application TOML edit is needed.

### Compiler integration in 8.3.9

The [console](../../stdlib/console/src/console/api.meo) and
[process](../../stdlib/process/src/process/api.meo) sources define the public
API for both the installed library and legacy compiler-only imports. After
editing any embedded standard provider, run `python scripts/embed_basic.py` to refresh the
[embedded copy](../../compiler/src/embedded_basic.h). The distribution test
checks that the snapshots match the package sources. The checked-in copy lets C embedders build
without Python. When compiling generated C from these resolver-free hosts,
add the distribution directory to the include path (`-I stdlib`) for native sources.
The snapshot supports ordered includes and OS or target selection. Link
[separate C units](native-packages.md#independent-c-units-and-embedded-providers)
with the generated C when the host controls linking.

Direct calls to private operations use ordinary argument evaluation, temporary
cleanup and returned-string ownership. Console calls and references use ordinary function lowering. Process calls and references also use ordinary lowering.
Process exceptions use ordinary Meo declarations. Child-process support, including `StreamReady`, stays
separate from argument access and exit status.

### Application package

Place `meo.toml` at the project root and the source below in
`src/app/main.meo`. Run `meo build` from the root.

```toml
[package]
name = "app"
kind = "application"
```

```meo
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

To add the existing [mathlib example](../../examples/53_local_packages/app/meo.toml),
put the library beside the application directory and append this table to
the application manifest.

```toml
[dependencies]
mathlib = { path = "../mathlib" }
```

The following file can replace the previous `main.meo`.

```meo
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

## Shared UTF-8 conversions

Import `std.text` for complete byte ranges. The [Meo API](../../stdlib/text/src/text/api.meo)
uses `std.native` for error identity. The same package supplies the native
[string and numeric algorithms](string-primitives.md#866-floating-point-conversions)
used by existing methods and interpolation without an explicit import. The following module encodes and decodes six bytes.

```meo
module app;
import std.text as text;

void main() {
    string v_source = "é🙂";
    NativeBuffer s_bytes = new NativeBuffer(v_source.byteLength());
    int64 v_written = text.encodeUtf8(v_source, s_bytes, 0);
    string v_copy = text.decodeUtf8(s_bytes, 0, v_written);
}
```

- `encodeUtf8(string, NativeBuffer, int64)` writes the entire string at
  a byte offset and returns the byte count. It checks capacity before
  writing, so an invalid range or short buffer leaves all bytes unchanged.
  The lower-level `writeUtf8` still supports partial byte transfers.
- `decodeUtf8(const NativeBuffer, int64, int64)` reads a byte offset and
  byte count. It returns an independent managed string. Empty ranges at
  the end are valid. Embedded zero bytes are data. Neither call retains
  an address or resizes the borrowed buffer.

Catch `std.native`'s `NativeStringError` for invalid ranges (`range`, offset
`-1`) or invalid UTF-8 (`utf8`, byte offset within the slice). Use a separate
[`native.Utf8Decoder`](native-packages.md#868-streaming-utf-8) for each stream with potentially split scalars.
Call `finish()` to detect a truncated final scalar. A decoding error reports
a byte offset relative to the pending bytes followed by the supplied slice.
Console translates decoding failures into its existing `ConsoleError`.
The standard package owns the whole-string policy. Core retains managed
storage, lifetime checks, byte bounds and UTF-8 validation.

## What ships with Meo

| Surface | Destination | Compatibility condition |
| --- | --- | --- |
| Fundamental types, existing collection operations, concurrency and ownership | Available without imports | Preserve existing source behavior. |
| Console input, output, `print` and errors | `std.console` | Apply the 8.3.8 import migration. Preserve nullable EOF, Unicode handling and existing console error types. |
| Arguments, exit status, child processes and streams | `std.process` | The package owns the child and pipes. The runtime owns startup, final status and scheduling. |
| File and directory APIs | `std.filesystem` | Use the [internal filesystem adapters](../architecture/filesystem-adapters.md). Preserve overloads, byte limits, save guarantees, error fields and async behavior. |
| Listener, stream and network errors | `std.net` | Preserve typed owners, cancellation, deadlines and deferred close. |
| Native conversion errors and streaming UTF-8 decoder | `std.native` | Keep existing qualified type identities and copied pending bytes. |
| Complete UTF-8 ranges and whole-string encoding | [`std.text`](#shared-utf-8-conversions) | Keep scoped buffers and typed range errors. |
| `NativeResource`, `NativeBuffer`, `NativeView`, `NativeCallback` | Existing language-visible names | Keep their storage, transfer and unsafe restrictions. |
| Additional text or collection utilities | Evaluate under 8.6 and 8.7 | Existing methods must keep working without new imports. Decide each extraction separately. |

Use `std.*` in new code. The catalog also accepts `builtin.*` for compatibility. The
[type classification audit](../records/audits/type-classification.md) and
[library boundary](core-library-boundary.md) define the limits of extraction.

## Package layout and authorship

### 8.2.1 naming contract

Each standard package provides one public entry module. Use the exact
lowercase name in the [package catalog](../../stdlib/providers.toml)
for the package directory, TOML `package.name`, source directory and
`module` declaration. The import qualifier is separate from the name.
For example, `std.console` names package `console`, declared as
`module console;`. Files within the entry module may have different names.

| Target import | Manifest relative to the toolchain | Public sources relative to the package |
| --- | --- | --- |
| `std.console` | `stdlib/console/meo.toml` | `src/console/*.meo` |
| `std.process` | `stdlib/process/meo.toml` | `src/process/*.meo` |
| `std.filesystem` | `stdlib/filesystem/meo.toml` | `src/filesystem/*.meo` |
| `std.net` | `stdlib/net/meo.toml` | `src/net/*.meo` |
| `std.native` | `stdlib/native/meo.toml` | `src/native/*.meo` |
| `std.text` | `stdlib/text/meo.toml` | `src/text/*.meo` |

### Distribution directory in 8.2.2

The toolchain root is the directory containing the installed compiler.
The [build script](../../scripts/build.py) stages the repository's
[standard packages](../../stdlib) beside the compiler. For example,
the Windows installation includes these files among the six packages.

```text
meo/
  meo.exe
  stdlib/
    providers.toml
    default-bindings.toml
    console/
      meo.toml
      src/console/console.meo
    filesystem/
      meo.toml
      src/filesystem/api.meo
      native/filesystem.h
```

Build from a clean checkout or rebuild with the existing toolchain.
The build copies both distribution indexes, each package manifest, Meo files in `src/<module>/` and
adapter inputs under `native/`. Supported adapter file extensions are `.c`, `.h`,
`.inc`, `.a`, `.lib`, `.dll`, `.so` and `.dylib`. Keep unrelated artifacts
outside that directory. The build does not compile adapter C sources or
ship lockfiles. Move the entire
`stdlib/` directory with the compiler when relocating an installation.

Edit the source packages in the repository. The installed copy carries
a `.meo-stdlib` marker and is replaced on rebuild. A pre-existing unmarked
directory is left alone and the build reports a conflict. If publishing
the compiler fails, the build restores the previous library directory.
A compiler built in the repository root uses the source tree directly.

The compiler loads each standard provider once. The
[distribution test](../../tests/harness/stdlib_distribution.py) checks
publication, rollback and isolation from ordinary dependencies.

### Package discovery in 8.2.3

The compiler requests a standard package only when it encounters a reachable
`std.<name>` import. The scoped resolver receives the qualified name and
returns the installed package identity. The module loader receives the bare
entry name. The current installer supplies the API and the compiler parses
the package sources once, even if a built-in import appeared first.

The [package graph](../../driver/common/package_graph.c)
locates `stdlib` relative to the compiler executable. It validates the
catalog name, library manifest, source directory and entry module. Ordinary
imports in a provider see its own modules and declared dependencies.
Provider dependencies must stay inside the installed library tree. The
application lockfile contains no installation paths. A missing or invalid
provider fails at the import site and leaves previous build output intact.

The [L8.3 loader](../records/audits/v1-library-baseline.md#l83-package-filesystem-work)
resolves the installed root once per build graph. Each module directory
is listed once. Source names are a snapshot for that build. Source contents
are read only when the module is requested, with containment checked at
load time. The compiler sorts loaded files by their original UTF-8 paths.
Builds share no cached paths, so a later build sees additions and removals.
Avoid editing a package during a build. This snapshot covers names only.

The [Windows regression suite](../../tests/fixtures/standard_package_tests.py)
checks relocation, aliasing, helper isolation, locked builds, missing and
invalid providers, and allocation failure cleanup.

Use the existing library manifest format. For a pure Meo console provider
the minimum manifest is

```toml
[package]
name = "console"
kind = "library"
stdlib_revision = 49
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

The [catalog](../records/phase-9/phase-9-catalog.md) is read once per build graph on first use.
Its positions determine standalone native traversal order. They never
appear in a lockfile or public ABI. A provider change must
preserve package identity across aliases and both import spellings.

### Package-owned C source in 8.3.13

```toml
[native]
source = "native/console.h"
```

Any package can supply one self-contained C implementation for the
`extern "C"` declarations in its same-named module. The driver reads it
inside the package root and includes its contents in generated C. Use
unique C names, static definitions and system includes. Clang checks the
definitions against generated declarations. These functions use the usual
unsafe call and borrowing rules. The source is trusted native code and
shares the generated translation unit. Keep archive-backed declarations
in a separate module. Existing `headers` and `libraries` remain available.

### Native adapters in 8.2.6

Use the existing `[native]` table in the installed provider's `meo.toml`.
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
R8 applies the same expansion to ordinary packages and to inline C sources.
Use `{os}` for a shared OS directory or `{target}` for the full target.
See [ordered native inputs](native-packages.md#native-inputs-after-r8).

The driver parses reachable modules once, then prepares the build with
the resolved headers and libraries. Standard import edges affect native
link order only. The driver keeps ordinary lookup and the lockfile separate,
orders consumers before providers, and deduplicates canonical package paths.
Standalone builds retain explicit native flags ahead of provider inputs.
A missing adapter fails the build before publication. C emission validates
the inputs but does not embed a native archive in generated C.

The [Windows tests](../../tests/fixtures/standard_package_tests.py) use a
temporary archive provider. The driver loads the [console C implementation](../records/audits/console-process-audit.md#8313-independent-console-package)
from the installed package when compiling an importing application. Both
import spellings share one copy.

Omit `[native]` for a pure Meo package. The provider owns its platform
adapter declarations. Consumers supply no paths for that adapter. A library
used as a source dependency does not need to expose its Meo API as C exports.
Keep standalone C bundle generation and explicit `export "C"` separate.

Reuse strict manifest validation, package-scoped modules, relative local
dependencies and existing native provider checks. Keep the application's
local dependency lockfile independent of installation paths. Pin the Meo
distribution for reproducibility.

### Compiler compatibility in 8.2.7

The compiler and installed standard library share a positive integer
revision. Revision **49** preserves [direct macOS child launch](../records/phase-10/phase-10-host-packages.md).
Revision **48** uses [ordered TCP inputs](../records/phase-10/phase-10-tcp-native.md) for installed and embedded builds.
Revision **47** declares [TCP owners and operations](../../stdlib/net/src/net/ready.meo) in source.
Revision **46** [consolidates Unicode in std.text](../records/phase-10/phase-10-unicode.md).
Revision **45** introduced the [provider catalog](../records/phase-9/phase-9-catalog.md).
Revision **44** grouped [std.text declarations](../records/phase-9/phase-9-text-units.md)
by responsibility. Revision **43** moved private text adapters into the
package and required a [matching compiler](../records/phase-9/phase-9-text-boundary.md). Revision **30** added selective Unicode 17 adapters and tracked normalization workspace. Revision **25** added the private `textcase` dependency for [Unicode case methods](string-primitives.md#867-unicode-case-operations) in `std.text`. It shares child event waits and retains native staging accounting and shutdown cleanup for [local event waits](native-packages.md#local-readiness-registrations), supports [package readiness declarations](native-packages.md#package-readiness-declarations) and retains the revision 17 error adapters. Every installed provider and
its library dependencies must declare `stdlib_revision = 49` under
`[package]`. The compiler checks for an exact match when it loads each
manifest, before reading that package's sources or preparing native inputs.
A missing, malformed, older or newer revision fails the import. Restore the
`stdlib/` directory shipped with the compiler or rebuild the pair together.

Ordinary applications omit this library-only field. A library's declaration
does not grant standard package identity. The resolver applies the revision
check only to packages loaded through the installed standard library.
A provider outside the resolved graph needs no check. An explicit import
still requires a compatible provider even when none of its names are used.
See the [L8.4 import evaluation](../records/audits/v1-library-baseline.md#l84-unused-imports).
Standalone compilation, C emission,
application builds and library builds use the same resolver, including
under `--locked`. The revision adds no dependency or lockfile entry.

Keep the revision for compatible fixes. When a change requires a coordinated
compiler and provider update, bump `MEO_STDLIB_REVISION` in
[standard_packages.h](../../compiler/src/standard_packages.h) and update
both distribution indexes and the shipped manifests together. Examples include a change to the ownership
contract of a compiler-provided operation or the adapter calling convention.
The optional `package.version` remains release metadata. The
[exported C ABI](io-and-native.md#abi-v2-compatibility-baseline) and native
target validation have separate checks. The revision records a compatibility
claim and cannot detect edited sources with an unchanged declaration.

### Legacy imports in 8.2.8

In command-line builds, `builtin.console`, `builtin.process`,
`builtin.filesystem`, `builtin.net`, `builtin.native` and `builtin.text` resolve to the
corresponding `std.*` provider. Existing source files can keep their
imports. Use `std.*` for new code. The following two imports share one
provider and one set of types, declarations and native inputs.

```meo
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

Standard library source files use `std.*` for every package dependency.
The distribution check rejects legacy imports in those files.

The public compiler C API preserves compiler-supplied `builtin.*` declarations
for hosts with no installed library or their own resolver. Compiler-internal
requests for runtime support also retain their existing behavior. They
share the provider identity without adding an import to the user's file.
Dependencies of embedded providers resolve within the same snapshot.
Each embedded file has a distinct source path. A source-only host without a package
resolver uses the same embedded snapshot for `std.*` and `builtin.*`.
A configured resolver that rejects a standard import still fails the build.

### Application and library dependencies in 8.2.9

Run `meo build` in an application or library as usual. A local library
can import `std.process` without adding it to `[dependencies]`. An application
that uses that library lists only the local dependency. It needs its own
`std.process` import only to use the module directly.

Each build owns one package graph. The driver resolves each installed
provider once and records which packages import it. These references are
separate from the manifest dependency list. They participate in native
link ordering and never add names to ordinary lookup or entries to
`meo.lock`. Use `meo build --locked` with the same project lockfile.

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

The 8.3.12 Windows run covered 1,953 allocation points for compatible packages and
152 for a revision mismatch. The probe discovers those counts at runtime.
Validation and publication callbacks are test doubles in this probe.
Separate integration tests link and run an application and an external
C client against a generated DLL.

## Compiler and build audit

The following observations describe the code before extraction.

| Current code | Consequence for the design |
| --- | --- |
| [Import parser](../../compiler/src/frontend/parser_headers.c) recognizes `builtin.` and binds the last name, an alias or selected symbols. | Reuse the binding logic. Add the import origin to resolution. Preserve the distinction between `std` and `std.name`. |
| [Module registry](../../compiler/src/core/compiler_modules.c) keys modules by package identity and name. Each catalog entry has a distinct registry address. Installers and platform gates are optional. | Resolve both spellings to one canonical identity before loading. Do not create a second exception type or static owner for an alias. |
| [Provider resolution](../../compiler/src/core/compiler_modules.c) loads package declarations and checks private error adapter signatures. [Typed discovery](../../compiler/src/sema/sema_specialization.c) requests implicit native support after receiver resolution. | Route implicit requests through the same identity. Switch providers one module at a time. Avoid installing duplicate declarations when a module is only partly extracted. |
| [Manifest parser](../../driver/common/package_manifest.c) validates package, dependency and native tables. [Package graph](../../driver/common/package_graph.c) resolves the current package and direct dependencies and rejects visible name collisions. | Use a separate lookup origin for standard imports. Adding all standard packages as ordinary dependencies would break valid user module names. |
| [Package compilation](../../driver/common/package_compile.c) collects native paths and prepares the build before the compiler discovers source imports. [Native path ordering](../../driver/common/package_native.c) walks dependencies from the root. | Loading a standard module during parsing alone would discover its native files too late. Integrate reachable providers before native preparation and preserve dependency order. |
| [Standalone compilation](../../driver/common/source_build.c) retains its local loader. | Both paths share standard discovery. Test executable builds and C emission separately. |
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
| Allocation failure, partial construction, exception, cancellation and shutdown | Preserve ownership diagnostics, cleanup order, handle counts and prior build outputs. Run the [V1 verification matrix](specification.md#windows-verification-at-7910). |

Start with the [module identity fixture](../../tests/fixtures/modules/process/main.meo),
[package tests](../../tests/fixtures/package_build_tests.py) and
[library compatibility tests](../../tests/fixtures/library_package_tests.py).
Keep [dual-spelling and standalone coverage](../../tests/fixtures/standard_package_tests.py) when moving providers.

## Follow-up decisions

Deprecation timing and any additional standard modules remain open.
