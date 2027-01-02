# Standard library

> **Status:** current · **Authority:** navigation · **Owner:** standard library

## Phase 48 package contracts

The [language migration](../guides/migration.md#phase-48-migration) changes
public APIs. Preserve the following distinctions when porting callers.

| Package | Required distinction |
| --- | --- |
| text and numeric conversions | Successful zero, false or NUL versus invalid text or out-of-range conversion. Use throwing conversions when required and concrete status records for recoverable parsing. |
| console, io and process | End of input versus an empty line, incomplete delimiter versus empty segment, no exit status versus exit code zero, absent argument versus empty argument. |
| cli and regex | Missing default, absent flag argument and unmatched capture differ from explicit empty text. |
| json | A missing child differs from `Kind.Null`. A writer with no key must still allow an explicit empty key on an object. |
| http and WebSocket | Incomplete header or frame, successful empty body, closed connection and protocol failure are different outcomes. |

Use top-level `text.tryParseInt64(input)` for a `ParseInt64Result` with
`success` and `value`. Other primitive widths follow the same naming.
Use `input.parseInt64()` in methods and handle `ConversionError`.
`console.readLine()` and `readLineAsync()` return a `LineResult` with
`available` and `value`. For argument defaults use `process.argumentOr`.
For CLI options use `hasValue` and `valueOr`. Register a default with
`optionDefault`. Use ordinary `option` when there is none.

Use `writer.beginObject()` at the root or in arrays and
`writer.beginObject("key")` for a named field. The other writer operations
likewise omit the key argument for unkeyed output. For streaming reads,
check the operation's completion status before retrieving its text.

Result records remain ordinary values. Test the status before using the
payload. Domain failures must not turn allocation, encoding or native errors
into a successful missing result. Do not infer missing data from the payload.

- [Standard package directory](packages.md)
- [Ordering, traversal and byte transfers](algorithms.md)
- [Console input and output](console.md)
- [Building values and documents](data.md)
- [Filesystem operations](filesystem.md)
- [Addresses, sockets, TLS and HTTP](networking.md)
- [Process arguments and child processes](process.md)
- [Regular expressions](regex.md)
- [Math, time, randomness and command tools](utilities.md)

---

[Documentation index](../README.md)
