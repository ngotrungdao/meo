# Filesystem native adapters

> **Status:** current · **Authority:** current architecture · **Owner:** filesystem

## 8.4.2 boundary

The [package manifest](../../stdlib/filesystem/meo.toml) selects
[native/filesystem.h](../../stdlib/filesystem/native/filesystem.h) through
ordinary `native.source`. Revision 11 replaces five bodyless declarations
with ordinary Meo functions and private C calls. These operations also work
in a renamed local package with an unchanged compiler.

Revision 13 completes the extraction. Direct calls and function references
use ordinary Meo bodies. The compiler still recognizes the standard package
name and its legacy alias through the catalog. It has no filesystem API
installer, layout validator, dedicated call lowering or file runtime.

## 8.4.3 public types

[The Meo package](../../stdlib/filesystem/src/filesystem/api.meo) declares
`FileError`, `FileInfo` and `PathKind` once. Both import spellings resolve
to those declarations. For compiler-only hosts, `scripts/embed_basic.py`
generates the legacy fallback from the same source.

The package throws `FileError` and fills a caller-owned `FileInfo`.
It uses named `PathKind` members.

## 8.4.4 binary operations

The [Meo provider](../../stdlib/filesystem/src/filesystem/api.meo) calls
`meoFsRead` with mutable bytes and `meoFsWrite` with read-only bytes.
The caller's capacity and requested length stay separate. A negative
offset, invalid length or overflowing write range fails before opening.

The caller supplies an explicit `NativeBuffer w_data` reference. The parameter refers to
that same buffer during the call. It creates no new owner, moves no bytes
on entry and registers no second destructor. Ordinary scoped buffer
rules apply. The adapters return the actual count, including
short transfers. The caller can still use the buffer after a caught error.
An error does not undo a partial transfer.

## 8.4.5 creation, truncation and metadata

The [Meo package](../../stdlib/filesystem/src/filesystem/api.meo) defines
`createFile`, `truncateFile` and `info(path, s_info)`. Both direct calls and
function references execute those bodies. Metadata queries also include
`exists(path)`, `kind(path)` and `size(path)`. Size is −1 for missing paths
and non-files.

Creation remains exclusive. Truncation requires an existing file and a
nonnegative length. A close failure can follow a successful change and
does not reverse it. Missing files and missing parent directories produce
a missing record. Other metadata errors throw `FileError`. The native
adapter closes any handle before returning to Meo.

## Package entry points

Each call owns one local `NativeBuffer` of `3 * byteLength + 32` bytes,
with overflow checked before allocation. The package verifies the count
returned by `std.text.encodeUtf8`. POSIX appends a terminator after
validating the bytes. Windows writes UTF-16 after the aligned input.
The path and data buffers are distinct, and all pointers expire on return.
No native heap allocation or managed runtime representation is required.

| Private C call | Inputs after scratch and path byte count | Success |
| --- | --- | --- |
| `meoFsRead` | Mutable data, capacity, offset | Bytes read |
| `meoFsWrite` | Read-only data, capacity, length, offset | Bytes written |
| `meoFsCreate` | None | Zero |
| `meoFsTruncate` | Length | Zero |
| `meoFsInfo` | None | Regular file size or zero |

After the last OS call, four 64-bit words replace the start of scratch.
`meoFsField` reads the primary code, close code, kind and close flag via
`memcpy`. Negative status selects the operation name. All handles close
before error translation, even on type and seek errors. A close failure
preserves any earlier failure and is reported independently.

## 8.4.6 synchronous text files

Revision 12 moves both `readText` overloads, `writeText` and `saveText`
into [the package](../../stdlib/filesystem/src/filesystem/api.meo).
Direct calls, named arguments and function references use the same bodies.
These calls are synchronous and can block. The private `atomic_safe`
declarations promise that they do not suspend the Meo task.

### Reading

The one-argument overload supplies `INT64_MAX`. Negative limits fail
before opening a path. A single local `NativeResource` owns the open file.
A POSIX descriptor is encoded as descriptor plus one to reserve null for
open failure. A failed type check closes the handle before returning.
`meoFsFill` borrows the handle and mutable buffer only for the call.
The caller may grow the buffer between calls without reopening the path.
Short reads continue until EOF. A one-byte probe distinguishes exact EOF
from exceeding a limit, including a zero-byte limit.

The reader closes before decoding the complete byte range with
`std.text.decodeUtf8`. NUL and BOM bytes are preserved. A read, limit
or encoding failure takes priority over a simultaneous close failure.
`FileError` records both codes. Automatic cleanup during an interrupted
read uses the standard `NativeResource` release diagnostic if close fails.

### Writing and saving

`std.text.encodeUtf8` fills a caller-owned buffer before opening a file.
Direct writes create or truncate and may leave partial contents on error.
Both writers retry short writes and interrupted POSIX writes. A zero-byte
write with outstanding data fails.

`saveText` reserves work storage before creating the temporary file.
Windows sizes the absolute path, rename record and temporary name, then
renames the open handle. POSIX uses `mkstemp` in the target directory
and renames the staged path. Neither implementation retains caller
storage. Failure before rename leaves the target unchanged. A close
failure after rename can leave the replacement visible. Failed temporary
deletion is reported separately with the name for recovery. There is no
durability guarantee.

## 8.4.7 directory creation and listing

`createDirectory` creates one level. `listDirectory` takes a `List<string> w_names`.
The output must be live at commit. The function accumulates decoded names in a fresh local
list. Each entry is copied before advancing the search. The 4096-byte
entry scratch covers the directory component limits on the three tested
hosts. The aggregate entry count and UTF-8 byte limits apply after
excluding `.` and `..`. Enumeration order is platform-defined.

