# Archive and bitcode inputs

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

## Static archives on macOS arm64

For an ordinary C library built for the Mac, use an indexed BSD-format
archive with a compatible arm64 Mach-O slice. An archive can also call
functions from a second archive. List both in the existing manifest.

```toml
[native]
headers = ["native/api.h"]
libraries = ["native/top.a", "native/leaf.a"]
```

Keep each imported C function's private `extern "C"` declaration and the
usual `unsafe` boundary. The same rule applies when an independent C unit
is the only caller. Use `linked_symbols` when mixing source and prebuilt
providers as in the [adapter example](native-packages.md).

The linker selects the needed members. Distribute the executable or
exported library without the `.a` files. If the build also uses a vendor
dylib, ship it at its runtime install name. System libraries remain dynamic.
The driver rejects a missing, incompatible or competing declared provider.
It checks header types and the origin of linked symbols before publication.

## Preparing LLVM bitcode offline

Package authors can convert a small subset of ordinary C bitcode to a
self-contained static archive for a supported desktop target. Use the [author command](../../scripts/prepare_bitcode.py)
in the source checkout, Python 3.9 or newer and an installed Meo
toolchain. Use trusted inputs. A matching producer string and IR profile
cannot authenticate the source, the original options or its safety.

For example, put the following in `step.c` and its prototype
`int step(int x);` on a line by itself in `step.h`.

```c
int step(int x) { return x + 1; }
```

With `MEO_CLANG` unset, use the same installed Clang to produce and
prepare the input. Create the parent `native` directory first. Use
`meo.exe` and `clang.exe` in a Windows installation.

```sh
dist/llvm/bin/clang -target arm64-apple-macos11 -std=c17 -O0 -ffp-contract=off -emit-llvm -c step.c -o step.bc
python3 -B scripts/prepare_bitcode.py --compiler dist/meo --input step.bc --header step.h --export step --output native/step-v1
```

Use a fresh version directory for each publication. The command captures
the header and input once, checks the original module metadata, decodes
and checks the IR, then compiles each captured module independently.
It rechecks object definitions, imports, relocations and the rebuilt
index. After writing and reading back all three files it publishes the
directory in one rename. A failed conversion leaves prior versions alone.

Select the **author tool** target explicitly when preparing a non-Mac
library. The default stays `macos-arm64` for existing packages.

| Author option | Clang input target | Published objects |
| --- | --- | --- |
| `--target windows-x86_64` | `x86_64-w64-windows-gnu` | x64 COFF |
| `--target linux-x86_64` | `x86_64-unknown-linux-gnu` | x64 ELF |
| `--target macos-arm64` | `arm64-apple-macos11` | arm64 Mach-O |

Use that exact target with the installed Clang and the same C and
floating-point settings shown above. The verified route builds each
target on its own host. For example, on Linux run the following commands.

```sh
dist/llvm/bin/clang --no-default-config -target x86_64-unknown-linux-gnu -std=c17 -O0 -ffp-contract=off -emit-llvm -c step.c -o step.bc
python3 -B scripts/prepare_bitcode.py --target linux-x86_64 --compiler dist/meo --input step.bc --header step.h --export step --output native/step-linux-v1
```

For mixed inputs, verify the native members' prototypes, calling convention,
target and lifetime contracts against the original C source. Only then
pass `--reviewed-native` to the author tool. An object symbol cannot prove
its C signature. The converter preserves each approved native member
byte for byte and compiles only the bitcode. A missing review, conflicting
definition, unlisted import or foreign object fails preparation.

Review `preparation.json` before distributing `api.h` and `library.a`.
It contains the input, tool and output hashes, fixed compiler arguments,
target, data layout, signatures and per-member imports and definitions.
Keep it as author evidence. Only the native pair goes in the package.

```toml
[native]
headers = ["native/step-v1/api.h"]
libraries = ["native/step-v1/library.a"]
```

