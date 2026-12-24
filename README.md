# VO4

VO4 is an experimental programming language. The compiler is written in C and translates VO4 source into C. Clang handles source and package builds on Windows, Linux, and macOS; Windows also supports library packages and COFF/DLL providers. Linux and macOS support remains experimental, and Windows linking rejects legacy ELF native archives.

## Current implementation status

See the [current implementation status](docs/status.md) for the implemented language/tooling surface, the compiler boundary, and links to current design and evidence. Current build commands are in the [installation guide](docs/installation.md); older phase records and revision notes are historical evidence, not current setup instructions.

## VS Code Copilot agents

This repository provides Planner and Coder custom agents. In a new VS Code
chat, select the Copilot harness and **Planner**, then describe the task.
Planner delegates implementation and testing to Coder, reviews the result, and
updates documentation when needed. Review the resulting changes and test
results. Tool availability and approval prompts depend on your VS Code and
Copilot settings; delegation and uninterrupted execution are not guaranteed.
See the [VS Code custom agents guide](https://code.visualstudio.com/docs/agent-customization/custom-agents).

## Installation and builds

Use the single current [installation and build guide](docs/installation.md) for Windows, WSL/Linux, macOS, clean-checkout and separate-installation builds, distribution-manifest verification, toolchain prerequisites, and test commands. The old per-platform build instructions have been consolidated there; phase records remain historical evidence.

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
