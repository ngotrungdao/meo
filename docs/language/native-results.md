# Native package results and lifetime

> **Status:** current · **Authority:** normative language design · **Owner:** native interoperability

These rules apply to ordinary packages and standard packages. They use the
existing [import contracts](io-and-native.md) and [async runtime](async-runtime.md).
They add no public C layout, language syntax or privileged package entry point.

## 3.4 Results and publication

Use a scalar for one result. For independent outcomes, use initialized
outputs or a value record when the existing declaration and C header agree.
Keep each host code at its original width. Capture the operation failure
before closing anything that could overwrite it. Report close failure
separately, even if the operation also failed. Finish native cleanup or
register a live owner before constructing a managed value or exception.

| Outcome | Wrapper action |
| --- | --- |
| Success, including zero bytes | Publish exactly the validated prefix. |
| Short success | Discard the unused tail. Never infer EOF from length alone. |
| Explicit EOF | Return the API's EOF result. |
| Operation failed after partial progress | Preserve progress if the API promises it. Withhold uncommitted bytes. External writes may already have happened. |
| Close failed | Report close alone or alongside the original operation failure. Never repeat physical release. |
| Invalid result | Reject before indexing, decoding or replacing the previous value. |

Validate header length against capacity first. Check offset in range,
then count against remaining initialized bytes using subtraction. Validate
status combinations. Finish conversion in temporary storage and commit only
on success. Keep existing implicit exception identities and the public error
type of each API.

The [ordinary package test](../../tests/fixtures/native_contract_tests.py)
uses a private six-byte buffer. A scalar gives the delivered size. Four
one-byte fields encode EOF, operation error, close error and payload count
for the synthetic adapter only. Short headers, oversized deliveries and
inconsistent counts all leave the old value intact. A null result means
EOF. An empty string remains a successful read. The adapter allocates no
native heap memory. The local buffer owns the bytes through conversion.

## 3.5 State and ownership

Keep decoder state inline where possible. Persist only copied scalar state,
including offsets and pending bytes. Never retain an input address.
Since 3.8 the decoder follows ordinary class ownership. Embedded fields own their decoder and weak references expire with it.

For handles, pair acquisition with its declared release immediately.
Unwind acquired fields in reverse dependency order on partial construction.
Prepare replacement before committing. A failed acquisition preserves
the previous owner. A successful transfer moves the same identity and
disarms the source. Views follow that identity until closure or invalidation
of the underlying storage. Logical close prevents new use immediately.
Physical release occurs once after outstanding access ends. A release
failure cannot resurrect an owner or replace a higher-priority failure.

## 3.6 Async completion

Synchronous adapters need no scheduler. Use a bounded worker for blocking
calls. Copy inputs before suspension. Keep request data and handles alive
until final access. The worker must return only after all users of the
staging address have stopped. For a compound reply, return a validated
delivery length into a private local buffer, then interpret the operation
and close statuses as in 3.4. A negative worker result delivers no bytes.
Reserve -1 through -5 for runtime outcomes and use -6 or below for package
failures. Check destination identity and epoch before copyback.

Timeout or cancellation revokes delivery. Removing queued work can confirm
final access immediately. Running work needs a return or backend acknowledgement.
Discard late results and ignore duplicate completions. Stop callback production
and drain in-flight callbacks before releasing context. Shut down by stopping
admission, cancelling, draining and releasing. A blocked native call can delay
this indefinitely.

For sections 6–8, synchronous filesystem calls can use ordinary adapters.
Blocking async work needs bounded staging and a policy for partial external
effects. Scalable socket readiness still needs a package-facing registration,
cancellation and drain contract. The private readiness probe exercises runtime
behavior only. Keep scheduler IDs and runtime layouts private.

### Checked package examples

The [lifetime project](../../tests/harness/native_lifetime_tests.py) illustrates
V1 contracts. These checks belong to the example package. No new pointer
type, release predicate or implicit copy is introduced.

- A raw `NativePtr` can carry a `Db *` into a `Stmt *` parameter. The test
  compares addresses without dereferencing the wrong type. Inside `unsafe`
  the author still owes the correct type, access rights, lifetime and extent.
  The owned output uses `NativeResource` with a matching release signature.
  Resource-flow analysis tracks the existing owners and aliases across
  branches. Raw pointers do not retain this proof. A required outer slot
  and a required inner handle need separate checks. Never retain a slot.
