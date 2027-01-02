# Examples by task

> **Status:** current · **Authority:** tutorial · **Owner:** onboarding

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Port nullable examples with an explicit fallback or concrete result record and initialize embedded class children. The earlier examples below describe the Phase 47 baseline.

These examples cover the newer implemented features. Unless noted otherwise, output values in the table appear on separate lines.

The experimental [C library example](../../examples/93_c_library/README.md) builds a
shared library and calls it from a separate C program.

| Example | Features | Expected output |
| --- | --- | --- |
| [17 — Updating a point](../../examples/17_struct_methods/main.meo) | Copy a point explicitly and update the copy | `Gốc: 10, bản sao: 15` |
| [49_exceptions](../../examples/49_exceptions/main.meo) | Throw, typed catch, and finally | `42`, `Invalid quantity:`, `-1`, `Finished` |
| [50_enums_and_switch](../../examples/50_enums_and_switch/main.meo) | Enums, exhaustive switch, iteration, and checked conversion | `Working`, `2`, `Pending`, `Running`, `Done`, `Unknown status` |
| [51_static_members](../../examples/51_static_members/main.meo) | Static methods, values, and strong roots | `42`, `42`, `2` |
| [52_callbacks](../../examples/52_callbacks/main.meo) | Generic callable aliases, nested closures, weak bound methods, and weak returns | `42`, `21`, `Order: tea`, `Order: tea ready`, `Menu: coffee`, `Menu: tea`, `unavailable`, `true` |
| [53_local_packages](../../examples/53_local_packages/app/src/demo/main.meo) | Application and local library dependency | `42` |
| [54_native_interop](../../examples/54_native_interop/main.meo) | C strings, checked C types, buffers, pointers, and resource cleanup | `5`, `6`, `true`, `9`, `2`, `42`, `7`, `0`, `false`, `0` |
| [55_native_package](../../examples/55_native_package/app/src/nativeapp/main.meo) | Package dependency with a precompiled native library | `42` |
| [56_sensor_report](../../examples/56_sensor_report/main.meo) | Combined sensor report using native resources, buffers, exceptions, enums, callbacks, and statics | `Readings:`, `3`, `Sum:`, `69`, `high`, `3`, `0` |
| [57_native_utf8](../../examples/57_native_utf8/main.meo) | UTF-8 C strings and bounded mutable/read-only buffers | `5`, `662`, `99`, `169`, `3`, `298` |
| [58_native_resource_lifetime](../../examples/58_native_resource_lifetime/main.meo) | Null handles, borrowed calls, scope cleanup, and idempotent close | `false`, `7`, `1`, `8`, `2`, `1`, `0`, `2` |
| [59_inventory_report](../../examples/59_inventory_report/main.meo) | Aggregate deliveries, identify low stock, and reject invalid quantities | `Stock:`, `tea`, `3`, `coffee`, `5`, `Reorder:`, `tea`, `Rejected delivery:`, `-1` |
| [60_order_invoice](../../examples/60_order_invoice/main.meo) | Calculate an invoice in cents and reject an invalid order line | `tea`, `500`, `coffee`, `375`, `Subtotal in cents:`, `875`, `Total in cents:`, `1000`, `Invalid order line:`, `invalid` |
| [61_filesystem_read](../../examples/61_filesystem_read/reader/main.meo) | Read bytes at offsets, including a short read and EOF | `4`, `86`, `33`, `true`, `0` |
| [62_filesystem_errors](../../examples/62_filesystem_errors/errors/main.meo) | Zero-capacity read and catchable open, offset, and directory errors | `0`, `open`, `false`, `offset`, `type` |
| [63_owned_native_string](../../examples/63_owned_native_string/native_demo/main.meo) | Bounded UTF-8 copy, catchable error, and independent string lifetime | `unterminated`, `3`, `true`, `false`, `true`, `0` |
| [64_flags](../../examples/64_flags/main.meo) | Flag combinations, membership, masked complement, and checked conversion | `true`, `false`, `4`, `true` |
| [65_filesystem_create](../../examples/65_filesystem_create/create/main.meo) | Exclusively create, write, and truncate a file | `3`, `1`, `86` |
| [66_filesystem_directory](../../examples/66_filesystem_directory/demo/main.meo) | Inspect a directory and list its immediate names | `true`, `true` |
| [67_filesystem_cleanup](../../examples/67_filesystem_cleanup/demo/main.meo) | Create, rename, and remove a temporary file and directory | `true`, `false` |
| [68_nested_patterns](../../examples/68_nested_patterns/main.meo) | Read a delivery and its embedded address | `order-42`, `Hanoi` |
| [69_generic_methods](../../examples/69_generic_methods/main.meo) | Format values of different types with one method | `Item: tea`, `Quantity: 3`, `Paid: true` |
| [70_generic_type_methods](../../examples/70_generic_type_methods/main.meo) | Generic class methods and a generic function accepting value arguments | `tea: 3`, `Product 42, quantity 3` |
| [71_generic_interfaces](../../examples/71_generic_interfaces/main.meo) | Type-safe formatting through weak generic interface views | `3 units`, `3 boxes`, `Product: tea` |
| [72_generic_inheritance](../../examples/72_generic_inheritance/main.meo) | Specialize and extend a generic product container | `Store: tea`, `Shelf: coffee` |
| [73_abstract_generic_classes](../../examples/73_abstract_generic_classes/main.meo) | Implement a shared abstract generic report | `tea: in stock`, `coffee: reorder` |
| [74_generic_constraints](../../examples/74_generic_constraints/main.meo) | Use numeric, integer, and unmanaged constraints | `8`, `14`, `4` |
| [75_generic_named_constraints](../../examples/75_generic_named_constraints/main.meo) | Require an interface for a generic class and function | `tea`, `Product: tea` |
| [76_multiple_constraints](../../examples/76_multiple_constraints/main.meo) | Combine base-class and interface constraints | `42: tea` |
| [77_hashable_constraint](../../examples/77_hashable_constraint/main.meo) | Use hashable values as set elements | `true`, `true` |
| [78_console_input](../../examples/78_console_input/app/main.meo) | Prompt, read a line, and parse an integer with retry and EOF handling | Input `42`: `Enter an integer: You entered: 42` |
| [79_process_arguments](../../examples/79_process_arguments/app/main.meo) | Read and display command-line arguments | `Argument 0: hello`, `Argument 1: two words` |
| [80_cli_status](../../examples/80_cli_status/app/main.meo) | Report usage on stderr and set a nonzero exit code | Argument `Ada`: `Hello, Ada!` |
| [81_numeric_conversion](../../examples/81_numeric_conversion/main.meo) | Convert between `int64` and `float64`, including an out-of-range check | `42`, `23`, `Out of range` |
| [82_conversion_matrix](../../examples/82_conversion_matrix/main.meo) | Parse, format, and convert numeric and boolean values with fallbacks and checked conversions | `42`, `42`, `42`, `1.5`, `2`, `true`, `Invalid number`, `Caught conversion error`, `true` |
| [83_object_casts](../../examples/83_object_casts/main.meo) | Compare smart and explicit casts, expiration, and reassignment | `Smart local: Rex`, `Smart parameter: Rex`, `Explicit cast: Rex`, `Interface: Rex`, `true`, `Invalid cast`, `After replacement: expired`, `Retested: cat`, `Cat: not a dog` |
| [84_filesystem_text](../../examples/84_filesystem_text/demo/main.meo) | Read ASCII/UTF-8 text of unknown size and handle an optional size limit | `Hello, Meo!`, `true`, `limit` |
| [85_filesystem_write_text](../../examples/85_filesystem_write_text/demo/main.meo) | Write and read ASCII/UTF-8 text | `Hello, Meo!` |
| [86_binary_files](../../examples/86_binary_files/demo/main.meo) | Write and read raw bytes, including non-UTF-8 values | `4`, `4`, `0`, `255`, `65`, `128` |
| [87_filesystem_save_text](../../examples/87_filesystem_save_text/demo/main.meo) | Save text through a temporary file before replacement | `Saved safely` |
| [88_text_copy](../../examples/88_text_copy/app/main.meo) | Copy UTF-8 text between command-line paths using a staged save | `Text copied.` |
| [89_process_streams](../../examples/89_process_streams/app/main.meo) | Run a child and stream stdout and stderr as bytes | Bytes and exit status depend on the executable |
| [90_process_utf8](../../examples/90_process_utf8/app/main.meo) | Send UTF-8 stdin while draining stdout and stderr | Requires a child that uses UTF-8 for both output streams |
| [91_static_collections](../../examples/91_static_collections/main.meo) | Use static collections with generic weak and embedded elements, generic functions and static methods, and automatic observation cleanup | `tea: 12`, `coffee: true`, `Counts: 1, 1`, `Removed observation: true` |
| [92_nullable_collections](../../examples/92_nullable_collections/main.meo) | Distinguish missing map entries and expired weak contacts | `0`, `-1`, `Hanoi`, `unknown` |
| [100_class_copy](../../examples/100_class_copy/main.meo) | Create a fresh copy of an eligible plain-data class; owned data is independent while weak observations retain their original targets | `Original`, `100`, `1`, `2`, `100`, `true`, `V8`, `250` |

