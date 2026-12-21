# 8.3.1 Console and basic process audit

This records behavior before extraction. See the [8.3.4 operations](core-packages.md#console-operations-in-834) and [8.3.5 process functions](core-packages.md#process-arguments-and-exit-status-in-835) for the current providers. The [package design](core-packages.md)
defines the destination. The installed console and process modules originally
supplied module declarations. [Module resolution](../../compiler/src/compiler_modules.c)
and [builtin installation](../../compiler/src/compiler_builtins.c) supplied
the API. For CLI builds, `std.console` and `std.process` share declarations
and exception identities with their respective `builtin` imports. Preserve
file-local aliases, selective imports and the compiler-only embedding path.

## Observable contracts

All six functions are synchronous, accept positional arguments and can be
used as function references. They require no unsafe block. The compiler
accepts direct calls inside atomic blocks. A blocking host read can still
delay progress.

| Function | Result and effects |
| --- | --- |
| `readLine() -> string?` | Empty line gives a present empty string. Return a final partial line once, then null on repeated EOF. |
| `write(string)` | Write to stdout without a newline. Validate UTF-8 and flush pending output before writing. Flush redirected output afterwards. |
| `writeError(string)` | Same behavior on stderr. A failed write can leave partial output. |
| `argumentCount() -> int64` | Exclude the program name. |
| `argumentAt(int64) -> string?` | Zero-based. Negative and past-end indices yield null. An empty argument stays present. |
| `setExitCode(int64)` | Accept 0 through 4294967295. Default zero. Last valid assignment wins. Invalid input preserves the previous value. Execution continues. |

### Console

[Console runtime](../../compiler/runtime/console_runtime.h) distinguishes
Windows terminals from redirected streams. Terminal input decodes UTF-16
surrogate pairs, handles LF, CRLF and lone CR with lookahead, and remembers
Ctrl+Z as EOF. Redirected input reads binary bytes through LF, strips one CR
immediately before LF, retains a trailing CR at EOF and treats byte 0x1a as
data. Validate the complete line as UTF-8. Terminal writes convert chunks
of up to 512 UTF-8 bytes at scalar boundaries and retry short writes.
Redirected writes preserve embedded NUL and use CRT newline translation.

`ConsoleError` carries `v_operation`, `v_code` and `v_offset`. Encoding
errors use `encoding`, code zero and a zero-based byte offset (UTF-8 prefix
length for invalid terminal input). Host errors use `read`, `write` or
`writeError`, a host code and offset -1. The owner stack protects the line
buffer during growth. Transfer it once on success and restore the cleanup
boundary on EOF or failure. Keep pending input in runtime state. Standard
handles belong to the host.

### Process

[Process runtime](../../compiler/runtime/process_runtime.h) parses the Windows
command line for each count or nonnegative lookup using `CommandLineToArgvW`.
Release the shell library and free the argument vector with `LocalFree` on
all applicable paths, including allocation failure. Strict two-pass UTF-8
conversion produces owned text. Release temporary bytes if conversion or
vector release fails. No global argument cache or extra strong root is needed.

`ProcessError` carries `v_operation` and `v_code`. Operations include
`arguments` for host failures, `encoding` for invalid UTF-16 (1113) and
`exitCode` for invalid status (zero). Both early return and fallthrough must
observe the status after cleanup. A finally block can change it. Fatal
failure returns 1. Keep child processes, pipes, `StreamReady` and their
shared error identity working behind the separate child feature gate.

## 8.3.2 Private runtime primitives

The [shared emitter](../../compiler/src/codegen/c/emit_c_builtin.c) maps
resolved functions to these five synchronous operations. They are internal
to generated C. No source-level escape hatch, public native ABI or new
strong root is required.

| Primitive | Input lifetime | Success payload |
| --- | --- | --- |
| `vo_console_read_line()` | No input | `VoConsoleResult` with `eof` or transferred `text` |
| `vo_console_write(text, to_error)` | Borrow `VoString` through the call. The Vo4 wrapper selects stdout (0) or stderr (1). | No payload |
| `vo_process_count()` | No input | `VoProcessResult.count` as int64 |
| `vo_process_argument(index)` | int64 by value | `present` and transferred `text` when present |
| `vo_process_set_exit_code(code)` | uint32 checked by Vo4 | No payload or failure |

A non-null `operation` is a static error label. Check it before reading
any payload. The binding raises the appropriate module exception with the
code and, for console operations, offset. No owned result escapes failure.
Direct calls evaluate each argument once, restore the cleanup mark
and register nullable text with its owner. Callable wrappers return the
same result to the caller for ownership. Neither path retains borrowed input.

Startup argument capture and final status retrieval are entry-point hooks.
[Runtime selection](../../compiler/src/codegen/c/emit_c_runtime.c) still
uses installed declarations for basic support. Child construction and
receiver operations separately request child, pipe and streaming code
during lowering. Native tests that exercise these internals must generate
a program using a child. Keep printing and fatal reporting independent.

## Extraction decisions

- **8.3.2–8.3.5** [Runtime selection](../../compiler/src/codegen/c/emit_c_runtime.c)
  depends on builtin imports, even unused ones. Track primitive needs explicitly before removing those
  flags. Preserve startup argument handling and [entry return](../../compiler/src/codegen/c/emit_c_dispatch.c)
  independently of import spelling, including the [shared Linux and macOS startup path](core-packages.md#macos-process-arguments-in-8371). Keep fatal reporting available without library imports.
- **8.3.6** [Windows compatibility checks](core-packages.md#console-compatibility-in-836) cover Unicode, EOF, errors and flushing.
- **8.3.7** [Function reference compatibility](core-packages.md#function-references-in-837)
  covers all six public functions. Direct calls and references both run
  the Vo4 bodies. Uncaught errors retain provider and application frames.
- **8.3.8** [Standard printing](core-packages.md#printing-after-838) now
  uses ordinary generic calls and interpolation. Each line flushes stdout
  and write failures raise `ConsoleError`. Allocation probes exercise the
  temporary string, including failure during formatting.
- **8.3.9** [Compiler integration](core-packages.md#compiler-integration-in-839)
  shares the Vo4 declarations with C embedders and uses normal call cleanup
  for the five private runtime operations.
- **8.3.10** Windows verification covers provider identity, direct and
  callable operations, child APIs, diagnostics and cleanup.

## Windows verification

The [console suite](../../tests/fixtures/console_input_tests.py) covers
redirected streams, pseudo-console input, prompts and allocation failures.
The combined fixture calls all six functions through aliases, catches errors
through legacy imports and checks retained status. The process arguments
and CLI status suites cover quoting, Unicode, child behavior, cleanup and
exit propagation.

The [shared allocation sweep](../../tests/fixtures/test_support.py) measures
each baseline before injecting faults. It fails one allocation at a time,
then repeats the test with every allocation from that position onward
failing. It checks the output produced before failure, the fatal diagnostic
and the exit status. The [allocation probe](../../tests/fixtures/allocation_probe.c)
checks outstanding blocks and bytes, balanced allocation counts and invalid
frees. The CLI suite also compares the uncaught exception trace with and
without allocation accounting.

The 8.3.10 Windows run exercised 126 console and 42 CLI allocation positions
in both modes. These counts describe the tested paths and can change as the
implementation evolves. Package and child-process probes separately check
compiler cleanup, native handles, pipe failures and shutdown.
