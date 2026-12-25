# Phase 9.5 text and formatting migration

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## 9.5J final verification

Windows x64, Linux x64 under WSL and macOS arm64 used the retained
[9.1.1 reference](phase-9-baseline.md) at revision 30 and the 9.5I compiler
and distribution at revision 38. This verification changed tests and
documentation only. All reference pair manifests verified. The 79
candidate stdlib files matched the working sources on all three hosts.
The SHA-256 of their sorted manifest is
`b6523059196cefddb3f05885fc028062a94b41ad8df0e47b6b11d81afab2783a`.
It uses the 9.1 manifest format with paths relative to stdlib and excludes
the generated installation marker.

### Compatibility and release checks

- [Method matrix](../../../tests/fixtures/string_method_tests.py) with
  `--owned-trim` passed 58 isolated no-import spellings and the combined
  interaction program. [Diagnostic comparison](../../../tests/harness/compare_phase95_diagnostics.py)
  matched all 73 failures, including locations, against revision 30 and
  verified preservation of existing C output.
- [Unicode conformance](../../../tests/harness/run_unicode_conformance.py)
  passed 402,625 Unicode 17 checks per host and the exhaustive scalar
  lookup probe. Individual calls selected only the expected table families.
- [Source-only builds](../../../tests/harness/run_phase9_compiler_probe.py)
  with `--run-generated --positive` passed diagnostics and 1,014 compiler
  allocation failures for `phase95_format.meo` and 4,353 for
  `string_method_contract.meo` on each host. Both generated programs ran.
