# Console input and output

> **Status:** current · **Authority:** package API · **Owner:** standard library

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Separate EOF from empty input and resolve skipped arguments before print or interpolation.

Import `std.console` explicitly. Use `print` for a value followed by a
newline. The [package source](../../stdlib/console/src/console/api.meo) also
defines text writes, error output and asynchronous variants.

## Console input

`std.console` and its compatibility spelling `builtin.console` provide synchronous, potentially blocking line input.

```meo
// project: app
// stdout: Enter a line: You entered: Ada
// stdin: Ada\n
module app;
import std.console { print };
import std.console;

void main() {
    console.write("Enter a line: ");
    console.LineResult lineValue = console.readLine();
    if (!lineValue.available) {
        print("End of input");
    } else {
        print(`You entered: ${lineValue.value}`);
    }
}
```

`readLine()` removes the line ending (`\n` or `\r\n`). A blank line has `available == true` and an empty `value`. EOF before any input has `available == false`. A final unterminated line is available once. Input is UTF-8. Invalid UTF-8 and I/O failures throw the catchable `console.ConsoleError`, which has `string operationValue`, `int64 codeValue`, and `int64 offsetValue` fields. Encoding errors have operation `encoding`, code `0`, and the byte offset of the invalid sequence; I/O errors have operation `read` and offset `-1`. Out-of-memory remains a fatal runtime failure with cleanup.

On a Windows console, an unmatched high surrogate immediately before CRLF raises an encoding error and consumes both line-ending characters. Ctrl+Z followed by Enter signals EOF and subsequent reads also return `null`. If text precedes Ctrl+Z on that line, the text is returned first. In redirected input, byte `0x1A` is ordinary input.

`write(string)` writes to standard output without appending a newline and submits it directly to the host before returning, so a prompt is visible before a subsequent `readLine()`. It throws `console.ConsoleError` with operation `write` for output or flush errors; encoding errors use the same contract as input. I/O error codes come from the host C runtime or, for Windows console calls, the Windows API. Output may already be partially written when an error is reported. Windows redirected output expands LF to CRLF. POSIX output preserves the supplied bytes.

`writeError(string)` has the same UTF-8 validation, newline, flushing, partial-write, and error behavior, but writes to standard error. Output and flush failures use operation `writeError`; encoding errors use operation `encoding`. It does not write to standard output.

On output failure, `offsetValue`
reports the confirmed source UTF-8 byte count accepted by the host for
synchronous and asynchronous calls. Zero means no bytes were accepted.
A byte stream can stop inside a scalar. Windows counts a complete surrogate
pair or expanded CRLF against the original UTF-8 input. A failure halfway
through either pair has no corresponding source offset and reports `-1`.
Repeating a message after partial or unknown progress can duplicate output.

The asynchronous console functions
suspend the calling task and return the same result types as their synchronous
counterparts. Call them directly outside atomic blocks and cleanup.

```meo
// project: app
// stdout: Name: Ada
// stdin: Ada\n
module app;
import std.console as io;

void main() {
    io.writeAsync("Name: ");
    io.LineResult nameValue = io.readLineAsync();
    if (!nameValue.available) {
        io.writeErrorAsync("End of input\n");
        return;
    }
    io.printAsync(nameValue.value);
}
```

An overlapping read or concurrent async write to the same stream can
raise `ConsoleError("busy", 0, -1)`. Cancelling a pending async read
preserves input already collected by the adapter. The next synchronous
or asynchronous read resumes that line. For example, if the adapter
collected `hel` before cancellation and the user then enters `lo` followed
by Enter, the next read returns `hello`. Write failures report offset
-1 because delivery is uncertain. Retrying may duplicate output.
See cancellation and host limits.

For a complete interactive example including integer parsing, invalid-input retry, and EOF handling, see [78_console_input](../../examples/78_console_input/app/main.meo).

---

[Standard library](README.md) · [Documentation index](../README.md)
