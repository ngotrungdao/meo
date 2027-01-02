# Asynchronous operations and readiness

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Resolve a potentially absent non-void weak await. Propagate cancellation and errors independently. Do not retain a weak receiver while waiting. The earlier examples below describe the Phase 47 baseline.

## Choose a pattern

* [Pipeline](../../examples/concurrency/README.md). A producer task sends
  64 jobs to two isolates. Four slots in each direction limit buffering.
  Drain progress while producing, check the budget on an empty poll, close
  input after the producer finishes, then await both workers. Dropping a
  task or isolate owner requests cooperative cancellation. A blocked native
  call may still have to return.
* [File search](../../examples/regex_search/README.md). Keep traversal and
  regex state local. Overlap up to two bounded reads and consume results
  in input order. A direct call to `writeTextAsync` suspends the task.
  A started write can reach disk after delivery is cancelled. Use a
  temporary path and a separate publication step when rollback matters.
* [Pipe example](../../examples/concurrency/src/concurrency/main.meo).
  A parent waits for readiness and handles partial transfers. The child
  uses suspending console calls. Keep a single monotonic budget with
  `remainingMillis` when retrying. A timeout and a completed zero-byte
  attempt have different meanings.
* [REST pair](../../examples/rest_client/README.md). One task per client
  owns its requests. Collect both replies before reporting in argument
  order. Each file publishes independently when its transfer succeeds.
  The local test server waits for both requests before releasing either response.
* [Notebook and workbench](../../meow/docs/guides/application-validation.md). The notebook runs
  its operation in a database isolate. The workbench sends a copied
  [command](../../meow/packages/notes/src/notes/api.meo) and polls for a
  snapshot. Only that isolate opens and uses the two connections. The
  display thread owns SDL and Nuklear. At most one command is outstanding.
  Closing the input lets the worker finish and return its last result
  without needing another frame.
* [Service](../../meow/applications/note_service/src/note_service/main.meo).
  The accepting task owns both streams, closes the listener before
  processing, and alternates reads in 15 ms slices. Each slot has its own
  parser. Two-entry channels connect the socket owner to one database
  isolate. A client timeout cannot roll back a committed transaction.
* [Inference](../../meow/applications/inference/src/inference/main.meo). Copy
  the network weights. Each isolate constructs and releases its own Genann
  model and checks 5,000 predictions against pure Meo.

Ordering, idempotency, deadline policy and thread affinity differ across
these examples. The common mechanisms are bounded channels, explicit owners
and time budgets. No generic executor or implicit handle sharing is needed.

## Operation lifecycle

Cancelling a native read revokes delivery. The managed destination stays
unchanged. The staging buffer remains charged and unavailable for reuse
until the provider finishes accessing it and acknowledges completion.
A stuck provider can delay [shutdown](cancellation.md) indefinitely.

Track two independent facts. Can the owner still receive a result? Can
the backend still access storage? The existing `PENDING`, `ARMED`,
`READY` and `CANCELLED` phases can encode these facts together with
registry membership and the resource lifetime record. The table describes
events, without requiring an additional state machine.

| Event | Delivery and storage action |
|---|---|
| Admission fails | Publish nothing. Unwind partial reservations, storage and handle charges exactly once. |
| Submission rejected before acceptance | The adapter guarantees no retained access or future callback. Retire locally through the common cleanup path. |
| Submission accepted | The adapter owes one terminal acknowledgement after its last access, including error and cancellation. It may finish inline before submission returns. |
| Owner arms a pending wait | Under the publication lock, recheck readiness and install one waiter if needed. Preserve the early result if already ready. |
| Terminal publication while deliverable | Mark ready. Notify the owning isolate if parked. Retain result storage until commit or discard. |
| Timeout, cancellation, close or owner loss before completion | Revoke delivery and detach the waiter. Request stop once if supported. Keep the record and native charges until final access ends. |
| Cancellation after publication but before commit | Discard the unread result and retire. No destination write occurs. |
| Completion after revocation | Retire without delivery. Queue any final resource release. |
| Owner commits a ready result | Validate, claim once and finish delivery without suspension. Release staged storage on success or failure. |
| Duplicate or stale notice | Ignore by ID. Never dereference an old operation pointer, redeliver or repeat cleanup. |

