# 8.3.1 Console and basic process audit

This records behavior before extraction. See the [8.3.4 operations](core-packages.md#console-operations-in-834-and-8313) and [8.3.5 process functions](core-packages.md#process-arguments-and-exit-status-in-835) for the current providers. The [package design](core-packages.md)
defines the destination. The installed console and process modules originally
supplied module declarations. [Module resolution](../../compiler/src/compiler_modules.c)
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
| `write(string)` | Write to stdout without a newline. Validate UTF-8 and flush pending output before writing. Flush redirected output afterwards. |
| `writeError(string)` | Same behavior on stderr. A failed write can leave partial output. |
| `argumentCount() -> int64` | Exclude the program name. |
| `argumentAt(int64) -> string?` | Zero-based. Negative and past-end indices yield null. An empty argument stays present. |
| `setExitCode(int64)` | Accept 0 through 4294967295. Default zero. Last valid assignment wins. Invalid input preserves the previous value. Execution continues. |

### Console

#### 8.3.11 Native implementation and ownership

The [native implementation](../../stdlib/console/native/console.h) uses only
the platform and C library. The [standalone probe](../../tests/fixtures/console_native_probe.c)
compiles it independently of Vo4 and checks length-delimited I/O.

#### 8.3.12 Standalone C and managed strings

The original managed result bridge was retired in 8.3.13.

#### 8.3.13 Independent console package

[vo4.toml](../../stdlib/console/vo4.toml) selects the C implementation.
[api.vo4](../../stdlib/console/src/console/api.vo4) owns the private
`extern "C"` declarations, `unsafe` calls, error conversion and formatting.
The original read and write calls are synchronous and promise `atomic_safe`. Input can block. See [R7](#asynchronous-console-operations-r7) for suspending calls.

* `vo4ConsoleWrite` borrows a read-only buffer of exactly the encoded byte
  length. A nonzero return is a host error.
* `vo4ConsoleRead` appends to a local buffer up to its capacity.
  It returns the new length or a negated host error. Byte zero of the
  control buffer reports complete (0), EOF (1), invalid UTF-16 (2) or
  more space needed (3). Bytes one and two indicate whether the
  next read should skip one LF and whether Ctrl+Z ended input.
  R7 stores these two scalar flags in the adapter under exclusive access.
* Vo4 grows the buffer and decodes after consuming the terminator so
  malformed UTF-8 does not prevent reading the next line. It calls
  `text.decodeUtf8(s_bytes, 0, v_count)` once and translates the slice-relative error
  directly. Local buffers unwind on failure. C retains no pointer.

The [console tests](../../tests/fixtures/console_input_tests.py) build
a renamed local library and replace its C implementation using the same
compiler executable.

#### Platform behavior

[Package-owned console I/O](../../stdlib/console/native/console.h) distinguishes
Windows terminals from redirected streams. Terminal input decodes UTF-16
surrogate pairs, handles LF, CRLF and lone CR without reading past CR, and remembers
Ctrl+Z as EOF. Redirected input reads binary bytes through LF, strips one CR
immediately before LF, retains a trailing CR at EOF and treats byte 0x1a as
data. Validate the complete line as UTF-8. Terminal writes convert chunks
of up to 512 UTF-8 bytes at scalar boundaries and retry short writes.
Redirected writes preserve embedded NUL and use CRT newline translation.

`ConsoleError` carries `v_operation`, `v_code` and `v_offset`. Encoding
errors use `encoding`, code zero and a zero-based byte offset (UTF-8 prefix
length for invalid terminal input). Host errors use `read`, `write` or
`writeError`, a host code and offset -1. The owner stack protects the line
buffer during growth. The decoded string owns an independent copy.
Both buffers unwind on return, EOF or failure. The adapter holds the optional LF and EOF flags across calls. Standard handles belong to the host.

### 8.3.14.12 Console dependency review

The [console module](../../stdlib/console/src/console/api.vo4) imports
`std.text` for complete UTF-8 conversion and `std.native` to catch
`NativeStringError`. Text also imports native. The resolver shares one
provider across these paths. Applications only need `std.console`.
The package requires no process, filesystem or networking dependency.
The [manifest](../../stdlib/console/vo4.toml) supplies the only platform
adapter. No compiler table defines console operations or error fields.

The [adapter](../../stdlib/console/native/console.h) writes directly through
`vo4ConsoleWrite`. Windows input stores two flags in the borrowed control buffer. A growth request is valid only when fewer than four bytes
remain, since a terminal scalar can occupy four bytes. Vo4 checks capacity,
status, error magnitude and flags before retaining state. An invalid reply
or impossible growth raises `ConsoleError("read", 0, -1)`. A real host
failure keeps its error code. The unsafe provider must still respect
pointer bounds and accurately report how many bytes it initialized.

The [dependency test](../../tests/fixtures/package_independence_tests.py)
builds a locked console-only echo application. Replacing the text provider
in an isolated installation maps input A to B on decode and B to C on
encode. Restoring the provider returns A. An incompatible dependency leaves
the previous executable and lock intact. A separate ordinary console copy
exercises C replacement and restoration with the installed provider isolated.
Generated C contains one copy of each imported adapter. Importing console
also includes native's streaming adapter at module granularity. A program
with no relevant imports omits both adapters.

The [input suite](../../tests/fixtures/console_input_tests.py) checks invalid
replies, successful recovery and CRLF and supplementary scalars spanning
growth boundaries. Native I/O is synchronous. A blocked call can delay
cleanup until the host returns. Failed writes can leave partial output.
See the [verification log](../../urgent_refactor.md#5-console-dependency-review).

### Console follow-up after basic process extraction

A terminal CR completes a line immediately, including an invalid line.
On the next read, consume one leading LF if present. Otherwise process
the first unit normally. The Windows probe checks the exact input cursor
after CR, so a blocking lookahead fails the test. Redirected input retains
its existing LF and CRLF rules.

On Windows terminals, advance by the exact positive UTF-16 count reported
by each successful write. Reject zero or impossible progress. For stdio,
flush prior output first. Clear stale errors before writing new bytes.
Check both the byte count and the stream error flag before the final flush.
The [output probe](../../tests/fixtures/console_output_probe.c) checks
short, zero and full-count error returns and both flush failures. Never
reissue an uncertain prefix. Host write errors keep `v_offset = -1`
because buffering and newline conversion prevent a reliable delivered
UTF-8 count. No rollback is possible.

Keep synchronous calls scoped. The child pipe backend does not own the
host terminal and cannot safely close it to wake a blocked call.
[Remaining work](improvements.md#console-review-after-stdprocess-extraction)
covers blocking host calls and unused dependencies.

### Asynchronous console operations (R7)

The [Vo4 package](../../stdlib/console/src/console/api.vo4) exposes
`readLineAsync()`, `writeAsync(string)`, `writeErrorAsync(string)` and
`printAsync<T : value>(T?)`. The calls suspend the caller and are rejected in
atomic blocks and cleanup. R7.1 replaced R7's blocking pool jobs with
[local readiness registrations](native-packages.md#local-readiness-registrations).
Install compiler and library revision 21 together.

#### Cancellation and input recovery (R7.1)

Each call owns one strong local native registration. Its dedicated thread
can access native state and staged bytes only. Cancellation interrupts
the operation and joins that thread before releasing its state. A later
reader never competes with a detached worker from a cancelled call.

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
  with offset -1. Bytes already delivered cannot be withdrawn.
- **Windows.** Interrupt the dedicated thread with `CancelSynchronousIo`.
  Repeat during withdrawal to cover the gap before a call begins. Use
  terminal Unicode APIs for console handles and direct descriptor or
  handle access for redirection. No task closes a host handle.
- **Linux and macOS.** Poll the stream and a private wake pipe together.
  Read without stdio read-ahead and write in small pieces, advancing only
  by confirmed progress. Linux blocks SIGPIPE on the dedicated thread.
  Darwin temporarily suppresses it on the descriptor. Direct async writes
  avoid replay of a failed buffered flush at process exit.
- **Limits.** The operation budget covers active staging. Input growth
  also respects `VO4_STREAM_BYTES`. Retained bytes stay charged to the
  heap until consumption or shutdown. Avoid mixing external buffered
  stdio with descriptor reads. Cancellation cannot restore input which
  the terminal driver discarded before returning it to the package.
  Synchronous calls can still block. An in-progress kernel call on a
  stalled file, a noninterruptible device or a descriptor shared with
  outside writers can delay withdrawal. No hard shutdown deadline is
  promised.

The [interactive suite](../../tests/fixtures/console_input_tests.py)
holds stdin open, leaves output undrained, exercises reader contention
and verifies recovery of a prefix through both public input paths.

### Process

[Process adapter](../../stdlib/process/native/process.h) parses the Windows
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

Revision 14 supersedes the three private runtime primitives from 8.3.2.
The [Vo4 provider](../../stdlib/process/src/process/api.vo4) validates
status, handles absent arguments and translates platform and decoding
errors. The [native adapter](../../stdlib/process/native/process.h)
uses ordinary synchronous C calls. It defines `VO4_HOST_STARTUP` to
request the runtime's POSIX entry handoff. The host vector belongs to
the host for the lifetime of main. The adapter reads it only during the
call. On Windows each query releases the shell library and argument
vector before returning to Vo4, including conversion failures.

`vo4ProcessCount` requests the count excluding the program name using
index -1 and a null output pointer. It needs no Vo4 buffer, including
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

[Replacement tests](../../tests/fixtures/package_independence_tests.py)
rename the package, change the exit adapter and restore it with the same
compiler. Windows, macOS and Linux WSL exercised scheduled calls and
21 allocation positions in both failure modes.

### Child ownership and readiness

Revision 15 implements `ChildProcess` as a [Vo4 class](../../stdlib/process/src/process/api.vo4)
with a private embedded `NativeResource<vo4ChildDrop>`. The constructor
accepts a live string list and prepares counted, NUL-terminated arguments.
The [adapter](../../stdlib/process/native/process.h) checks the exact number
of terminators and rejects embedded NUL. It never owns the input buffer.
A local resource protects all partial acquisitions. Only successful
launch transfers that resource into the class. Weak references can expire.
They do not extend the lifetime of the owner.

Windows uses overlapped pipes and bounded, package-owned storage. Teardown
cancels pending I/O and confirms final access before freeing the storage.
Linux and macOS use nonblocking parent pipe ends and `posix_spawnp`.
Linux closes unrelated descriptors with `addclosefrom_np`. macOS uses
`POSIX_SPAWN_CLOEXEC_DEFAULT` and suppresses SIGPIPE on the input pipe.
Scope exit releases pipes and terminates and reaps a still-running direct
child. Descendants and external effects remain outside that guarantee.

The signed native result reserves -1 for EOF or a still-running child.
Other failures encode an operation in the high word and an unsigned
platform error in the low word of the magnitude. Vo4 raises `ProcessError`.
The runtime supplies allocation failure and release reporting callbacks,
startup storage, exit handoff and scheduler deadlines. No package code
inspects managed object layouts. Hosts using `VO4_DISABLE_PROCESS_CHILDREN`
get an unsupported launch error from the adapter.

`wait` blocks the caller. `waitAsync` checks the requested interests
immediately, then parks the task using a [local readiness registration](native-packages.md#local-readiness-registrations).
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
owner remains alive. Destruction terminates and reaps the direct child
only. Descendants, process groups and already written bytes remain
outside this guarantee. Native cancellation and reaping can delay cleanup.

The [portable fixture](../../tests/fixtures/process_async.vo4) launches
itself through a renamed package, exercises all three streams, verifies
timeout and exit, then checks weak expiry and cancelled-scope cleanup.
The [Windows probes](../../tests/fixtures/process_arguments_tests.py)
and [Linux harness](../../tests/harness/run_linux_process_tests.py)
also cover partial construction, error reporting and release failures.
As with other ordinary packages, an argument-only import includes the
module's native implementation until general reachability work in 8.8.

## Extraction decisions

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
