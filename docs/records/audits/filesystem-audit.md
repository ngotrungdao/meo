# Filesystem API and failure guarantees

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## 8.4.1 baseline

The original compiler installed 16 signatures across 14 names. As of
revision 13 the [package](../../../stdlib/filesystem/src/filesystem/api.vo4)
owns those functions and all three types. The catalog retains one identity
for standard and legacy imports. See the [current boundary](../../architecture/filesystem-adapters.md).

## Public contract on Windows

Paths, source and destination names, and text are `string` values. Offsets,
lengths, limits and byte counts are `int64`. Brackets below denote a second
overload. A callable requires an exact signature. The table records the pre-extraction behavior.

| Operation | Result | Callable | Observable behavior on failure |
| --- | --- | --- | --- |
| `readAt(path, buffer, offset)` | count | No | Reads up to buffer length from an existing file. EOF can return zero. A short transfer returns its byte count. A later failure may leave a changed buffer prefix. |
| `writeAt(path, buffer, length, offset)` | count | No | Requires an existing file. Checks offset, length against buffer size and offset plus length overflow before open. A short write returns its count. Earlier bytes may remain written on failure. |
| `createFile(path)` | void | Yes | Exclusive creation. An existing file is preserved. A close error can follow successful creation. |
| `truncateFile(path, length)` | void | Yes | Rejects negative length. Requires an existing file. A resize survives a later close error. |
| `info(path)` | `FileInfo` | Yes | Missing file or parent returns a missing record. Other open, type, metadata or close failures throw. Only files report size. |
| `readText(path[, maxBytes])` | string | Both | Rejects negative limits. Checks for an extra byte at the limit, validates UTF-8 and closes before returning any text. Preserves embedded NUL in content. |
| `readTextAsync(path[, maxBytes])` | string | No | Both overloads may suspend. Same text and byte-limit rules, with additional admission, worker and cancellation outcomes. |
| `writeText(path, text)` | void | Yes | Creates or immediately truncates. Retries short writes and rejects zero progress. Failure can leave an empty or partially written file. |
| `saveText(path, text)` | void | Yes | Writes a sibling temporary and replaces the target by handle. The rename is the commit point. See below. |
| `createDirectory(path)` | void | Yes | Creates one directory. An existing entry or absent parent can fail. |
| `listDirectory(path, names, maxEntries, maxBytes)` | void | No | Stages names in enumeration order, omitting dot entries. Counts UTF-8 name bytes. Replaces the list only after enumeration and search close succeed. |
| `removeFile(path)` | void | Yes | Calls the file deletion API. Failure reports `remove`. |
| `removeDirectory(path)` | void | Yes | Removes an empty directory without recursion. Failure reports `rmdir`. |
| `rename(source, destination)` | void | Yes | Converts both paths, then moves without replacing an existing destination. Failure reports `path` or `rename`. |

`FileInfo` contains `bool v_exists`, `PathKind v_kind` and `int64 v_size`.
Keep `PathKind` in the order `Missing`, `File`, `Directory`, `Other` because the
runtime currently returns numeric kinds. Both lowering paths construct
`FileError` positionally. Preserve `string v_operation`, `int64 v_code`,
`bool v_closeFailed` and `int64 v_closeCode` in that order.

## Ownership and failure priority

- Reject empty paths, embedded NUL and failed UTF-8 conversion before using
  the path. Release temporary UTF-16 storage on every exit. Rename registers
  the first converted path for cleanup before converting the second.
- Binary transfers require a strong local `NativeBuffer`. Directory listing
  requires a strong local `List<string>`. Both remain caller-owned. Never
  retain their addresses, transfer their ownership or allow aliases to escape.
  Mutation of a list during iteration remains a runtime guard. A failed
  enumeration, byte limit or close leaves the previous list intact.
- Preserve the first operation and native error code. A subsequent failed
  close sets both close fields. A close-only error reports `close` and also
  sets both fields. Cleanup attempts each acquired handle once. The OS may
  still fail to release it. During fatal unwinding a close failure is a
  secondary diagnostic. Allocation failures use runtime unwinding, not a
  synthetic `FileError`.
- `saveText` tries up to 256 exclusive sibling names. Before commit it
  attempts deletion on failure. A failed deletion can leave a temporary
  and reports its name. After commit a close failure can accompany **new
  destination contents**. No rollback or crash-durability guarantee follows
  from a successful rename.
- The [async backend](../../../runtime/async/async_stream_runtime.h) copies
  the request into the operation and charges result chunks to its
  budget. Admission or chunk pressure can report `busy`. Startup failure
  can report `worker`. The worker closes the file before publishing.
  The waiting task copies committed bytes into its own string. Disposal
  frees the chunks. Cancellation must retain operation storage until the
  backend is done with it. A blocked OS call can delay this cleanup.
  Keep suspension checks in atomic blocks, finally blocks and their callees.

## Historical extraction risks and simplifications

The [8.4.2 adapter boundary](../../architecture/filesystem-adapters.md) addresses the duplicated
arity and result handling identified in this baseline.

1. The installer and direct lowering separately calculate arity and operation
   categories. Use the resolved declaration for arity and signature checks.
   Migrate one family at a time so a public name has exactly one definition.
2. Direct and callable lowering separately construct results, `FileInfo` and
   exceptions. Share the error and ownership handoff. Retain the runtime
   distinction between a partial binary transfer and a complete text write.
3. Preserve the commit points for saves and directory replacement. Keep
   handles, staged names and pending async buffers private to the runtime.
   No new public native pointer, strong field or C ABI change is needed.
4. [Runtime selection](../../../compiler/src/codegen/c/emit_c_runtime.c) currently
   includes synchronous file support when a filesystem function is installed.
   Keep the async pool conditional on actual async use. Preserve target
   restrictions until independently verified.

## Windows verification

The 8.4.1 run passed six filesystem suites and 708 compiler rejection
checks. The read and callable probes covered 211 allocation positions.
The async probes covered 88 for `async_file`, 63 for `async_file_pool`
and 27 for `async_mixed`. All 389 positions ran in both fault modes.
No tracked allocation or handle leaks were reported.

The [read suite](../../../tests/fixtures/filesystem_tests.py) checks package and
standalone imports, input validation, UTF-8 boundaries, partial reads and
combined operation and close errors. The [callable fixture](../../../tests/fixtures/filesystem_callables.vo4)
uses standard functions and catches the legacy exception type. Counted
sweeps inject one failure and then persistent failures at each measured
allocation position. Each mutating callable run has an isolated directory
and checks for abandoned save temporaries before teardown.

The [write](../../../tests/fixtures/filesystem_write_tests.py),
[save](../../../tests/fixtures/filesystem_save_tests.py),
[mutation](../../../tests/fixtures/filesystem_mutation_tests.py),
[directory](../../../tests/fixtures/filesystem_directory_tests.py) and
[removal](../../../tests/fixtures/filesystem_removal_tests.py) suites check
observable state and injected OS errors. The [handle probe](../../../tests/fixtures/filesystem_probe.c)
tracks file and search handles and rejects double closes. Its injected close
errors follow a real close, so they test reporting and retry behavior.
The [allocation probe](../../../tests/fixtures/allocation_probe.c) checks tracked
blocks and bytes at exit.

Run the [runtime harness](../../../tests/harness/run_runtime_cases.py) with
`--async-audit --test-case async_file async_file_pool async_mixed` for
bounded reads, queue pressure, cancellation and shutdown. These checks
cover exercised Windows paths. Phase 8.4.12 must repeat them against the
extracted implementation and verify the remaining mutation fault paths.
