# 8.3.1 Console and basic process audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

This records behavior before extraction. See the [8.3.4 operations](../../language/core-packages.md#console-operations-in-834-and-8313) and [8.3.5 process functions](../../language/core-packages.md#process-arguments-and-exit-status-in-835) for the current providers. The [package design](../../language/core-packages.md)
defines the destination. The installed console and process modules originally
supplied module declarations. [Module resolution](../../../compiler/src/core/compiler_modules.c)
and the former built-in installer supplied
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
| `write(string)` | Write to stdout without a newline. Validate UTF-8 and flush pending output before writing. Submit bytes directly to the host. |
| `writeError(string)` | Same behavior on stderr. A failed write can leave partial output. |
| `argumentCount() -> int64` | Exclude the program name. |
| `argumentAt(int64) -> string?` | Zero-based. Negative and past-end indices yield null. An empty argument stays present. |
| `setExitCode(int64)` | Accept 0 through 4294967295. Default zero. Last valid assignment wins. Invalid input preserves the previous value. Execution continues. |

### Console

#### 8.3.11 Native implementation and ownership

The [native implementation](../../../stdlib/console/native/console.h) uses only
the platform and C library. The [standalone probe](../../../tests/fixtures/console_native_probe.c)
compiles it independently of Meo and checks length-delimited I/O.

#### 8.3.12 Standalone C and managed strings

The original managed result bridge was retired in 8.3.13.

#### 8.3.13 Independent console package

[meo.toml](../../../stdlib/console/meo.toml) selects the C implementation.
[api.meo](../../../stdlib/console/src/console/api.meo) owns the private
`extern "C"` declarations, `unsafe` calls, error conversion and formatting.
The original read and write calls are synchronous and promise `atomic_safe`. Input can block. See [R7](#asynchronous-console-operations-r7) for suspending calls.

* `meoConsoleWrite` borrows a read-only buffer of exactly the encoded byte
  length. A nonzero return is a host error.
* `meoConsoleRead` appends to a local buffer up to its capacity.
  It returns the new length or a negated host error. Byte zero of the
  control buffer reports complete (0), EOF (1), invalid UTF-16 (2) or
  more space needed (3). Bytes one and two indicate whether the
  next read should skip one LF and whether Ctrl+Z ended input.
  R7 stores these two scalar flags in the adapter under exclusive access.
* Meo grows the buffer and decodes after consuming the terminator so
  malformed UTF-8 does not prevent reading the next line. It calls
  `text.decodeUtf8(s_bytes, 0, v_count)` once and translates the slice-relative error
  directly. Local buffers unwind on failure. C retains no pointer.

The [console tests](../../../tests/fixtures/console_input_tests.py) build
a renamed local library and replace its C implementation using the same
compiler executable.

#### Platform behavior

[Package-owned console I/O](../../../stdlib/console/native/console.h) distinguishes
Windows terminals from redirected streams. Terminal input decodes UTF-16
surrogate pairs, handles LF, CRLF and lone CR without reading past CR, and remembers
Ctrl+Z as EOF. Redirected input reads binary bytes through LF, strips one CR
immediately before LF, retains a trailing CR at EOF and treats byte 0x1a as
data. Validate the complete line as UTF-8. Terminal writes convert chunks
of up to 512 UTF-16 units at scalar boundaries and continue short writes.
Redirected writes preserve embedded NUL. Windows expands LF to CRLF in the adapter.

`ConsoleError` carries `v_operation`, `v_code` and `v_offset`. Encoding
errors use `encoding`, code zero and a zero-based byte offset (UTF-8 prefix
length for invalid terminal input). Host errors use `read`, `write` or
`writeError` and a host code. Reads use offset -1. L23 defines output offsets below. The owner stack protects the line
buffer during growth. The decoded string owns an independent copy.
Both buffers unwind on return, EOF or failure. The adapter holds the optional LF and EOF flags across calls. Standard handles belong to the host.

### 8.3.14.12 Console dependency review

The [console module](../../../stdlib/console/src/console/api.meo) imports
`std.text` for complete UTF-8 conversion and `std.native` to catch
`NativeStringError`. Text also imports native. The resolver shares one
provider across these paths. Applications only need `std.console`.
The package requires no process, filesystem or networking dependency.
The [manifest](../../../stdlib/console/meo.toml) supplies the only platform
adapter. No compiler table defines console operations or error fields.

The [adapter](../../../stdlib/console/native/console.h) writes directly through
`meoConsoleWrite`. Windows input stores two flags in the borrowed control buffer. A growth request is valid only when fewer than four bytes
remain, since a terminal scalar can occupy four bytes. Meo checks capacity,
status, error magnitude and flags before retaining state. An invalid reply
or impossible growth raises `ConsoleError("read", 0, -1)`. A real host
failure keeps its error code. The unsafe provider must still respect
pointer bounds and accurately report how many bytes it initialized.

The [dependency test](../../../tests/fixtures/package_independence_tests.py)
builds a locked console-only echo application. Replacing the text provider
in an isolated installation maps input A to B on decode and B to C on
encode. Restoring the provider returns A. An incompatible dependency leaves
the previous executable and lock intact. A separate ordinary console copy
exercises C replacement and restoration with the installed provider isolated.
Generated C contains one copy of each imported adapter. Importing console
also includes native's streaming adapter at module granularity. A program
with no relevant imports omits both adapters.

The [input suite](../../../tests/fixtures/console_input_tests.py) checks invalid
replies, successful recovery and CRLF and supplementary scalars spanning
growth boundaries. Native I/O is synchronous. A blocked call can delay
cleanup until the host returns. Failed writes can leave partial output.
See the [verification log](../../history/urgent-refactor-limitations.md#5-console-dependency-review).

### Console follow-up after basic process extraction

A terminal CR completes a line immediately, including an invalid line.
On the next read, consume one leading LF if present. Otherwise process
the first unit normally. The Windows probe checks the exact input cursor
after CR, so a blocking lookahead fails the test. Redirected input retains
its existing LF and CRLF rules.

### L23 write progress

For `write` and `writeError` exceptions, `v_offset` counts source UTF-8
bytes accepted by the host. Zero means none of this message was accepted.
A count can split a UTF-8 scalar on byte streams. Print includes the
appended newline. A count does not prove that the receiver processed or
persisted the data. Never repeat a message automatically after an error.

- **L23.1 Direct output.** The synchronous path flushes older host output
  first. Both paths submit this message directly using POSIX `write`,
  Windows `WriteFile` or `WriteConsoleW`. Only positive short writes
  advance the suffix. The synchronous caller lends its private UTF-8
  copy with at least eight bytes of capacity. On failure the adapter
  reuses that copy for the offset, leaving the original string intact.
  The asynchronous owner reads its job after worker withdrawal. The
  adapter adds no heap allocation, shared progress variable or retained
  pointer. See the [progress probe](../../../tests/fixtures/console_progress_probe.c).
- **L23.2 Terminal output.** Windows maps completed UTF-16 units back to
  source offsets in a bounded stack table. Detect the terminal with the
  Windows standard handle, since a write-only CRT handle can reject
  `GetConsoleMode`. Redirected output uses the CRT descriptor’s OS handle.
  In `A😀B` the offset after
  the emoji is 5. If only its high surrogate was accepted, the offset
  is -1 until the second unit is accepted.
- **L23.3 Redirected output.** Windows emits CRLF for each LF, independent
  of the CRT text mode. In `A\nB` the offset after CRLF is 2, while an
  interruption between CR and LF gives -1. POSIX forwards bytes unchanged.
  Impossible host counts also produce -1. See the
  [Windows boundary probe](../../../tests/fixtures/console_boundary_probe.c).

Keep synchronous calls scoped. The child pipe backend does not own the
host terminal and cannot safely close it to wake a blocked call.
[Remaining work](../../language/improvements.md#console-review-after-stdprocess-extraction)
covers blocking host calls and unused dependencies.

### Asynchronous console operations (R7)

The [Meo package](../../../stdlib/console/src/console/api.meo) exposes
`readLineAsync()`, `writeAsync(string)`, `writeErrorAsync(string)` and
`printAsync<T : value>(T?)`. The calls suspend the caller and are rejected in
atomic blocks and cleanup. R7.1 replaced R7's blocking pool jobs with
[local readiness registrations](../../language/native-packages.md#local-readiness-registrations).
Install compiler and library revision 30 together.

#### Cancellation and input recovery (R7.1)

Each call owns one strong local native registration. The package shares
up to three workers across stdin, stdout and stderr (L20). Each stream
allows one active async operation. Independent streams can proceed while
another blocks. The pool starts workers on demand, reuses idle workers
across streams and rejects a competing writer before starting a thread.
A complete line retained after cancellation needs no worker.

The pool lock protects assignment and withdrawal. Host I/O and scheduler
notification run outside it. A worker clears the assignment after its
last access to the job. Only the non-reused notification ID can outlive
that acknowledgement. The owner waits for withdrawal before freeing
staged bytes. Shutdown wakes and joins the workers before releasing the
pool's handles and any unclaimed input. No managed pointer is retained.

- **Input.** One reader holds the adapter gate. The adapter keeps one
  pending line, including its length, completion status and terminal
  decoding state. Collection and delivery are separate. The caller copies
  the complete result into a local buffer and commits consumption before
  decoding it. Cancellation before that handoff preserves the prefix or
  complete line for the next `readLine` or `readLineAsync`. Invalid encoding
  still consumes that line and reports the original byte offset. The
  runtime releases unclaimed storage after all workers join.
- **Output.** The job owns a byte copy. An overlapping async write on
  the same descriptor can return `busy`. Sequence calls to order output.
  Never replay a message on failure. Report `write` or `writeError`
  with [known byte progress or -1](#l23-write-progress). Bytes already delivered cannot be withdrawn.
- **Windows.** Use `CancelSynchronousIo` only while the worker owns this job.
  Repeat during withdrawal to cover the gap before a call begins. Use
  terminal Unicode APIs for console handles and direct descriptor or
  handle access for redirection. No task closes a host handle.
- **Linux and macOS.** Poll the stream and a worker's wake pipe together.
  Read without stdio read-ahead and write in small pieces, advancing only
  by confirmed progress. Each withdrawal
  consumes its wake byte before reuse. Linux temporarily blocks SIGPIPE on the writing thread.
  Darwin temporarily suppresses it on the descriptor. Direct writes leave no package output to replay at process exit.
- **Limits.** The operation budget covers active staging. Input growth
  also respects `MEO_STREAM_BYTES`. Retained bytes stay charged to the
  heap until consumption or shutdown. Avoid mixing external buffered
  stdio with descriptor reads. Cancellation cannot restore input which
  the terminal driver discarded before returning it to the package.
  Synchronous calls can still block. An in-progress kernel call on a
  stalled file, a noninterruptible device or a descriptor shared with
  outside writers can delay withdrawal. No hard shutdown deadline is
  promised.

The [interactive suite](../../../tests/fixtures/console_input_tests.py)
holds stdin open, leaves output undrained, exercises reader contention
and verifies recovery of a prefix through both public input paths.
The [reuse probe](../../../tests/fixtures/console_pool_probe.c) injects a
failed startup and verifies one successful start for 192 sequential calls.
A separate test blocks stdin and stdout while stderr reports a busy writer.

### Process

[Process adapter](../../../stdlib/process/native/process.h) parses the Windows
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

## Section 7 process startup

<a id="832-private-runtime-primitives"></a>
Revision 14 supersedes the three private runtime primitives from 8.3.2.
The [Meo provider](../../../stdlib/process/src/process/api.meo) validates
status, handles absent arguments and translates platform and decoding
errors. The [native adapter](../../../stdlib/process/native/process.h)
uses ordinary synchronous C calls. It defines `MEO_HOST_STARTUP` to
request the runtime's POSIX entry handoff. The host vector belongs to
the host for the lifetime of main. The adapter reads it only during the
call. On Windows each query releases the shell library and argument
vector before returning to Meo, including conversion failures.

`meoProcessCount` requests the count excluding the program name using
index -1 and a null output pointer. It needs no Meo buffer, including
during `finally`. Windows still releases its temporary host argument vector. For lookup,
zero means absent. A positive size includes a trailing NUL, so an empty
argument occupies one byte. The first call measures and the second fills
a scoped local buffer. A changed size fails before decoding. Negative
results carry platform errors, with -4294967296 reserved for unsupported
targets. `std.text` decodes only the payload into an owned string.
Neither the native pointer nor the temporary buffer escapes.

The exit adapter stores a checked uint32 in the active runtime.
The ordinary and scheduled entry points return that status after cleanup.
The adapter has no access to managed object layouts. There is no argument
cache. Revision 15 also removes the `ProcessError` layout check and child
call lowering. See [child ownership and readiness](#child-ownership-and-readiness).

[Replacement tests](../../../tests/fixtures/package_independence_tests.py)
rename the package, change the exit adapter and restore it with the same
compiler. Windows, macOS and Linux WSL exercised scheduled calls and
21 allocation positions in both failure modes.

### Child ownership and readiness

Revision 15 implements `ChildProcess` as a [Meo class](../../../stdlib/process/src/process/api.meo)
with a private embedded `NativeResource<meoChildDrop>`. The constructor
accepts a live string list and prepares counted, NUL-terminated arguments.
The [adapter](../../../stdlib/process/native/process.h) checks the exact number
of terminators and rejects embedded NUL. It never owns the input buffer.
A local resource protects all partial acquisitions. Only successful
launch transfers that resource into the class. Weak references can expire.
They do not extend the lifetime of the owner.

Windows uses overlapped pipes and bounded, package-owned storage. Teardown
cancels pending I/O and confirms final access before freeing the storage.
Linux and macOS use nonblocking parent pipe ends. Linux uses
`posix_spawnp` and closes unrelated descriptors with `addclosefrom_np`.
Since [revision 49](../phase-10/phase-10-host-packages.md), macOS searches PATH in
the process adapter and uses `posix_spawn` directly so an unrecognized
executable never falls back to a shell. macOS retains
`POSIX_SPAWN_CLOEXEC_DEFAULT` and suppresses SIGPIPE on the input pipe.
Scope exit releases pipes and requests termination of the owned job or
process group. See [process cleanup](#process-cleanup) for the limits.

The signed native result reserves -1 for EOF or a still-running child.
Other failures encode an operation in the high word and an unsigned
platform error in the low word of the magnitude. Meo raises `ProcessError`.
The runtime supplies allocation failure and release reporting callbacks,
startup storage, exit handoff and scheduler deadlines. No package code
inspects managed object layouts. Hosts using `MEO_DISABLE_PROCESS_CHILDREN`
get an unsupported launch error from the adapter.

`wait` blocks the caller. `waitAsync` checks the requested interests
immediately, then parks the task using a [local readiness registration](../../language/native-packages.md#local-readiness-registrations).
A wakeup triggers a fresh check of the weak receiver, pipe state and exit
status against the original monotonic deadline. An expired receiver reports
`closed`. Zero timeout checks once. Expiry returns `StreamReady.none`.

Windows waits on overlapped pipe events and the process handle. Linux
uses nonblocking pipes and a lazily opened pidfd. A kernel without
`pidfd_open` can still check exit immediately but a pending exit watch
reports a wait error. macOS uses nonblocking pipes and a kqueue process
filter with `NOTE_EXIT`. If the exiting process is already absent from
the event registry, the owner collects its final status with `waitpid`.
This last step can delay the caller until the OS publishes the status.

Child waits share one POSIX poll loop and wake pipe per runtime execution.
Windows uses one-shot thread-pool registrations. The isolate retains the
owner and registration list. Withdrawal waits until the reactor or host
has stopped using the watched handles before the owner can close them.
Only numeric IDs cross back to the scheduler.
A failed registration unwinds the partially created watch. Timeout and
cancellation remove the watch. Neither action terminates a child whose
owner remains alive.

### Process cleanup

Each `ChildProcess` has a single owner. Leaving scope, unwinding an
exception or dropping a cancelled task releases its native resource.
Already delivered bytes and other external effects cannot be reversed.

- Windows starts the child suspended and resumes it only after assignment
  to a private kill-on-close job. Setup failure unwinds the partial launch.
  Closing the job stops remaining members even if the leader exited first.
  A host job that forbids nesting can prevent launch. Before starting a
  redirected child, reserve one Windows thread pool wait. Failure unwinds
  the launch without running child code. Termination confirmation and pipe
  completion share a 250 ms wait budget. Request cancellation on all pending
  pipes first. If completion is late, transfer the native record to the
  reserved callback. It rearms the wait for any remaining pipe and closes
  the events, handles and storage only after final kernel acknowledgement.
- Linux and macOS launch a fresh process group. `exitCode()` observes status
  with `waitid(WNOWAIT)`. An exited leader retains a kernel wait record
  until scope exit so its numeric group ID cannot be reused. Keep owner
  lifetimes short. The host must leave child reaping to the package.
  Automatic reaping via ignored SIGCHLD or SA_NOCLDWAIT prevents launch.
- At release the package signals the group before reaping its leader.
  Descendants that leave the group or change privileges can survive.
  Darwin can report EPERM for a group containing only an exited leader.
  An EPERM with a confirmed exited leader is treated as an empty group,
  so it cannot confirm termination of privilege-changing descendants.
- Before spawning, Linux and macOS reserve one queue entry and ensure that
  a shared reaper is running. Allocation failure follows normal allocation
  error handling. Worker creation failure produces a start error before
  accepting a child. Failed launches and promptly reaped children return
  their reservations. After 250 ms of nonblocking reaping attempts, cleanup
  passes only the reserved entry and PID to the worker. The worker checks
  every outstanding PID without blocking on any one child. It sleeps when
  there is no backlog and exits after the last reservation is released.

The wait budget applies per child. It does not set an overall deadline
for shutdown or explicit waits. A kernel operation that never finishes
can retain its native cleanup record. Neither platform transfers a managed
owner to background work. A native host must keep the package code loaded
while a worker or callback can still run.

The [tree regression](../../../tests/fixtures/process_tree_tests.py) checks
a running and an already-exited leader with a live descendant. The
[delayed wait probe](../../../tests/fixtures/process_reaper_probe.c) verifies
that worker exhaustion stops launch and a stalled PID does not block
another child's cleanup. The [Windows pipe probe](../../../tests/fixtures/process_pipe_probe.c)
forces wait allocation failure and delays callback delivery while tracking
handles, allocations and the reserved wait.

The [portable fixture](../../../tests/fixtures/process_async.meo) launches
itself through a renamed package, exercises all three streams, verifies
timeout and exit, then checks weak expiry and cancelled-scope cleanup.
The [Windows probes](../../../tests/fixtures/process_arguments_tests.py)
and [Linux harness](../../../tests/harness/run_linux_process_tests.py)
also cover partial construction, error reporting and release failures.
As with other ordinary packages, an argument-only import includes the
module's native implementation until general reachability work in 8.8.

## Extraction decisions

- **8.3.6** [Windows compatibility checks](../../language/core-packages.md#console-compatibility-in-836) cover Unicode, EOF, errors and flushing.
- **8.3.7** [Function reference compatibility](../../language/core-packages.md#function-references-in-837)
  covers all six public functions. Direct calls and references both run
  the Meo bodies. Uncaught errors retain provider and application frames.
- **8.3.8** [Standard printing](../../language/core-packages.md#printing-after-838) now
  uses ordinary generic calls and interpolation. Each line flushes stdout
  and write failures raise `ConsoleError`. Allocation probes exercise the
  temporary string, including failure during formatting.
- **8.3.9** [Compiler integration](../../language/core-packages.md#compiler-integration-in-839)
  shares the Meo declarations with C embedders and uses normal call cleanup
  for the five private runtime operations.
- **8.3.10** Windows verification covers provider identity, direct and
  callable operations, child APIs, diagnostics and cleanup.

## Windows verification

The [console suite](../../../tests/fixtures/console_input_tests.py) covers
redirected streams, pseudo-console input, prompts and allocation failures.
The combined fixture calls all six functions through aliases, catches errors
through legacy imports and checks retained status. The process arguments
and CLI status suites cover quoting, Unicode, child behavior, cleanup and
exit propagation.

The [shared allocation sweep](../../../tests/fixtures/test_support.py) measures
each baseline before injecting faults. It fails one allocation at a time,
then repeats the test with every allocation from that position onward
failing. It checks the output produced before failure, the fatal diagnostic
and the exit status. The [allocation probe](../../../tests/fixtures/allocation_probe.c)
checks outstanding blocks and bytes, balanced allocation counts and invalid
frees. The CLI suite also compares the uncaught exception trace with and
without allocation accounting.

### 8.3.10 verification after package separation

With revision 9, Windows, Linux WSL and macOS each exercised 458 console
allocation positions and 11 process argument positions in both modes.
Windows additionally exercised 56 CLI status positions in both modes and
13 individual text copy failures. Counts describe the tested paths only.
The runtime probe checks cleanup for the managed buffer used by console
output as well as the argument strings.

The Windows copy probe records successful replacement of the destination.
Before replacement, a failed allocation must preserve the old bytes.
After replacement, printing the confirmation can fail independently and
the destination must contain the complete new bytes. Both paths must leave
no temporary files, leaked handles or outstanding allocations.

The Windows package probe exercised 2,919 allocation failures and another
158 on revision mismatch with a stable handle count. The child-process
probes separately check ownership, pipe failures and shutdown. The public
streaming probe measured 116 allocation positions on its successful path
and injected a failure at each one.