- The [9.5I replacement and restoration checks](#95i-verification)
  apply to these same binaries. Changing the count symbol required only
  package edits. Dead calls omitted the provider. Rejected metadata preserved
  the prior output. The compiler retains the intrinsic `byteLength`,
  string storage, checked argument evaluation, cleanup and the public ABI.
  The package owns the other 57 method bodies. Provider discovery and
  the remaining compiler integration for primitive formatting and list
  joining still have separate follow-up work.

### Allocation and failure comparison

Run [run_runtime_cases.py](../../../tests/harness/run_runtime_cases.py) with
`--compiler`, `--cc`, a separate `--scratch` directory per installation
and `--test-case` followed by the names below. The first twelve cases
ran against both revisions. The final four are now registered in the
runtime suite and ran against revision 38. Each row had the same result
on all three hosts.

| Fixture | Revision 30 | Revision 38 | Verification |
| --- | ---: | ---: | --- |
| unicode_extensions | 18 | 18 | Single and persistent |
| unicode_temporary_cleanup | 30 | 30 | Single and persistent |
| string_method_contract | 20 | 20 | Single and persistent |
| console_print | 120 | 120 | Single |
| char4_primitives | 327 | 327 | Single and persistent |
| integer_widths | 277 | 277 | Single and persistent |
| conversion_matrix | 270 | 270 | Single and persistent |
| conversion_parse_noalloc | 0 | 0 | No allocation |
| float_formatting | 161 | 161 | Single and persistent |
| string_search_and_transform | 353 | 353 | Single and persistent |
| string_repeat_fault | Pass | Pass | Expected failure |
| unicode_case_queries | 0 | 0 | No allocation |
| phase95_queries | — | 0 | No allocation |
| phase95_format | — | 8 | Single and persistent |
| phase95_qualified | — | 2 | Single and persistent |
| phase95_normalization_hash | — | 6 | Single and persistent |

Runtime probes reported no live storage on the tested paths. On WSL,
[run_phase95_sanitizers.py](../../../tests/harness/run_phase95_sanitizers.py)
used the compiler built by `build_phase9_asan_compiler.py` and Clang.
AddressSanitizer and leak detection covered the compiler and six generated
programs. UndefinedBehaviorSanitizer also covered generated C. The four
new runtime entries, string contract and Unicode temporary cleanup passed.
Sanitizer runs were separate from performance measurements.

### Build and runtime costs

Run [runtime_selection.py](../../../tests/harness/runtime_selection.py) with
`--compiler`, `--cc` and `--save-c`, adding `--baseline` for revision 30.
The table shows revision 30 → 38. Emission is the median of runs two
through six. Compile/link is one Clang C99 build at `-O2`. Sizes are in
bytes. Allocation counts came from separate instrumented programs.
Generated C was retained under `tiny/phase9/9.5j/<host>` on Windows and
WSL and `~/meo-baselines/9.5j` on macOS, in the reference and candidate
emitted directories. Timings include process startup and vary with load.

| Host | Program | Allocations both | C bytes | Executable bytes | Emit ms | Compile/link ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Windows | minimal | 0 | 169746 → 170083 | 28672 → 28672 | 34.99 → 42.65 | 869.24 → 1355.30 |
| Windows | list | 11 | 212187 → 212525 | 46592 → 46592 | 53.30 → 97.29 | 1086.88 → 2098.97 |
| Windows | case | 12 | 336856 → 342059 | 66048 → 67584 | 53.23 → 71.82 | 1118.77 → 1416.66 |
| Windows | task | 14 | 240138 → 240476 | 60928 → 60928 | 52.13 → 63.29 | 1264.60 → 1387.02 |
| WSL | minimal | 0 | 169630 → 169967 | 22240 → 22240 | 23.50 → 25.36 | 1291.34 → 538.15 |
| WSL | list | 11 | 212135 → 212473 | 36048 → 36048 | 259.55 → 1040.54 | 576.95 → 572.38 |
| WSL | case | 12 | 336804 → 342015 | 56432 → 56568 | 281.73 → 950.82 | 648.80 → 678.61 |
| WSL | task | 14 | 239854 → 240192 | 54488 → 54488 | 258.84 → 898.97 | 773.78 → 837.81 |
| macOS | minimal | 0 | 169838 → 170175 | 35432 → 35432 | 2.88 → 3.61 | 71.53 → 74.25 |
| macOS | list | 11 | 211831 → 211977 | 37432 → 37432 | 5.99 → 7.91 | 125.32 → 125.95 |
| macOS | case | 12 | 336500 → 341431 | 70360 → 70584 | 5.94 → 8.16 | 133.41 → 144.37 |
| macOS | task | 14 | 239966 → 240112 | 57000 → 57000 | 5.87 → 8.12 | 176.70 → 177.63 |

Compiler sizes were 1,465,344 → 1,498,624 bytes on Windows,
1,325,592 → 1,358,800 on WSL and 1,351,720 → 1,386,216 on macOS.
Only the case workload grew in executable size among these four programs.

### WSL filesystem control

The main comparison used installations under `/mnt/c`. Copying each
compiler and its sibling stdlib together to separate directories under
Linux `/tmp` and repeating the same benchmark gave these emission medians.

| Program | Revision 30 ms | Revision 38 ms |
| --- | ---: | ---: |
| minimal | 3.82 | 2.47 |
| list | 8.14 | 20.98 |
| case | 9.31 | 17.63 |
| task | 9.66 | 19.89 |

Installation location substantially affected both builds. A gap remains
for programs using packages even on the native filesystem. Allocation
counts and executable sizes stayed constant. Generated C includes source
paths and changed size with the installation path. Profile package lookup
and source loading in 9.8 before attributing the difference to one cause.

### Count throughput

[measure_direct_count.py](../../../tests/harness/measure_direct_count.py)
used `--baseline` revision 30, `--before` revision 32 and `--compiler`
revision 38 with each matching distribution. Each invocation takes the
median of five process runs of 500,000 calls on a heap-backed string.
The table reports the median of three such invocations in milliseconds.
Every measured program allocated once. All checked the result on every call.

| Host | Revision 30 | Revision 32 | Revision 38 | Revision 38 C / executable bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows | 42.62 | 42.43 | 49.92 | 185677 / 37888 |
| WSL | 13.51 | 13.30 | 20.26 | 185461 / 27176 |
| macOS | 9.60 | 6.97 | 17.16 | 185701 / 36552 |

The short count loop remains slower than revision 30 by about 17%,
50% and 79% respectively. The host and startup costs are visible in
the spread. Windows reference medians ranged from 29.89 to 44.31 ms.
Keep this workload in 9.10 and preserve trace capture, cancellation and
cleanup when investigating further inlining. No timing threshold was
specified for 9.5J. The measurements establish a remaining cost.

## Revision 38 declaration-only method bindings

The [distribution index](../../../stdlib/default-bindings.toml) contains
version and revision fields, canonical providers in `[default.string]`
and shared declaration stems in `[source.string]`. The installed loader
and snapshot generator reject the obsolete native section, even if empty.
Install the compiler and distribution together.

For `s.count(part)`, the [resolver](../../../compiler/src/sema/sema_expressions.c)
selects the public [Meo function](../../../stdlib/text/src/text/search.meo).
The function declares its C extern and calls it with borrowed inputs.
Only reachable externs request native sources through package manifests.
Changing the C symbol requires changes to the package alone. The compiler
retains signature checks, positional argument rules, receiver evaluation
and ownership. A resolved call caches the declaration and result type.
Specialization reads the parameter list directly. The only intrinsic
string method is `byteLength`, which also works without an installed library.

The removed redirect mechanism was specific to method calls. The shared
UTF-8 view, output sink, native dependency selector, list joining and
primitive formatting still have callers. The restriction on newly added
pilot declarations remains in place pending general effect analysis.

### 9.5I verification

Windows, Linux WSL and macOS passed the following checks.

- The installed loader rejected empty and populated legacy tables and
  preserved prior C output. Missing declarations, missing private helpers,
  dead calls without stdlib, replacement and restoration passed.
- [Matched distribution comparison](../../../tests/harness/compare_phase9_resolution.py)
  with `--matched-stdlib` used each compiler's own installation at the
  same temporary path. Six C outputs and 73 diagnostics matched revision
  37 byte for byte. The method matrix passed all 58 spellings.
- The five direct suites covered count, nine other scalar methods, eleven
  transformations, 24 parser spellings and 12 Unicode methods. WSL ran
  these with AddressSanitizer. The transformation and Unicode suites
  passed 34 and 50 allocation sites respectively in both fault modes.
  Runtime selection retained 0, 11, 12 and 14 allocation attempts for
  minimal, list, case and task programs.
- The resolver-free compiler cleanup probe passed 2,177 injected failures
  on the standard fixture and 660 on the normalization and hashing fixture
  per host. Both generated programs ran successfully. A separate WSL
  compiler build with AddressSanitizer and leak detection passed invalid
  declarations, private dependency selection and package replacement.

## Revision 37 Unicode methods

Deploy the compiler and stdlib together. All 57 package methods now
execute Meo bodies. Only `byteLength` remains intrinsic. The legacy
`[native.string]` table is empty. Removing its schema and the remaining
redirect code is 9.5I.

For example, [normalizeNFC](../../../stdlib/text/src/text/normalization.meo)
declares and calls `meo_text_nfc` directly. The private
[normalizer](../../../stdlib/text/native/unicode/normalization.h) counts the
decomposed scalars, requests two uint32 slots per scalar from the sink
and writes the result separately. Empty input needs no scratch. The
[scalar writer](../../../stdlib/text/native/unicode/output.h) encodes into four
local bytes and checks every append. A failed append stops conversion.
The sink owns temporary storage and publishes only a checked result.

The other output externs retain scalar title mapping, context-sensitive
sigma, explicit locale rules and Unicode word boundaries. Folding returns
a Boolean using two bounded cursors. Exact equality and hashing remain
byte-based. No new public C ABI symbol or language syntax is required.

For installed builds the driver looks up each live inline helper in
the provider's native selection rules and its direct dependencies.
The compiler includes each selected private provider once. Source-only
builds use the ordered sources and selection rules generated from the
package manifests. No case feature bit, normalization workspace argument
or per-method Unicode dispatch remains in the compiler.

### 9.5H verification

Windows, Linux WSL and macOS each passed the following checks.

- [Unicode conformance](../../../tests/harness/run_unicode_conformance.py)
  ran 402,625 Unicode 17 normalization and word boundary checks, the
  scalar mapping probe and individual table selection checks. The
  fold-only probe uses its own bounded output buffer so it can exercise
  mappings without enabling managed output in a query-only program.
- [Direct Unicode tests](../../../tests/fixtures/direct_unicode_tests.py)
  verified all 12 methods and qualified calls, replacement bodies and
  omission of all three table families after replacement. The large
  expansion and scratch test passed 50 single and 50 persistent faults.
  WSL also ran this fixture with AddressSanitizer.
- Runtime validation passed `unicode_extensions` (18 fault positions),
  `unicode_temporary_cleanup` (30), `string_method_contract` (20),
  `unicode_case` (241) and `unicode_case_queries` (zero allocations).
  Each counted position was tested once and persistently.
- All 58 method checks and 73 byte-identical diagnostics against revision
  36 passed. The private dependency probe rejected a missing helper
  without replacing prior output and verified restoration. Runtime
  selection retained 0, 11, 12 and 14 allocation attempts for minimal,
  list, case and task programs respectively.
- The compiler cleanup probe ran generated C after 2,181 injected failures
  on the default fixture and 661 on the normalization and exact set-key
  fixture. Both used the embedded provider.

## Revision 36 string parsing

Install compiler and stdlib together. The [index](../../../stdlib/default-bindings.toml)
maps 24 methods to six shared Meo units through `[source.string]`. Each
value is a source filename stem restricted to ASCII identifiers. The
installed resolver checks containment and the embedded snapshot stores
each shared unit once. An explicit import and a default call can reuse
one declaration. Only 12 Unicode operations still use native redirects.

For example, [parseInt8](../../../stdlib/text/src/text/parse_integer.meo)
calls the ordinary `tryParseInt8` function. Its extern borrows UTF-8
bytes and writes a `c_inout uint8` success flag. The wrapper returns
null on failure and uses `tryToInt8()` on success. The strict function
uses `?? throw ConversionError()`. The other signed widths and unsigned
widths through 32 use the same signed decoder. The full unsigned range,
both float widths, Boolean and Char4 have independent extern declarations.
A zero result alone never signals failure. No public ABI extension was needed.

The compiler unpacks nullable storage for ordinary default calls. It
recognizes the exception constructor on a direct coalescing throw for
flow analysis. A private C entry takes the method path and line for this
wrapper shape. The ordinary entry retains the function signature for
qualified calls and callable values. Scalar adapters with a single
read-only receiver can borrow through the guarded native call. Other
bodies retain normal ownership handling.

### 9.5G verification

Windows, Linux WSL and macOS passed the following checks.

- [Direct parser tests](../../../tests/fixtures/direct_parser_tests.py)
  exercised all 24 spellings as methods and qualified calls, changed a
  shared package body without rebuilding the compiler and rejected an
  invalid source stem without overwriting output. The uncaught multiline
  method failure matched revision 35 byte for byte. The owned input case
  allocated once for `repeat` and passed both fault modes. WSL also ran
  this test with AddressSanitizer.
- The 58-method matrix, 73 exact diagnostic and output comparisons against
  revision 35, ordinary package replacement and restoration, Char4 UTF-8
  probe and runtime selection passed. The compiler cleanup probe recovered
  from 2,181 injected failures per host and ran resolver-free generated C.
- The eight runtime cases were `string_method_contract`, `integer_widths`,
  `integer_width_matrix`, `char4_primitives`, `numeric_conversions`,
  `numeric_conversion_temporary`, `conversion_matrix` and
  `conversion_parse_noalloc`. The conversion matrix passed 270 single and
  270 persistent failures per host. The allocation-free case stayed at zero.

## Revision 35 string transformations

Deploy the compiler and stdlib together. The 11 transformation wrappers
now declare synchronous `c_out string` externs. Both method syntax and
qualified calls execute those bodies. The default index contains 36
native redirects for parsers and Unicode operations. The compiler no
longer recognizes a trim helper or emits a private `MeoTextResult`.

- `slice` advances by Unicode scalars. Invalid bounds retain their fatal diagnostic.
- `trim` and `trimSpace` share the whitespace algorithm through a package
  C alias. Prefix and suffix removal match exact bytes once. The three
  character-set trims decode scalars.
- `replace` and `replaceAll` share nonoverlapping search. Empty matches
  advance one scalar. A failed append stops further work and returns to
  the sink's checked publication path.
- `repeat` checks the total byte count and reserves once. Bounded batching
  avoids exposing managed output bytes to C. Negative counts retain the
  original diagnostic.

The compiler retains the synthetic receiver in its build arena because
suspension analysis reads bound arguments after lowering. A stack copy
previously became invalid there. The macOS AddressSanitizer compiler
reproduced the failure in the interaction program and passed after the
fix. Managed results are tracked after argument cleanup, with a single
owner and independent output. Embedded sources need the public sink
declaration even when a scalar call selects the entire operations header.

### Collection adapter audit

Before [9.6C](#96c-string-list-joining), `List<string>.join` called `meo_text_join` in `stdlib/text/native/utilities.h`.
It shares no migrated operation function. The compiler still evaluates
the separator, revalidates a weak receiver, borrows the list storage and
tracks the output. The original scalar sink could not accept that list
storage. Revision 42 replaced this adapter with a checked borrow. The list fixture exercises list replacement
and clearing during separator evaluation.

### Transformation verification

Windows, Linux WSL and macOS passed 58 methods, 73 diagnostics, the
[11-body replacement test](../../../tests/fixtures/direct_transform_tests.py),
trim ownership, package replacement and restoration, throwing arguments,
atomic and finally flow, and resolver-free execution with 723 compiler
allocation failures. The transformation fixture swept 34 allocation
positions in single and persistent modes. WSL ran it under AddressSanitizer.
The runtime suite also checked the string contract, list join, string
operations, search and transformation, slice, four invalid bounds and
negative repeat. Runtime selection retained 0, 11, 12 and 14 attempts
for minimal, list, case and task. Clang reported unused expressions in
generated test programs. No live allocations were reported.

## Revision 34 scalar and search methods

Install the compiler and standard library together. Phase 9.5E removes
nine entries from `[native.string]`. All ten search and scalar methods
including `count` now use the default Meo declaration and an explicit
package extern. The 47 remaining redirects cover 11 transformations,
24 parsers and 12 case and normalization methods.

| Meo methods | Result | Dependencies used by the C implementation |
| --- | --- | --- |
| `contains` | bool | Bounded byte search |
| `containsRune`, `containsAny` | bool | UTF-8 decoding, with rune lookup shared by both |
| `startsWith`, `endsWith` | bool | Length checks and byte comparison |
| `indexOf`, `lastIndexOf` | int64 | Count scalars before the match |
| `compare` | int64 | Exact byte order and length |
| `codePointCount` | int64 | UTF-8 decoding |

The package uses C `_Bool` for Meo Boolean externs. Automatic blocks in
[operations.h](../../../stdlib/text/native/operations.h) select each live
function and its transitive dependencies. The installed package matrix
checks the exact scalar helper set for each isolated call. An embedded
host still selects the containing header.

The positional forwarding proof now permits int64 values alongside
borrowed strings, with a string first. The integer follows ordinary
argument evaluation. A single direct return has no stores or escaping
captures. Caller storage lives through the call. A managed result still
has its own tracked output and workspace, and only scalar results qualify
for the trace-only frame. The sink fixture now needs 15 allocations
instead of 17 because forwarding avoids two input copies.

The [scalar fixture](../../../tests/fixtures/direct_scalar_tests.py) uses a
heap-backed multibyte receiver, invalid rune values, empty needles and
missing matches. It replaces all nine Meo bodies in a disposable install
and checks both method syntax and qualified calls with the same compiler.
Its only allocation constructs the receiver. The WSL AddressSanitizer
run includes single and persistent failure at that allocation.

Windows, Linux WSL and macOS passed the 58-method matrix, 73 exact
diagnostics, qualified calls and replacement controls, installed declaration
failures with output preservation, missing-library controls and resolver-free
C execution with 677 compiler allocation failures. Runtime selection retained
0, 11, 12 and 14 allocation attempts for minimal, list, case and task.
Clang reported unused expression warnings in generated test programs.
The count and sink fixtures passed single and persistent failures at 10
and 15 sites respectively. The sink replay covered heap-backed assignment
rollback, self-replacement, overlong UTF-8 and encoded surrogates. WSL
also ran the scalar and sink fixtures under AddressSanitizer. No live
allocations were reported.

## Revision 33 direct count binding

The revision 32 inventory contained 58 spellings. The intrinsic
`byteLength` reads storage metadata. Of 57 package declarations, 56
called their own spelling on the receiver and `trimSpace` called `trim`.
At revision 33 the [index audit](../../../tests/harness/check_default_bindings.py)
allowed 55 remaining self-calls and the alias to use redirects.
The [method matrix](../../../tests/fixtures/string_method_tests.py) records
each spelling, result, required helper and unrelated helper exclusions.

| Family | Spellings | Remaining work at revision 33 |
| --- | ---: | --- |
| Core byte length | 1 | Retain storage query |
| Search, comparison and scalar counts | 10 | Direct count complete, nine scalar wrappers remain |
| Slice, trim, replace and repeat | 11 | Generalize tracked output sinks |
| Strict and nullable parsing | 24 | Move presence, checked narrowing and conversion error decisions into the package |
| Case and normalization | 12 | Move workspace and private dependency selection into the package |

The [wrapper](../../../stdlib/text/src/text/search.meo) explicitly declares
and calls the C function. The default index selects its Meo declaration.
The source-only snapshot embeds that declaration. During migration the
C emitter combines reachable inline externs from the text provider with
legacy helper requests before selecting headers. This avoids duplicate
definitions and header guards hiding one set of operations. The remaining
redirects still pass through `compiler_default_string_binding`,
`resolve_string_call` and `emit_c_lower_string_method`. The latter handles
output slots, scratch storage and parser success. Formatting and joining
also used the text adapter. [9.6E](phase-9-text-boundary.md) removed the old bridge.

Scalar `c_in string` follows the [native contract](../../language/native-packages.md).
A plain local can lend its bytes. Other operands use tracked temporaries
evaluated in source order. A wrapper with only an unsafe return of an
atomic-safe extern and matching positional string parameters can borrow on
both sides of the wrapper. Other bodies retain normal value semantics.
The compiler recognizes this shape independently of method or C names.

### Revision 33 verification

Windows, Linux WSL and macOS each passed 58 methods and 73 diagnostics,
the resolver-free generated program and 677 compiler allocation failures.
[Direct count tests](../../../tests/fixtures/direct_count_tests.py) verified
both call forms, a constant replacement, a renamed C symbol, rejection of
a wrong native argument, dead helper omission and a separate package.
Empty, multibyte and embedded NUL cases passed. Ordered calls and a
throwing argument passed with ten allocation sites injected once and
persistently per host. WSL also passed the instrumented C probes with
AddressSanitizer. No leak was reported in those runs.

### Count measurements

[measure_direct_count.py](../../../tests/harness/measure_direct_count.py)
runs 500,000 calls on a heap string, with Clang at `-O2` and allocation
accounting enabled. Each pair shows revision 32 then 33. Times are
medians of five process runs including startup on shared hosts.

| Host | C bytes | Executable bytes | Attempts | Elapsed ms |
| --- | ---: | ---: | ---: | ---: |
| Windows | 184744 → 187303 | 34304 → 35840 | 1 → 1 | 43.13 → 85.97 |
| Linux WSL | 183808 → 186375 | 22768 → 27040 | 1 → 1 | 12.22 → 45.24 |
| macOS | 184224 → 186703 | 35944 → 36184 | 1 → 1 | 10.54 → 95.38 |

The sole allocation constructs the input. These measurements preceded
the forwarding optimization below.

### Forwarding performance follow-up

In a successful disposable workload, removing the wrapper's setjmp alone
changed macOS from 95.47 to 16.53 ms, WSL from 33.32 to 29.99 ms and
Windows from 60.82 to 59.93 ms. On WSL, encouraging inlining of both
calls then reduced a 30.77 ms sample to 14.17 ms. Either change to
inlining alone left the median near 30 ms.

The compiler recognizes the existing positional, all-string forwarding
body only for this optimization and further restricts it to integer and
Boolean results. It keeps the Meo function, source line, task checks and
cleanup boundary. The runtime pops a trace-only frame after cleanup and
forwards a pending exception or control unwind without jumping into an
uninitialized buffer. Atomic safety alone does not imply that a call
cannot fail. Optimized Clang and GCC builds request inlining. The C
helper in std.text uses standard static inline linkage. The public ABI
and revision 33 package contract are unchanged.

Run `tests/harness/measure_direct_count.py` with `--baseline` pointing to
revision 32, `--before` to the original revision 33, `--compiler` to the
optimized revision 33 and `--cc` to Clang. These are fresh five-run
medians in ms for the same 500,000 calls, including process startup.

| Host | Revision 32 | Original wrapper | Optimized wrapper | Optimized C / executable bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows | 27.30 | 64.17 | 42.43 | 187519 / 35840 |
| Linux WSL | 11.29 | 33.36 | 14.21 | 186591 / 27040 |
| macOS | 10.68 | 95.67 | 16.27 | 186919 / 36200 |

All nine runs allocated once per process. This short-string benchmark
still costs 26–55% more than the original redirect. It does not predict
application throughput. Keep the trace and cleanup guarantees when
evaluating further changes.

The direct binding fixture forces a failure inside the optimized native
call, checks the live wrapper name and line, catches the failure in Meo
and calls count again. Windows, WSL and macOS passed this probe and the
ten-site single and persistent allocation sweep. All three hosts passed
58 methods, 73 diagnostics and coroutine lifecycle checks covering
cancellation, fatal unwind and emergency containment. WSL also passed
the direct count AddressSanitizer run.

### Managed output verification

9.5D adds a general synchronous result convention to the compiler.
Revision 33 remains the package baseline. The new syntax requires an
updated compiler. No existing standard method needs the new convention
yet. At this stage 56 redirects remained.

The [sink fixture](../../../tests/fixtures/string_sink_tests.py) builds a
standalone writer package, checks a shared native file with only a scalar
entry reachable and links a separate translation unit against the public
header. A dead wrapper omits the runtime helpers. Unsafe access, wrong
argument types and mutable input slots are rejected.

Windows, Linux WSL and macOS passed the output and scratch tests.
Each host injected one failure and persistent failures at all 17 allocation
sites. Tests covered preservation of an existing prefix, empty output,
split UTF-8, NUL, invalid input ranges, malformed final bytes, scratch
growth, size overflow, assignment rollback and a throwing later argument.
WSL ran the instrumented programs under AddressSanitizer. The allocation
probes reported no live storage at exit. All three hosts passed the 58
string methods, 73 diagnostics, direct count and its ten-site fault sweep.

## Revision 32 boundary and installation

Revision 32 binds all 57 non-intrinsic V1 string method spellings through
`stdlib/default-bindings.toml` to public, typed `std.text` functions. The
compiler's string operation table now contains only `byteLength`, whose
constant-time storage query is a core primitive. The generated source-only
snapshot gets names, signatures, native helper names and case dependency
classes from the same package declarations and manifests. An installed
declaration is checked against that snapshot; removing its binding is an
error, while a resolver-free build retains the V1 compatibility declaration.
One build-scoped cache holds validated binding targets for all methods and is
released with the compiler arena. There is no `contains`-specific cache.

The algorithms and Unicode policy remain in `stdlib/text` and its private
`textcase` dependency. Native helpers receive counted UTF-8 spans and
synchronously borrowed arguments. String-producing helpers write into one
compiler-tracked output slot; normalization also gets tracked scratch storage.
Boolean and Char4 formatting now use package helpers alongside the existing
integer and floating-point formatters. Scalar `toString` and interpolation
share these formatters, evaluate operands once in source order, and keep the
core `null` spelling. Strict parsing still uses compiler-checked narrowing and
throws `ConversionError` at the original call location. None of these paths
adds a public C ABI symbol.

The installed graph checks native helpers declared by `std.text` or a direct
dependency, including private `textcase`. Its native selector includes only
the files and tables requested by live helpers. A missing declared helper or
installed default method fails before replacing the prior C output.

This completes the Phase 9.5 method and formatter migration. The compiler
still owns string storage, UTF-8 validation, value copying, typed argument
evaluation, checked narrowing, exception locations and the native calling
bridge. The text-specific package loading bridge and embedded source
generation are scheduled for generalization in 9.8 and removal of redundant
paths in 9.10; they are not string algorithms or public library policy.

## Verification against 9.1

Windows, Linux WSL and macOS used matched revision-32 compiler and standard
library installations. The revision-30 9.1.1 pairs were retained and run
against the same runtime fixtures. Each host passed the same number of
allocation attempts and single and persistent failure positions:

| Fixture | 9.1.1 | 9.5 |
| --- | ---: | ---: |
| `unicode_extensions` | 18 | 18 |
| `unicode_temporary_cleanup` | 30 | 30 |
| `string_method_contract` | 20 | 20 |
| `console_print` | 120 | 120 |
| `conversion_parse_noalloc` | 0 | 0 |
| `float_formatting` | 161 | 161 |
| `string_search_and_transform` | 353 | 353 |
| `integer_widths` | 277 | 277 |
| `conversion_matrix` | 270 | 270 |

`string_repeat_fault` retained its failure result. The 58-method no-import
matrix, including intrinsic `byteLength`, passed with 73 rejections on all
three hosts. `compare_phase95_diagnostics.py` matched all 73 diagnostics and
source locations exactly against the retained revision-30 pair and verified
that failed builds preserved prior C output.
The `integer_widths` harness previously stopped after 64 positions on both
the 9.1 and 9.5 compilers. It now uses the measured count and sweeps all 277
positions. `char4_primitives` passed 327 positions and Unicode case queries
remained allocation-free on the final candidate on all three hosts.

`phase95_queries.meo` covered Unicode scalar indices, empty patterns,
nonoverlapping counts and comparison order. `phase95_format.meo` covered
Boolean, Char4, numeric and null formatting plus operand order. The qualified
`std.text` fixture exercised query-independent parsing, case conversion and
replacement without recursive formatter or wrapper calls. Source-only
generation compiled and ran the formatting and string contract fixtures on
all three hosts; the latter survived 2,336 injected compiler allocation
failures with no live arena allocations. The formatter fixture survived 814.

`run_unicode_conformance.py` passed 402,625 Unicode 17 normalization and
word-boundary checks per host, as well as the scalar lookup probe. Single
method selection omitted unused word and normalization tables.
`phase95_normalization_hash.meo` verified that canonically equivalent but
byte-distinct strings remain distinct set keys until normalization is called.
`check_phase95_private_dependency.py` rejected a missing private helper and
a missing installed default method without changing prior C output, then
passed after restoration. `runtime_selection.py` retained allocation counts
0, 11, 12 and 14 for minimal, list, case and task programs on each host.
The installed `contains` declaration rejection and ordinary method
replacement controls also passed with the revision-32 index on all three
hosts.

The counted runtime probes found no live allocations under any injected
single or persistent failure. On WSL, the final compiler and representative
generated formatting, query, string contract and Unicode cleanup programs
passed AddressSanitizer and LeakSanitizer with leak detection enabled.

## 9.6A typed scalar formatting

9.6A used matched revision 40. The retained revision 39
builds live under `tiny/phase9/9.6/{windows,linux}` and
`meo-baselines/9.6` on macOS. The shared source archive SHA-256 is
`59d1f8f8eae9b637973cc15284e522e3c14a3ddce2ea5195b3877da8696e4c25`.
The retained compiler SHA-256 values are

| Host | Revision 39 compiler |
| --- | --- |
| Windows | `64f2fa5e30862c6f4b7a6090d325d59d8c7df68643223e38c6179373cf48a601` |
| Linux WSL | `00147cb5ef2c111c4beff7eb270f7c6bfd6b047a5290bcb64a0dd6ed2759ac24` |
| macOS | `ae82d963fdcb914bcfb92cbb9227a5ce372c93698581a4cb1b5f702b8406c4bb` |

### Binding and ownership

Before [9.6F](phase-9-text-units.md), the [append table](../../../stdlib/default-bindings.toml)
mapped each scalar to a private declaration unit in `std.text`.
Each unit contained one synchronous
`extern "C" atomic_safe c_out string` declaration with an exact by-value input.
The declaration owns the native name. No new public method, syntax or C ABI
is required. Regenerate the embedded snapshot with `scripts/embed_basic.py`
after changing the table or declarations.

| Receiver | Declaration stem | Package behavior |
| --- | --- | --- |
| int8, int16, int32, int64 | formatInt8 through formatInt64 | Widen signed values to int64 and form the magnitude with unsigned subtraction |
| uint8, uint16, uint32, uint64 | formatUint8 through formatUint64 | Widen to uint64 without a signed intermediate |
| float32, float64 | formatFloat32, formatFloat64 | Preserve source precision, using 9 or 17 significant digits under the [V1 rules](../../language/syntax.md) |
| bool | formatBool | C `_Bool` input and lowercase output |
| char4 | formatChar4 | Append the counted UTF-8 scalar, including U+0000 |

String methods and scalar `toString()` share receiver-aware declaration
lookup, call validation and reachability. The source receiver is evaluated
once. [Scalar lowering](../../../compiler/src/lowering/emit_c_methods.c)
tracks a new owned string. [Template lowering](../../../compiler/src/lowering/emit_c_strings.c)
uses the existing destination. Both call `emit_c_append_value`.
`std.console.print` writes an interpolated line and retains console I/O
responsibility. 9.6C retired the last use of `emit_c_text_helper`.
9.6B covers literal assembly and null rendering.

The [sink](../../../runtime/memory/string_sink_runtime.h) borrows the output
for one call. Track scratch before native entry and release it at the
cleanup boundary, including on failure. Validate only the newly appended
suffix so successive scalars do not rescan a growing prefix. The checked
signature excludes callbacks, borrowed receivers and suspension. Native
providers must obey the existing [synchronous lifetime contract](../../../compiler/include/meo_string_sink.h)
and never retain the context or its buffers. Raw C remains a trust boundary.

### Revision 40 verification

The [scalar harness](../../../tests/harness/check_scalar_bindings.py) copied
both installations into a common temporary filesystem on each host. Each
cell gives revision 39 / 40. Emission is the median of three runs after
warmup. Compile and link time is a single Clang C99 -O2 sample. Treat
timings as observations, especially when comparing different hosts.
Program output and allocation attempts were identical within every pair.

| Host and fixture | C bytes | Executable bytes | Emit ms | Compile/link ms | Attempts |
| --- | --- | --- | --- | --- | --- |
| Windows scalar | 230269 / 235380 | 56320 / 67584 | 47.0 / 59.6 | 1189.0 / 1332.9 | 23 |
| Windows float | 262157 / 264928 | 68096 / 76288 | 82.9 / 83.9 | 1342.6 / 1460.3 | 161 |
| Windows join | 264649 / 265082 | 94720 / 95232 | 73.3 / 77.6 | 1545.6 / 1577.1 | 173 |
| WSL scalar | 229797 / 234908 | 48664 / 61080 | 14.7 / 14.5 | 832.6 / 1004.5 | 23 |
| WSL float | 260345 / 263116 | 57864 / 66176 | 22.4 / 23.3 | 1010.4 / 1131.8 | 161 |
| WSL join | 263437 / 263870 | 90352 / 90392 | 24.0 / 21.6 | 1496.8 / 1462.4 | 173 |
| macOS scalar | 231101 / 236212 | 54952 / 55096 | 5.6 / 6.9 | 178.7 / 217.7 | 23 |
| macOS float | 263921 / 266692 | 55928 / 72584 | 9.0 / 11.7 | 197.0 / 229.2 | 161 |
| macOS join | 265741 / 266174 | 71976 / 72024 | 10.1 / 10.5 | 259.5 / 260.7 | 173 |

Sharing the scoped call reduced the scalar fixture's extra emitted C from
16,062 to 5,111 bytes. The checked sink still increases binary size and
scalar compile/link time. Recheck these costs and measure repeated execution
in 9.6D. These build measurements do not establish runtime throughput.

Use the matched compiler and host Clang with `--compiler` and `--cc` where
supported. Windows used the bundled Clang, WSL and macOS used
`/usr/bin/clang`. All three passed the following suites.

- `tests/harness/check_scalar_bindings.py --reference <revision-39-compiler>`
  checked all widths, rounding modes, console output, dead helper omission,
  four invalid calls, ten malformed package contracts, output preservation
  and restoration. Renaming the private int64 symbol inside the package
  changed both call paths with the original compiler binary.
- `tests/fixtures/string_method_tests.py --owned-trim` covered 58 methods
  and interactions. `tests/harness/compare_phase95_diagnostics.py --reference <39> --candidate <40>`
  matched 73 rejections and preserved prior output.
  `direct_parser_tests.py` checked 24 parser spellings.
- `run_runtime_cases.py --test-case phase96_scalar phase95_format char4_primitives integer_widths list_join conversion_parse_noalloc float_formatting`
  passed 23, 8, 327, 277, 173, 0 and 161 positions respectively, both
  single and persistent. No live allocations were reported.
- `run_phase9_compiler_probe.py --run-generated --positive tests/fixtures/phase96_scalar.meo`
  passed diagnostics, 2,594 compiler allocation failures and resolver-free
  execution. The compiler probe injects individual failures. Persistent
  injection is covered by the generated runtime tests.
- `runtime_selection.py`, `check_phase9_package_replacement.py`,
  `check_phase9_fallback.py`, `embedded_native_tests.py` and
  `stdlib_distribution.py` checked selection, replacement, isolation,
  embedded providers and publication rollback. Use a distinct installation
  directory for the distribution comparison.

WSL additionally ran `build_phase9_asan_compiler.py` followed by
`run_phase95_sanitizers.py`. The instrumented compiler and seven generated
programs passed with leak detection enabled. Generated code also used UBSan.

## 9.6B package template assembly

9.6B used matched revision 41. The private template table
in [default-bindings.toml](../../../stdlib/default-bindings.toml) selects
[declarations](../../../stdlib/text/src/text/template.meo) for five
operations. They are independent of source method lookup. The installed
loader and embedded snapshot use the same roles. Regenerate with
`scripts/embed_basic.py` after changing declarations or metadata.

| Role | Input | V1 policy in [template.h](../../../stdlib/text/native/template.h) |
| --- | --- | --- |
| start | None | Begin with empty output and defer allocation |
| literal | Borrowed text | Append decoded literal bytes |
| text | Borrowed text | Append counted bytes, including embedded zero |
| null | None | Append the four bytes of `null` for absent values and explicit null |
| finish | None | Leave the completed output in place without a copy |

Typed scalar segments use the revision 40 append declarations. Each operation
has one synchronous `atomic_safe c_out string` sink. The compiler tracks
one output owner before evaluating substitutions. It stages expressions once
in source order, including any that suspend, before invoking start. A throw
or cancellation unwinds staged values and skips later substitutions and
assembly. A nested call returning a template completes its own assembly as
part of evaluating that expression. Directly nesting backtick literals was
rejected by revision 40 and the [V1 grammar](../../language/syntax.md#string-interpolation)
is unchanged.

Every package call borrows the destination for that call only. The sink
tracks scratch separately, checks failure and the appended UTF-8 suffix,
and ends the borrow before the next call. The [9.6D follow-up](phase-9-builder.md#interpolation-follow-up)
reuses the validity of whole immutable inputs forwarded at the checked
boundary. Every other newly produced byte still requires validation.
Only a successful finish publishes
the result. The compiler keeps grammar, expression typing, the presence
branch, storage ownership and cleanup. Native providers must honor the
synchronous C contract. No public ABI changes were needed.

### Revision 41 verification

The [template harness](../../../tests/harness/check_template_bindings.py)
compares matched revision 40 / 41 installations on the same temporary
filesystem. Each pair used identical [mixed source](../../../tests/fixtures/phase96_templates.meo)
and produced identical output with 21 allocation attempts. Emission is a
three-run median after warmup. Compile/link uses one Clang C99 -O2 sample.
These build timings do not measure execution throughput.

| Host | C bytes | Executable bytes | Emit ms | Compile/link ms |
| --- | --- | --- | --- | --- |
| Windows | 210700 / 213647 | 54784 / 62976 | 66.0 / 75.9 | 1711.0 / 1467.8 |
| Linux WSL | 210792 / 213739 | 43872 / 52064 | 14.4 / 16.0 | 1078.1 / 1111.5 |
| macOS | 211052 / 213999 | 53704 / 53704 | 5.0 / 8.2 | 149.9 / 178.0 |

Recheck the extra 2,947 C bytes, binary growth and declaration loading
costs in 9.6D. The default start and finish make no allocations. A
disposable package replaced them with reserve and scratch operations,
changed null spelling and surrounded the result with brackets. The test
checked that a substitution exception wins before assembly, both side
effects precede reserve failure, and growth or finish failure releases
partial output. It passed six single and six persistent fault positions.

Run the following with the matched compiler and host Clang. Use the
bundled Windows Clang and `/usr/bin/clang` on WSL and macOS.

- `check_template_bindings.py --reference <revision-40-compiler>` verifies
  plain strings, empty templates, literal-only, null and mixed dependencies,
  omitted dead helpers, five invalid contracts and prior-output preservation.
- `check_scalar_bindings.py --reference <revision-40-compiler>` preserved
  output and allocation counts for float formatting (161), joining (173)
  and all scalars (23). Scalar executable size grew by 5,632 bytes on
  Windows, 4,096 on WSL and 16,464 on macOS. Include all three in 9.6D.
- `run_runtime_cases.py --test-case phase96_templates phase96_suspend phase96_scalar phase95_format pending_return_cancel static_cancel char4_primitives integer_widths list_join conversion_parse_noalloc float_formatting struct_method_template`
  exercises evaluation, output and cleanup. The [suspension fixture](../../../tests/fixtures/phase96_suspend.meo)
  checks a live temporary across yield and cancellation in a substitution.
  Revisions 40 and 41 passed 21 mixed and eight suspension positions under
  both single and persistent failure injection.
- `run_phase9_compiler_probe.py --run-generated --positive tests/fixtures/phase96_templates.meo`
  verified resolver-free execution and compiler arena cleanup after diagnostics
  and 1,791 individual allocation failures per host.
- `string_method_tests.py --owned-trim`, `compare_phase95_diagnostics.py`,
  `runtime_selection.py`, `embedded_native_tests.py` and `stdlib_distribution.py`
  covered 58 methods, 73 exact diagnostics, native selection and rollback.
- On WSL, `build_phase9_asan_compiler.py` and `run_phase95_sanitizers.py`
  passed eight cases with leak detection and generated-code UBSan.
  Suspension and cancellation ran in the ordinary allocation suite.

## 9.6C string list joining

9.6C shipped compiler and stdlib revision 42 together. The
[string list index](../../../stdlib/default-bindings.toml) selects a
[private declaration](../../../stdlib/text/src/text/join.meo). Its synchronous
`atomic_safe c_out string` extern takes a view token and a counted separator.
[Package code](../../../stdlib/text/native/join.h) iterates the elements and
decides when to append separators. It stops on sink failure. The compiler
retains list typing, argument evaluation, borrowing and cleanup. The old
helper selector and raw storage, reserve and append adapters were removed.
No public syntax or C ABI changed.

### Read-only string list view

1. Track the destination before evaluating the separator. An absent weak
   receiver skips the argument. A live receiver evaluates it once. A throw
   unwinds temporaries before any view opens.
2. [Revalidate](../../../compiler/src/lowering/emit_c_list_stored.c) a weak
   receiver after the argument. Replacement or clearing expires the original
   observer. In-place mutation before the borrow is visible to the join.
3. Check element size, text destructor, storage, count and capacity before
   opening the view. A thread-local generation identifies one synchronous
   scope in the active runtime. Generation exhaustion fails before reuse.
   The token contains no list address. Count and indexed reads check the
   active scope and index before returning a counted UTF-8 span.
4. The [runtime](../../../runtime/collections/embedded_runtime.h) registers a
   cleanup entry and increments the existing iteration guard. It blocks
   structural mutation, replacement of stored elements, reserve and nested
   views. A view cannot cross a Meo suspension point. The declaration admits
   no callbacks, writable parameters or asynchronous operations.
5. Unwind scratch and close the view before publishing an independent
   result. On failure the same cleanup chain releases the view and partial
   output. Later reads through a closed or superseded token fail. Like other
   native providers, trusted C must never retain spans, transfer tokens to
   another thread or call back into the runtime during the borrow.

For 9.7 the view covers only stored non-null strings. Nullable, weak and
embedded elements require separate lifetime and representation checks.
The existing copied `c_in string[]` interoperability contract is unchanged.

### Revision 42 verification

Windows, Linux WSL and macOS passed the following tests with matched builds.
Use the bundled Clang on Windows and `/usr/bin/clang` on WSL and macOS.

- Run `tests/harness/check_join_binding.py --compiler <42> --cc <clang> --reference <41>`.
  It checks unreachable join omission, seven invalid package declarations or
  index edits, output preservation, restoration and a private symbol rename
  with the same compiler. The [C probe](../../../tests/fixtures/string_list_view_probe.c)
  covers bad extents, out-of-range reads, expired and stale tokens, generation
  exhaustion, reentry, mutation attempts, sink overflow and guard release.
  `package_independence_tests.py --utilities-only` also changed and restored
  the package's separator behavior.
- Run `run_runtime_cases.py --test-case phase96_join list_join list_insert list_insert_iteration list_insert_revalidate list_replace_commit_fault weak_expiration_nested_iteration`.
  Both revisions passed 40 single and 40 persistent fault positions for
  [receiver and cleanup traces](../../../tests/fixtures/phase96_join.meo)
  and 173 of each for [list_join](../../../tests/fixtures/list_join.meo).
  The fixtures cover empty and singleton lists, empty separators, embedded
  zeros, multibyte text, repeated growth and source integrity after failure.
  Revision 42 also passed 96 insertion positions twice and 71 weak expiry
  positions. Allocation accounting found no live storage.
- `run_phase9_compiler_probe.py --run-generated --positive tests/fixtures/phase96_join.meo`
  passed diagnostics, 2,574 compiler allocation failures and resolver-free
  execution per host. `runtime_selection.py`, `embedded_native_tests.py`,
  `stdlib_distribution.py`, `string_method_tests.py --owned-trim` and
  `compare_phase95_diagnostics.py` passed, including all 58 methods and
  73 exact rejection comparisons.
- WSL ran `build_phase9_asan_compiler.py` and `run_phase95_sanitizers.py`.
  All nine cases passed with leak detection and generated-code UBSan.

Each pair below gives revision 41 / 42 with identical output and allocation
attempts. Emission is the median of three runs after warmup. Compile/link
is one Clang C99 -O2 observation. Recheck the size and timing differences
in 9.6D before drawing conclusions about runtime performance.

| Host and fixture | C bytes | Executable bytes | Emit ms | Compile/link ms | Attempts |
| --- | --- | --- | --- | --- | --- |
| Windows phase96_join | 233563 / 236959 | 79360 / 77824 | 60.9 / 58.9 | 1891.7 / 1617.4 | 40 |
| Windows list_join | 266683 / 270503 | 96768 / 93184 | 88.9 / 144.4 | 2075.1 / 2657.5 | 173 |
| WSL phase96_join | 233703 / 237099 | 73064 / 73408 | 13.6 / 12.4 | 1623.5 / 1427.7 | 40 |
| WSL list_join | 265471 / 269291 | 90392 / 86680 | 27.6 / 35.8 | 1745.4 / 2396.9 | 173 |
| macOS phase96_join | 233975 / 237371 | 70984 / 71288 | 5.0 / 8.0 | 256.9 / 285.1 | 40 |
| macOS list_join | 267775 / 271595 | 72024 / 88840 | 10.9 / 10.8 | 265.6 / 290.2 | 173 |
