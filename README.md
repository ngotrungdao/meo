# VO4

VO4 is an experimental programming language. The compiler is written in C and translates VO4 source into C. On Windows it uses TinyCC to produce an executable.

## Current implementation status

The compiler currently supports functions and control flow, structs, classes, enums, switch statements and expressions, weak and embedded object references, inheritance and interfaces, strings, lists, maps, sets, modules, and a subset of generics. Examples and tests under `language_synx_sample/` show the implemented surface.

The implementation is a subset of the broader design. Custom exceptions, typed and universal catches, rethrow, cleanup during exception propagation, and `finally` are implemented. Invalid checked enum or flags conversion raises the catchable `EnumConversionError`; bounded filesystem reads and writes raise a catchable `FileError`; CLI line input raises a catchable `ConsoleError` for I/O and UTF-8 errors; and owned native-string conversion raises a catchable `NativeStringError`. Other built-in runtime faults and out-of-memory conditions are not catchable. Native FFI is partially implemented for Windows x64 with the bundled TCC backend. Coroutines and tasks, isolates and channels, and async I/O remain future work. Switch patterns support constants, null, runtime class types, and nested struct destructuring. See the [implementation roadmap](language-design-v1-corrected.md#16-implementation-roadmap) and [syntax decisions](syntax_design_decision.md).

Packages can list precompiled C headers and libraries in `vo4.toml`; see the [native interoperability syntax](syntax_design_decision.md#initial-c-interoperability-milestone).

On Windows, `import builtin.filesystem as fs;` provides synchronous bounded reads and writes with a `NativeBuffer`, file creation and truncation, metadata, directory creation and listing, removal, and rename without replacement. Writes require an existing file and do not truncate it. The API is designed for portability, but non-Windows backends are not yet implemented; see the [filesystem syntax and error contract](syntax_design_decision.md#built-in-filesystem).

`import builtin.console as console;` provides blocking `console.readLine()` input with nullable EOF semantics, newline removal, UTF-8 validation, and catchable errors; see the [console input contract](syntax_design_decision.md#built-in-console-input).

An owned `NativeResource` can copy a bounded, NUL-terminated UTF-8 string using `copyUtf8Z` inside `unsafe`. The bound must be the actual readable extent; see the [native string contract](syntax_design_decision.md#owned-native-strings).

`NativeBuffer.resize(size)` preserves the retained bytes and zero-initializes growth. Native access must not overlap resizing; see the [native buffer contract](syntax_design_decision.md#initial-c-interoperability-milestone).

The allocation-probe tests track live allocation blocks and requested bytes, reject unknown/double frees, and require all tracked allocations to be released at process exit. They also sweep injected allocation failures and self-test leak detection. This is stronger regression evidence, not a formal memory-safety proof.

## Build on Windows

Provide a Windows TinyCC distribution under the repository's `tiny/` directory. The build expects `tcc.exe`, `libtcc.dll`, `include/`, `lib/`, and `COPYING` there.

```powershell
& .\transpiler\dist\src\build.ps1
& .\transpiler\dist\executable\vo4c.exe .\language_synx_sample\23_string_operations\main.vo4
& .\language_synx_sample\tests\run.ps1
```

The regression suite includes a deterministic, five-seed lifetime stress test and sweeps all 2,309 allocation points it exercises. For optional use-after-free checks, run `.\language_synx_sample\tests\run_asan_tests.ps1` after building VO4. It runs the same stress case and ownership/cleanup fixtures with MSVC AddressSanitizer, only to instrument generated C in temporary test executables; the VO4 compiler and normal executable pipeline continue to use TinyCC exclusively.

The ASan lane enables `VO4_RUNTIME_VALIDATE`, which checks weak-reference counts against live weak locals, inherited object fields, and weak collection entries at stable statement boundaries. These debug checks and their type visitors are excluded from normal generated executables.

The ASan lane also includes negative self-tests that intentionally duplicate a tracked weak slot or add an unmatched weak retain and require the exact-count validator to reject both.

The compiler and its bundled local backend are built under `transpiler/dist/executable/`. The sample executable is written beside its source.

## Recent examples

These examples cover the newer implemented features. Output values in the table appear on separate lines.

| Example | Features | Expected output |
| --- | --- | --- |
| [49_exceptions](language_synx_sample/49_exceptions/main.vo4) | Throw, typed catch, and finally | `42`, `Invalid quantity:`, `-1`, `Finished` |
| [50_enums_and_switch](language_synx_sample/50_enums_and_switch/main.vo4) | Enums, exhaustive switch, iteration, and checked conversion | `Working`, `2`, `Pending`, `Running`, `Done`, `Unknown status` |
| [51_static_members](language_synx_sample/51_static_members/main.vo4) | Static methods, values, and strong roots | `42`, `42`, `2` |
| [52_callbacks](language_synx_sample/52_callbacks/main.vo4) | Function references and value-capturing closures | `42`, `21` |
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