A rejected submission and an accepted operation that finishes immediately
with an error have different cleanup obligations. Submission must resolve
to exactly one of these outcomes or accepted pending work. Once completion
can be published, backend code must make no further use of the record or
its buffers. A stop routine racing with completion needs its own stable
access guarantee. Invoke external code outside the scheduler lock.

### Example of cancellation during a read

A task starts a read on handle A. The backend starts writing to native
storage. The task times out and its scope closes A. Its destination stays
unchanged and its views expire. The program may open B in the same slot.
When the backend finishes A, the runtime discards those bytes, refunds
their charge and queues A's release. B receives neither the bytes nor the
release. If A had completed before timeout but its owner closed before
commit, the runtime would discard the ready result without waiting again.

## Buffers and resource transfers

The [operation runtime](../../runtime/async/async_operation_runtime.h)
checks allocation arithmetic and makes bounded copies for workers.
A retry advances by the accepted prefix. Neither cancellation nor a later
error can undo bytes the peer has already received.

### Exclusive buffer leases (R3.2)

TCP runs each nonblocking step synchronously on the owning task. A
strong local cannot escape into a field, closure or message. Scoped
arguments cannot be retained. The caller and any local views cannot
execute concurrently with that step. The owner checks the full range,
weak identity, isolate and resize epoch on every attempt. A send borrows
immutable input. A receive borrows writable storage for at most 64 KiB.
The adapter must respect the count, change only a successful prefix,
leave bytes unchanged on error or EOF, and never retain a pointer or
reenter Meo. The cancellation checkpoint precedes the step. A successful
receive commits immediately, so later cancellation cannot undo it.
The lease ends before waiting, and the weak guard unwinds on every exit.
Only watch IDs reach the reactor.

A worker may continue after the owner returns. It always uses private
staging until final acknowledgement. Stream jobs grow one contiguous
allocation. Capacity, including spare bytes, counts against backend,
process and isolate I/O budgets. When a preferred growth increment would
exceed a budget, halve it down to the exact append requirement.

After a successful claim and destination check, reserve the exact final
size against the owner's heap and only the growth against the process
heap. Resize the private allocation, transfer its charge from the worker
heap and make room for the updated request prefix. Swap it into the
buffer once, invalidate old views and disarm job disposal of that storage.
With no appended bytes, copy the prefix in place and preserve views.
Allocation failure leaves the old destination and epoch intact. The
allocator can still move storage internally. Input snapshots, the old
destination and subsequent decoding can overlap with the staged result.

### Staged delivery

The owner records the destination as a scoped weak identity, isolate,
resize epoch, offset and requested length. Only native staging storage
can cross the backend boundary. The owner rechecks identity, epoch and
the full requested range after waking. A resize followed by restoration
of the old length still invalidates the read. A replacement at the same
address cannot revive the old weak identity. An exhausted epoch is invalid.

A successful read copies only the returned prefix. The count is published
after copying. There is no suspension or allocation inside this commit.
A missing output, oversized result, failed operation or expired destination
leaves the original bytes and count unchanged. The scope guard retires
unread results on cancellation and failure.

An open handle with outstanding work remains in its original ownership
slot. Local, field and return transfers check the source before retiring
a destination. An unread completion remains outstanding until disposal.
Closing the original generation still revokes delivery immediately and
defers physical release until final access. See [resource ownership](../memory/lifetime.md#outstanding-asynchronous-operations).

## Regression coverage

- [Scheduling and cancellation tests](../../tests/concurrency/tasks/async_smoke_tests.py)

---

[Concurrency](README.md) · [Documentation index](../README.md)
