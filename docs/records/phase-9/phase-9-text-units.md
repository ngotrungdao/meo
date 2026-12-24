# 9.6F — Grouped std.text declarations

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Install the compiler and standard library together at revision 44. Earlier
compilers expect a different declaration layout. V1 calls, interpolation
syntax, ownership rules and the public C ABI are unchanged.

## Where to edit

The [text module](../../../stdlib/text/src/text) now has 15 files, down from
59. Keep the entry in `text.vo4` and the UTF-8 buffer API in `api.vo4`.
The other files each cover one family of operations.

| Source stems | Declarations in order |
| --- | --- |
| search, transform, trim | 10, 4, 7 public wrappers |
| case, normalization | 8, 4 public wrappers |
| parse_integer, parse_float, parse_scalar | 16, 4, 4 public wrappers |
| format_integer, format_float, format_scalar | 8, 2, 2 private formatters |
| template, join | 5 private template operations and 1 synchronous list operation |

For example, [count](../../../stdlib/text/src/text/search.vo4) declares and
calls its native function directly. Keep each extern with its wrapper.
Map all 57 default methods to their file stems in `[source.string]` in
[default-bindings.toml](../../../stdlib/default-bindings.toml). The 58th
spelling in the compatibility suite is the core byteLength primitive.
Loading a file does not make its sibling helpers reachable.

For private roles, map the key in `[append]`, `[template]` or
`[string_list]` to a qualified source stem. Put the matching package
comment on its own line immediately above the typed extern, as in
[template.vo4](../../../stdlib/text/src/text/template.vo4). For example,
`// vo4:binding literal` distinguishes a literal span from a text span
with the same signature. Order and native symbol names can change.
These comments are package metadata and introduce no V1 syntax.
Keep the list view borrowed only for the synchronous join call.
Regenerate the embedded snapshot with `python scripts/embed_basic.py`
after editing the index or sources. Each shared body is embedded once.

## Lifetime and verification

The installed resolver parses and validates the index once per build graph.
It frees invalid parse results and releases the retained TOML result in
`package_free_graph`. Sources load on demand by stem. Checked private
declarations live in the compilation arena and their lookup state is
cleared by `compiler_reset_modules`.

On Windows x86-64, Linux WSL x86-64 and macOS arm64, the following passed.

- `string_method_tests.py --owned-trim`, direct count and parser tests,
  and `compare_phase95_diagnostics.py` against revision 43 covered 58
  spellings, 73 exact diagnostics and preservation of prior output.
- `check_default_bindings.py`, `check_text_boundary.py`, scalar, template
  and join checks covered reordered declarations, 19 renamed helpers,
  replacement, missing groups, sibling omission and restoration. Installed
  and resolver-free builds, embedded native selection, distribution
  rollback, runtime selection and frozen C/C++ clients passed.
- `run_phase9_compiler_probe.py --run-generated --positive tests/fixtures/phase96_build.vo4`
  exercised 961 compiler allocation failures. `run_runtime_cases.py`
  covered phase96_build, templates, scalar, join and suspend at 13, 21,
  23, 40 and 8 allocation positions respectively. With 7 additional
  template replacement positions, single and persistent failures gave
  224 runtime fault runs per host across those checks.

On Windows, `standard_package_tests.py` also passed 13,994 compiler and
package allocation failures and 252 revision mismatch failures. The
process handle count stayed at 52 in both sweeps.

Separate WSL ASan and UBSan runs with leak detection covered both the
compiler and generated programs for build, templates, scalar and join.
The instrumented compiler also passed package replacement and template
checks. No sanitizer errors or leaks were reported in these runs.

## Comparison

Run `python tests/harness/profile_text_units.py --cc CLANG --compilers C39 C43 C44`
with each compiler beside its matching library. Each cell lists revisions
39 / 43 / 44. Emission and execution include process startup and use
medians of six alternating emissions and five executions after warmup.
Compile and link time is one Clang C99 -O2 sample. Allocation probes run
separately. Temporary paths affect C sizes.

| Host and program | Emit ms | Compile + link ms | Run ms | C bytes | Executable bytes |
| --- | --- | --- | --- | --- | --- |
| Windows count | 46.28 / 42.89 / 46.92 | 1022.93 / 1077.09 / 1102.59 | 18.53 / 19.79 / 18.54 | 175059 / 174458 / 174465 | 31232 / 31232 / 31232 |
| Windows matrix | 262.43 / 136.94 / 105.34 | 10937.88 / 3293.75 / 3495.37 | 23.06 / 22.12 / 23.44 | 1222384 / 1225888 / 1225872 | 395264 / 399360 / 396288 |
| WSL count | 3.06 / 3.16 / 3.64 | 442.73 / 457.35 / 461.21 | 1.33 / 1.27 / 1.25 | 174711 / 174110 / 174117 | 22200 / 22200 / 22200 |
| WSL matrix | 29.68 / 35.54 / 20.33 | 2527.53 / 2659.89 / 2418.91 | 1.07 / 1.06 / 1.24 | 1211248 / 1214752 / 1214736 | 393896 / 397960 / 393864 |
| macOS count | 4.02 / 4.16 / 4.36 | 82.33 / 93.52 / 92.85 | 2.51 / 2.54 / 2.74 | 175335 / 174734 / 174741 | 35496 / 35496 / 35496 |
| macOS matrix | 14.58 / 16.51 / 10.22 | 460.43 / 499.70 / 499.96 | 2.76 / 2.82 / 2.79 | 1231216 / 1234720 / 1234704 | 383272 / 383208 / 383208 |

All revisions used zero allocation attempts for count and 62 for the
matrix. Relative to 43, matrix emission fell by 23% on Windows, 43% on
WSL and 38% on macOS. Count emission rose by 4.03, 0.48 and 0.20 ms
respectively. The Windows package fault sweep ran concurrently on the
same machine as the Windows and WSL timings. Treat these as observations,
especially the unusually long Windows revision 39 compile and link sample.
