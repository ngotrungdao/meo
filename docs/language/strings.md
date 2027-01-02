# Strings and interpolation

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Resolve potential absence inside interpolation. An empty string is valid data. Release staged text on fallback, throw and cancellation.

## String values

`string` is an immutable UTF-8 value. Use value for string bindings. A typed string variable or field starts as an empty string when it has no initializer. Double-quoted literals and backtick templates can initialize strings, pass into functions, and return from functions. Equality uses exact UTF-8 contents.

Call built-in string methods with `.` on a non-null receiver. Arguments are
positional. The receiver and arguments are evaluated once in written order.
No import or explicit type arguments are needed. For example,
`" 42 ".trim().parseInt64()` returns `42`. A failed strict parse throws
`ConversionError` at the call site. For a recoverable outcome, import `std.text` and use a top-level adapter such as `text.tryParseInt64(input)`. Check `success` before using `value`. Inside a method use the throwing form because records cannot enter a class.

Assignment evaluates and prepares the new string before releasing the previous buffer. String parameters have independent value semantics, and temporary buffers are released when evaluation finishes.

| Operation | Behavior |
| --- | --- |
| `a + b` | Concatenates two strings into a new value. |
| `s.contains(part)`, `s.startsWith(prefix)`, `s.endsWith(suffix)` | Test exact UTF-8 content and return `bool`. |
| `s.trim()` | Returns a string with leading and trailing Unicode whitespace removed. |
| `s.replaceAll(old, replacement)` | Replaces non-overlapping matches from left to right. An empty search inserts the replacement at each code-point boundary, including both ends. |
| `s.byteLength()` | Returns the byte count as `int64`. |
| `s.codePointCount()` | Returns the Unicode scalar count as `int64`. Combining marks count separately. |
| `s.parseInt8()`, `s.parseInt16()`, `s.parseInt32()`, `s.parseInt64()`, `s.parseUInt8()`, `s.parseUInt16()`, `s.parseUInt32()`, `s.parseUInt64()` | Return the named non-nullable integer type or throw `ConversionError` for invalid text or overflow. |
| `s.parseFloat32()`, `s.parseFloat64()` | Parse strict decimal floating-point text or throw `ConversionError`. |
| `s.parseBool()` | Parse exactly `true` or `false`. |
| `s.parseChar4()` | Parse one valid UTF-8 Unicode scalar. |
| `s.containsAny(chars)`, `s.containsRune(codePoint)` | Test for any Unicode scalar in `chars` or a single scalar supplied as `int64`. Invalid scalar numbers return false. |
| `s.indexOf(part)`, `s.lastIndexOf(part)` | Return a zero-based Unicode scalar offset or `-1` if absent. For an empty search, they return zero and the scalar count, respectively. |
| `s.slice(start, end)` | Copies a range using zero-based Unicode scalar offsets, with an inclusive start and exclusive end. Both bounds are `int64`. |
| `s.count(part)` | Counts non-overlapping matches. An empty search counts every code-point boundary, including both ends. |
| `s.trimPrefix(prefix)`, `s.trimSuffix(suffix)` | Remove one exact match at the specified edge, when present. |
| `s.trimSpace()`, `s.trimChars(chars)`, `s.trimLeft(chars)`, `s.trimRight(chars)` | `trimSpace()` is equivalent to `trim()`. The other methods remove scalars in `chars` from both ends, the start, or the end, respectively. |
| `s.replace(old, replacement, limit)` | Replaces up to `limit` non-overlapping matches. A negative limit replaces all matches. Zero preserves the original content. |
| `s.repeat(count)` | Repeats the string `count` times. Zero produces an empty string. A negative count raises a runtime error. |
| `s.compare(other)` | Returns `-1`, `0`, or `1` in lexicographic UTF-8 byte order. |
| `s.toLower()`, `s.toUpper()` | Return new strings using Unicode 17.0 default case mappings. Mappings may expand to several scalars. |
| `s.toTitle()` | Applies the Unicode titlecase mapping to each scalar. For example, `"ǳ a".toTitle()` returns `"ǲ A"`. |
| `s.toLowerLocale(tag)`, `s.toUpperLocale(tag)` | Apply Turkish (`tr`), Azerbaijani (`az`) or Lithuanian (`lt`) special casing. The primary language subtag is ASCII case-insensitive. Other languages use default casing. |
| `s.toTitleWords()`, `s.toTitleWordsLocale(tag)` | Titlecase the first cased scalar in each Unicode word segment and lowercase the rest. For example, `"HELLO don't".toTitleWords()` returns `"Hello Don't"`. |
| `s.normalizeNFC()`, `s.normalizeNFD()` | Return canonically composed or decomposed text. |
| `s.normalizeNFKC()`, `s.normalizeNFKD()` | Apply compatibility decomposition, with recomposition for NFKC. This can erase distinctions such as circled digits. |
| `s.equalFold(other)` | Tests equality using full Unicode case folding. For example, `"Straße".equalFold("STRASSE")` is true. |

