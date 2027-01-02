# Process arguments and child processes

> **Status:** current · **Authority:** package API · **Owner:** standard library

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Keep an unavailable exit code distinct from successful exit zero, and missing arguments distinct from empty text. The earlier examples below describe the Phase 47 baseline.

## Process arguments

On Windows, Linux and macOS, import `std.process` or use the compatible `builtin.process` spelling.

| Function | Result |
| --- | --- |
| `process.argumentCount()` | Number of arguments, excluding the executable name, as `int64`. |
| `process.argumentAt(index)` | Read a zero-based argument. An invalid index throws `ProcessError`. |
| `process.argumentOr(index, fallback)` | Return the fallback only for a missing argument. An empty argument stays empty. |
| `process.setExitCode(code)` | Set the exit status to return when `main` finishes. |

Empty arguments are empty strings, not `null`. Windows uses `CommandLineToArgvW` rules; Linux and macOS borrow the host argument vector for the lifetime of the executable. Quoting and shell expansion happen before the program reads arguments. Each retrieved argument is copied to an independent UTF-8 string. A malformed UTF-16 argument on Windows or invalid UTF-8 argument on Linux or macOS throws `process.ProcessError` with operation `encoding` and the OS error code (`EILSEQ` on Linux and macOS). Other Windows failures use operation `arguments` and the Windows error code. The count does not decode argument contents. Out-of-memory remains a fatal runtime failure with cleanup. Other backends report `ProcessError` with operation `unsupported` and code `0`.

The exit code defaults to zero. `setExitCode` accepts an `int64` in the Windows unsigned 32-bit range `0`–`4294967295`; invalid values throw `ProcessError` with operation `exitCode` and code `0`, without changing the prior status. It does not terminate execution: normal returns, scope cleanup, and `finally` blocks still run, and the last valid value set before `main` returns wins. Uncaught exceptions and fatal runtime failures retain their failure status instead. Windows exposes all 32 bits; other operating systems may expose only the low 8 bits, so use `0`–`255` for portable scripts.

See [79_process_arguments](../../examples/79_process_arguments/app/main.meo) for a runnable example.

### Streaming child processes

Use `std.io.Buffer.readPipeAsync(child, error, max, ms)` and
`writePipeAsync(child, ms)`. They wait for the corresponding pipe using
`waitAsync` and return the transferred byte count. A timeout throws `io.PipeTimeout`. EOF still returns `-1`.
A completed attempt retains the underlying pipe's return convention.
Choose stderr with `error = true`. Keep both owners alive across suspension
and retry a partial transfer with the remaining budget.

`std.time.remainingMillis(start, budget)` uses a monotonic instant, rejects
negative budgets and clamps elapsed budgets to zero. `std.time.delayAsync(ms)`
suspends the calling task for a scheduler delay from 0 through 4294967294 ms.
See the [runnable example](../../examples/concurrency/README.md).

On Windows and experimental Linux, `std.process` also supports owned children with separate arguments and binary streaming:

```dart
List<string> argumentsOwner = new List<string>();
argumentsOwner.add("--version");
List<string> argumentsView = argumentsOwner;
process.ChildProcess childOwner = new process.ChildProcess("program", argumentsView);
NativeBuffer bytesOwner = new NativeBuffer(4096);
```

`ChildProcess` is an ordinary owning class. A fresh strong local or an
embedded field owns its private native resource. A weak reference does
not keep the child alive. Owners cannot be copied or captured by a closure.
The constructor accepts a weak `List<string>`; a null or expired list throws `ProcessError`. Arguments are borrowed only during construction. The executable and arguments are separate; no shell is invoked implicitly. On Windows, an absolute path is used directly; a bare name is looked up with `SearchPathW` using the current `PATH`, adding `.exe` if there is no extension. `PATHEXT` is not used. Windows relative paths containing separators are not yet supported; relative `PATH` entries are relative to the working directory. Windows command-line quoting targets the usual Windows argument parsing rules; programs with custom parsers may interpret arguments differently. Linux uses `posix_spawnp`, accepts relative paths, and requires `posix_spawn_file_actions_addclosefrom_np` to prevent unrelated descriptor inheritance; if unavailable, launch reports `platform` with `ENOSYS`. macOS uses `posix_spawn` with close-on-exec by default. For a name without a slash, the process package searches `PATH` in order, using the system default when unset and the current directory for empty entries. An executable text file without a recognized interpreter reports `start` with `ENOEXEC`. No shell retry occurs. Executable and argument strings must be UTF-8 and contain no NUL.