In example 52, the closure captures the original factor by value. In example 54, the borrowed pointer refers to C static storage and must not be freed; the owned resource is automatically closed when an exception leaves its scope, as shown by the active-resource count.

From the repository root, build the compiler as above and set these paths:

```powershell
$meo = (Resolve-Path '.\dist\meo.exe').Path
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
& $meo '.\examples\49_exceptions\main.meo'
& '.\examples\49_exceptions\main.exe'
```

For numeric conversions:

```powershell
& $meo '.\examples\81_numeric_conversion\main.meo'
& '.\examples\81_numeric_conversion\main.exe'
& $meo '.\examples\82_conversion_matrix\main.meo'
& '.\examples\82_conversion_matrix\main.exe'
```

For weak object casts:

```powershell
& $meo '.\examples\83_object_casts\main.meo'
& '.\examples\83_object_casts\main.exe'
```

For the interactive console example:

```powershell
& $meo '.\examples\78_console_input\app\main.meo'
& '.\examples\78_console_input\app\main.exe'
```

Enter an integer, or press Ctrl+Z then Enter on Windows to signal end of input.

For the command-line arguments example:

```powershell
& $meo '.\examples\79_process_arguments\app\main.meo'
& '.\examples\79_process_arguments\app\main.exe' hello 'two words'
```