String methods use `.` on a non-null string. Use `??` to supply a value before calling a method on a guarded string result.

Integer parsers accept one or more ASCII decimal digits, optionally preceded
by a single `+` or `-`, and accept leading zeros. Signed parsers accept the
entire range of their result type. Unsigned parsers accept the full unsigned
range; `-0` is accepted as zero, but other negative values are rejected. They
reject whitespace, separators, prefixes, non-ASCII digits, embedded NUL,
trailing characters, and out-of-range values. Use `s.trim()` first to accept
surrounding Unicode whitespace. Parsing does not allocate or depend on the
host locale.

Float parsing accepts an optional sign, ASCII decimal digits with an optional decimal point, and an optional signed `e` or `E` exponent. At least one digit is required in the significand and, when present, in the exponent. It rejects whitespace, separators, non-ASCII digits, embedded NUL, NaN, and infinity. Results round to nearest with ties to even, independently of locale and the floating-point rounding mode; representable subnormal results are accepted, finite overflow fails, and underflow can round to signed zero. Parsing does not allocate.

Boolean parsing accepts only the lowercase strings `true` and `false`. The record and throwing forms use the same accepted input; strict parsing throws the catchable built-in `ConversionError` on failure.

`parseChar4()` accepts exactly one valid UTF-8 encoded Unicode scalar,
including U+0000. Empty strings, multiple scalars, malformed UTF-8, surrogate
values, and values above U+10FFFF fail; the adapter reports `success == false` and
the strict form throws the catchable built-in `ConversionError`.

Only methods with a language tag tailor casing. Case operations do not normalize text. For canonical equality compare `a.normalizeNFC() == b.normalizeNFC()`. Use `==` for exact equality and `compare()` for case-sensitive order.

A slice requires `0 <= start <= end <= s.codePointCount()`. Equal bounds return an empty string, including at the end of the source. Invalid bounds raise a runtime error. Unicode scalar offsets can separate a combining mark from its base character.

```meo
// stdout: Xin chào, Bình!
import std.console { print };
string lời_chào(string tên) {
    return `Xin chào, ${tên}!`;
}

void main() {
    string lời_chào = lời_chào("Bình");
    print(lời_chào);
}
```

## String interpolation

Strings use JavaScript-style backtick templates with `${...}` interpolation:

```meo
`こんにちは ${variable}`
```

The interpolation expression is enclosed by `${` and `}`.

Substitutions accept strings, numeric values, Boolean values and `char4`. Resolve a guarded result with `??` or `?? throw` first. Object handles, callable values, records, native pointers and void
expressions cannot be interpolated directly. Convert an eligible value
explicitly before substituting it. The compiler checks each substitution
during analysis, including editor diagnostics, before generating C.

---

[Language reference](README.md) · [Documentation index](../README.md)
