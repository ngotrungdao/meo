# Standard library foundations

> **Status:** current · **Authority:** package usage · **Owner:** standard library

[Revision 56](wave-a.md) adds explicit imports for `std.math`, `std.time`,
`std.random` and `std.encoding`, with checked inputs and scoped storage.

Revision 51 adds eight explicit imports. The [installed projects](../../tests/fixtures/phase20)
show their use. Caller limits count bytes unless the API names another unit.
Treat partially filled output buffers as scratch until the call succeeds.

Revision 52 adds `console.writeExact` for UTF-8 output without redirected
Windows newline conversion. For a live JSON document, use `first(parent)`
and `next(parent, child)` to visit children in source order. Both return
null at the end. A child must belong to that document and be a direct
child of the supplied parent. Read object names with `key(child)`.
Use `encodeNode(node, pretty, limit)` for a subtree and `json.quote(text, limit)`
for a string literal. Both limits include the encoded punctuation.
Revision 55 adds `hasMemberBelow(node, key)` to check for an object member
anywhere inside a validated subtree. Array elements have no member names.

## Building and reading data

- [std.bytes](../../stdlib/bytes/src/bytes/api.meo) uses caller-owned NativeBuffer
  storage. A cursor holds a position. Reserve checks available capacity without
  growing the allocation. Read and write unsigned fields of one through eight
  bytes with an explicit little-endian flag. Validate before advancing.
  Use moveRange within one buffer and copyRange across distinct buffers.
- [std.builder](../../stdlib/builder/src/builder/api.meo) owns fragments up to
  a byte limit. Join once with snapshot, then reset for reuse. Prior snapshots
  survive. Pass a caller-owned `builder.Line` as the last argument to `scanLine`.
  On false, keep the unconsumed bytes when a nonfinal chunk ends mid-line. Decode complete lines, including the final unterminated line.
- [std.order](../../stdlib/order/src/order/api.meo) provides stable string
  sorting and lowerBound on sorted data. Use exact spelling for ordering.
  Do not mutate input during traversal. compareInteger accepts canonical
  signed decimals. scaleInteger doubles up to 64 times with a caller-specified
  result length. Validate C type ranges separately.

## Structured documents

```meo
import std.json;
import std.console { print };

void main() {
    json.Document s_doc = new json.Document("{\"n\":18446744073709551616}", 128, 8, 4);
    print(s_doc.encode(false, 128));
}
```

[std.json](../../stdlib/json/src/json/api.meo) owns a flat tree. Supply input
bytes, node count and depth limits (maximum depth 100). Keep the document
alive when using `json.Node w_node`. A missing child yields a null weak
reference. JSON null has its own node. The document checks node identity.
Foreign, expired and independently constructed handles fail validation.
Duplicate keys fail within each object. The parser follows parent indices
when a container closes. The encoder keeps pending nodes in an explicit
list. Both support depth 100 without recursive descent. Use the sibling
cursor for sequential scans. Repeated positional lookup starts from the
first child each time. Number tokens retain their spelling. Encoding sorts
keys and escapes non-ASCII scalars. Pretty output uses two spaces and a
final newline. Filter large tool output before parsing. Both the input and
tree may be live together.

[std.toml](../../stdlib/toml/src/toml/api.meo) keeps source and parser state
inside a native resource. Use paths like /input/header and /items/0.
Escape a tilde as ~0 and slash as ~1. Read copied strings, signed integers
and Booleans. Check types before access. [Revision 57](wave-b.md) adds floatAt,
`calendarAt(path, s_calendar)` with a caller-owned `toml.Calendar` and a
validated scalar writer. The [vendored parser](../../third_party/tomlc17) supplies
syntax diagnostics. When parsing fails after a key was recognized,
`TomlError.v_path` holds the key as written, including quotes and dots.
For an inline table the failing inner key takes precedence. `v_reason`
carries the parser message and line when available. Failures before a
key is known leave `v_path` empty. Lookup errors still use the requested
slash path. The [packaging script](../../scripts/sync_toml.py) applies
the diagnostic changes only to the standard package. Package selection
stays with the driver.

## Files, processes and releases

