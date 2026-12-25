# 8.6.1 — String and conversion audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Recommendation for 8.6.2.** Keep the string value, its lifetime and
checked scalar conversions in the language. Define a scoped, counted UTF-8
input and an owned result path before moving utility algorithms. Preserve
the existing method syntax, evaluation order and public C ABI. This audit
changes tests and documentation only. It introduces no new syntax or ABI.

## Current operations

The [semantic table](../../../compiler/src/sema/sema_expressions.c) defines
50 string methods. [Specialization](../../../compiler/src/sema/sema_specialization.c)
uses the same parameter types. Since [8.6.9](../../language/string-primitives.md#869-method-compatibility),
the semantic resolver checks call syntax and arity. [C lowering](../../../compiler/src/lowering/emit_c_strings.c)
checks operand types and nullability and prepares the result storage and error path.

| Count | Methods | Recommended boundary |
| ---: | --- | --- |
| 2 | `byteLength`, `codePointCount` | Keep counted byte access primitive. Scalar counting can use shared UTF-8 traversal. |
| 9 | `contains`, `containsAny`, `containsRune`, `indexOf`, `lastIndexOf`, `count`, `startsWith`, `endsWith`, `compare` | Move queries together in 8.6.4. Preserve zero-allocation callers. |
| 11 | `slice`, `trimPrefix`, `trimSuffix`, `trim`, `trimSpace`, `trimChars`, `trimLeft`, `trimRight`, `replace`, `replaceAll`, `repeat` | Move algorithms in 8.6.4. Use owned results and preserve fatal bounds checks. |
| 16 | `parse` and `tryParse` for Int8/16/32/64 and UInt8/16/32/64 | Extract decimal scanning in 8.6.5. Keep checked target ranges and nullable result types. |
| 4 | `parseFloat32`, `tryParseFloat32`, `parseFloat64`, `tryParseFloat64` | Move decimal parsing and formatting together in 8.6.6. |
| 4 | `parseBool`, `tryParseBool`, `parseChar4`, `tryParseChar4` | Include these parsers in the conversion work. Keep scalar validity intrinsic. |
| 4 | `toLower`, `toUpper`, `toTitle`, `equalFold` | Move case algorithms and versioned tables together in 8.6.7. |

### Semantics to preserve

- [Search and transformation](../../../stdlib/text/native/operations.h)
  use counted bytes. Index results and half-open slice bounds count Unicode
  scalars. There is no grapheme segmentation. Missing matches return -1.
  Empty patterns match at scalar boundaries. Counting uses nonoverlapping
  matches. Comparison is bytewise. `trim` and `trimSpace` share a helper.
  Negative repeat counts and invalid slice bounds trigger fatal cleanup.
- Parsing consumes the whole input. Boolean spellings are lowercase.
  Char4 requires one scalar. Integer magnitude accumulation checks
  overflow before multiplication. Signed minima and the entire UInt64
  range matter. A negative sign with zero magnitude succeeds for UInt64.
  Narrow unsigned types currently pass through signed parsing and range
  checks. Failed `tryParse` returns null. Failed `parse` throws
  `ConversionError` at the caller's source location.
- [Decimal conversion](../../../stdlib/text/native/floating.h)
  uses fixed-size arithmetic, retains up to 1,200 significant digits and
  tracks discarded nonzero digits for ties-to-even rounding. Preserve
  signed zero, subnormals and overflow behavior. Finite formatting uses
  9 significant digits for Float32 and 17 for Float64. Nonfinite values
  currently use host `snprintf`. Check host spellings before promising
  portable output.
- [Case conversion](../../../stdlib/text/native/unicode/unicode_case.h) uses
  [Unicode 16.0.0 data](../../../stdlib/text/native/unicode/unicode_case_data.h).
  Preserve multi-scalar mappings, contextual lowercasing and streaming
  case-fold comparison. Title mapping operates on scalars.
- [Primitive conversions](../../../compiler/src/lowering/emit_c_methods.c)
  are separate from the 50 string methods. Keep numeric narrowing,
  float-to-integer checks, Char4 validation, nullable `tryTo` results
  and throwing conversions in the compiler. Bool supports formatting
  but has no numeric conversion. Preserve the current method set.
- [Console print](../../../stdlib/console/src/console/api.meo) formats by
  interpolation in the package. Extraction must preserve interpolation
  without introducing a console import into string-only programs.

## Ownership and native boundaries

[MeoString](../../../runtime/memory/string_runtime.h) stores bytes, length
and capacity. Zero capacity means the value does not free the bytes.
Static literals and transient views both use this representation. A
borrowed view cannot be returned as an independent owned value.

| Path | Required lifetime |
| --- | --- |
| Local operand | A plain non-null local can lend its bytes for an operation. Evaluate other receivers and arguments once into stable temporaries before mutation or cleanup. |
| Copy and transfer | Preserve value semantics. Copy owned bytes when values must survive independently. Taking a value clears its source. Replacement releases the previous owner after preparing the replacement. |
| Builder and result | Register the result slot before fallible appends. Check sizes before growth, release partial output on failure and publish one completed value. No second owner or escaping pointer. |
| Fields, collections and tasks | Maintain existing embedded ownership, weak expiry, snapshot copies and deterministic destruction. Do not capture a scoped borrow in a task or retain it across suspension. |
| C interoperability | Keep counted input distinct from NUL-terminated input. The latter rejects embedded NUL and needs a terminated copy. Preserve UTF-8 validation, bounds and caller-owned release obligations at ABI crossings. |

Relevant implementations include [temporary tracking](../../../compiler/src/lowering/emit_c_values.c),
[assignment](../../../compiler/src/lowering/emit_c_assignment.c),
[operators](../../../compiler/src/lowering/emit_c_operators.c),
[buffer conversions](../../../runtime/collections/embedded_runtime.h) and
[C export validation](../../../compiler/src/codegen/c/emit_c.c).

## Simplification opportunities

1. **8.6.2–3** [Completed](../../language/string-primitives.md#863-runtime-separation). Separate value lifetime, validation, scalar encoding and
   tracked construction from search and formatting. At the time of the audit the
   [runtime emitter](../../../compiler/src/codegen/c/emit_c_runtime.c)
   always included the string and decimal fragments. An empty Windows
   program still emitted find, slice, repeat, decimal parsing and float
   formatting. Unicode tables were absent.
2. **8.6.4–7** 8.6.3 unified formatting for primitive `toString` and
   interpolation. 8.6.5 recorded parse behavior in the
   operation table and unified [integer conversions](../../language/string-primitives.md#865-integer-conversions).
   Nullable and throwing calls share a parser.
3. **8.6.8** Verify the existing extraction before moving anything else.
   [std.text](../../../stdlib/text/src/text/api.meo) wraps counted buffer
   reads and writes. [std.native.Utf8Decoder](../../../stdlib/native/src/native/native.meo)
   owns up to three pending bytes as values and uses the
   [native adapter](../../../stdlib/native/native/stream.h). It commits the
   tail after successful decoding. [8.6.8](../../language/native-packages.md#868-streaming-utf-8)
   replaced the full-chunk join with a four-byte native scratch buffer.
   Managed strings still use space proportional to decoded output.
4. **8.6.9–11** Preserve source syntax and diagnostics. Select optional
   runtime code from reachable operations, including implicit formatting.
   Verify generated dependencies and failure paths again after each move.

## Verification

Windows x64, Linux WSL x64 and macOS ARM64 passed 24 runtime fixtures
and the [UTF-8 suite](../../../tests/fixtures/utf8_streaming_tests.py).
The original 64-attempt sweep stopped early on `string_values`, which
actually made 101 allocations. Ten successful-output cases now reuse the
counted allocation audit. Each host exercised **1,590 single and 1,590
persistent** fault positions across those ten cases. These totals include
printing and test setup. The UTF-8 suite separately swept 69 text,
125 counted buffer, 33 streaming and 27 embedded decoder positions in
each mode. Five query and parse fixtures retained zero-allocation checks.

WSL and macOS ran sanitizer builds. WSL enabled leak detection. Seven
independent macOS `leaks --atExit` runs reported zero leaked bytes for
string values, string operations, search and transformation, float
formatting, Unicode case conversion, streaming and text UTF-8. Windows
used the allocation ledger. No leaks were detected in the exercised paths.

Reproduce with a matching compiler and Clang. Create the scratch directory
first. Pass `--asan` to the UTF-8 runner on supported hosts and use a
sanitizer-enabled Clang wrapper for the runtime runner.

```sh
python3 tests/harness/run_runtime_cases.py --compiler "$MEOC" --cc "$CC" --scratch "$SCRATCH" --test-case generic_inferred_string_fault generic_string_fault string_values string_fault string_operations string_queries string_parse_int64 string_parse_int64_temporary numeric_conversions numeric_conversion_temporary conversion_matrix conversion_parse_noalloc float_formatting string_search_and_transform string_repeat_fault unicode_case unicode_case_queries string_slice string_slice_negative string_slice_reversed string_slice_past_end string_slice_empty_past_end nullable_string_fault struct_method_template
python3 tests/fixtures/utf8_streaming_tests.py --compiler "$MEOC" --cc "$CC"
```