- The codec wrapper measures offsets, requests and capacity in bytes.
  It evaluates arguments once, resolves the current storage after any
  resize, validates the offset before subtracting it from the available
  count, and checks the C integer range before conversion. Zero capacity
  is rejected by this wrapper. It snapshots input and stages output, so
  only a successful count in `[0, capacity]` reaches the destination.
  Repeated input arguments identify the same snapshot. For element APIs
  check the element count against the byte limit divided by the element
  size before multiplying. C must respect the supplied bounds and must
  neither retain nor resize the storage. A post-call check cannot repair
  an out-of-bounds write.
- [SQLite](../../tests/fixtures/native_sqlite_lifetime.c) binds with an
  immediate copy and tests the column type before conversion. It copies
  exactly the reported bytes while the selected representation is live,
  before conversion, step, reset or finalize. SQL NULL, zero bytes and
  an embedded zero differ. On allocation failure the destination stays
  unchanged. A failed finalize consumes its statement. A busy `sqlite3_close`
  leaves a live connection, so the adapter retains it, finishes children,
  retries and keeps `sqlite3_close_v2` for final disposal. Never use a
  retaining busy close as an unconditional release.
- Use `dependsOn` for fields with one owner. The [dynamic example](../../tests/fixtures/native_lifetime_adapter.h)
  registers each child before the next acquisition and drains children
  before the parent even after cancellation or an error. It saves `errno`
  before cleanup and keeps progress and a secondary finalize error separate.
  Use the corresponding immediate host or vendor snapshot for other APIs.
  An unconditional owned output remains eligible on failed open. Evaluate
  conditional consumption on the raw result, disarm consumed inputs and
  secure each unique eligible output before fallible copyback. A reused
  address can denote a new acquisition.

## 3.7 Verification

Run each fixture from the repository root with the local compiler and Clang.
Use the same arguments for each script in the table.

```sh
python tests/harness/native_lifetime_tests.py --compiler <meo> --flow
python tests/fixtures/native_transfer_outputs_tests.py --compiler <meo> --cc <clang>
python tests/fixtures/native_release_status_tests.py --compiler <meo> --cc <clang> --no-sockets
python tests/fixtures/native_contract_tests.py --compiler <meo> --cc <clang>
python tests/harness/run_runtime_cases.py --compiler <meo> --cc <clang> --scratch <work> --async-audit --test-case async_library async_operation async_backend retained_callback
```

| Fixture under `tests/fixtures/` | Evidence |
| --- | --- |
| `native_contract_tests.py` | Locked consumer, then standalone wrapper with 197 allocation positions failed once and persistently |
| `utf8_streaming_tests.py` | 109 counted, 29 streaming and 23 embedded ownership positions twice after 3.8, bounded memory and weak expiry |
| `native_owner_returns_tests.py` | Iterator 58, composition 35, wrapper 47, generic parameters 36 and owner returns 368 positions, 55 rejections |
| `native_release_status_tests.py` | 121 positions, seven rejections, exceptions, fatal unwind and library cleanup |
| `package_independence_tests.py` | Ordinary and legacy imports, implicit error identity, isolation, replacement and dependency resolution |
| `abi_v2_tests.py` | Compile frozen C and C++ clients before building and linking the new library |

The four async cases above cover 112, 104, 29 and 40 positions respectively,
each with single and persistent faults. They exercise failed and partial
delivery, cancellation, timeout, stale and duplicate completion, callback
drain and shutdown. Require zero tracked live allocations, balanced native
acquisitions and releases, and empty pending queues after drain. The native
ledger also checks intentional leak, duplicate release and stale read controls.
The frozen fixture tree is `f2349499e6836802ac8f684117291d598296683b`.

Windows uses runtime accounting. On Linux WSL and macOS repeat the owner and
release scripts with `--asan` for sanitizer coverage. Run coroutine cancellation
with ordinary accounting because the owner sanitizer lane skips alternate
stacks. These tests cover observed paths and cannot prove arbitrary native
code releases every allocation.
