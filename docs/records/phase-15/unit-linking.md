# Phase 15.2 — Linking from independent C units

> **Historical record.** See the [installation guide](../../guides/installation.md) for current setup and
> the [native package rules](../../language/native-packages.md#calling-a-linked-function-from-an-independent-unit)
> for the author workflow.

## What changed

The [15.1 reproducer](baseline.md#what-the-link-cases-isolate) has two
independent decisions. The manifest requires a matching private Meo
declaration for each linked symbol. Separately, a build must decide
whether to validate and link that symbol. Before 15.2, using it only
from `bridge.c` left no reachable Meo call. The library was omitted and
the symbol was missing from the provider checks.

1. [Declaration resolution](../../../compiler/src/core/compiler.c) still
   matches the exact C name in the declaring module. Omitting the extern
   fails at the import on line 3. LSP reports zero-based range 2:7–2:12.
   The analysis path ends before Clang or provider execution.
2. [Code generation](../../../compiler/src/codegen/c/emit_c.c) keeps
   candidate mixed imports in the invocation arena. The driver selects
   source and unit files using the existing Meo reachability rules.
3. The [shared driver](../../../driver/common/package_native.c) stages
   each selected mixed unit with its package prototypes and private
   configuration. Clang produces one LLVM module. The
   [unit check](../../../driver/common/unit_check.h) matches its external
   references against the owning package's linked names. A unit that
   defines a linked name is rejected. A header declaration alone leaves
   the binding inactive.
4. A matching reference activates the corresponding header and library
   rules and the normal signature and provider checks. Linking consumes
   the inspected IR. It creates no Meo call or additional source root.
   Explicit C names, private include directories, existing host library
   formats and package locking still apply.

Only ordinary C function names in selected units are covered. This
does not discover dependencies hidden in assembly or prebuilt binaries.
There is no change to the manifest, public compiler API or runtime ABI.

## Lifetime and cleanup

The compiler owns the import list and each function's selection flag for
one invocation. The driver borrows them only while preparing the package.
The link plan owns the staged files, IR paths, reserved names, include
directories and framework name copies. Standalone builds release their
manifest graph before linking, so borrowing framework names from that
graph would leave dangling pointers. The allocation probe overwrites the
original name before checking the saved plan.

The driver restores the previous link state before releasing the plan.
[Native path cleanup](../../../driver/common/package_native.c) handles
partially staged units and reports removal failures. The Windows backend
closes its private response file before launching Clang and removes the
file on success or failure. None of this introduces a runtime object,
callback, thread or new lifetime rule for a Meo value.

## Regression cases

The [created-project suite](../../../tests/harness/native_project_tests.py)
uses a sibling library and a fresh `meo create cli addapp` consumer per
case. The missing extern must fail during analysis, build and run. Both
the C-only caller and the direct-call control must pass check and LSP
and print `9`. A post-run failure in the inline adapter exposes the
selected files without disturbing the unit's import discovery.

The shared variant takes a macro-expanded function address through an
aliased extern. The inactive branch, unused prototype and unrelated
sibling have deliberately missing inputs. The executable must also run
from an empty directory with the provider staged beside it. Linux sets
the loader path for this child only.

The suite then checks six failures in each of release, debug and library
builds. It removes the provider, removes its symbol, changes the machine
type, adds a second definition, changes the header prototype and defines
the linked symbol in the C unit. It checks diagnostics, prior artifact
hashes, project entries and the temporary directory after each rejection.
A repaired build must succeed for every output kind. Successful library
publication can retain earlier versioned bundles.

The [command-length test](../../../tests/harness/native_unit_length.py)
builds and runs four real units. For the larger measurement it repeats
one long input path with spaces and non-ASCII characters and asks Clang
to print its phases. This checks argument parsing without compiling 384
objects. The [Windows probe](../../../tests/fixtures/windows_unit_length_probe.c)
also forces the response path for one real debug object. Only the unit
list moves to a UTF-16LE response file when it would exceed the Windows
command limit. The base command must still fit.

## Verification results

The [captured results](unit-linking.json) include compiler and provider
hashes, selected files, diagnostic spans, published artifact hashes,
command sizes and SQLite counters. The Windows run used a fresh install.
Linux and macOS used extracted archives and also passed the build with
no Clang on PATH. All three passed distribution verification, the quick
tier, independent unit and installed package tests. The standalone
mixed-provider fixture printed `42` and used CoreFoundation on macOS.

| Host | Provider and selective shared case | C-only / control output | Rejections with rollback | Injected plan allocation failures |
| --- | --- | --- | ---: | ---: |
| Windows x64 | Indexed COFF archive and direct DLL | 9 / 9 | 18 | 75 |
| WSL Linux x64 | Indexed ELF archive and shared object with SONAME | 9 / 9 | 18 | 96 |
| Experimental macOS arm64 | Mach-O dylibs with deferred provider validation | 9 / 9 | 18 | 96 |

The Mac application path does not support archive providers. The Linux
launcher now respects the explicit `-x ir` on a staged `unit.c`. This
removed two unused system include flags from the IR link. The extracted
toolchain passed again without filtering compiler warnings.

| Host | Clang inputs parsed | Measured command size | Host limit used for comparison |
| --- | ---: | --- | --- |
| Windows | 384 | 64,216 UTF-16 units inline, 598 with a 127,490-byte response file | 32,767 UTF-16 units including terminator |
| Linux | 384 | 48,972 argv bytes | 2,097,152 bytes (`ARG_MAX`) |
| macOS | 384 | 68,947 argv bytes | 1,048,576 bytes (`ARG_MAX`) |

Unix counts include argument terminators. Environment and pointer
storage also consume space. Path lengths vary by installation. The
recorded clean build times are individual observations.

The plan probe reported zero live tracked allocations and no staged
files after fault injection. Each compiler analysis probe recorded
311 allocation attempts, 45,740 peak tracked bytes and zero at teardown.
Linux also passed AddressSanitizer and UndefinedBehaviorSanitizer with
leak detection enabled. The SQLite query returned `42` on each host.
Both the scalar and copy probes closed each database, finalized each
statement, freed their scratch buffers and reported zero SQLite bytes
after shutdown. The Mac also passed its system zlib fixture.

## Reproduction

Run each command separately from the repository root. Substitute an
installed compiler for `<meo>`, its bundled Clang on Windows or
`/usr/bin/clang` on Unix for `<cc>`, and an existing output directory
for `<out>`. Use `--adapter-baseline` only with the older 15.1 compiler.

```text
python -B tests/harness/run_quick.py --compiler <meo> --cc <cc>
python -B tests/harness/native_project_tests.py --compiler <meo> --adapter-link --report <out>/link.json
python -B tests/harness/native_unit_length.py --compiler <meo> --report <out>/length.json
python -B tests/harness/native_unit_tests.py --compiler <meo>
python -B tests/fixtures/package_independence_tests.py --units-only --compiler <meo> --cc <cc>
python -B tests/harness/native_system_libraries.py --compiler <meo> --report <out>/sqlite.json
python -B tests/harness/native_contract_probe.py --cc <cc>
python -B tests/harness/native_analysis_probe.py --save <out>/analysis
```

On Windows add `--llvm-root <install>` to the analysis probe. On Linux
add `--sanitize` to the last two commands. The
[inventory](../../../tests/test_inventory.json) lists the focused matrix
entries. No GUI libraries are required.
