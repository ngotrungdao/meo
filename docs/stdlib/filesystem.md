# Filesystem operations

> **Status:** current · **Authority:** package API · **Owner:** standard library

## Filesystem operations

The Windows x64 compiler and experimental Linux driver provide synchronous, potentially blocking text reads and writes, bounded binary file reads and writes, file creation and truncation, metadata, and directory operations. Synchronous functions with value-only signatures may also be used as callables. Desktop executables also support [asynchronous text reads](#asynchronous-text-reads).

```meo
// project: app
// stdout: 3
// file: data.bin abc
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(1024);
    try {
        weak NativeBuffer bytesView = bytesOwner;
        int64 countValue = fs.readAt("data.bin", bytesView, 0);
        print(countValue);
    } catch (fs.FileError errorValue) {
        print(errorValue.operationValue);
        print(errorValue.codeValue);
    }
}
```

`std.filesystem` is distinct from user modules, including a module named `filesystem` or `builtin`. The default qualifier is `filesystem`; aliases and selective imports also work. Standalone source files can also use `std.*` imports.

`readAt` takes a UTF-8 `string` path, a mutable local or scoped `NativeBuffer`, and a nonnegative `int64` byte offset. Arguments are evaluated left to right. It opens the file, seeks, reads at most the buffer capacity, and closes the handle before returning the `int64` byte count. Reads may be short; only the returned bytes are valid. A zero-capacity read returns zero on success, but does not establish EOF and still validates, opens, seeks, and closes the file. Concurrent changes are not a snapshot.

Invalid UTF-8 or embedded NUL in paths, empty paths, invalid UTF-8 when reading text, negative offsets, directories, non-disk files, invalid write ranges, and OS failures throw `filesystem.FileError`. Its fields are `string operationValue`, `int64 codeValue`, `bool closeFailed`, and `int64 closeCode`. The operation is `platform`, `path`, `offset`, `length`, `range`, `open`, `type`, `seek`, `read`, `write`, `truncate`, `metadata`, `mkdir`, `list`, `encoding`, `limit`, `remove`, `rmdir`, `rename`, `busy`, `worker`, or `close`; codes are native OS error codes: Windows codes on Windows and `errno` values on Linux. For example, invalid lengths use `length` with `ERROR_INVALID_PARAMETER` on Windows or `EINVAL` on Linux; an offset-plus-length overflow uses `range` with `ERROR_ARITHMETIC_OVERFLOW` or `EOVERFLOW`, respectively. If close also fails after another failure, the primary operation and code are preserved and the close fields report the secondary error. A close-only failure is reported as `close` and also sets the close fields. The read destination or file being written may already be modified on failure. Every acquired handle is closed once before reporting the result; an OS close failure is reported but may not guarantee that the OS released the handle. Out-of-memory remains a fatal runtime failure with cleanup.

Paths are UTF-8 strings; invalid or unrepresentable paths and directory entry names are errors rather than silently replaced. Native error codes and host path semantics differ by OS. Other text encodings, recursive traversal, persistent file handles, async writes and additional platform implementations remain future work.

### Asynchronous text reads

```meo
// project: app
// stdout: Hello
// file: message.txt Hello
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        string textValue2 = fs.readTextAsync("message.txt");
        print(textValue2);
    } catch (fs.FileError errorValue) {
        print(errorValue.operationValue);
    }
}
```

`readTextAsync(path)` suspends only the current task and returns
an independently owned `string`, not a `Task<string>`. Do not add `await`.
To overlap several reads, start each in an `async` block. This direct-call
API requires an executable scheduler and cannot suspend in `finally`.

Use `fs.readTextAsync("message.txt", 65536)` to impose an optional
nonnegative `int64` byte limit. Neither form reserves the maximum up front.
The file must be regular
and contain strict UTF-8. An exact fit succeeds; a larger file reports
`limit`, a negative bound reports `length`, and invalid UTF-8 reports
`encoding`. No partial text is returned. Catch `FileError` as for `readText`.
The operation `busy` means the [file pool](../internals/runtime.md#bounded-file-workers)
cannot admit the request or grow its buffer within the shared byte budget.
The default file budget is 16 MiB across all outstanding reads, including paths
and chunk headers. The [process limits](../internals/runtime.md#asynchronous-operation-limits)
also apply. A large explicit limit does not consume that budget
unless data is read. The call does not wait for capacity or return partial text.
`worker` means native thread creation failed. Cancellation discards the
result but cannot forcibly interrupt an active OS call.

`fs.writeTextAsync(path, text)` stages a
copy of the path and UTF-8 bytes and suspends the caller during the worker
operation. It has the create and truncate behavior of `writeText`. Catch
`FileError` for admission, worker, path, write and close failures.
Cancellation stops delivery and cannot undo a partial write or prevent a
worker already running from finishing.

### ASCII text files

ASCII is a subset of UTF-8, so the text APIs can read and write ASCII files:

```meo
// project: app
// stdout: Hello, ASCII!
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        fs.writeText("ascii.txt", "Hello, ASCII!");
        string textValue2 = fs.readText("ascii.txt");
        print(textValue2);
    } catch (fs.FileError errorValue) {
        print(errorValue.operationValue);
        print(errorValue.codeValue);
    }
}
```

`writeText` creates or replaces the file. The text APIs do not restrict strings to ASCII: non-ASCII text is written as UTF-8, and a legacy single-byte encoding with bytes that are not valid UTF-8 is rejected by `readText`.

### Binary files

Use `NativeBuffer` for arbitrary bytes, including values that are not valid UTF-8. This example creates a new file without overwriting an existing one:

```meo
// project: app
// stdout: 4\n4\n0\n255\n65\n128
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        own NativeBuffer bytesOwner = new NativeBuffer(4);
        bytesOwner[0] = 0;
        bytesOwner[1] = 255;
        bytesOwner[2] = 65;
        bytesOwner[3] = 128;
        fs.createFile("meo-binary-example.bin");
        weak NativeBuffer bytesView = bytesOwner;
        int64 written = fs.writeAt("meo-binary-example.bin", bytesView, 4, 0);
        print(written);
        if (written != 4) {
            print("Short write");
            return;
        }

        own NativeBuffer readOwner = new NativeBuffer(4);
        weak NativeBuffer readView = readOwner;
        int64 countValue = fs.readAt("meo-binary-example.bin", readView, 0);
        print(countValue);
        int64 indexValue = 0;
        while (indexValue < countValue) {
            print(readOwner[indexValue]);
            indexValue = indexValue + 1;
        }
        if (countValue != 4) {
            print("Short read");
        }
    } catch (fs.FileError errorValue) {
        print(errorValue.operationValue);
        print(errorValue.codeValue);
    }
}
```

The example reports a short write instead of assuming all four bytes were saved, and inspects only the bytes actually read. For larger files, repeat reads with an updated file offset; a short positive read does not by itself establish EOF. On a short write, retry the unwritten suffix at the updated offset; `writeAt` always starts at index zero of the buffer, so move the suffix to the front before retrying. Stop and report an error if a nonempty write returns zero, rather than looping forever. `writeAt` requires an existing file and does not truncate it.

### UTF-8 text reads

```meo
try {
    string messageValue = fs.readText("message.txt");
    print(messageValue);
} catch (fs.FileError errorValue) {
    print(errorValue.operationValue);
    print(errorValue.codeValue);
}
```

`fs.readText(path)` reads the entire file without a caller-specified size limit. `fs.readText(path, maxBytes)` provides an optional safety limit. Both return an independently owned string containing the file as strict UTF-8, including any embedded NUL or byte-order mark. The nonnegative `int64` limit counts file bytes, not characters: an empty file succeeds with a zero limit, and a file exactly at the limit succeeds. A negative limit reports `length`; exceeding the limit reports `limit`; malformed or truncated UTF-8 reports `encoding`. On Windows these use `ERROR_INVALID_PARAMETER`, `ERROR_INSUFFICIENT_BUFFER`, and `ERROR_NO_UNICODE_TRANSLATION`, respectively; on Linux and macOS they use `EINVAL`, `EFBIG`, and `EILSEQ`. No partial string is returned.

Arguments are evaluated left to right. Both overloads read incrementally and continue after short reads until EOF, rather than relying on file size metadata. The bounded overload probes for one additional byte at its limit. The overload without a caller-specified limit is still constrained by the maximum `int64` byte length and available memory; exceeding the representable byte limit reports `limit`, while managed allocation failure raises `OutOfMemoryException`. The completed string and its growing buffer must fit in memory.

The result is not a snapshot of a concurrently changing file, and reaching EOF does not prevent later changes. The handle is closed before returning or reporting an error, preserving secondary close failures. Both the handle and the growing buffer are tracked for cleanup on allocation failure. Memory grows with the data read rather than being allocated from `maxBytes` up front.

### UTF-8 text writes

```meo
try {
    fs.writeText("message.txt", "Hello, Meo!");
} catch (fs.FileError errorValue) {
    print(errorValue.operationValue);
    print(errorValue.codeValue);
}
```

`fs.writeText(path, text)` returns `void`. It creates a missing file or truncates and replaces an existing file, without creating parent directories. The string's UTF-8 bytes are written exactly, including embedded NUL or a byte-order mark; no terminator or newline is added. An empty string creates or truncates the file to zero bytes. Arguments are evaluated left to right before opening the file.

The operation retries short writes until all bytes are written; a successful write that makes no progress reports `write` with `ERROR_WRITE_FAULT` on Windows or `EIO` on Linux and macOS. Open, type, write and close failures use the `FileError` contract, including secondary close errors. Creation or truncation happens before writing, so even a later write or close failure can leave the file empty or partially written. The operation is not atomic, does not isolate concurrent changes, follows host path and link semantics, and does not guarantee durable storage. There is no fallible allocation while the file handle is live.

### Staged text saves

```meo
// project: app
// stdout:
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        fs.saveText("settings.txt", "theme=dark");
    } catch (fs.FileError errorValue) {
        print(errorValue.operationValue);
        print(errorValue.codeValue);
    }
}
```

`fs.saveText(path, text)` returns `void` and creates or replaces the destination with the string's exact UTF-8 bytes. Unlike `writeText`, it first creates an exclusive temporary file in the destination directory, writes all bytes, and then asks the OS to rename that file over the destination in one operation. It does not create parent directories. The destination is not modified by this operation before the rename succeeds; short writes are retried and a zero-progress write reports an error.

Pre-replacement failures preserve the destination, except for independent concurrent changes. A failure during the final close is reported as `close` **after** replacement may already have succeeded. Other failures preserve the primary `FileError` and report a secondary close failure in its close fields. If the OS refuses to delete a temporary file after an error, a cleanup diagnostic including its name is written to stderr and the file may remain. Process termination or a system crash can also leave a temporary file behind.

Replacement behavior and atomic visibility depend on the host filesystem and its sharing and link semantics. The new file may have different metadata, permissions, hard-link relationships, or link behavior from the previous destination; existing metadata is not copied. This operation does not guarantee durable storage after a crash. It allocates its path and rename buffers before acquiring the temporary handle, tracks them for cleanup, and does not perform fallible runtime allocations while that handle is live.

### Bounded writes

`fs.writeAt(path, buffer, length, offset)` writes up to `length` bytes from a local or scoped `NativeBuffer` (including a read-only parameter) at a nonnegative byte offset. The length must be nonnegative and no greater than the buffer capacity; the offset plus length must fit in `int64`. Arguments are evaluated left to right. Invalid paths or ranges are catchable `fs.FileError`s and do not modify the file.

The operation opens an **existing** file only, without creating or truncating it. It may extend the file; the contents of any gap created by writing beyond EOF are not guaranteed. The result is the number of bytes written, which can be less than requested. A zero-length write still validates, opens, seeks and closes the file, but does not establish that a nonzero write would succeed.

Open, type, seek, write and close failures use the existing `fs.FileError` contract, preserving a secondary close error. Every acquired handle is closed once before returning or reporting an error; an OS close failure cannot guarantee that the OS released it. A failure may leave partial file changes and does not report a byte count. Writes are not atomic, do not provide a snapshot against concurrent changes, and do not guarantee durable storage. There is no fallible allocation while the file handle is live.

### File creation and truncation

`fs.createFile(path)` creates an empty file exclusively and returns `void`. It fails with an `open` error if the path already exists and does not create parent directories or replace existing files.

`fs.truncateFile(path, length)` returns `void` and changes the length of an existing regular file to a nonnegative `int64` byte count. Shrinking discards the removed bytes; extension is allowed, but newly added bytes are unspecified. The path and length arguments are evaluated left to right. Invalid lengths are reported before the file is opened. `readAt` and `writeAt` do not create or truncate files.

Both operations validate the opened handle's type and close it before returning or reporting a `FileError`. Creation may already have succeeded when a later type or close error is reported. Truncation is not atomic or rollback-safe: a failure, including close failure, may leave the file changed. Neither operation guarantees durable storage, isolates concurrent changes, or prevents the OS from following links in the path. Flushing and persistent handles remain future work.

### Metadata and directories

`fs.info(path)` returns `fs.FileInfo` with `bool existsValue`, `fs.PathKind kindValue`, and `int64 sizeValue`. Kinds are `Missing`, `File`, `Directory`, and `Other`; size is the byte size for a file and `-1` otherwise. Missing paths are not errors. Links are followed, so a dangling link is missing. Other failures, including a file size that cannot fit in `int64`, are errors.

`fs.createDirectory(path)` exclusively creates one directory, without creating parents; an existing path is an error. Once created, the directory may remain even if a subsequent failure is reported.

`fs.listDirectory(path, namesView, maxEntries, maxBytes)` returns `void` and replaces the contents of the live weak list argument only after successful enumeration and close. It lists immediate entry names, excluding `.` and `..`; order is unspecified and concurrent changes are not a snapshot. Both limits are nonnegative `int64` values; `maxEntries` bounds the number of names and `maxBytes` bounds their combined UTF-8 byte lengths, excluding terminators. A missing destination at commit reports `output`. Exceeding either limit reports `limit`; a failure leaves the destination unchanged. The destination must not be actively iterated. Arguments are evaluated left to right, and path and search handles are cleaned up on allocation failure as well as normal error paths.

`fs.removeFile(path)` removes a file, and `fs.removeDirectory(path)` removes an empty directory without recursive deletion. `fs.rename(source, destination)` moves or renames a file or directory without replacing an existing destination or copying across filesystems. On Linux this requires `renameat2` with `RENAME_NOREPLACE` support from the kernel and filesystem. macOS uses `renamex_np` with `RENAME_EXCL`. Unsupported systems report a `rename` error without falling back to a race-prone replacement. Missing sources and OS errors are reported as `FileError`; paths are evaluated left to right. These operations are synchronous and subject to host filesystem link, sharing, and concurrency semantics.

---

[Standard library](README.md) · [Documentation index](../README.md)
