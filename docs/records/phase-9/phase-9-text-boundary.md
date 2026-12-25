# 9.6E String library boundary

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

9.6E used matched **revision 43** builds. See [9.6F](phase-9-text-units.md) for revision 44. Revision 42
expected the emitter to define private adapters after the package code.
Revision 43 supplies those definitions in [std.text](../../../stdlib/text/native/shared.h).
Mixing the two would produce missing or duplicate definitions. Public C ABI
v2 and the V1 source language are unchanged.

## Inventory

| Retained dependency | Design guarantee and test |
|---|---|
| [Lexer](../../../compiler/src/frontend/lexer.c) and [template lowering](../../../compiler/src/lowering/emit_c_strings.c) | [Syntax](../../language/syntax.md) owns UTF-8 literals, substitution order, null presence and type checking. Evaluate each expression once before opening a synchronous borrow. Exercise phase96_templates and phase96_suspend. |
| [Default resolution](../../../compiler/src/sema/sema_expressions.c) and [declaration validation](../../../compiler/src/core/compiler_modules.c) | [Package bindings](phase-9-package-bindings.md) preserve byteLength as the storage intrinsic and resolve the other 57 spellings by declaration. Keep scalar toString dispatch, checked signatures, the additional-method literal Boolean restriction and [call locations](../../../compiler/src/codegen/c/emit_c_dispatch.c). Test string_method_tests.py and check_phase9_package_replacement.py. |
| [String runtime](../../../runtime/memory/string_runtime.h) | [String primitives](../../language/string-primitives.md) cover counted immutable bytes, exact equality, concatenation, UTF-8 validation, scalar encoding, storage replacement and release. meo_string_replace moves ownership. meo_string_append_char4 is an encoding primitive exercised by string_primitives_probe.c. Neither selects a package formatter. Test char4_runtime_probe.py and phase96_build. |
| [Scoped sink](../../../runtime/memory/string_sink_runtime.h) and [ABI views](../../../compiler/src/codegen/c/emit_c_runtime.c) | [Native contracts](../../language/native-packages.md) and [forwarding proof](phase-9-builder.md#interpolation-follow-up) require synchronous copying, suffix validation, tracked scratch and single release. meo_string_span makes a counted meo_utf8_view with no allocation. Test check_template_bindings.py, check_scalar_bindings.py and abi_v2_tests.py. |
| [List call](../../../compiler/src/lowering/emit_c_list_stored.c) and [collection storage](../../../runtime/collections/embedded_runtime.h) | [9.6C](phase-9-text-migration.md#revision-42-verification) preserves weak receiver revalidation, checked live view extent and lifetime. The list method spelling and storage checks remain for 9.7. Test check_join_binding.py and phase96_join. |
| [Package graph](../../../driver/common/package_graph.c), [standard identities](../../../compiler/src/standard_packages.h), [snapshot generator](../../../scripts/embed_basic.py) and [installation](../../../scripts/build.py) | [Core packages](../../language/core-packages.md) distinguish canonical, legacy and user modules. The installed index and generated declarations must agree. Check stdlib_distribution.py, check_phase95_private_dependency.py and check_text_boundary.py. |

The old code generation feature bit, per-emitter helper requests and
compiler_text_source entry point are gone. Reachability marks externs once.
The module selector gathers live inline declarations from default and
explicit text modules, selects private dependencies once, and emits their
source after the string primitives. std.text owns the span alias and
validation, decoding and failure adapters shared with textcase. The numeric
probe now consumes the runtime view. The only historical meo_text_span
pattern in the profiler matches disposable revision 42 output.

**Still open for 9.8** are provider identity, the canonical text paths and
tables, the module selector's provider-specific loading and ordering, and
resolver-free snapshot generation. Keep the generic import redirect for
standard provider identity. Reaudit those paths and remaining storage
intrinsics in 9.10. The checked-in snapshot intentionally includes private
names generated from package files.

## Reproduction and coverage

Run [check_text_boundary.py](../../../tests/harness/check_text_boundary.py) and
[check_phase9_package_replacement.py](../../../tests/harness/check_phase9_package_replacement.py)
with `--compiler TOOL --cc CLANG`. Both run in the regular unfocused
[runner](../../../tests/harness/run.py). The guard scans handwritten compiler
and script sources, checks quoted method spellings against the binding
index and limits exceptions for enum, native buffer and collection names.
It rejects injected formatter, join, method and redirect references. It checks
snapshot freshness separately using embed_basic.render(). This is a source
regression check and cannot prove absence of arbitrary computed names.

A disposable installation renames 12 scalar externs, five template externs,
join and the internal floating formatter together. The unchanged installed
compiler and a source-only driver built beside a regenerated snapshot both
compile and run live and dead programs. Preprocessed C must include all 19
renamed symbols for the live workload and none for the dead workload.
Old symbols must be absent from both. Embedded selection works at header
granularity. The installed selector also checks individual helper omission
in the scalar, template and join suites.

The replacement probe exercises implicit calls, std.text and builtin.text,
private isolation, wrong arguments, a rejected nonliteral pilot body,
invalid provider metadata, a revision 42 text manifest, removal and byte-identical restoration. Rejected
emission preserves the previous output. No public extension mechanism was added.

Windows, Linux WSL and macOS each passed the above checks, string_method_tests.py
(58 spellings and 73 diagnostics), runtime_selection.py, stdlib_distribution.py,
private textcase dependency checks, Char4 rejection and frozen C and C++ clients.
Run run_phase9_compiler_probe.py with `--run-generated --positive tests/fixtures/phase96_build.meo`
for 930 compiler fault positions and resolver-free execution on each host.
run_runtime_cases.py covered phase96_build, phase96_templates, phase96_suspend,
phase96_join and phase96_scalar with 13, 21, 8, 40 and 23 positions. Replacement
hooks added seven. Each position passed single and persistent failure injection
(224 runs per host). WSL separately passed Clang ASan with leak detection and
UBSan at -O1 with MEO_RUNTIME_VALIDATE on build, templates, scalar and join.
Suspension ran with runtime accounting. utf8_streaming_tests.py also passed
the string primitive probe, split-scalar retry, weak expiry, rollback and
312 allocation positions twice on each host. The additional Windows
standard_package_tests.py sweep passed 14,622 compiler and package failures
and 252 revision mismatch failures with 52 handles before and after each
sweep. It also verified locked builds, dependency cycles and rollback.
No leaks were observed.

## Host measurements

Run check_scalar_bindings.py, check_template_bindings.py and check_join_binding.py
with `--compiler C43 --reference C39 --cc CLANG`. The harness copies each
matched installation into a temporary directory. Pairs show 39 / 43.
Allocations and output matched. Emission is the median of three warm samples.
Compile and link is one Clang -O2 observation. Some host checks ran concurrently.
Do not interpret single build timings as stable speedups.

| Host and fixture | Attempts | C bytes | Executable bytes | Emit ms | Compile and link ms |
|---|---:|---:|---:|---:|---:|
| Windows scalar |23|230269 / 237576|56320 / 75776|112.4 / 85.1|1307.7 / 1798.4|
| Windows float_formatting |161|262157 / 268052|68096 / 86528|113.7 / 122.1|1768.2 / 2619.8|
| Windows templates |21|209556 / 214090|52736 / 65536|74.3 / 74.3|1835.8 / 1927.7|
| Windows join |40|232704 / 237633|78336 / 78336|67.2 / 62.3|1693.9 / 2086.9|
| Windows list_join |173|264649 / 271205|94720 / 94208|101.0 / 130.7|1706.2 / 1931.3|
| WSL scalar |23|229797 / 237104|48664 / 69272|13.0 / 17.6|942.2 / 1416.2|
| WSL float_formatting |161|260345 / 266240|57864 / 78464|61.4 / 29.7|2601.0 / 1713.4|
| WSL templates |21|209648 / 214182|43792 / 56160|16.0 / 14.9|1178.3 / 1368.5|
| WSL join |40|232844 / 237773|72976 / 73408|12.3 / 15.3|1458.6 / 1672.8|
| WSL list_join |173|263437 / 269993|90352 / 86680|42.2 / 23.9|1560.6 / 1286.2|
| macOS scalar |23|231101 / 238408|54952 / 71560|5.8 / 7.4|180.9 / 236.2|
| macOS float_formatting |161|263921 / 269816|55928 / 72552|12.5 / 12.8|197.4 / 250.8|
| macOS templates |21|209908 / 214442|53656 / 53704|4.9 / 8.5|140.3 / 190.0|
| macOS join |40|233116 / 238045|70952 / 71288|4.9 / 8.1|233.5 / 287.6|
| macOS list_join |173|265741 / 272297|71976 / 88840|10.0 / 10.9|259.6 / 295.3|

The typed calls, scoped sinks and checked list view still cost generated
code versus 39. Compare the [fixed revision 42 templates](phase-9-builder.md#follow-up-measurements).
Revision 43 emits 79 fewer C bytes for this fixture on every host and keeps
the same executable sizes. The scalar and floating executables remain larger
than 39 on all hosts. Keep size and package discovery costs in the 9.10 audit.

The WSL runtime selection probe showed slow emission from the Windows mount.
Repeating phase96_templates with a fixed source and temporary output, moving
only each compiler and its sibling stdlib, gave warm medians of 428.0 / 13.4 ms
(mount / native filesystem) for the interpolation fix and 417.1 / 15.8 ms
for 43. Retain native staging for comparisons and track filesystem work in 9.8.

### Interpolation time

Run [profile_interpolation.py](../../../tests/harness/profile_interpolation.py)
with `--baseline C39 --previous ORIGINAL42 --compiler C43 --cc CLANG`.
Median microseconds per construction using the [same three workloads](phase-9-builder.md#construction-results).
Each cell lists tiny / ASCII / multibyte with embedded NUL.

| Host | Revision 39 | Original 42 | Revision 43 |
|---|---:|---:|---:|
| Windows |0.511 / 335.938 / 367.188|0.641 / 3625 / 5500|0.626 / 324.219 / 640.625|
| WSL |0.218 / 191.570 / 265.918|0.382 / 3534.125 / 6102|0.329 / 238.754 / 304.609|
| macOS |0.289 / 94.334 / 130.201|0.370 / 2247.656 / 2400.469|0.347 / 111.354 / 141.383|

The 1,024-step loops retain the major improvement over the original 42.
Tiny constructions still pay for scoped calls. Timing varies, particularly
on Windows. The replacement probe independently checks that whole forwarded
inputs avoid scans and changed, malformed or split spans still get validated.

A second Windows check compiled phase96_build with the fixed 42 and 43
compilers and ran the template driver in 42, 43, 43, 42 order. Medians of
ten batches per version were 441 / 445 microseconds for ASCII and 590 / 637
for multibyte. Multibyte ranges overlapped at 438 to 797 and 438 to 703
microseconds respectively. These samples do not establish parity. Track
the Windows variation and remaining gap to revision 39 in 9.10.
