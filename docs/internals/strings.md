# String runtime and conversions

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Temporary guarded text needs a presence test and a single cleanup owner, including on exceptions. The earlier examples below describe the Phase 47 baseline.

## Value and lifetime

A Meo string is an immutable UTF-8 value. A [MeoString](../../runtime/memory/string_runtime.h)
stores a byte pointer, byte length and capacity. Length excludes the
terminator and can include embedded NULs. All-zero storage is a valid
empty string. A skipped read carries transient presence. Stored strings always hold a value.

| Storage | Permitted use | Lifetime |
| --- | --- | --- |
| Literal | Share immutable bytes for ordinary value copies | Static, capacity zero |
| Counted view | Read a validated range during a call | Capacity zero, bounded by the source owner |
| Owned value | Copy independently or transfer ownership | One slot owns the buffer, with room for a trailing zero |
| Builder | Mutate only while constructing an unpublished result | Same ownership as an owned value |

Capacity distinguishes ownership. It cannot establish whether non-owning
bytes outlive a call. A view into a buffer, stack array or temporary must
be copied before storage, return or suspension. A shallow C struct copy
of owned storage is only a read borrow. It must never create a second
release obligation.

## Internal operations

| Operation | Contract |
| --- | --- |
| `meo_string_literal` | Read a terminated static literal. Use a counted view for data containing NUL. |
| `meo_string_utf8_prefix`, `meo_string_valid_utf8` | Check external bytes before treating them as text. Preserve offset conventions and incomplete trailing sequences. |
| `meo_string_decode`, `meo_char4_valid`, `meo_char4_encode`, `meo_string_append_char4` | Decode validated scalars, validate and encode scalar results. Unicode case conversion uses this same encoder. |
| `meo_string_equal` | Compare length and bytes without allocation. |
| `meo_string_try_materialize`, `meo_string_materialize` | Copy a validated span into independent terminated storage, even for an empty C string. The try form requires an empty destination and leaves it unchanged on failure. |
| `meo_string_try_clone`, `meo_string_copy` | Duplicate a stable value. Ordinary literal copies may share static bytes. Channel snapshots copy nonempty literals into message storage. Never pass a transient view here. |
| `meo_string_try_append`, `meo_string_append` | Check the combined byte length including terminator. Allow the suffix to borrow the destination. Complete both reads before releasing old storage. An empty suffix does nothing. |
| `meo_track_text`, `meo_string_take`, `meo_string_replace`, `meo_string_release` | Track a slot for cleanup, move by clearing the source, replace with an independently prepared value and release once. Releasing a cleared slot is safe. |
| `meo_native_cstring` | Reject embedded NUL and create an independent terminated copy for the call. The C ABI remains unchanged. |

Use the try forms where a surrounding operation must roll back before
reporting failure. Throwing wrappers use the existing out-of-memory path.
On failed growth the builder still owns its original allocation. Track a
builder before fallible work and transfer the completed value only once.
A successful append invalidates old borrows. Do not retain a pointer
into a builder across another append.

[Native buffer reads](../../runtime/collections/embedded_runtime.h) validate
ranges and UTF-8 before materialization. Empty reads return the empty
value without allocating. Bounded C input must have a terminator within
its bound. [Message snapshots](../../runtime/concurrency/channel_runtime.h)
keep their own heap and restore the caller's heap on completion or unwind.

## Outside this boundary

Search, slicing, trimming, replacement, repetition, parsing, formatting
and Unicode case policy remain utilities. Checked scalar conversion,
method resolution and evaluation order remain compiler responsibilities.
8.6.3 separates the physical runtime fragments. Later extraction must
preserve diagnostics and the zero-allocation query paths.

## text operations

The [method table](../../compiler/src/sema/sema_expressions.c) selects
the installed [std.text native source](../../stdlib/text/meo.toml) for
21 methods. They cover the nine queries and eleven transformations in
the audit, plus `codePointCount()`.
`byteLength()` stays in core. Calls keep their existing spelling and
evaluation order. No import is required and no module names enter scope.