For the stderr and exit-code example:

```powershell
& $meo '.\examples\80_cli_status\app\main.meo'
& '.\examples\80_cli_status\app\main.exe' Ada
& '.\examples\80_cli_status\app\main.exe'
$LASTEXITCODE # 2
```

For the streaming example, run Windows `where.exe` to locate `cmd.exe` on `PATH`:

```powershell
& $meo '.\examples\89_process_streams\app\main.meo'
if ($LASTEXITCODE -eq 0) {
    & '.\examples\89_process_streams\app\main.exe' (Join-Path $env:SystemRoot 'System32\where.exe') cmd.exe
}
```

The example closes stdin and prints each output byte and the child exit status.

Weak sets and weak-key maps are enabled by default. Pass `--no-weak-sets`
or `--no-weak-map-keys` to `meo` or `meo build` to reject the respective
types, including in dependencies. The switches are independent and can be
combined. They apply at compilation time: rebuild programs for changes to
take effect. A failed package build preserves its previous executable.

For the local package example:

```powershell
Push-Location '.\examples\53_local_packages\app'
try {
    & $meo build
    if ($LASTEXITCODE -eq 0) { & '.\build\demo.exe' }
} finally { Pop-Location }
```

The native examples use Clang and a GNU-compatible archiver to compile C and create a compatible archive; Meo does not compile package C sources automatically:

```powershell
$native = Join-Path (Get-Location) 'examples\54_native_interop'
& $clang @clangArgs -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $ar.Source rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
& $meo --c-header "$native\api.h" --native-lib "$native\api.a" "$native\main.meo"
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
    & $meo build
    if ($LASTEXITCODE -eq 0) { & '.\build\nativeapp.exe' }
} finally { Pop-Location }
```

Native calls are unsafe: C must respect buffer bounds and the lifetime and ownership contracts described in the [native interoperability syntax](../interop/c-import.md).