Keep the C declaration private, call it inside `unsafe` and check the
argument range before a call that can overflow in C. The usual Meo
checked arithmetic rules apply to Meo expressions. C retains its own
semantics. The ordinary package driver checks headers, target, symbol
providers and the linked image. Consumers need neither Python nor the
bitcode. Installing a package, `check`, LSP and ordinary builds never
run this converter.

| Input | Accepted author profile |
| --- | --- |
| Compiler | The same installed Clang producer, bitstream identifier, default CPU attributes and data layout as a fresh reference module. The tool recognizes the tested Clang 21 and 23 families. |
| Target | Use the table above. The Mac module must report `arm64-apple-macosx11.0.0`. The final image also depends on the consumer's SDK and deployment settings. |
| Container | Single bare or Darwin-wrapped module, or a [supported indexed archive](#portable-archive-inputs) containing at least one module. Each member needs a unique name and exact indexed definitions. |
| C interface | One plain prototype per line with `int`, `long long`, `float` or `double` parameters and result. Use `(void)` for no arguments. Repeat `--export` for every definition, including helpers shared between members. The prototypes, IR signatures and exported set must agree. |
| Code | Straight-line unoptimized scalar C with ordinary stack locals, basic arithmetic and direct calls within the supplied input. All imports must resolve there. No extra runtime library is introduced by the converted objects. |
| Outside this profile | Unreviewed native members or imports, global data, pointer interfaces, inline assembly, optimized and fast-math IR, ThinLTO and full LTO. Direct bitcode linking remains unsupported. |

Use `-emit-llvm -c` without `-flto`. The converter rejects LTO markers
and summaries. At `-O0`, some Clang builds emit the same unmarked IR
even when passed `-flto=full`. The command cannot infer a flag that left
no identifying metadata. It always compiles modules individually and never
performs whole-program optimization.

For larger libraries keep using native object builds from reviewed C
source or a compatible prebuilt archive. See the three-host evidence
for the tested profiles and the original bitcode record
for the producer restrictions.

## Portable archive inputs

Windows x64, Linux x64 and experimental macOS arm64 can consume an indexed
GNU thin archive containing native objects for that host. List the archive
in `native.libraries`. Keep the package directory intact when moving it.
For standalone `--native-lib`, including `--emit-c`, the explicit library's
canonical parent directory is the root. Changing the caller's working
directory never changes how member names resolve.

- Use a GNU `/` or `/SYM64/` symbol index, followed by the `//` UTF-8 name
  table for thin files. Use `/offset` for an external object or
  `/offset:header` for a specific member of an external indexed archive.
  Each offset is in bytes. The size must match the selected member.
- Use relative paths with forward slashes. Empty components, `.`, `..`,
  absolute paths, backslashes, colons, controls, symlinks, Windows reparse
  points and multiple hard links are rejected. A referenced archive may
  supply several distinct members. A repeated object or cycle is invalid.
- Regular nested archives must have an exact parent index. GNU 32/64-bit
  and little-endian BSD `__.SYMDEF` and `__.SYMDEF_64` indexes are checked
  before repacking. Embedded thin files lack a directory and are rejected.
  Use unique exported C functions. Supply native objects for a single
  target. Prepare bitcode separately using the author tool above.
- The extended profile allows 16 levels including the root, 4,096 visited
  members, 8,192 indexed symbols across visits and 64 MiB each for captured
  input and private output per library. A selected nested archive counts
  again on each visit. Keep paths below 4,096 UTF-8 bytes. The author tool
  applies the capture limit to its inputs. Existing ordinary native archives
  continue through the target readers.
- Wide **input** indexes do not imply multi-gigabyte linking. The private
  writer checks that all offsets fit the host's 32-bit link index. It
  leaves the input unchanged. If a library exceeds the profile, publish
  smaller, independently indexed native archives with distinct providers.

Use [offline review](binding-tools.md) to pin the
ordered input graph. Analysis and LSP never open external objects. A
consumer needs only the native files listed in the package and the
external files named by its thin archives.

## Thin archives in macOS packages

A thin archive stores an index and paths to external object files. On
experimental macOS arm64, declare the `.a` in `native.libraries` just as
above. Keep the paths relative to the directory containing the archive.
For example, if `top.a` names `objects/add.o` and `objects/unused.o`,
ship this whole tree with the package, alongside its Meo source and
manifest.

```text
native/
  api.h
  top.a
  objects/
    add.o
    unused.o
  leaf.a
```

List only the two archives as libraries. Keep the external files even
when a particular program never calls their functions. If you have
LLVM's archive writer, you can create this layout from `native/` with
`llvm-ar --format=gnu rcsT top.a objects/add.o objects/unused.o`.
Authors may also ship a self-contained indexed BSD archive to avoid
distributing loose objects. Consumers need no archive writer.

Follow the [portable path and index rules](#portable-archive-inputs).
On macOS the driver builds a private indexed BSD archive and passes it
through the existing descriptor path. The linker selects only needed
members. Ship the linked product and any required dynamic libraries to
end users. The `.a` and `.o` files are build inputs.

## Combining archives and SDK frameworks

A package can call a public macOS framework through C code in a static
archive. For example, a drawing library can use CoreGraphics and a vendor
dylib in the same build. List the SDK names under the existing platform
setting. Only include the dylib if the package actually uses it.

```toml
[native]
headers = ["native/widget.h"]
libraries = ["native/widget.a", "native/libpalette.dylib"]

[native.platform.macos]
frameworks = ["CoreGraphics", "CoreFoundation"]
```

This example is for a Mac package. For a portable package, select the
appropriate libraries per platform. Other hosts ignore the framework list
after checking its syntax. Frameworks can also come from another selected
package. The Mac supplies them at runtime. Ship the vendor dylib alongside
the product as required by its install name.

With an archive present, the installed Clang wrapper uses Meo's bundled
SDK. For external Apple Clang, select an absolute SDK directory with
`SDKROOT` or leave it unset to use `xcrun --show-sdk-path`. For example,
run the following from the project directory on a Mac with a second SDK.

```sh
MEO_CLANG=/usr/bin/clang SDKROOT=/path/to/MacOSX.sdk meo build
```

The driver follows declared reexports and supplies one checked list of
ordinary C exports per requested framework. For instance, AppKit can
provide a CoreFoundation function through Foundation. Accelerate can
provide a vector operation through vecLib and its embedded library
documents. Those nested declarations must come from the same SDK stub.
The driver verifies the linked image's dependency
names, versions and symbol bindings before replacing the previous
product. `meo check` and the language server only validate the plan.
The build checks whether the SDK actually supplies those frameworks.

The experimental arm64 path requires Apple Clang, indexed archives with
supported object metadata, and TAPI v4 stubs with an embedded libSystem
export list. Framework lookup supports a public `Name.framework/Name.tbd`,
`Versions/Current/Name.tbd` or one unambiguous version directory inside
the SDK. The system stub can be `usr/lib/libSystem.tbd` or, if that alias
is absent, `usr/lib/libSystem.B.tbd`. A broken alias, cycle, incompatible
target or invalid stub fails the build. For a framework error, start at
the indicated `meo.toml` line and follow the reported reexport chain.
Check the SDK compatibility table
and widget example.

Direct LLVM bitcode linking, arbitrary framework search paths, weak
imports and direct Objective-C or Swift bindings remain outside this
archive path. Dylib-only and source-only framework builds keep their
existing behavior. The strict `--require-pinned-native-libraries` option
still refuses native library inputs. The checks do not guarantee the
identity of dylibs at launch.

## Regression coverage

- [Archive project tests](../../tests/interop/projects/native_archive_project_tests.py)

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