After reachability analysis, a live method requests the package through
the standard resolver. The build graph caches and releases its source.
The CLI embeds the selected C source in the generated translation unit.
An explicit `std.text` import shares the same package. Legacy source-only
embedders need the matching `stdlib` include root when compiling generated
C that uses these methods. Revision 22 is the first distribution with
this header. A mismatched installation fails during package resolution.

The [algorithms](../../stdlib/text/native/operations.h) receive immutable
counted UTF-8 spans. Queries allocate nothing. Transformations write to
an opaque, tracked destination through the [runtime bridge](../../compiler/src/codegen/c/emit_c_runtime.c).
The bridge owns allocation, scalar decoding and failure cleanup. After
each append, only the newly returned span is valid. Repetition reserves
once and doubles the initialized prefix, including embedded zero bytes.
Neither the managed string layout nor ownership crosses the package boundary.

Indices and slice bounds count Unicode scalars. Empty patterns match at
scalar boundaries. Counting and replacement use nonoverlapping matches.
Invalid slice bounds and negative repetition still trigger fatal cleanup.
A live method selects the whole operations header. The compiler retains
the method signatures and an internal C bridge. No public C ABI changed.

### Regression coverage

[Runtime selection](../../tests/runtime/cases/runtime_selection.py) checks
dead calls and a live method chain without imports. The Windows
[package tests](../../tests/stdlib/packages/standard_package_tests.py) replace
the header in a private installation, check explicit and implicit use,
then remove it to distinguish a missing provider from a core-only call.

Windows, Linux WSL and macOS passed 24 string and conversion cases,
runtime selection, the UTF-8 suite and frozen C and C++ clients.
[Counted UTF-8](../../tests/language/text/runtime/utf8_counted.meo) exercises search,
repetition, slicing and replacement across an embedded zero and multibyte
scalars. Its fault sweep covered 130 allocation sites in both modes.
The search and transformation fixture covered 353 sites in both modes.
The Windows compiler and package probe kept its handle count stable
through 6,396 allocation failures and 233 revision mismatch failures.
Linux WSL ran address, undefined behavior and leak checks. macOS ran
AddressSanitizer and six separate `leaks --atExit` probes with zero
leaked bytes, including search, transformation and slicing.

## integer conversions

Revision 23 adds [integer.h](../../stdlib/text/native/integer.h) after
`operations.h` in the [std.text manifest](../../stdlib/text/meo.toml).
The installed compiler and standard library must be upgraded together.
A reachable integer parse, `toString()` or integer interpolation selects
the package without adding names to scope. Only shared declarations and the integer adapter are required. The public C ABI is unchanged.

All 16 integer methods share one decimal scanner. It borrows counted
bytes, accepts an optional sign followed by ASCII digits and rejects
trailing data, including embedded zero bytes. It checks the magnitude
before multiplication. Unsigned parsing accepts negative zero. Signed
parsing handles the minimum separately to avoid signed overflow.

In revision 73 the [status adapters](../../stdlib/text/src/text/api.meo)
read the native parser's success flag directly. An unsuccessful parse produces
`success == false`. Narrow integer adapters check that converting the result
back to the parsed width reproduces the input. A parsed zero is valid.
The scalar adapters borrow the counted input for the synchronous native
call. The lowering check requires a single string parameter, a local status
slot and a scalar result. It rejects uses of the input after the call,
including captures and interpolation. Creating a heap-backed input can
allocate, but parsing it through these adapters adds no managed allocation.

The [throwing methods](../../stdlib/text/src/text/parse_integer.meo) raise
`ConversionError` in the package. The trace includes the caller's active
statement. Flow analysis treats package methods like ordinary calls, so
a catch that falls through still runs the enclosing scope's cleanup.

Formatting uses unsigned arithmetic for the signed minimum. One local
20-byte array holds either the longest unsigned decimal or the signed
minimum including its sign. The runtime copies the occupied bytes into
the tracked destination during one synchronous append. No pointer to
the array escapes and no intermediate managed string needs cleanup.

The [conversion matrix](../../tests/language/expressions/runtime/conversion_matrix.meo)
checks both extremes through direct formatting and interpolation.
[Allocation-free cases](../../tests/language/syntax/runtime/conversion_parse_noalloc.meo)
cover overflow, narrow ranges and negative zero. The Windows package
suite removes the integer header in a private installation to check
that parsing, formatting and interpolation require the installed provider.

