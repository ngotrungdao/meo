# Strings and interpolation

> **Status:** current · **Authority:** language rules · **Owner:** language design

## String values

`string` is an immutable UTF-8 value. Use `v_` for string bindings. A typed string variable or field starts as an empty string when it has no initializer. Double-quoted literals and backtick templates can initialize strings, pass into functions, and return from functions. Equality uses exact UTF-8 contents.

Call built-in string methods with `.` on a non-null receiver. Arguments are
positional. The receiver and arguments are evaluated once in written order.
No import or explicit type arguments are needed. For example,
`" 42 ".trim().parseInt64()` returns `42`. A failed strict parse throws
`ConversionError` at the call site. A failed `tryParse` returns `null`.

Assignment evaluates and prepares the new string before releasing the previous buffer. String parameters have independent value semantics, and temporary buffers are released when evaluation finishes.

| Operation | Behavior |
| --- | --- |
| `a + b` | Concatenates two strings into a new value. |
| `s.contains(part)`, `s.startsWith(prefix)`, `s.endsWith(suffix)` | Test exact UTF-8 content and return `bool`. |
| `s.trim()` | Returns a string with leading and trailing Unicode whitespace removed. |
| `s.replaceAll(old, replacement)` | Replaces non-overlapping matches from left to right. An empty search inserts the replacement at each code-point boundary, including both ends. |
| `s.byteLength()` | Returns the byte count as `int64`. |
| `s.codePointCount()` | Returns the Unicode scalar count as `int64`. Combining marks count separately. |
| `s.tryParseInt8()`, `s.tryParseInt16()`, `s.tryParseInt32()`, `s.tryParseInt64()`, `s.tryParseUInt8()`, `s.tryParseUInt16()`, `s.tryParseUInt32()`, `s.tryParseUInt64()` | Parse strict decimal integer text into the named nullable type, or return `null` for invalid text or a value outside that type's range. |
| `s.parseInt8()`, `s.parseInt16()`, `s.parseInt32()`, `s.parseInt64()`, `s.parseUInt8()`, `s.parseUInt16()`, `s.parseUInt32()`, `s.parseUInt64()` | Return the named non-nullable integer type or throw `ConversionError` for invalid text or overflow. |
| `s.tryParseFloat32()`, `s.tryParseFloat64()` / `s.parseFloat32()`, `s.parseFloat64()` | Parse strict decimal floating-point text; `try` forms return nullable values, and strict forms throw `ConversionError` on failure. |
| `s.tryParseBool()` / `s.parseBool()` | Parse exactly `true` or `false`; the `try` form returns `bool?`, and the strict form throws `ConversionError` on failure. |
| `s.tryParseChar4()` / `s.parseChar4()` | Parse exactly one valid UTF-8 Unicode scalar into `char4?` or `char4`; strict parsing throws `ConversionError` on failure. |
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

String methods use `.` on a non-null string. Use `??` to supply a value before calling a method on a nullable string.

Integer parsers accept one or more ASCII decimal digits, optionally preceded
by a single `+` or `-`, and accept leading zeros. Signed parsers accept the
entire range of their result type. Unsigned parsers accept the full unsigned
range; `-0` is accepted as zero, but other negative values are rejected. They
reject whitespace, separators, prefixes, non-ASCII digits, embedded NUL,
trailing characters, and out-of-range values. Use `s.trim()` first to accept
surrounding Unicode whitespace. Parsing does not allocate or depend on the
host locale.

Float parsing accepts an optional sign, ASCII decimal digits with an optional decimal point, and an optional signed `e` or `E` exponent. At least one digit is required in the significand and, when present, in the exponent. It rejects whitespace, separators, non-ASCII digits, embedded NUL, NaN, and infinity. Results round to nearest with ties to even, independently of locale and the floating-point rounding mode; representable subnormal results are accepted, finite overflow fails, and underflow can round to signed zero. Parsing does not allocate.

Boolean parsing accepts only the lowercase strings `true` and `false`. The nullable and strict forms use the same accepted input; strict parsing throws the catchable built-in `ConversionError` on failure.

`parseChar4()` accepts exactly one valid UTF-8 encoded Unicode scalar,
including U+0000. Empty strings, multiple scalars, malformed UTF-8, surrogate
values, and values above U+10FFFF fail; the nullable form returns `null`, and
the strict form throws the catchable built-in `ConversionError`.

Only methods with a language tag tailor casing. Case operations do not normalize text. For canonical equality compare `a.normalizeNFC() == b.normalizeNFC()`. Use `==` for exact equality and `compare()` for case-sensitive order.

A slice requires `0 <= start <= end <= s.codePointCount()`. Equal bounds return an empty string, including at the end of the source. Invalid bounds raise a runtime error. Unicode scalar offsets can separate a combining mark from its base character.

```meo
// stdout: Xin chào, Bình!
import std.console { print };
string lời_chào(string v_tên) {
    return `Xin chào, ${v_tên}!`;
}

void main() {
    string v_lời_chào = lời_chào("Bình");
    print(v_lời_chào);
}
```

## String interpolation

Strings use JavaScript-style backtick templates with `${...}` interpolation:

```meo
`こんにちは ${variable}`
```

The interpolation expression is enclosed by `${` and `}`.

Substitutions accept strings, numeric values, Boolean values and `char4`,
including nullable values. An absent value or the literal `null` appends
`null`. Object handles, callable values, records, native pointers and void
expressions cannot be interpolated directly. Convert an eligible value
explicitly before substituting it. The compiler checks each substitution
during analysis, including editor diagnostics, before generating C.

---

[Language reference](README.md) · [Documentation index](../README.md)
