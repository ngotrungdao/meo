# VO4

VO4 is an experimental programming language. The compiler is written in C and translates VO4 source into C. On Windows it uses TinyCC to produce an executable.

## Current implementation status

The compiler currently supports functions and control flow, structs, classes, enums, switch statements and expressions, weak and embedded object references, inheritance and interfaces, strings, lists, maps, sets, modules, and a subset of generics. Examples under `language_synx_sample/` and tests under `language_synx_sample/tests/` and `tests/` show the implemented surface.

The implementation is a subset of the broader design. Custom exceptions, typed and universal catches, rethrow, cleanup during exception propagation, and `finally` are implemented. Invalid checked object casts raise `InvalidCastException`; invalid checked numeric and string conversions raise `ConversionError`; invalid checked enum or flags conversion raises `EnumConversionError`; bounded filesystem reads and writes raise `FileError`; CLI line input raises `ConsoleError` for I/O and UTF-8 errors; and owned native-string conversion raises `NativeStringError`. Other built-in runtime faults and out-of-memory conditions are not catchable. Native FFI is partially implemented for Windows x64 with the bundled TCC backend. Coroutines and tasks, isolates and channels, and async I/O remain future work. Switch patterns support constants, null, runtime class types, and nested struct destructuring. See the [implementation roadmap](language-design-v1-corrected.md#16-implementation-roadmap) and [syntax decisions](syntax_design_decision.md).

Packages can list precompiled C headers and libraries in `vo4.toml`; see the [native interoperability syntax](syntax_design_decision.md#initial-c-interoperability-milestone).

On Windows, `import builtin.filesystem as fs;` provides synchronous UTF-8 text reads with an optional size limit, text writes and staged saves, binary reads and writes with a `NativeBuffer`, file creation and truncation, metadata, directory creation and listing, removal, and rename without replacement. `writeAt` requires an existing file and does not truncate it; `writeText` creates or replaces the file. `saveText` writes a temporary file before replacing the destination. The API is designed for portability, but non-Windows backends are not yet implemented; see the [filesystem syntax and error contract](syntax_design_decision.md#built-in-filesystem).

`import builtin.console as console;` provides blocking `console.readLine()` input, `console.write()` for stdout, and `console.writeError()` for stderr. Writes flush without adding a newline. Input has nullable EOF semantics, newline removal, UTF-8 validation, and catchable errors; see the [console contract](syntax_design_decision.md#built-in-console-input).

Use `tryParseInt64()`, `tryParseFloat32()`, `tryParseFloat64()`, and `tryParseBool()` for nullable parsing, or their `parse...()` counterparts to throw `ConversionError` on failure. Use `trim()` first when surrounding whitespace should be accepted.

Explicit numeric conversions and numeric/boolean `toString()` are available; checked `try...` conversions return `null`, while strict conversions throw `ConversionError`. Finite float formatting is locale-independent and round-trips through its parser. See the [numeric conversion contract](syntax_design_decision.md#numeric-conversions).

On Windows, `import builtin.process as process;` provides command-line argument access, exit status, and owned child processes with bounded binary streaming; see the [process contract](syntax_design_decision.md#built-in-process-arguments) and [streaming contract](syntax_design_decision.md#streaming-child-processes).

An owned `NativeResource` can copy a bounded, NUL-terminated UTF-8 string using `copyUtf8Z` inside `unsafe`. The bound must be the actual readable extent; see the [native string contract](syntax_design_decision.md#owned-native-strings).

`NativeBuffer.resize(size)` preserves the retained bytes and zero-initializes growth. Native access must not overlap resizing; see the [native buffer contract](syntax_design_decision.md#initial-c-interoperability-milestone).

For explicitly UTF-8 streams, `native.Utf8Decoder` incrementally decodes bounded `NativeBuffer` slices, while `NativeBuffer.writeUtf8` copies text bytes into a buffer. Use separate decoders for separate streams and call `finish()` at EOF; see the [streaming UTF-8 contract](syntax_design_decision.md#streaming-utf-8).

The allocation-probe tests track live allocation blocks and requested bytes, reject unknown/double frees, and require all tracked allocations to be released at process exit. They also sweep injected allocation failures and self-test leak detection. This is stronger regression evidence, not a formal memory-safety proof.

## Build on Windows

Provide a Windows TinyCC distribution under the repository's `tiny/` directory. The build expects `tcc.exe`, `libtcc.dll`, `include/`, `lib/`, and `COPYING` there.

```powershell
& .\scripts\build.ps1
& .\transpiler\dist\executable\vo4c.exe .\language_synx_sample\23_string_operations\main.vo4
& .\tests\harness\run.ps1
```

The regression suite includes a deterministic, five-seed lifetime stress test and sweeps the allocation points it exercises. For optional use-after-free checks, run `.\tests\harness\run_asan_tests.ps1` after building VO4. It runs the same stress case and ownership/cleanup fixtures with MSVC AddressSanitizer, only to instrument generated C in temporary test executables; the VO4 compiler and normal executable pipeline continue to use TinyCC exclusively.

For a focused run of named runtime cases, including their configured allocation-failure sweeps:

```powershell
& .\tests\harness\run.ps1 -TestCase @('weak_returns', 'weak_returns_fault')
```

Case names are the `Name` entries in the runner. Focused runs also self-test allocation accounting, but do not run the separate rejection, compiler-probe, example, or integration suites. Omitting `-TestCase` runs the full suite.
The previous `language_synx_sample\tests\run.ps1` and `run_asan_tests.ps1` commands remain available as compatibility wrappers. Most fixtures and individual test suites remain under `language_synx_sample\tests`; weak-return fixtures are under `tests\runtime\weak_returns`, and weak-reference lifetime and cleanup fixtures are under `tests\runtime\weak_lifetime`.

The ASan lane enables `VO4_RUNTIME_VALIDATE`, which checks weak-reference counts against live weak locals, inherited object fields, and weak collection entries at stable statement boundaries. These debug checks and their type visitors are excluded from normal generated executables.

The ASan lane also includes negative self-tests that intentionally duplicate a tracked weak slot or add an unmatched weak retain and require the exact-count validator to reject both.

The compiler and its bundled local backend are built under `transpiler/dist/executable/`. The sample executable is written beside its source.
The previous `transpiler\dist\src\build.ps1` command remains available as a compatibility wrapper.

### Compiler layout

The [compiler](compiler) contains its API in `include`, implementation in `src`, and emitted runtime in `runtime`. Under `src`, `driver` handles the command line and package builds; `compiler.c` coordinates modules, allocation, and diagnostics; `frontend` and `sema` handle language input and validation; and `codegen/c` lowers programs to C, including ownership cleanup and generic specialization. Package building separates graph discovery, source loading, lockfiles, native paths, and path helpers. Native library handling separates archive and PE inspection from staging and provider validation. The frontend separates names, types, expressions, statements, switches, declarations, module and import headers, external declarations, and enum numeric parsing. Generic specialization, argument validation, and constraint comparison have separate units. Semantic analysis separates types, lookup, expression hints, class validation, and struct validation. C code generation has separate units for expression lowering, call arguments and construction, strings, methods, operators, built-in operations, callables and closures, assignments, field access, function bodies, statement control flow, bindings, jumps and exception cleanup, static properties, generic inference, dispatch, classes, structs, map types, map/set and list operations, switches, runtime fragments, and shared naming, literal, type, and value helpers. Lowering passes an emitter context between units; the existing inference callback still accesses the compiler-wide context, so this does not make the compiler reentrant. The compiler build and cleanup probes share the frontend, sema, and codegen source lists in `scripts/compiler_frontend_sources.ps1`, `scripts/compiler_sema_sources.ps1`, and `scripts/compiler_codegen_sources.ps1`. Build and Unicode generation scripts are in [scripts](scripts), and vendored dependencies are in [third_party](third_party).

The [runtime fragments](compiler/runtime) are C source embedded into generated programs, not a separately linked runtime library. The emitter lowers function bodies before emitting declarations and interface type-match tables because lowering can discover more generic specializations. Keep that ordering and the existing runtime fragment order when reorganizing the emitter.

## Recent examples

These examples cover the newer implemented features. Unless noted otherwise, output values in the table appear on separate lines.

| Example | Features | Expected output |
| --- | --- | --- |
| [49_exceptions](language_synx_sample/49_exceptions/main.vo4) | Throw, typed catch, and finally | `42`, `Invalid quantity:`, `-1`, `Finished` |
| [50_enums_and_switch](language_synx_sample/50_enums_and_switch/main.vo4) | Enums, exhaustive switch, iteration, and checked conversion | `Working`, `2`, `Pending`, `Running`, `Done`, `Unknown status` |
| [51_static_members](language_synx_sample/51_static_members/main.vo4) | Static methods, values, and strong roots | `42`, `42`, `2` |
| [52_callbacks](language_synx_sample/52_callbacks/main.vo4) | Generic callable aliases, nested closures, weak bound methods, and weak returns | `42`, `21`, `Order: tea`, `Order: tea ready`, `Menu: coffee`, `Menu: tea`, `unavailable`, `true` |
| [53_local_packages](language_synx_sample/53_local_packages/app/src/demo/main.vo4) | Application and local library dependency | `42` |
| [54_native_interop](language_synx_sample/54_native_interop/main.vo4) | C strings, checked C types, buffers, pointers, and resource cleanup | `5`, `6`, `true`, `9`, `2`, `42`, `7`, `0`, `false`, `0` |
| [55_native_package](language_synx_sample/55_native_package/app/src/nativeapp/main.vo4) | Package dependency with a precompiled native library | `42` |
| [56_sensor_report](language_synx_sample/56_sensor_report/main.vo4) | Combined sensor report using native resources, buffers, exceptions, enums, callbacks, and statics | `Readings:`, `3`, `Sum:`, `69`, `high`, `3`, `0` |
| [57_native_utf8](language_synx_sample/57_native_utf8/main.vo4) | UTF-8 C strings and bounded mutable/read-only buffers | `5`, `662`, `99`, `169`, `3`, `298` |
| [58_native_resource_lifetime](language_synx_sample/58_native_resource_lifetime/main.vo4) | Null handles, borrowed calls, scope cleanup, and idempotent close | `false`, `7`, `1`, `8`, `2`, `1`, `0`, `2` |
| [59_inventory_report](language_synx_sample/59_inventory_report/main.vo4) | Aggregate deliveries, identify low stock, and reject invalid quantities | `Stock:`, `tea`, `3`, `coffee`, `5`, `Reorder:`, `tea`, `Rejected delivery:`, `-1` |
| [60_order_invoice](language_synx_sample/60_order_invoice/main.vo4) | Calculate an invoice in cents and reject an invalid order line | `tea`, `500`, `coffee`, `375`, `Subtotal in cents:`, `875`, `Total in cents:`, `1000`, `Invalid order line:`, `invalid` |
| [61_filesystem_read](language_synx_sample/61_filesystem_read/reader/main.vo4) | Read bytes at offsets, including a short read and EOF | `4`, `86`, `33`, `true`, `0` |
| [62_filesystem_errors](language_synx_sample/62_filesystem_errors/errors/main.vo4) | Zero-capacity read and catchable open, offset, and directory errors | `0`, `open`, `false`, `offset`, `type` |
| [63_owned_native_string](language_synx_sample/63_owned_native_string/native_demo/main.vo4) | Bounded UTF-8 copy, catchable error, and independent string lifetime | `unterminated`, `3`, `true`, `false`, `true`, `0` |
| [64_flags](language_synx_sample/64_flags/main.vo4) | Flag combinations, membership, masked complement, and checked conversion | `true`, `false`, `4`, `true` |
| [65_filesystem_create](language_synx_sample/65_filesystem_create/create/main.vo4) | Exclusively create, write, and truncate a file | `3`, `1`, `86` |
| [66_filesystem_directory](language_synx_sample/66_filesystem_directory/demo/main.vo4) | Inspect a directory and list its immediate names | `true`, `true` |
| [67_filesystem_cleanup](language_synx_sample/67_filesystem_cleanup/demo/main.vo4) | Create, rename, and remove a temporary file and directory | `true`, `false` |
| [68_nested_patterns](language_synx_sample/68_nested_patterns/main.vo4) | Destructure a delivery and its nested address | `order-42`, `Hanoi` |
| [69_generic_methods](language_synx_sample/69_generic_methods/main.vo4) | Format values of different types with one method | `Item: tea`, `Quantity: 3`, `Paid: true` |
| [70_generic_type_methods](language_synx_sample/70_generic_type_methods/main.vo4) | Generic methods on a generic class and struct | `tea: 3`, `Product 42, quantity 3` |
| [71_generic_interfaces](language_synx_sample/71_generic_interfaces/main.vo4) | Type-safe formatting through weak generic interface views | `3 units`, `3 boxes`, `Product: tea` |
| [72_generic_inheritance](language_synx_sample/72_generic_inheritance/main.vo4) | Specialize and extend a generic product container | `Store: tea`, `Shelf: coffee` |
| [73_abstract_generic_classes](language_synx_sample/73_abstract_generic_classes/main.vo4) | Implement a shared abstract generic report | `tea: in stock`, `coffee: reorder` |
| [74_generic_constraints](language_synx_sample/74_generic_constraints/main.vo4) | Use numeric, integer, and unmanaged constraints | `8`, `14`, `4` |
| [75_generic_named_constraints](language_synx_sample/75_generic_named_constraints/main.vo4) | Require an interface for a generic class and function | `tea`, `Product: tea` |
| [76_multiple_constraints](language_synx_sample/76_multiple_constraints/main.vo4) | Combine base-class and interface constraints | `42: tea` |
| [77_hashable_constraint](language_synx_sample/77_hashable_constraint/main.vo4) | Use hashable values as set elements | `true`, `true` |
| [78_console_input](language_synx_sample/78_console_input/app/main.vo4) | Prompt, read a line, and parse an integer with retry and EOF handling | Input `42`: `Enter an integer: You entered: 42` |
| [79_process_arguments](language_synx_sample/79_process_arguments/app/main.vo4) | Read and display command-line arguments | `Argument 0: hello`, `Argument 1: two words` |
| [80_cli_status](language_synx_sample/80_cli_status/app/main.vo4) | Report usage on stderr and set a nonzero exit code | Argument `Ada`: `Hello, Ada!` |
| [81_numeric_conversion](language_synx_sample/81_numeric_conversion/main.vo4) | Convert between `int64` and `float64`, including an out-of-range check | `42`, `23`, `Out of range` |
| [82_conversion_matrix](language_synx_sample/82_conversion_matrix/main.vo4) | Parse, format, and convert numeric and boolean values with nullable and strict failure handling | `42`, `42`, `42`, `1.5`, `2`, `true`, `Invalid number`, `Caught conversion error`, `true` |
| [83_object_casts](language_synx_sample/83_object_casts/main.vo4) | Compare smart and explicit casts, expiration, and reassignment | `Smart local: Rex`, `Smart parameter: Rex`, `Explicit cast: Rex`, `Interface: Rex`, `true`, `Invalid cast`, `After removal: expired`, `Retested: cat`, `Cat: not a dog` |
| [84_filesystem_text](language_synx_sample/84_filesystem_text/demo/main.vo4) | Read ASCII/UTF-8 text of unknown size and handle an optional size limit | `Hello, Vo4!`, `true`, `limit` |
| [85_filesystem_write_text](language_synx_sample/85_filesystem_write_text/demo/main.vo4) | Write and read ASCII/UTF-8 text | `Hello, Vo4!` |
| [86_binary_files](language_synx_sample/86_binary_files/demo/main.vo4) | Write and read raw bytes, including non-UTF-8 values | `4`, `4`, `0`, `255`, `65`, `128` |
| [87_filesystem_save_text](language_synx_sample/87_filesystem_save_text/demo/main.vo4) | Save text through a temporary file before replacement | `Saved safely` |
| [88_text_copy](language_synx_sample/88_text_copy/app/main.vo4) | Copy UTF-8 text between command-line paths using a staged save | `Text copied.` |
| [89_process_streams](language_synx_sample/89_process_streams/app/main.vo4) | Run a child and stream stdout and stderr as bytes | Bytes and exit status depend on the executable |
| [90_process_utf8](language_synx_sample/90_process_utf8/app/main.vo4) | Send UTF-8 stdin while draining stdout and stderr | Requires a child that uses UTF-8 for both output streams |
| [91_static_collections](language_synx_sample/91_static_collections/main.vo4) | Use static collections with generic weak and embedded elements, generic functions and static methods, and automatic observation cleanup | `tea: 12`, `coffee: true`, `Counts: 1, 1`, `Removed observation: true` |
| [92_nullable_collections](language_synx_sample/92_nullable_collections/main.vo4) | Use nullable values in collections and nullable structs | `Static null key: true`, `Local null key: 12`, `Optional address: Hanoi` |

In example 52, the closure captures the original factor by value. In example 54, the borrowed pointer refers to C static storage and must not be freed; the owned resource is automatically closed when an exception leaves its scope, as shown by the active-resource count.

From the repository root, build the compiler as above and set these paths:

```powershell
$vo4c = (Resolve-Path '.\transpiler\dist\executable\vo4c.exe').Path
$tcc = (Resolve-Path '.\transpiler\dist\executable\tcc\tcc.exe').Path
```

For examples 49–52, 59–60, and 64, compile and run the desired source, for example:

```powershell
& $vo4c '.\language_synx_sample\49_exceptions\main.vo4'
& '.\language_synx_sample\49_exceptions\main.exe'
```

For numeric conversions:

```powershell
& $vo4c '.\language_synx_sample\81_numeric_conversion\main.vo4'
& '.\language_synx_sample\81_numeric_conversion\main.exe'
& $vo4c '.\language_synx_sample\82_conversion_matrix\main.vo4'
& '.\language_synx_sample\82_conversion_matrix\main.exe'
```

For weak object casts:

```powershell
& $vo4c '.\language_synx_sample\83_object_casts\main.vo4'
& '.\language_synx_sample\83_object_casts\main.exe'
```

For the interactive console example:

```powershell
& $vo4c '.\language_synx_sample\78_console_input\app\main.vo4'
& '.\language_synx_sample\78_console_input\app\main.exe'
```

Enter an integer, or press Ctrl+Z then Enter on Windows to signal end of input.

For the command-line arguments example:

```powershell
& $vo4c '.\language_synx_sample\79_process_arguments\app\main.vo4'
& '.\language_synx_sample\79_process_arguments\app\main.exe' hello 'two words'
```

For the stderr and exit-code example:

```powershell
& $vo4c '.\language_synx_sample\80_cli_status\app\main.vo4'
& '.\language_synx_sample\80_cli_status\app\main.exe' Ada
& '.\language_synx_sample\80_cli_status\app\main.exe'
$LASTEXITCODE # 2
```

For the streaming example, run Windows `where.exe` to locate `cmd.exe` on `PATH`:

```powershell
& $vo4c '.\language_synx_sample\89_process_streams\app\main.vo4'
if ($LASTEXITCODE -eq 0) {
    & '.\language_synx_sample\89_process_streams\app\main.exe' (Join-Path $env:SystemRoot 'System32\where.exe') cmd.exe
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
Push-Location '.\language_synx_sample\53_local_packages\app'
try {
    & $vo4c build
    if ($LASTEXITCODE -eq 0) { & '.\build\demo.exe' }
} finally { Pop-Location }
```

The native examples require the bundled Windows x64 TCC. Compile the provided C separately; Vo4 does not compile package C sources automatically:

```powershell
$native = Join-Path (Get-Location) 'language_synx_sample\54_native_interop'
& $tcc -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $tcc -ar rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
& $vo4c --c-header "$native\api.h" --native-lib "$native\api.a" "$native\main.vo4"
if ($LASTEXITCODE -eq 0) { & "$native\main.exe" }
```

For the package-native example, compile its library first, then build the application:

```powershell
$native = Join-Path (Get-Location) 'language_synx_sample\55_native_package\native_math\native'
& $tcc -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $tcc -ar rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
Push-Location '.\language_synx_sample\55_native_package\app'
try {
    & $vo4c build
    if ($LASTEXITCODE -eq 0) { & '.\build\nativeapp.exe' }
} finally { Pop-Location }
```

Native calls are unsafe: C must respect buffer bounds and the lifetime and ownership contracts described in the [native interoperability syntax](syntax_design_decision.md#initial-c-interoperability-milestone).

To run examples 56–58, use the same commands as example 54, replacing `54_native_interop` with the desired example directory. In example 57, the buffer contains raw UTF-8 bytes, not a NUL-terminated string; byte-limited copies can split a character. Example 58's final two values show that no handles remain active and two were released.

The filesystem examples use paths relative to their working directories:

```powershell
Push-Location '.\language_synx_sample\61_filesystem_read'
try {
    & $vo4c '.\reader\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\reader\main.exe' }
} finally { Pop-Location }

Push-Location '.\language_synx_sample\62_filesystem_errors'
try {
    & $vo4c '.\errors\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\errors\main.exe' }
} finally { Pop-Location }
```

Example 61 reads the included `message.txt`; its final short read contains the file's line ending. Example 62 assumes `missing-vo4-example.bin` does not exist in its directory. A successful zero-capacity read is not an EOF test.

Example 84 reads its included text file and demonstrates the catchable size-limit error:

```powershell
Push-Location '.\language_synx_sample\84_filesystem_text'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

Example 85 creates or **overwrites** `vo4-write-text-example.txt` in its working directory:

```powershell
Push-Location '.\language_synx_sample\85_filesystem_write_text'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

ASCII files work with the UTF-8 text functions:

```vo4
module app;
import builtin.filesystem as fs;

void main() {
    fs.writeText("ascii.txt", "Hello, ASCII!"); // Creates or replaces the file.
    string v_text = fs.readText("ascii.txt");
    print(v_text);
}
```

For arbitrary binary bytes, example 86 creates `vo4-binary-example.bin` exclusively and reports short reads or writes. It fails instead of overwriting an existing file. The created file remains afterward, including after a short write; remove or move it before rerunning:

```powershell
Push-Location '.\language_synx_sample\86_binary_files'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

See the [ASCII and binary code examples](syntax_design_decision.md#ascii-text-files) for complete programs and details about partial I/O.

Example 87 creates or replaces `vo4-save-text-example.txt` using a staged save:

```powershell
Push-Location '.\language_synx_sample\87_filesystem_save_text'
try {
    & $vo4c '.\demo\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

See the [staged save contract](syntax_design_decision.md#staged-text-saves) for close errors, cleanup failures, metadata, and durability limitations.

Example 88 reads a whole UTF-8 file and creates or **replaces** the destination:

```powershell
& $vo4c '.\language_synx_sample\88_text_copy\app\main.vo4'
if ($LASTEXITCODE -eq 0) {
    & '.\language_synx_sample\88_text_copy\app\main.exe' '.\language_synx_sample\84_filesystem_text\message.txt' '.\my-copy.txt'
}
```

Replace `my-copy.txt` with the desired output path; an existing file at that path will be replaced. The program reports usage on stderr with exit code 2, file or process errors with exit code 1, and success with exit code 0. It loads the entire input into memory and rejects invalid UTF-8; use the binary APIs for arbitrary bytes. A reported close error can occur after the destination has already been replaced. The staged-save limitations linked above also apply.

Example 65 creates `vo4-new-example.bin` in its working directory and fails rather than overwriting it if it already exists:

```powershell
Push-Location '.\language_synx_sample\65_filesystem_create'
try {
    & $vo4c '.\create\main.vo4'
    if ($LASTEXITCODE -eq 0) { & '.\create\main.exe' }
} finally { Pop-Location }
```

For example 63, build the C adapter and run the Vo4 program:

```powershell
$native = Join-Path (Get-Location) 'language_synx_sample\63_owned_native_string'
& $tcc -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $tcc -ar rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
& $vo4c --c-header "$native\api.h" --native-lib "$native\api.a" "$native\native_demo\main.vo4"
if ($LASTEXITCODE -eq 0) { & "$native\native_demo\main.exe" }
```

See [syntax decisions](syntax_design_decision.md), [language design decisions](language-design-decisions.md), and [examples](language_synx_sample).