Windows, Linux WSL and macOS passed 24 string and conversion cases, three
integer width and boundary cases, UTF-8 tests and frozen C and C++ clients.
The width matrix, collections and UInt64 fixtures measured 227, 66 and 212
allocation positions respectively. Each ran single and persistent failures
at every position. These totals include console and fixture allocations.
The allocation-free parsing probes reported zero. The Windows compiler
and package probe retained a stable handle count through 6,404 failures
and 233 revision mismatch failures. WSL ran address, undefined behavior
and leak checks. Six macOS leak probes reported zero leaked bytes.

## floating-point conversions

Revision 24 adds [floating.h](../../stdlib/text/native/floating.h) to
[std.text](../../stdlib/text/meo.toml). Upgrade the compiler and installed
standard library together. Existing Float32 and Float64 methods and
interpolation keep their syntax. No new imports or public C ABI changes
are required. The compiler retains literal handling, numeric casts,
evaluation order, guarded conversion results and call-site conversion exceptions.

The package reads a scoped UTF-8 span and consumes the entire decimal.
Fixed-size arithmetic rounds directly to the requested binary precision,
including ties to even, signed zero and subnormals. Invalid input and
overflow yield an absent result. Parsing allocates no managed storage.
Finite formatting uses 9 significant digits for Float32 and 17 for
Float64. The formatter returns the byte count. A single synchronous
append copies those bytes from a stack buffer into the tracked result.
Allocation failure follows the existing runtime cleanup path.

Nonfinite output retains the host C library's spelling. Parsing rejects
those spellings. Programs without reachable text operations omit the
decimal code. Only floating-point conversions need the decimal adapter.

The [numeric probe](../../tests/language/numbers/providers/numeric_conversion_probe.c)
passed on Windows, Linux WSL and macOS under four rounding modes and
a comma-decimal locale. It checks exact bit patterns, round trips,
embedded zero bytes, long midpoints, nonfinite output and preservation
of the caller's rounding mode and locale. The allocation-free fixture
adds exact and just-above halfway inputs for both widths.

All three platforms passed 25 shared string and conversion cases, UTF-8
checks and frozen C and C++ clients. The formatting and literal boundary
fixtures exercised 161 and 162 allocation positions respectively with
single and persistent failures. Windows tracked 6,411 compiler and package
allocation failures with stable handles. WSL ran address, undefined behavior
and leak checks. Six macOS probes reported zero leaked bytes.

## Unicode case operations

Revision 25 introduced a private dependency for case operations.
Revision 46 puts all nine Unicode headers under
[std.text](../../stdlib/text/meo.toml). Install the compiler and library
together. Existing calls need no imports. The shared span declarations
precede selected Unicode headers. Numeric conversion and search omit
the tables. The public C ABI is unchanged.

The [case algorithms](../../stdlib/text/native/unicode/unicode_case.h) borrow
UTF-8 spans. Conversion appends each mapped scalar through the runtime
encoder to a single tracked result. Cleanup releases partial results on
failure. Folding compares two bounded cursors without allocating folded
strings. Unicode 17.0.0 default full mappings include expansions and
context-sensitive Greek final sigma. Title conversion applies the title
mapping to each scalar. No locale tailoring or normalization is applied.

#### Explicit Unicode operations

Revision 30 adds [opt-in string methods](../language/README.md) without changing byte
equality, hashing, ordering, default folding or per-scalar title casing.
Use `"istanbul".toUpperLocale("tr-TR")` for `"İSTANBUL"`. The language
selector recognizes tr, az and lt before the first hyphen. It never reads
the process locale. Other tags select the Unicode defaults. Word titles
use the Unicode 17 default word boundaries and preserve characters before
the first cased scalar. They do not use dictionaries or editorial rules.

NFD and NFKD decompose, then stably order nonstarters by combining class.
NFC and NFKC also compose unblocked pairs, respecting exclusions and
algorithmic Hangul. As of revision 37,
the private normalization code requests scratch from the managed output
sink. It uses two 32-bit slots per decomposed scalar for ordering.
The result owns separate UTF-8 storage. Neither input nor workspace escapes.
The manifest selects the case, word and normalization tables independently.

