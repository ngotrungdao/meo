# Standard library revision 57 — Wave B

> **Status:** current · **Authority:** package usage · **Owner:** standard library

Use explicit imports for the new APIs. Existing string methods, argument
passing and Boolean test discovery are unchanged. See the [working examples](../../tests/fixtures/phase22/wave_b.meo)
and the [CLI and logging project](../../tests/fixtures/phase22/service.meo).

## Text and numbers

```meo
import std.text;
import std.format;

void main() {
    text.Tokens s_pair = new text.Tokens("x=a=b", text.SplitMode.Once, "=", 2, 64);
    string v_key = s_pair.at(0);
    string v_value = s_pair.at(1);
    string v_display = format.fixed(2.125, 2);
}
```

[Tokens](../../stdlib/text/src/text/tokens.meo) bounds item count and input
bytes. Delimiter and Once keep empty fields. Words skips Unicode whitespace.
Lines handles CR, LF and CRLF without inventing a line after the last terminator.
Pass a caller-owned `text.Token` to `text.scanWord(buffer, at, limit, s_token)`.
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

Keep the JSON document alive for every `json.Node w_node`. A node is a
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

TOML `floatAt(path)` and `calendarAt(path, s_calendar)` use the existing
document paths. Allocate `toml.Calendar s_calendar = new toml.Calendar();` first. Check the
calendar kind before interpreting fields, especially offsets. The
[TOML writer](../../stdlib/toml/src/toml/writer.meo) creates quoted root
keys and scalar values. Use writeCalendar with a TOML date or time literal.
snapshot() reparses the result. Tables, comments and formatting are outside
this writer's scope. The TOML writer can copy prior content repeatedly.
Revision 59 stores JSON fragments and joins them at snapshot time.
Validation still uses the document parser, with node storage reserved from
the actual number of values written. JSON Lines buffers uint8 elements.
Allow space for both fragments and validation scratch.

## Commands, tests and logs

Declare commands, flags and options on a fresh [cli.Parser](../../stdlib/cli/src/cli/api.meo).
Use parse() for process arguments or parseArgs for a list. Options take a
long name, optional short spelling (empty to omit), required and repeatable
flags and a nullable default. count counts occurrences. value(name, 0) can
return a default. Use --name=-2 for a leading dash, -- for literal arguments
and -h or --help for help. Short options are separate tokens. The harness
compares a generate-support invocation with meo-bind. Its specialized grammar
remains independent.

[Testing helpers](../../stdlib/testing/src/testing/api.meo) throw AssertionError
with details in v_message. Use expectThrows for an arbitrary application
exception or a typed catch for a specific failure. Allocation and assertion
errors propagate through expectThrows. fixture runs setup and body in one
owned temporary directory. withTemp runs only the body. Both release the
tree on return or exception. Keep files and handles scoped to that call.

[Logger](../../stdlib/log/src/log/api.meo) filters by minimum level and writes
one synchronous JSON line with UTC timestamp per event. Pass a
`List<embed log.Field>` of fields created with `new log.Field(key, value, sensitive)`.
The byte limit
includes LF. Sensitive field values become [redacted] before encoding.
Keys, ordinary values and messages are public. Avoid secrets in these.
Console output flushes on write. A file destination requires a single writer,
creates a missing file and closes each write. Errors propagate. A failed
append can leave a partial line. There is no automatic retry, rotation or
power-loss durability guarantee.