A single `NativeResource` closes the search on every exit. Only successful
enumeration and close allow `swapContents`. The destination retains its
identity and the staging list releases the old values on scope exit.
The lists exchange values element by element. Each keeps its own allocation
unless it needs to grow before the exchange.
The swap checks active iterators and version exhaustion before modifying
either list. A failed enumeration, conversion or close leaves old names intact.

## 8.4.8 removal and rename

File removal and empty-directory removal use distinct OS operations.
The package implements exclusive rename with `MoveFileExW` without
replacement, `renamex_np` with `RENAME_EXCL`, or Linux `renameat2` with
`RENAME_NOREPLACE`. Unsupported exclusive rename fails without a replacing
fallback. Each path uses separate caller-owned storage.

## 8.4.9 asynchronous reads

Both `readTextAsync` overloads submit one scoped `NativeBuffer.runAsync`
operation. The [generic stream worker](../../runtime/async/async_stream_runtime.h)
copies the request, grows private output, checks cancellation and
refunds all charges on retirement. The worker receives a private byte
copy and an opaque append callback. It checks cancellation between reads.
A separate four-byte local buffer carries the native worker creation code
to `FileError("worker", ...)` when startup fails. The worker cannot retain the
request or callback. File opening,
bounded reads, close and error translation belong to the package.
The owning isolate validates the destination before adopting the staged allocation
and decodes UTF-8 only after the worker acknowledges completion.

The request occupies `3 * path.byteLength() + 32` bytes including conversion
scratch and the limit. The stream budget includes spare output capacity.
This changes the exact pressure threshold for small custom budgets.
The default pool has two ordinary workers, one [reserve](../language/async-runtime.md#bounded-worker-relief-l18),
64 requests and 16 MiB of staged data. Explicit worker counts stay fixed.
The package maps the existing `MEO_FILE_WORKERS`, `MEO_FILE_REQUESTS` and
`MEO_FILE_BYTES` overrides to the shared stream pool. The caller's full
read limit is never reserved up front. A blocked OS read can delay shutdown.

### Native read cancellation (R3.1.3–4)

The [host audit](../records/audits/native-cancellation-audit.md) motivated three package
backends. They use the [same delivery contract](../language/async-runtime.md#native-cancellation-contract-r312).
One worker owns the file and issues at most one read at a time. It checks
the stream sink before reading and while waiting for pending I/O. The
five-millisecond wait interval is a polling interval, not a latency bound.

| Platform | Request and terminal acknowledgement |
| --- | --- |
| Windows | Open the worker handle for overlapped reads. Use one manual-reset event per reader. On withdrawal target the pending request with `CancelIoEx` and wait for [GetOverlappedResult](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresult). Immediate success and EOF require no queued completion. |
| Linux | Probe a private two-entry io_uring for single mapping, read and asynchronous cancellation. Submit one explicit-offset read. After withdrawal, consume the original completion and any accepted [cancellation completion](https://man7.org/linux/man-pages/man3/io_uring_prep_cancel.3.html) in either order before reusing the ring. Release both mappings and close the ring on every exit. |
| macOS | Use POSIX AIO with no signal delivery. Check `aio_error`, request `aio_cancel` on withdrawal and call [aio_return](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/aio_return.2.html) once after each accepted request becomes terminal. |

Define `MEO_FS_BLOCKING_READS` when compiling generated C to force the
portable blocking path. Missing platform support or failed setup also
selects it. A rejected first read can switch only where the provider
proves no submission and the sequential file position is still at zero.
A later submission failure or terminal read error propagates instead.
All paths use the same short-read loop, 4 KiB maximum request, one-byte
limit probe, size checks and close-error reporting.

Platform resources are bounded by the number of active stream workers.
Kernel ring storage, mappings and event handles are additional OS
resources outside the staged-byte quota. Opens, closes, fallback reads
and native acknowledgement can still block. The runtime never kills a
worker or reclaims its storage to satisfy a deadline.

## 8.4.10–12 compatibility and verification

Async reads remain direct-only. Suspension analysis traces both overloads
to `runAsync` and rejects them in cleanup and atomic regions. Synchronous
operations with ordinary value signatures remain callable. The directory
output and binary buffer arguments are scoped borrows.

The [independence test](../../tests/fixtures/package_independence_tests.py)
runs the renamed package against an unchanged compiler. It exercises
directory commit and failure, exclusive rename, asynchronous reads and
removal alongside the earlier binary and text checks. See the
[verification log](../../urgent_refactor.md) for host coverage.

## Windows regression coverage

The [error fixture](../../tests/fixtures/filesystem_adapter_errors.meo)
compares both callable overloads and a direct read across standard and
legacy imports. The [read harness](../../tests/fixtures/filesystem_tests.py)
injects combined read and close failures and close-only failures, then
repeats the combined error under single and persistent allocation faults.
The [audit](../records/audits/filesystem-audit.md#windows-verification) lists the remaining
operation, handle, cancellation and shutdown checks.

## 8.4.2.1 macOS synchronous operations

Linux and macOS share path validation, descriptor cleanup, directory
enumeration and staged saves. A staged save replaces the destination only
after writing the temporary file. The handle closes after rename. Public `rename`
requires exclusive creation of the destination. macOS uses `renamex_np`
with `RENAME_EXCL` and Linux uses `renameat2` with `RENAME_NOREPLACE`.
The runtime reports failure without retrying with a replacing rename.

Run [the POSIX filesystem suite](../../tests/harness/run_linux_filesystem_tests.py)
on both hosts. It checks descriptor balance, allocation failures, interrupted
I/O and competing renames. When a filesystem rejects invalid UTF-8 names
at creation, the probe supplies a malformed directory entry to verify that
enumeration fails without changing the caller’s list.