For Android feasibility testing, generated C uses a separate child-launch path
that requires kernel and sandbox support for `close_range` with
`CLOSE_RANGE_CLOEXEC`; syscall errors report a `start` error. A sandbox that
terminates the child for a forbidden syscall can instead expose a signal exit
status. This does not yet make Android a supported compiler target.

| Method | Result |
| --- | --- |
| `readStdout(buffer, offset, length)`, `readStderr(buffer, offset, length)` | Bytes copied, `0` for no progress, or `-1` for EOF. |
| `writeStdin(buffer, offset, length)` | Bytes accepted into bounded runtime storage, or `0` if busy. Acceptance does not guarantee delivery; a later operation can report a write failure. |
| `closeStdin()` | `true` when closed (including an already-closed stdin), or `false` while a write is pending. |
| `wait(interests, timeoutMs)` | A `process.StreamReady` flags value with the requested ready streams and/or `Exit`; `none` on timeout. |
| `waitAsync(interests, timeoutMs)` | Same readiness result as `wait`. Parks the task until an event or deadline and rechecks the requested interests. Cannot run inside atomic blocks or cleanup. |
| `exitCode()` | Returns the exit status as `int64`. Check readiness first. A running child raises `ProcessError`. Windows returns the unsigned 32-bit status; Linux returns `128 + signal` for signal termination. |

`yield()` gives the next runnable task a turn. `yield(delayMs)` accepts
one positional `int64`. A positive delay parks a scheduled task on the
monotonic deadline queue. A nonpositive value acts like `yield()`.
Without a task scheduler both forms evaluate arguments and continue
immediately. Neither form is a wall-clock sleep guarantee.
Child readiness
uses timed yields only when a scheduler is present.

Read and write operations require a strong local `NativeBuffer`, a nonnegative buffer offset, and a positive length within the buffer. Transfers can be partial; callers must retain unsent data and retry. The runtime does not retain the caller's buffer after a method returns. `StreamReady` flags are `Stdout`, `Stderr`, `Stdin`, and `Exit`. A timeout of `-1` waits indefinitely; `0` polls; finite timeouts are milliseconds through `4294967294`. EOF counts as read readiness. Wait only reports requested interests, so omit stdin when waiting only for output. Service both output streams and stdin as needed: an ignored full output pipe can block the child, including when waiting for exit.

Failures throw `process.ProcessError` with an operation and OS error code. If stdin has failed or been closed, waiting for stdin readiness reports an error; unrelated stdout and stderr can still be drained. Other backends report `unsupported`. Scope exit, return, exception and fatal cleanup request termination of the owned Windows job or POSIX process group and release handles. Descendants that leave the group can survive. See process cleanup for the 250 ms wait budget, exit status retention and host requirements. Windows reserves a completion callback before launch so pending pipe storage can outlive scope cleanup safely. Linux and macOS reserve shared reaping capacity before spawning. Linux and macOS use nonblocking pipes, report bytes actually written without retaining a pending write, and use pidfd and kqueue respectively for exit notifications. Cleanup failures are reported, but the OS may refuse termination or handle release. Tests cover full-duplex binary pressure, timeouts, EOF, launch errors, exceptions, and allocation and handle cleanup; they are not a formal leak-freedom proof.

On Windows, if terminating a child fails with access denied, cleanup waits up to 250 ms for its process handle to signal: the child may already be exiting. If exit is not confirmed, cleanup reports the termination failure; a failed confirmation wait is also reported. A slowly exiting child can therefore still produce a warning, and a genuine OS refusal cannot be guaranteed to stop the child.

See [89_process_streams](../../examples/89_process_streams/app/main.meo) for a runnable example that closes stdin and prints stdout and stderr bytes.
See [90_process_utf8](../../examples/90_process_utf8/app/main.meo) for a full-duplex example with explicit UTF-8 conversion. Child output is not necessarily UTF-8; use the binary API when its encoding is unknown.
See [80_cli_status](../../examples/80_cli_status/app/main.meo) for stderr and exit-code handling.

---

[Standard library](README.md) · [Documentation index](../README.md)
