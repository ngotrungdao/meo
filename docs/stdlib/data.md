# Building values and documents

> **Status:** current · **Authority:** package API · **Owner:** standard library

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Separate unkeyed root or array emission from named fields. Preserve empty keys and JSON null nodes. The earlier examples below describe the Phase 47 baseline.

## Building and reading data

- [std.bytes](../../stdlib/bytes/src/bytes/api.meo) uses caller-owned NativeBuffer
  storage. A cursor holds a position. Reserve checks available capacity without
  growing the allocation. Read and write unsigned fields of one through eight
  bytes with an explicit little-endian flag. Validate before advancing.
  Use moveRange within one buffer and copyRange across distinct buffers.
- [std.builder](../../stdlib/builder/src/builder/api.meo) owns fragments up to
  a byte limit. Join once with snapshot, then reset for reuse. Prior snapshots
  survive. Pass a caller-owned `builder.Line` as the last argument to `scanLine`.
  On false, keep the unconsumed bytes when a nonfinal chunk ends mid-line. Decode complete lines, including the final unterminated line.
- [std.order](../../stdlib/order/src/order/api.meo) provides stable string
  sorting and lowerBound on sorted data. Use exact spelling for ordering.
  Do not mutate input during traversal. compareInteger accepts canonical
  signed decimals. scaleInteger doubles up to 64 times with a caller-specified
  result length. Validate C type ranges separately.

## Structured documents

```meo
// stdout: {"n":18446744073709551616}
import std.json;
import std.console { print };

void main() {
    own json.Document docOwner = new json.Document("{\"n\":18446744073709551616}", 128, 8, 4);
    print(docOwner.encode(false, 128));
}
```

[std.json](../../stdlib/json/src/json/api.meo) owns a flat tree. Supply input
bytes, node count and depth limits (maximum depth 100). Keep the document
alive when using `json.Node nodeView`. A missing child yields a null weak
reference. JSON null has its own node. The document checks node identity.
Foreign, expired and independently constructed handles fail validation.
Duplicate keys fail within each object. The parser follows parent indices
when a container closes. The encoder keeps pending nodes in an explicit
list. Both support depth 100 without recursive descent. Use the sibling
cursor for sequential scans. Repeated positional lookup starts from the
first child each time. Number tokens retain their spelling. Encoding sorts
keys and escapes non-ASCII scalars. Pretty output uses two spaces and a
final newline. Filter large tool output before parsing. Both the input and
tree may be live together.

[std.toml](../../stdlib/toml/src/toml/api.meo) keeps source and parser state
inside a native resource. Use paths like /input/header and /items/0.
Escape a tilde as ~0 and slash as ~1. Read copied strings, signed integers
and Booleans. Check types before access. The package includes floatAt,
`calendarAt(path, calendar)` with a caller-owned `toml.Calendar` and a
validated scalar writer. The [vendored parser](../../third_party/tomlc17) supplies
syntax diagnostics. When parsing fails after a key was recognized,
`TomlError.pathValue` holds the key as written, including quotes and dots.
For an inline table the failing inner key takes precedence. `reasonValue`
carries the parser message and line when available. Failures before a
key is known leave `pathValue` empty. Lookup errors still use the requested
slash path. The [packaging script](../../scripts/sync_toml.py) applies
the diagnostic changes only to the standard package. Package selection
stays with the driver.

## Text and numbers

```meo
// stdout:
import std.text;
import std.format;

void main() {
    own text.Tokens pairOwner = new text.Tokens("x=a=b", text.SplitMode.Once, "=", 2, 64);
    string keyValue = pairOwner.at(0);
    string valueData = pairOwner.at(1);
    string displayValue = format.fixed(2.125, 2);
}
```

[Tokens](../../stdlib/text/src/text/tokens.meo) bounds item count and input
bytes. Delimiter and Once keep empty fields. Words skips Unicode whitespace.
Lines handles CR, LF and CRLF without inventing a line after the last terminator.
Pass a caller-owned `text.Token` to `text.scanWord(buffer, at, limit, tokenOwner)`.
Read its text and next byte offset when the call returns true. The split helper appends
to a caller's list and rolls back additions on failure. escape and unescape
handle double quotes, backslashes, CR, LF and tab. Use the document writers
for serialization.

[Fixed and scientific](../../stdlib/format/src/format/api.meo) take finite
binary64 values and 0–64 fractional digits. They round the actual binary
value to nearest with ties to even, preserve negative zero and use a decimal
point independent of locale. radix accepts signed integers and bases 2–36.
Alignment and padding measure Unicode scalars. Terminal column width can differ.
Output limits for padded and escaped strings count UTF-8 bytes.

## Documents

Keep the JSON document alive for every `json.Node nodeView`. A node is a
weak reference. Missing children return null.
A JSON null has its own node. requireField and typed reads report a JSON
Pointer path with escaped keys. For [json.Writer](../../stdlib/json/src/json/writer.meo),
use null keys at the root and in arrays, and string keys inside objects.
Close each container with end(). Only publish snapshot() after it succeeds.
It validates structure, depth and duplicate keys.

Feed json.Lines one byte at a time. A line feed or finish() returns the validated
line, or null for an empty record. Set byte and node limits per record.
Drop the reader after an error. Each record is buffered in memory.
This supports JSON Lines, including a final unterminated record.

TOML `floatAt(path)` and `calendarAt(path, calendar)` use the existing
document paths. Allocate `toml.Calendar calendar = new toml.Calendar();` first. Check the
calendar kind before interpreting fields, especially offsets. The
[TOML writer](../../stdlib/toml/src/toml/writer.meo) creates quoted root
keys and scalar values. Use writeCalendar with a TOML date or time literal.
snapshot() reparses the result. Tables, comments and formatting are outside
this writer's scope. The TOML writer can copy prior content repeatedly.
The implementation stores JSON fragments and joins them at snapshot time.
Validation still uses the document parser, with node storage reserved from
the actual number of values written. JSON Lines buffers uint8 elements.
Allow space for both fragments and validation scratch.

## Encoding

[std.encoding](../../stdlib/encoding/src/encoding/api.meo) accepts arbitrary
bytes including zero. Encoders read the first n bytes. The last argument is
the maximum ASCII output size. Decoders return the number of bytes written.

| Encode | Decode | Format |
| --- | --- | --- |
| `hex(srcOwner, n, limit)` | `decodeHex(text, outOwner)` | Uppercase output, either case accepted, complete pairs required |
| `base64(srcOwner, n, false, limit)` | `decodeBase64(text, false, outOwner)` | Standard alphabet with required padding |
| `base64(srcOwner, n, true, limit)` | `decodeBase64(text, true, outOwner)` | URL-safe alphabet without padding |
| `percent(srcOwner, n, limit)` | `decodePercent(text, outOwner)` | Escape all but ASCII letters, digits and - . _ ~ |

Both Base64 modes reject whitespace, the other alphabet, malformed padding
and nonzero unused bits. Percent decoding preserves literal plus signs.
`EncodingError` carries a reason and a zero-based byte offset. Use
[std.bytes.Cursor](../../stdlib/bytes/src/bytes/api.meo) for unsigned
fields one through eight bytes wide with explicit byte order. Use
`std.text.decodeUtf8` when decoded bytes must be valid text.

---

[Standard library](README.md) · [Documentation index](../README.md)