To regenerate, put Unicode 17.0.0 UnicodeData, SpecialCasing, CaseFolding,
DerivedCoreProperties, DerivedNormalizationProps, PropList, WordBreakProperty,
emoji-data, NormalizationTest and WordBreakTest text files and license.txt
in one directory. Flatten the auxiliary and emoji directories. Run
`scripts/generate_unicode_case.py` and `scripts/generate_unicode_extensions.py`
with that directory, then run `tests/language/text/run_unicode_conformance.py`
with the compiler, Clang and data directory as positional arguments.

The [generator](../../scripts/generate_unicode_case.py) now writes
[ordinary C tables](../../stdlib/text/native/unicode/unicode_case_data.h)
with the Unicode license. Revision 30 updates the data shipped with the original extraction. The [scalar probe](../../tests/language/text/providers/unicode_case_probe.c)
checks binary search against a linear walk of the same tables for every
valid scalar, including encoded output for mapped characters. The Meo
fixtures exercise context, expansion, unmatched suffixes and allocation
failures separately.

Windows, Linux WSL and macOS passed the scalar probe, four generator
tests, 25 shared runtime cases, UTF-8 tests and frozen C and C++ clients.
The Unicode conversion fixture exercised 241 single and 241 persistent
allocation failures. The query fixture allocated nothing. The Windows
compiler and package probe kept a stable handle count across 6,480
allocation failures and 233 revision mismatch failures. WSL ran address,
undefined behavior and leak checks. Four macOS probes reported zero
leaked bytes. The Windows package test also withheld the Unicode data
header and verified that trimming still worked and folding failed to build.

## Unicode and temporary cleanup

The [scalar probe](../../tests/language/text/providers/unicode_case_probe.c) exercises
all 1,112,064 Unicode scalar values. It checks UTF-8 width, validation,
decoding and rejection of every nonempty truncated prefix. It excludes
surrogates and rejects values above U+10FFFF. A linear walk of each shipped
case table checks binary lookup, mapped output and identity gaps.

A separate Windows comparison against Python's Unicode 17.0 implementation
agreed on all entries in the shipped Unicode 16.0 tables, expanded by
source scalar (1,460 lower, 1,552 upper, 1,479 title and 1,557 fold).
This comparison covers listed mappings only. Context-dependent final sigma,
combining marks, expansions and non-normalized comparisons are covered by
[language examples](../../tests/language/text/runtime/unicode_case.meo).

The [temporary cleanup fixture](../../tests/memory/allocations/runtime/unicode_temporary_cleanup.meo)
returns a slice of a transformed temporary, throws during reassignment,
checks the original values in the handler and finally block, then tests
nullable failure and a successful supplementary character conversion.
The allocation probe counts live blocks and bytes at exit. It injects
one failure and then persistent failures starting at each of the 30
allocation positions in separate runs.

Windows, Linux WSL and macOS passed the scalar probe, the 50-method
matrix, 57 diagnostics, UTF-8 streaming checks and frozen C/C++ clients.
The runtime suites included 30 fixtures on Windows and additional generic
or concurrency coverage on the other hosts. Unicode casing passed 241
single and 241 persistent failures on each host. The query fixture
allocated nothing. Windows used allocation accounting. WSL and macOS
ran sanitizer builds, with leak detection enabled on WSL. Six targeted
macOS `leaks` runs reported zero leaked bytes, including the new fixture.
These results cover the exercised paths and preserve revision 26.

## Numeric conversion selection

Revision 27 separates parsing from formatting within `integer.h` and
`floating.h` using [native blocks](../interop/native-packages.md).
A parse-only program omits numeric formatters. Interpolation and numeric
`toString()` omit parsers unless reachable code also parses. Floating-point
operations share the big integer representation, multiplication and shift.
Mixed calls retain each required implementation once. The source-only
fallback continues to include whole selected headers.

[Generated C tests](../../tests/runtime/cases/runtime_selection.py) check both
inclusion and omission, including dead functions and mixed calls.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