- [std.paths](../../stdlib/paths/src/paths/api.meo) separates lexical
  forward-slash names from existing canonical paths. Validate the parent
  before joining a missing leaf. Walk with depth, count and byte budgets.
  The traversal rejects links and includes empty directories. Name equivalence
  is a collision check. Preserve original names. Use a trusted parent for
  TemporaryDirectory and remove owned contents before scope exit. Cleanup
  removes only an empty directory. Metadata checks cannot secure a tree
  against concurrent replacement by another writer.
  For a trusted child tool that creates files in an exclusive scratch tree,
  `paths.TemporaryTree(parent)` owns a fresh directory and all its regular
  files and directories. Stop the child first. Call `clear()` before a
  publication to surface cleanup errors. Scope exit retries cleanup without
  allocating Meo objects. The owner cannot adopt an existing path. Depth
  is limited to 64. Links, special files, concurrent writers and shared
  directories are unsupported. Never use this owner when unrelated entries
  must be preserved.
  Revision 53 adds `paths.Workspace(parent)` for nonempty scratch trees.
  Use `create(parentId, name, directory)` with zero for the root and the
  returned ID for a subdirectory. IDs belong to that workspace. Keep
  the owner alive and write files in place. Budget one OS handle per entry.
  Cleanup releases entries in reverse creation order. Unregistered entries
  and replacements are preserved and can prevent directory removal. A
  cleanup error is reported separately. Choose a trusted, private parent
  with no competing writers.
  Revision 54 adds `makeExecutable(fileId)` for owner-only execution on
  Unix and `moveToSibling(name)` for exclusive same-parent publication.
  A successful move ends creation. The original `v_path` is now stale.
  The owner still cleans up the moved tree until `keepMoved()` transfers
  responsibility to the caller. Call it immediately after committing the
  pointer, including when the file writer reports only a post-commit close
  failure. Discard a workspace after a failed move. Windows must close
  children before moving and checks saved identities during rollback.
- [std.filesystem](../../stdlib/filesystem/src/filesystem/api.meo) readBytes
  fills a caller buffer from one open file and checks for excess input.
  For sequential reads use `new filesystem.FileReader(path)`. Each
  `read(buffer)` borrows nonempty storage and returns at most 1 MiB.
  Consume the returned prefix, including short reads, until zero signals
  EOF. Call `close()` to check close errors. A failed read also closes the
  handle. The owner releases any remaining handle on scope exit.
  saveBytes replaces a file. publishNew refuses replacement. Keep staging
  on the destination volume. Atomic visibility gives no power-loss guarantee.
  A close failure can occur after the complete new file becomes visible.
  On error recheck the target digest before retrying. A write failure before
  publication preserves the original file and can carry a secondary close error.
- [std.process](../../stdlib/process/src/process/api.meo) capture takes an
  executable, individual arguments, child directory, environment, three
  buffers, a timeout and a caller-owned `process.Capture`. A null environment inherits the parent environment.
  An explicit list supplies name=value entries. Output lengths delimit raw
  bytes. Check child status before interpreting them. Keep the buffers
  distinct. Timeout and overflow terminate the owned job or process group.
  For text commands use `captureText` with the same arguments through the
  timeout, then stdout and stderr byte limits and a caller-owned
  `process.TextCapture`. Each limit must cover the
  corresponding scratch buffer. Private storage grows only for excess
  bytes within the limit. Reuse the caller's buffers after return. Read
  `v_status`, `v_stdoutBytes` and `v_stderrBytes` directly on the result.
  Read `v_text` for UTF-8 stdout or,
  on nonzero exit with stderr, the diagnostic stream. Use fixed binary
  capture when both streams are needed.
  The positive timeout in milliseconds includes argument preparation.
  Capture checks a monotonic deadline before launch, after successful
  launch, during pipe processing, before waits and before returning.
  A synchronous OS launch cannot be interrupted. Expiry during that
  call is handled on return. Launch errors keep their original diagnostic.
  Revision 53 adds `process.environment(items, byteLimit)` for a UTF-8
  snapshot. Use a fresh list and discard it on failure. Entries can contain
  secrets. Avoid logging values. Windows drive pseudo-variables are omitted.
  One live `process.InterruptScope` per process installs SIGINT and SIGTERM
  handlers on POSIX or a Ctrl+C and Ctrl+Break handler on Windows. Install
  it before launching children. Scope exit restores the preceding handlers.
  A second registration fails. While active, `process.checkpoint()` and
  capture checkpoints throw ProcessError with operation `interrupted` until
  the scope ends. Expiry uses `timeout`. Cleanup does not poll for interrupts.
  Cleanup can extend elapsed time beyond the deadline.
- [std.hash](../../stdlib/hash/src/hash/api.meo) uses Windows BCrypt, Linux
  libcrypto.so.3 or macOS CommonCrypto. Finish each SHA-256 owner once,
  then discard it. `fileDigest` reads one open handle in chunks of at most
  1 MiB and checks for length changes. Concurrent edits of equal length
  still require a stable source or an independent snapshot.
  For publication use copyVerified to hash and publish the same bounded
  snapshot. CRC-32 checks ZIP data and provides no authenticity.
- [std.zip](../../stdlib/zip/src/zip/api.meo) writes stored UTF-8 entries in
  caller order. Use `List<embed zip.Entry>` with
  `new zip.Entry(name, offset, length)`. Supply a payload buffer and separate
  destination storage. Only publish the returned prefix. Compression,
  extraction and ZIP64 are outside this writer.

The [inspection](../../tests/fixtures/phase20/inspect.meo) and
[release](../../tests/fixtures/phase20/release.meo) programs keep binding
and publication policy in the application.