To run examples 56–58, use the same commands as example 54, replacing `54_native_interop` with the desired example directory. In example 57, the buffer contains raw UTF-8 bytes, not a NUL-terminated string; byte-limited copies can split a character. Example 58's final two values show that no handles remain active and two were released.

The filesystem examples use paths relative to their working directories:

```powershell
Push-Location '.\examples\61_filesystem_read'
try {
    & $meo '.\reader\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\reader\main.exe' }
} finally { Pop-Location }

Push-Location '.\examples\62_filesystem_errors'
try {
    & $meo '.\errors\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\errors\main.exe' }
} finally { Pop-Location }
```

Example 61 reads the included `message.txt`; its final short read contains the file's line ending. Example 62 assumes `missing-meo-example.bin` does not exist in its directory. A successful zero-capacity read is not an EOF test.

Example 84 reads its included text file and demonstrates the catchable size-limit error:

```powershell
Push-Location '.\examples\84_filesystem_text'
try {
    & $meo '.\demo\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

Example 85 creates or **overwrites** `meo-write-text-example.txt` in its working directory:

```powershell
Push-Location '.\examples\85_filesystem_write_text'
try {
    & $meo '.\demo\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

ASCII files work with the UTF-8 text functions:

```meo
// project: app
// stdout: Hello, ASCII!
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    fs.writeText("ascii.txt", "Hello, ASCII!"); // Creates or replaces the file.
    string textValue2 = fs.readText("ascii.txt");
    print(textValue2);
}
```

For arbitrary binary bytes, example 86 creates `meo-binary-example.bin` exclusively and reports short reads or writes. It fails instead of overwriting an existing file. The created file remains afterward, including after a short write; remove or move it before rerunning:

```powershell
Push-Location '.\examples\86_binary_files'
try {
    & $meo '.\demo\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

See the [ASCII and binary code examples](../stdlib/filesystem.md#ascii-text-files) for complete programs and details about partial I/O.

Example 87 creates or replaces `meo-save-text-example.txt` using a staged save:

```powershell
Push-Location '.\examples\87_filesystem_save_text'
try {
    & $meo '.\demo\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\demo\main.exe' }
} finally { Pop-Location }
```

See the [staged save contract](../stdlib/filesystem.md#staged-text-saves) for close errors, cleanup failures, metadata, and durability limitations.

Example 88 reads a whole UTF-8 file and creates or **replaces** the destination:

```powershell
& $meo '.\examples\88_text_copy\app\main.meo'
if ($LASTEXITCODE -eq 0) {
    & '.\examples\88_text_copy\app\main.exe' '.\examples\84_filesystem_text\message.txt' '.\my-copy.txt'
}
```

Replace `my-copy.txt` with the desired output path; an existing file at that path will be replaced. The program reports usage on stderr with exit code 2, file or process errors with exit code 1, and success with exit code 0. It loads the entire input into memory and rejects invalid UTF-8; use the binary APIs for arbitrary bytes. A reported close error can occur after the destination has already been replaced. The staged-save limitations linked above also apply.

Example 65 creates `meo-new-example.bin` in its working directory and fails rather than overwriting it if it already exists:

```powershell
Push-Location '.\examples\65_filesystem_create'
try {
    & $meo '.\create\main.meo'
    if ($LASTEXITCODE -eq 0) { & '.\create\main.exe' }
} finally { Pop-Location }
```

For example 63, build the C adapter and run the Meo program:

```powershell
$native = Join-Path (Get-Location) 'examples\63_owned_native_string'
& $clang @clangArgs -c -o "$native\api.o" "$native\api.c"
if ($LASTEXITCODE -ne 0) { throw 'C compilation failed' }
& $ar.Source rcs "$native\api.a" "$native\api.o"
if ($LASTEXITCODE -ne 0) { throw 'Native archive failed' }
& $meo --c-header "$native\api.h" --native-lib "$native\api.a" "$native\native_demo\main.meo"
if ($LASTEXITCODE -eq 0) { & "$native\native_demo\main.exe" }
```

Start with the [documentation index](../README.md) to find design, implementation, and historical details by topic. See also the [examples](../../examples).

---

[Getting started](README.md) · [Documentation index](../README.md)
