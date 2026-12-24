# VO4

VO4 is an experimental programming language. The compiler is written in C and translates VO4 source into C. Clang handles source and package builds on Windows, Linux, and macOS; Windows also supports library packages and COFF/DLL providers. Linux and macOS support remains experimental, and Windows linking rejects legacy ELF native archives.

## Current implementation status

The compiler currently supports functions and control flow, structs, classes, enums, switch statements and expressions, weak and embedded object references, inheritance and interfaces, strings, lists, maps, sets, modules, a subset of generics, and explicit copies of eligible plain-data classes, including weak-observed sources with an explicit default fallback. Examples under `examples/` and tests under `tests/` show the implemented surface.

Lists, maps and sets can own nested collections. Use `embed` at each owning level, as in `Map<string, embed Set<int32>>` or `List<embed List<int32>>`. `List<List<int32>>` is rejected. See [nested collection ownership](docs/design/collections.md#nested-collection-ownership).

The implementation is a subset of the broader design. Custom exceptions, typed and universal catches, rethrow, cleanup during exception propagation, and `finally` are implemented. Invalid checked object casts raise `InvalidCastException`; invalid checked numeric and string conversions raise `ConversionError`; invalid checked enum or flags conversion raises `EnumConversionError`; bounded filesystem reads and writes raise `FileError`; TCP operations raise `NetworkError`; CLI line input raises `ConsoleError` for I/O and UTF-8 errors; and owned native-string conversion raises `NativeStringError`. Other built-in runtime faults and out-of-memory conditions are not catchable. Native FFI is partially implemented on experimental Windows, Linux, and Apple Silicon macOS paths, using each host's Clang toolchain and compatible providers. Native calls remain an explicit unsafe boundary. `NativeResource` transfer parameters support binding-declared boolean, integer, pointer-nullness, or unconditional result policies, including multiple owners in one call. This is not general ownership transfer; the binding author must guarantee the native contract. See the [transfer syntax and native ownership contract](docs/design/syntax.md#conditional-native-ownership-transfer-pilot) and [focused platform evidence](docs/implementation/platform-support.md#conditional-native-ownership-transfer-pilot). Executables support cooperative tasks, pinned isolates, [typed channels](docs/design/concurrency.md#using-channels), [bounded asynchronous file reads](docs/design/syntax.md#asynchronous-text-reads) and [TCP clients and servers](docs/design/syntax.md#built-in-tcp). Desktop executables also support [retained native callbacks](docs/design/syntax.md#retained-native-callbacks) for queued `int64` notifications. Synchronous callbacks and DNS remain future work. Switch patterns support constants, null, runtime class types, and nested struct destructuring. See the [implementation roadmap](docs/roadmap.md#16-implementation-roadmap), [native interoperability syntax](docs/design/syntax.md#initial-c-interoperability-milestone), and [platform scope](docs/implementation/platform-support.md).

Packages can list precompiled C headers and libraries in `vo4.toml`; see the [native interoperability syntax](docs/design/syntax.md#initial-c-interoperability-milestone).

Standalone C libraries currently use experimental ABI v2
(`0x00020001`, `0x00020002` with string arrays, `0x00020003` with
nested int32 row exports, `0x00020004` with additional borrowed collection
inputs, `0x00020005` with additional owned collection outputs, `0x00020006`
with direct managed struct inputs or results, `0x00020007` with enums,
flags, nullable primitive fields or managed struct elements, or `0x00020008`
with nullable collection elements, keys or values, or `0x00020009` with
fixed-shape nested, map, set or nullable item copyback). The intended
compiler/runtime ABI contract preserves existing ABI behavior within a major
version; it does not freeze application-specific
export names, signatures, or behavior. A frozen C/C++ client baseline has
focused same-compiler and cross-generation evidence on Windows x64, Linux x64,
and Apple Silicon macOS, not universal ABI stability or support for every
platform. The historical comparison covers one representative package and one
older compiler revision only, established by separate manual builds; the
generic comparison script does not verify compiler provenance. See the [C library contract](docs/design/syntax.md#c-library-exports)
and [platform evidence](docs/implementation/platform-support.md#exported-bool-abi-v2).

On Windows and experimental Linux, `import std.filesystem as fs;` provides synchronous UTF-8 text reads with an optional size limit, text writes and staged saves, binary reads and writes with a `NativeBuffer`, file creation and truncation, metadata, directory creation and listing, removal, and rename without replacement. `writeAt` requires an existing file and does not truncate it; `writeText` creates or replaces the file. Linux no-replace rename requires kernel and filesystem support for `renameat2`. See the [filesystem syntax and error contract](docs/design/syntax.md#built-in-filesystem).

See the [V1 package migration and compatibility baseline](docs/design/v1-library-baseline.md).\n\n`import std.console as console;` provides blocking `console.readLine()` input, `console.write()` for stdout, and `console.writeError()` for stderr. Writes flush without adding a newline. Input has nullable EOF semantics, newline removal, UTF-8 validation, and catchable errors; see the [console contract](docs/design/syntax.md#built-in-console-input).

String parsing includes `tryParseInt8()`, `tryParseInt16()`, `tryParseInt32()`, `tryParseInt64()`, `tryParseUInt8()`, `tryParseUInt16()`, `tryParseUInt32()`, `tryParseUInt64()`, `tryParseFloat32()`, `tryParseFloat64()`, `tryParseBool()`, and `tryParseChar4()` for nullable results; their `parse...()` counterparts throw `ConversionError` on failure. Use `trim()` first when surrounding whitespace should be accepted.

Explicit numeric conversions and numeric/boolean `toString()` are available; checked `try...` conversions return `null`, while strict conversions throw `ConversionError`. Finite float formatting is locale-independent and round-trips through its parser. See the [numeric conversion contract](docs/design/syntax.md#numeric-conversions).

On Windows, `import std.process as process;` provides command-line argument access, exit status, and owned child processes with bounded binary streaming; see the [process contract](docs/design/syntax.md#built-in-process-arguments) and [streaming contract](docs/design/syntax.md#streaming-child-processes).

An owned `NativeResource` can copy a bounded, NUL-terminated UTF-8 string using `copyUtf8Z` inside `unsafe`. The bound must be the actual readable extent; see the [native string contract](docs/design/syntax.md#owned-native-strings).

Explicit `c_owned_out T` parameters acquire synchronous C `T **` outputs into
pre-registered, initially closed `NativeResource` locals, independently of the
function's status result. See the [owned output contract](docs/design/syntax.md#owned-native-output-slots).
Conditional `c_owned_out_if_*` forms apply an independent raw-result predicate
to each output: bool, integer (including exact literal equality/inequality), or
pointer-nullness. A matching output is acquired immediately; on mismatch Vo4
does not read the slot or acquire ownership, and C remains responsible for any
value written there. The unconditional `c_owned_out` behavior is unchanged.
See the [predicate and ownership contract](docs/design/syntax.md#owned-native-output-slots)
and [focused platform evidence](docs/implementation/platform-support.md#conditional-owned-outputs).

Typed array parameters borrow strong lists for the synchronous call; only
`uint8[]` also accepts `NativeBuffer`. Optional `T[]?` distinguishes `null`
(a NULL pointer) from present-empty storage (a non-NULL pointer with zero
elements). Bool and the 17 C integer alias arrays use staged exact-C-type
storage; header-backed native struct arrays are also supported. For calls
from Vo4 to C, `c_in cstring[]` stages a read-only C string vector, while
`c_in string[]`, `c_in string[][]` and deeper forms stage counted UTF-8
views. Pass the outer count separately. See the
[string array contract](docs/design/syntax.md#read-only-string-arrays).
`c_ptr T` and
`const c_ptr T` provide non-owning typed pointer results and pointer-to-pointer
slots; `c_in` versus `c_inout` controls outer-slot constness, while `const`
qualifies the pointee. Nullable slots distinguish a NULL outer pointer from a
NULL inner pointer value. Incomplete `extern "C" struct Tag;` declarations
are pointer-only. Header checks validate declared types and qualifiers, but
these unsafe interfaces do not validate the actual address, pointee, bounds,
lifetime, or provenance; the caller must enforce the C contracts. See
[typed arrays](docs/design/syntax.md#typed-byte-array-pointers),
[opaque pointers and pointer slots](docs/design/syntax.md#native-opaque-pointer-types),
and [pointer-to-pointer parameters](docs/design/syntax.md#native-opaque-pointer-types).

Standalone-library exports also support `c_array_out List<T>` for typed
primitive and unmanaged-struct outputs, plus `List<string>` input and owned
string-array output, and `List<embed List<int32>>` borrowed input and owned
output. Successful output descriptors must be released exactly
once with the matching function from the same loaded library and live context;
they are not direct collection returns. Borrowed `c_array` inputs also accept
maps, sets and mixed owned collections with supported value leaves. Vo4 copies
the inputs and rejects duplicate keys or elements. `c_array_out` supports the
same collection shapes. Release the whole result once, never its children.
Direct managed struct exports support values, strings and owned collections.
Inputs are borrowed and deep-copied. Results have a separate owned descriptor
with one typed release. Collection fields distinguish absent from present-empty.
Collections support nullable values, including strings and managed structs.
`c_array_inout` supports fixed-shape lists, maps and sets of non-owning value
types, including nullable items. Map keys and order must stay unchanged.
Weak references, general collection handles and mutable copyback for managed
structs or strings remain unsupported at this boundary.
The string-array form requires ABI `0x00020002` and nested int32
rows require `0x00020003`; see the
[export contract](docs/design/syntax.md#c-library-exports) and
[focused platform evidence](docs/implementation/platform-support.md#exported-vo4-struct-values).

`NativePtr` and `NativeConstPtr` also provide bounded
`copyToBuffer(buffer, bufferOffset, nativeOffset, nativeBound, count)`;
mutable `NativePtr` provides `copyFromBuffer` with the same arguments.
Invalid ranges and NULL pointers with nonzero count fail fatally, not with a
catchable exception. The supplied bound does not validate native memory.
`c_owned T` supports typed scalar and native-struct handles, including opaque
incomplete struct tags. `c_owned_out T` registers NULL or unique C outputs on
every return, independent of status, into matching initially closed
`NativeResource` locals. These forms do not provide general ownership transfer
or `detach`. Explicit transfer parameters have API-specific result policies
and consume matching owners only when their declared conditions hold. See the
[owned resource](docs/design/syntax.md#owned-native-strings),
[owned output](docs/design/syntax.md#owned-native-output-slots), and
[conditional transfer](docs/design/syntax.md#conditional-native-ownership-transfer-pilot)
contracts.

`NativeResource` also supports `c_int` releases declared with
`c_release_if_nonzero`. The unsafe binding contract requires C to consume the
handle on every return. Explicit `close()` returns the raw status as `int64?`,
or `null` when no C release call was made, and does not print a diagnostic.
Automatic cleanup prints one fixed stderr line for each nonzero result,
continues releasing other resources, and preserves a primary error; zero
results produce no diagnostic. Library cleanup has only this best-effort
stderr reporting, not a structured diagnostic channel. Other release status
types and predicates remain planned. See
[status releases](docs/design/syntax.md#status-returning-releases).

A borrowed `cstring` return is a nullable `NativeConstPtr`, not an automatic
copy. Use `copyUtf8Z` inside `unsafe` with a readable bound while the native
data remains valid. Header-backed C structs also support borrowed `cstring`
fields with exact C `const char *` types; they expose nullable
`NativeConstPtr` values and do not transfer ownership or copy automatically.
A const pointer cannot be passed to mutable `void *`; see the [borrowed string
contract](docs/design/syntax.md#borrowed-native-strings) and [C struct
contract](docs/design/syntax.md#scoped-pointers-to-c-structs).

`NativeBuffer.resize(size)` preserves the retained bytes and zero-initializes growth. Native access must not overlap resizing; see the [native buffer contract](docs/design/syntax.md#initial-c-interoperability-milestone).

`NativeView s_view = new NativeView(s_buffer, offset, count);` creates a
strong-local descriptor for bounded, non-owning byte access. A
`NativeResource` backing instead requires an explicit `unsafe` extent/lifetime
contract; const resources yield read-only views.
A successful size-changing resize, close, consumed transfer, backing-owner
destruction or resource reacquisition invalidates existing views; unchanged
resize and an unconsumed conditional transfer preserve them. Invalid access
fails fatally before touching storage. See [bounded native
views](docs/design/syntax.md#bounded-native-views).
Explicit resource moves also support typed internal returns and owning class
fields under narrow restrictions, preserving resource-backed views. They do
not expose resource handles through the experimental library ABI or provide
host-language integration. See the [restricted resource-owner contract](docs/design/syntax.md#owned-native-strings)
and [platform-specific evidence and limits](docs/implementation/platform-support.md).

For explicitly UTF-8 streams, `native.Utf8Decoder` incrementally decodes bounded `NativeBuffer` slices, while `NativeBuffer.writeUtf8` copies text bytes into a buffer. Use separate decoders for separate streams and call `finish()` at EOF; see the [streaming UTF-8 contract](docs/design/syntax.md#streaming-utf-8).

The allocation-probe tests track live allocation blocks and requested bytes, reject unknown/double frees, and require all tracked allocations to be released at process exit. They also sweep injected allocation failures and self-test leak detection. This is stronger regression evidence, not a formal memory-safety proof.

## VS Code Copilot agents

This repository provides Planner and Coder custom agents. In a new VS Code
chat, select the Copilot harness and **Planner**, then describe the task.
Planner delegates implementation and testing to Coder, reviews the result, and
updates documentation when needed. Review the resulting changes and test
results. Tool availability and approval prompts depend on your VS Code and
Copilot settings; delegation and uninterrupted execution are not guaranteed.
See the [VS Code custom agents guide](https://code.visualstudio.com/docs/agent-customization/custom-agents).

## Build on Windows

Provide a Windows x86-64 LLVM bundle containing `llvm\bin\clang.exe`,
`llvm\bin\ld.lld.exe`, Clang resource files, and a MinGW-w64 sysroot in
`mingw\`. The build uses Clang to compile Vo4 and copies the bundle into
`dist\`. Alternatively, place the bundle in `dist\` before running the build
and omit `--llvm-root`. This local bundle is not a release artifact; review
LLVM and MinGW runtime licenses and corresponding-source requirements before
redistribution.

The build installs [standard library packages](docs/design/core-packages.md#distribution-directory-in-822)
in `stdlib/` beside the compiler. Keep that directory with the toolchain.
The compiler checks the [standard library revision](docs/design/core-packages.md#compiler-compatibility-in-827)
when loading installed packages. This also applies to [legacy `builtin.*` imports](docs/design/core-packages.md#legacy-imports-in-828).
Applications need no version setting. [Local libraries can import standard modules](docs/design/core-packages.md#application-and-library-dependencies-in-829)
without adding them to the application's manifest or lockfile.
Edit the repository's `stdlib/` sources because rebuilding replaces the
generated copy. Package and standalone builds support `import std.console;` and the other
[standard imports](docs/design/core-packages.md#package-discovery-in-823)
without new manifest entries. Standalone sources need no manifest or lockfile.
Installed packages can supply [target-specific native adapters](docs/design/core-packages.md#native-adapters-in-826)
without requiring extra command-line flags.

The Windows compiler distribution and regression harness use Clang/LLD. The
Python scripts require Python 3.8 or newer.

```powershell
python .\scripts\build.py --llvm-root C:\path\to\vo4-llvm
& .\dist\vo4c.exe .\examples\23_string_operations\main.vo4
python .\tests\harness\run.py
```

The regression suite includes a deterministic, five-seed lifetime stress test and sweeps the allocation points it exercises. For optional use-after-free checks, run `python .\tests\harness\run_asan_tests.py` after building VO4. It uses MSVC AddressSanitizer to instrument generated C in temporary test executables.

For a focused run of named runtime cases, including their configured allocation-failure sweeps:

```powershell
python .\tests\harness\run.py --test-case weak_returns weak_returns_fault
```

Case names are the `Name` entries in `tests\harness\runtime_cases.json`. The Python harness runs runtime cases, cleanup probes, rejection checks, and integration suites. Focused runs also self-test allocation accounting, but do not run the separate rejection, compiler-probe, example, or integration suites. Omitting `--test-case` runs the full suite.

Both `run.py` and `run_asan_tests.py` accept `--compiler PATH` to verify a
candidate build without replacing `dist\vo4c.exe`. Keep the candidate beside
the bundled toolchain. Runtime case names must be unique ignoring case.

To exercise generated runtime code with a Windows Clang/LLD and MinGW sysroot:

```powershell
python .\tests\harness\run.py --clang C:\path\to\llvm\bin\clang.exe --sysroot C:\path\to\mingw --test-case weak_returns static_collections
```

The full run uses Clang for runtime cases and C probes, and checks Clang command construction and COFF archives against LLD.
Most fixtures and individual test suites are under `tests\fixtures`; weak-return fixtures are under `tests\runtime\weak_returns`, and weak-reference lifetime and cleanup fixtures are under `tests\runtime\weak_lifetime`.

The ASan lane enables `VO4_RUNTIME_VALIDATE`, which checks weak-reference counts against live weak locals, inherited object fields, and weak collection entries at stable statement boundaries. These debug checks and their type visitors are excluded from normal generated executables.

The ASan lane also includes negative self-tests that intentionally duplicate a tracked weak slot or add an unmatched weak retain and require the exact-count validator to reject both.
At stable-state validation, the debug runtime also rejects multiple strong
owner registrations for the same Vo4 object. This does not detect distinct
resource objects wrapping the same native handle.

The compiler and its bundled local backend are built under `dist/`. The sample executable is written beside its source.
To regenerate Unicode case data, run `python .\scripts\generate_unicode_case.py <data-directory>` with the Unicode 16.0.0 UCD files and license.

## Experimental macOS builds

The experimental macOS driver uses Clang for source-file and local
package builds, local modules, and native calls through explicitly supplied
headers and compatible host-architecture dylibs, including standard universal
dylibs. Standalone library packages produce a C header and dylib. Build with
Apple Clang:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/vo4c-macos
mkdir -p "$HOME/vo4-macos-test"
cp tests/fixtures/struct_class_field.vo4 "$HOME/vo4-macos-test/main.vo4"
VO4_CLANG=/usr/bin/clang /tmp/vo4c-macos "$HOME/vo4-macos-test/main.vo4"
"$HOME/vo4-macos-test/main"
python3 tests/harness/run_macos_cli_tests.py --compiler /tmp/vo4c-macos --clang /usr/bin/clang --cc /usr/bin/clang
python3 tests/harness/run_macos_native_headers_tests.py --compiler /tmp/vo4c-macos --cc /usr/bin/clang --reference-cc /usr/bin/clang
python3 tests/harness/run_macos_package_tests.py --compiler /tmp/vo4c-macos --cc /usr/bin/clang --reference-cc /usr/bin/clang
```

For a local application package, run `VO4_CLANG=/usr/bin/clang /tmp/vo4c-macos build`
from its directory. Native headers and dylibs are declared in the package manifest.
Executable builds can link dylibs using validated deferred bindings:

```sh
vo4c --c-header api.h --native-lib ./libapi.dylib main.vo4
vo4c build
```

The old `--allow-unsafe-macos-native-snapshots` flag now warns and uses the
same deferred linker; the vulnerable snapshot linker has been removed. This
does not pin the dylib loaded at runtime.
Use `--require-pinned-native-libraries` on source or package builds to fail
closed when any native library is declared; runtime provider pinning is not
implemented yet. This option does not protect system libraries or other build
inputs.
This does not establish full macOS or iOS support; see
[platform support](docs/implementation/platform-support.md).

## Experimental Linux source builds

On Linux x86-64, build the compiler with Clang and LLD. From the repository
root, for example:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/vo4c-linux
mkdir -p "$HOME/vo4-linux-test"
cp tests/fixtures/struct_class_field.vo4 "$HOME/vo4-linux-test/main.vo4"
VO4_CLANG=/usr/bin/clang /tmp/vo4c-linux "$HOME/vo4-linux-test/main.vo4"
"$HOME/vo4-linux-test/main"
python3 tests/harness/run_linux_cli_tests.py --clang /usr/bin/clang --cc /usr/bin/gcc
python3 tests/harness/run_linux_package_tests.py --compiler /tmp/vo4c-linux --clang /usr/bin/clang --cc /usr/bin/gcc
python3 tests/harness/run_linux_native_header_tests.py --compiler /tmp/vo4c-linux --clang /usr/bin/clang --cc /usr/bin/gcc
python3 tests/harness/run_linux_native_library_tests.py --compiler /tmp/vo4c-linux --clang /usr/bin/clang --cc /usr/bin/gcc
python3 tests/harness/run_linux_native_origin_tests.py --cc /usr/bin/gcc
python3 tests/harness/run_linux_native_shared_tests.py --cc /usr/bin/gcc
```

The compiler emits `main.c` and an executable named `main` next to the source.
`VO4_CLANG` selects the backend; otherwise `clang` is found on `PATH`. `--emit-c`,
multiple source files, local module imports, and the weak-collection switches
are available. The filesystem built-in supports file and directory operations,
and process arguments, exit status, and child streams are supported on tested
Linux systems. Local application packages can be built with `vo4c build` from
the package directory; `vo4c update` writes the local dependency lockfile, and
`--locked` and `--offline` are supported. On Linux x86-64, `--emit-c --c-header`
validates external declarations; optional `--native-lib` inputs check static
archives or ELF shared objects before emitting C for separate compilation.
Source builds can also link indexed x86-64 static archives and ELF shared
objects with `--c-header` and `--native-lib`; local packages can configure the
same inputs in their manifests. The driver links sealed snapshots and verifies
static providers. Shared objects follow normal Linux loader search and
interposition rules: the runtime library may differ from the inspected snapshot.
Install each shared dependency where the loader can find its SONAME, or its
input filename when it has no SONAME. For example, with matching declarations
in `example.h` and `main.vo4`:

```sh
gcc -shared -fPIC -o libexample.so example.c
vo4c --c-header example.h --native-lib ./libexample.so main.vo4
LD_LIBRARY_PATH="$PWD${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ./main
```

The experimental Linux ARM64 driver is tested with Clang under QEMU and on a
native ARM64 CI runner, including source and package builds, static archives,
shared libraries, and cleanup failures. On an ARM64 Linux host, build with
`python3 scripts/build.py --clang /usr/bin/clang --output /tmp/vo4c-arm64`.
On Linux, `--target linux-x86_64` or `--target linux-arm64` selects the output
architecture for source builds and `vo4c build`; without it the compiler's
own architecture is used. Cross-target builds require a Clang driver configured
for the target and its sysroot; `VO4_CLANG` can select a target-specific Clang
wrapper. The selector does not install or configure a cross toolchain.

On an x86-64 Linux host with an ARM64 GCC cross-compiler, ARM64 sysroot and
QEMU user-mode emulator installed, run the ARM64 regression tests with:

```sh
python3 tests/harness/run_linux_arm64_tests.py --cc /usr/bin/aarch64-linux-gnu-gcc \
  --clang /usr/bin/clang \
  --qemu /usr/bin/qemu-aarch64 --sysroot /usr/aarch64-linux-gnu
python3 tests/harness/run_linux_arm64_tests.py --cc /usr/bin/aarch64-linux-gnu-gcc \
  --clang /usr/bin/clang --host-cc /usr/bin/gcc --host-clang /usr/bin/clang \
  --qemu /usr/bin/qemu-aarch64 --sysroot /usr/aarch64-linux-gnu
```

On an ARM64 Linux host, run the same suite natively with
`python3 tests/harness/run_linux_arm64_tests.py --cc /usr/bin/gcc --clang /usr/bin/clang`.

Git dependencies and targeted updates remain unsupported. Failed builds
preserve the previous executable.
This limited workflow is not a general Linux support claim; see
[platform support](docs/implementation/platform-support.md).

### Compiler layout

The [compiler](compiler) contains its API in `include`, implementation in `src`, and emitted runtime in `runtime`. Under `src`, `driver` handles the command line and package builds; `compiler.c` coordinates compilation, allocation, and diagnostics; separate core units handle module loading and built-in registration; `frontend` and `sema` handle language input and validation; and `codegen/c` lowers programs to C, including ownership cleanup and generic specialization. The command-line driver separates source loading and backend handling. Package building separates graph discovery, source loading, lockfiles, native paths, and path helpers. Native library handling separates archive and PE inspection from staging and provider validation. The frontend separates names, types, expressions, statements, switches, declarations, module and import headers, external declarations, and enum numeric parsing. Generic specialization, argument validation, and constraint comparison have separate units. Semantic analysis separates types, lookup, expression hints, class validation, and struct validation. C code generation has separate units for expression lowering, call arguments and construction, strings, methods, operators, built-in operations, callables and closures, assignments, field access, function bodies, statement control flow, bindings, jumps and exception cleanup, static properties, generic inference, dispatch, classes, structs, map types, stored-list operations, embedded-map construction, other map/set and list operations, switches, runtime fragments, and shared naming, literal, type, and value helpers. Lowering passes an emitter context between units; the existing inference callback still accesses the compiler-wide context, so this does not make the compiler reentrant. The compiler build and cleanup probes share the source lists in `scripts/compiler_sources.py`, which the existing test harness also invokes. Build and Unicode generation scripts are in [scripts](scripts), and vendored dependencies are in [third_party](third_party).

The [runtime fragments](compiler/runtime) are C source embedded into generated programs, not a separately linked runtime library. The emitter lowers function bodies before emitting declarations and interface type-match tables because lowering can discover more generic specializations. Keep that ordering and the existing runtime fragment order when reorganizing the emitter.

## Recent examples

These examples cover the newer implemented features. Unless noted otherwise, output values in the table appear on separate lines.

The experimental [C library example](examples/93_c_library/README.md) builds a
shared library and calls it from a separate C program.

| Example | Features | Expected output |
| --- | --- | --- |
| [49_exceptions](examples/49_exceptions/main.vo4) | Throw, typed catch, and finally | `42`, `Invalid quantity:`, `-1`, `Finished` |
| [50_enums_and_switch](examples/50_enums_and_switch/main.vo4) | Enums, exhaustive switch, iteration, and checked conversion | `Working`, `2`, `Pending`, `Running`, `Done`, `Unknown status` |
| [51_static_members](examples/51_static_members/main.vo4) | Static methods, values, and strong roots | `42`, `42`, `2` |
| [52_callbacks](examples/52_callbacks/main.vo4) | Generic callable aliases, nested closures, weak bound methods, and weak returns | `42`, `21`, `Order: tea`, `Order: tea ready`, `Menu: coffee`, `Menu: tea`, `unavailable`, `true` |
| [53_local_packages](examples/53_local_packages/app/src/demo/main.vo4) | Application and local library dependency | `42` |
| [54_native_interop](examples/54_native_interop/main.vo4) | C strings, checked C types, buffers, pointers, and resource cleanup | `5`, `6`, `true`, `9`, `2`, `42`, `7`, `0`, `false`, `0` |
| [55_native_package](examples/55_native_package/app/src/nativeapp/main.vo4) | Package dependency with a precompiled native library | `42` |
| [56_sensor_report](examples/56_sensor_report/main.vo4) | Combined sensor report using native resources, buffers, exceptions, enums, callbacks, and statics | `Readings:`, `3`, `Sum:`, `69`, `high`, `3`, `0` |
| [57_native_utf8](examples/57_native_utf8/main.vo4) | UTF-8 C strings and bounded mutable/read-only buffers | `5`, `662`, `99`, `169`, `3`, `298` |
| [58_native_resource_lifetime](examples/58_native_resource_lifetime/main.vo4) | Null handles, borrowed calls, scope cleanup, and idempotent close | `false`, `7`, `1`, `8`, `2`, `1`, `0`, `2` |
| [59_inventory_report](examples/59_inventory_report/main.vo4) | Aggregate deliveries, identify low stock, and reject invalid quantities | `Stock:`, `tea`, `3`, `coffee`, `5`, `Reorder:`, `tea`, `Rejected delivery:`, `-1` |
| [60_order_invoice](examples/60_order_invoice/main.vo4) | Calculate an invoice in cents and reject an invalid order line | `tea`, `500`, `coffee`, `375`, `Subtotal in cents:`, `875`, `Total in cents:`, `1000`, `Invalid order line:`, `invalid` |
| [61_filesystem_read](examples/61_filesystem_read/reader/main.vo4) | Read bytes at offsets, including a short read and EOF | `4`, `86`, `33`, `true`, `0` |
| [62_filesystem_errors](examples/62_filesystem_errors/errors/main.vo4) | Zero-capacity read and catchable open, offset, and directory errors | `0`, `open`, `false`, `offset`, `type` |
| [63_owned_native_string](examples/63_owned_native_string/native_demo/main.vo4) | Bounded UTF-8 copy, catchable error, and independent string lifetime | `unterminated`, `3`, `true`, `false`, `true`, `0` |
| [64_flags](examples/64_flags/main.vo4) | Flag combinations, membership, masked complement, and checked conversion | `true`, `false`, `4`, `true` |
| [65_filesystem_create](examples/65_filesystem_create/create/main.vo4) | Exclusively create, write, and truncate a file | `3`, `1`, `86` |
| [66_filesystem_directory](examples/66_filesystem_directory/demo/main.vo4) | Inspect a directory and list its immediate names | `true`, `true` |
| [67_filesystem_cleanup](examples/67_filesystem_cleanup/demo/main.vo4) | Create, rename, and remove a temporary file and directory | `true`, `false` |
| [68_nested_patterns](examples/68_nested_patterns/main.vo4) | Destructure a delivery and its nested address | `order-42`, `Hanoi` |
| [69_generic_methods](examples/69_generic_methods/main.vo4) | Format values of different types with one method | `Item: tea`, `Quantity: 3`, `Paid: true` |
| [70_generic_type_methods](examples/70_generic_type_methods/main.vo4) | Generic methods on a generic class and struct | `tea: 3`, `Product 42, quantity 3` |
| [71_generic_interfaces](examples/71_generic_interfaces/main.vo4) | Type-safe formatting through weak generic interface views | `3 units`, `3 boxes`, `Product: tea` |
| [72_generic_inheritance](examples/72_generic_inheritance/main.vo4) | Specialize and extend a generic product container | `Store: tea`, `Shelf: coffee` |
| [73_abstract_generic_classes](examples/73_abstract_generic_classes/main.vo4) | Implement a shared abstract generic report | `tea: in stock`, `coffee: reorder` |
| [74_generic_constraints](examples/74_generic_constraints/main.vo4) | Use numeric, integer, and unmanaged constraints | `8`, `14`, `4` |
| [75_generic_named_constraints](examples/75_generic_named_constraints/main.vo4) | Require an interface for a generic class and function | `tea`, `Product: tea` |
| [76_multiple_constraints](examples/76_multiple_constraints/main.vo4) | Combine base-class and interface constraints | `42: tea` |
| [77_hashable_constraint](examples/77_hashable_constraint/main.vo4) | Use hashable values as set elements | `true`, `true` |
| [78_console_input](examples/78_console_input/app/main.vo4) | Prompt, read a line, and parse an integer with retry and EOF handling | Input `42`: `Enter an integer: You entered: 42` |
| [79_process_arguments](examples/79_process_arguments/app/main.vo4) | Read and display command-line arguments | `Argument 0: hello`, `Argument 1: two words` |
| [80_cli_status](examples/80_cli_status/app/main.vo4) | Report usage on stderr and set a nonzero exit code | Argument `Ada`: `Hello, Ada!` |
| [81_numeric_conversion](examples/81_numeric_conversion/main.vo4) | Convert between `int64` and `float64`, including an out-of-range check | `42`, `23`, `Out of range` |
| [82_conversion_matrix](examples/82_conversion_matrix/main.vo4) | Parse, format, and convert numeric and boolean values with nullable and strict failure handling | `42`, `42`, `42`, `1.5`, `2`, `true`, `Invalid number`, `Caught conversion error`, `true` |
| [83_object_casts](examples/83_object_casts/main.vo4) | Compare smart and explicit casts, expiration, and reassignment | `Smart local: Rex`, `Smart parameter: Rex`, `Explicit cast: Rex`, `Interface: Rex`, `true`, `Invalid cast`, `After removal: expired`, `Retested: cat`, `Cat: not a dog` |
| [84_filesystem_text](examples/84_filesystem_text/demo/main.vo4) | Read ASCII/UTF-8 text of unknown size and handle an optional size limit | `Hello, Vo4!`, `true`, `limit` |
| [85_filesystem_write_text](examples/85_filesystem_write_text/demo/main.vo4) | Write and read ASCII/UTF-8 text | `Hello, Vo4!` |
| [86_binary_files](examples/86_binary_files/demo/main.vo4) | Write and read raw bytes, including non-UTF-8 values | `4`, `4`, `0`, `255`, `65`, `128` |
| [87_filesystem_save_text](examples/87_filesystem_save_text/demo/main.vo4) | Save text through a temporary file before replacement | `Saved safely` |
| [88_text_copy](examples/88_text_copy/app/main.vo4) | Copy UTF-8 text between command-line paths using a staged save | `Text copied.` |
| [89_process_streams](examples/89_process_streams/app/main.vo4) | Run a child and stream stdout and stderr as bytes | Bytes and exit status depend on the executable |
| [90_process_utf8](examples/90_process_utf8/app/main.vo4) | Send UTF-8 stdin while draining stdout and stderr | Requires a child that uses UTF-8 for both output streams |
| [91_static_collections](examples/91_static_collections/main.vo4) | Use static collections with generic weak and embedded elements, generic functions and static methods, and automatic observation cleanup | `tea: 12`, `coffee: true`, `Counts: 1, 1`, `Removed observation: true` |
| [92_nullable_collections](examples/92_nullable_collections/main.vo4) | Use nullable values in collections and nullable structs | `Static null key: true`, `Local null key: 12`, `Optional address: Hanoi` |
| [100_class_copy](examples/100_class_copy/main.vo4) | Create a fresh copy of an eligible plain-data class; owned data is independent while weak observations retain their original targets | `Original`, `100`, `1`, `2`, `100`, `true`, `V8`, `250` |

In example 52, the closure captures the original factor by value. In example 54, the borrowed pointer refers to C static storage and must not be freed; the owned resource is automatically closed when an exception leaves its scope, as shown by the active-resource count.

From the repository root, build the compiler as above and set these paths:

```powershell
$vo4c = (Resolve-Path '.\dist\vo4c.exe').Path
$clang = (Resolve-Path '.\dist\llvm\bin\clang.exe').Path
$sysroot = (Resolve-Path '.\dist\mingw').Path
$linker = Join-Path (Split-Path $clang) 'ld.lld.exe'
$clangArgs = @(
    '--no-default-config'
    '--target=x86_64-w64-windows-gnu'
    "--sysroot=$sysroot"
    "--ld-path=$linker"
    '-rtlib=libgcc'
    '-static'
)
$ar = Get-Command llvm-ar -ErrorAction SilentlyContinue
if (-not $ar) { $ar = Get-Command ar -ErrorAction Stop }
```

For examples 49–52, 59–60, and 64, compile and run the desired source, for example:

```powershell
& $vo4c '.\examples\49_exceptions\main.vo4'
& '.\examples\49_exceptions\main.exe'
```

For numeric conversions:

```powershell
& $vo4c '.\examples\81_numeric_conversion\main.vo4'
& '.\examples\81_numeric_conversion\main.exe'
& $vo4c '.\examples\82_conversion_matrix\main.vo4'
& '.\examples\82_conversion_matrix\main.exe'
```

For weak object casts:

```powershell
& $vo4c '.\examples\83_object_casts\main.vo4'
& '.\examples\83_object_casts\main.exe'
```

For the interactive console example:

```powershell
& $vo4c '.\examples\78_console_input\app\main.vo4'
& '.\examples\78_console_input\app\main.exe'
```

Enter an integer, or press Ctrl+Z then Enter on Windows to signal end of input.

For the command-line arguments example:

```powershell
& $vo4c '.\examples\79_process_arguments\app\main.vo4'
& '.\examples\79_process_arguments\app\main.exe' hello 'two words'
```

For the stderr and exit-code example:

```powershell
& $vo4c '.\examples\80_cli_status\app\main.vo4'
& '.\examples\80_cli_status\app\main.exe' Ada
& '.\examples\80_cli_status\app\main.exe'
$LASTEXITCODE # 2
```

For the streaming example, run Windows `where.exe` to locate `cmd.exe` on `PATH`:

```powershell
& $vo4c '.\examples\89_process_streams\app\main.vo4'
if ($LASTEXITCODE -eq 0) {
    & '.\examples\89_process_streams\app\main.exe' (Join-Path $env:SystemRoot 'System32\where.exe') cmd.exe
}
```

The example closes stdin and prints each output byte and the child exit status.

Weak sets and weak-key maps are enabled by default. Pass `--no-weak-sets`
or `--no-weak-map-keys` to `vo4c` or `vo4c build` to reject the respective
types, including in dependencies. The switches are independent and can be
combined. They apply at compilation time: rebuild programs for changes to
take effect. A failed package build preserves its previous executable.

For the local package example:

```powershell
Push-Location '.\examples\53_local_packages\app'
try {
    & $vo4c build
    if ($LASTEXITCODE -eq 0) { & '.\build\demo.exe' }
} finally { Pop-Location }
```

The native examples use Clang and a GNU-compatible archiver to compile C and create a compatible archive; Vo4 does not compile package C sources automatically:

```powershell
$native = Join-Path (Get-Location) 'examples\54_native_interop'
& $clang @clangArgs -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $ar.Source rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
& $vo4c --c-header "$native\api.h" --native-lib "$native\api.a" "$native\main.vo4"
if ($LASTEXITCODE -eq 0) { & "$native\main.exe" }
```

For the package-native example, compile its library first, then build the application:

```powershell
$native = Join-Path (Get-Location) 'examples\55_native_package\native_math\native'
& $clang @clangArgs -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $ar.Source rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
Push-Location '.\examples\55_native_package\app'
try {
    & $vo4c build
    if ($LASTEXITCODE -eq 0) { & '.\build\nativeapp.exe' }
} finally { Pop-Location }
```

Native calls are unsafe: C must respect buffer bounds and the lifetime and ownership contracts described in the [native interoperability syntax](docs/design/syntax.md#initial-c-interoperability-milestone).

To run examples 56–58, use the same commands as example 54, replacing `54_native_interop` with the desired example directory. In example 57, the buffer contains raw UTF-8 bytes, not a NUL-terminated string; byte-limited copies can split a character. Example 58's final two values show that no handles remain active and two were released.

The filesystem examples use paths relative to their working directories:

```powershell
Push-Location '.\examples\61_filesystem_read'
try {
    & $vo4c '.\reader\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\reader\main.exe' }
} finally { Pop-Location }

Push-Location '.\examples\62_filesystem_errors'
try {
    & $vo4c '.\errors\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\errors\main.exe' }
} finally { Pop-Location }
```

Example 61 reads the included `message.txt`; its final short read contains the file's line ending. Example 62 assumes `missing-vo4-example.bin` does not exist in its directory. A successful zero-capacity read is not an EOF test.

Example 84 reads its included text file and demonstrates the catchable size-limit error:

```powershell
Push-Location '.\examples\84_filesystem_text'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

Example 85 creates or **overwrites** `vo4-write-text-example.txt` in its working directory:

```powershell
Push-Location '.\examples\85_filesystem_write_text'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

ASCII files work with the UTF-8 text functions:

```vo4
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    fs.writeText("ascii.txt", "Hello, ASCII!"); // Creates or replaces the file.
    string v_text = fs.readText("ascii.txt");
    print(v_text);
}
```

For arbitrary binary bytes, example 86 creates `vo4-binary-example.bin` exclusively and reports short reads or writes. It fails instead of overwriting an existing file. The created file remains afterward, including after a short write; remove or move it before rerunning:

```powershell
Push-Location '.\examples\86_binary_files'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

See the [ASCII and binary code examples](docs/design/syntax.md#ascii-text-files) for complete programs and details about partial I/O.

Example 87 creates or replaces `vo4-save-text-example.txt` using a staged save:

```powershell
Push-Location '.\examples\87_filesystem_save_text'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

See the [staged save contract](docs/design/syntax.md#staged-text-saves) for close errors, cleanup failures, metadata, and durability limitations.

Example 88 reads a whole UTF-8 file and creates or **replaces** the destination:

```powershell
& $vo4c '.\examples\88_text_copy\app\main.vo4'
if ($LASTEXITCODE -eq 0) {
    & '.\examples\88_text_copy\app\main.exe' '.\examples\84_filesystem_text\message.txt' '.\my-copy.txt'
}
```

Replace `my-copy.txt` with the desired output path; an existing file at that path will be replaced. The program reports usage on stderr with exit code 2, file or process errors with exit code 1, and success with exit code 0. It loads the entire input into memory and rejects invalid UTF-8; use the binary APIs for arbitrary bytes. A reported close error can occur after the destination has already been replaced. The staged-save limitations linked above also apply.

Example 65 creates `vo4-new-example.bin` in its working directory and fails rather than overwriting it if it already exists:

```powershell
Push-Location '.\examples\65_filesystem_create'
try {
    & $vo4c '.\create\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\create\main.exe' }
} finally { Pop-Location }
```

For example 63, build the C adapter and run the Vo4 program:

```powershell
$native = Join-Path (Get-Location) 'examples\63_owned_native_string'
& $clang @clangArgs -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $ar.Source rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
& $vo4c --c-header "$native\api.h" --native-lib "$native\api.a" "$native\native_demo\main.vo4"
if ($LASTEXITCODE -eq 0) { & "$native\native_demo\main.exe" }
```

Start with the [documentation index](docs/README.md) to find design, implementation, and historical details by topic. See also the [examples](examples).
