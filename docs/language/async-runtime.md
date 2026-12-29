# General asynchronous runtime interface

> **Status:** current · **Authority:** normative language design · **Owner:** asynchronous runtime

**7.8.1 design baseline.** The audit records the starting implementation.
The [7.8.2 update](#unified-operation-lifecycle-782) describes the shared lifecycle.
The [7.8.3 interface](#private-backend-interface-783) provides private backend hooks.
The [7.8.4 scheduler](#scheduler-and-deadlines-784) shares parking and deadline rules.
The [7.8.5 shutdown rules](#cancellation-and-shutdown-785) cover final access and diagnostics.
The [7.8.6 buffer rules](#buffers-and-resource-transfers-786) define when a read may commit.
The [7.8.7 limits](#operation-limits-and-failure-semantics-787) bound admission and storage.
The [7.8.8 consolidation](#existing-backends-788) applies the registry to built-in operations.
The [package interface](#package-operations-789) exposes scoped blocking work. See the
[implementation checklist](../history/legacy-roadmap.md#phase-78--general-asynchronous-runtime-interface).

The goal is for an ordinary Meo package to provide an asynchronous operation
through a native adapter without adding a compiler branch for that operation.
Keep the existing [ownership rules](ownership.md#outstanding-asynchronous-operations),
[scheduler guarantees](../architecture/runtime.md#scheduler-wakeups-and-deadlines)
and [native boundary](io-and-native.md). A call can suspend even if it
sometimes completes immediately.

## Debugger observation

A source debugger may take a read-only sample at entry to an existing
mapped statement. A native debugger stop freezes execution. It does not
park a coroutine, run a scheduler turn, deliver cancellation, release an
atomic region or advance a `finally` block. Continue and detach leave the
next language operation and cleanup order unchanged. Wall time and external
deadlines may still advance while the debugger is stopped.

Each isolate publishes only its own logical task state. A parent may report
a child through its existing proxy. It cannot inspect the child's stack.
Observation must not retain a managed root, promote a weak reference, invoke
user code or introduce a suspension point. The last mapped statement can
precede an internal poll. The mapping describes the last statement entered.
The debugger may read a live local from a parked frame only while it can
establish that the frame, binding and storage are still valid. In particular,
a weak target can expire while its task is parked. Revalidate it in the owning
isolate at each stop. An old address cannot establish identity.
A pause-local reference expires on resume or detach. Completion
and cancellation remove access to suspended locals. This live view is
independent of the await history copied into an exception.

See [task inspection](../architecture/debugger-roadmap.md#async-tasks-and-isolates)
for the opt-in view and its limits.

## Implementation audit

| Path before 7.8.2 | Evidence | Consolidation decision |
|---|---|---|
| Operation registry | [Operation runtime](../../runtime/async/async_operation_runtime.h) assigns non-reused IDs. `meo_io_finish` publishes under the scheduler lock. `meo_io_receive` unlinks and copies on the owning isolate. | Keep one registry and one decision about who can consume a result. Separate notification from result storage. |
| Scheduling | [Task cancellation](../../runtime/concurrency/task_runtime.h) unlinks parked waits. [Isolate turns](../../runtime/concurrency/isolate_runtime.h) collect completions and drain deferred releases. | Retain pinned workers and the existing deadline list. Centralize the guard and wait sequence. |
| Native handles | [Resource cleanup](../../runtime/collections/embedded_runtime.h) invalidates views and defers release through `MeoIoLifetime`. [The probe](../../tests/fixtures/async_operation_probe.h) exercises `meo_native_resource_begin_io`. | Keep the per-generation count and owner-side release. The private helper is not a public C borrowing API. |
| Files | The [package](../architecture/filesystem-adapters.md) provides file operations and encoding policy. | The [stream runtime](../../runtime/async/async_stream_runtime.h) handles admission, staging, cancellation and retirement. |
| TCP | [TCP watches](../../runtime/async/readiness_runtime.h) use an ID to signal readiness. The owner retries the socket call, checks buffer epochs and commits bytes. | A ready watch allows a retry. It does not establish a transfer count. Keep platform polling and retries in the adapter. |
| Retained callbacks | [Registration runtime](../../runtime/concurrency/retained_callback_runtime.h) queues copied messages, wakes an individual wait and requires provider acknowledgement after stop. | Finishing one wait leaves the registration alive. Only the provider's final acknowledgement permits reclaiming its context. |
| Compiler | [Receiver calls](../../compiler/src/lowering/emit_c_builtin_receiver.c) recognize scoped workers. | Suspension analysis follows package calls to `runAsync`. |

## Unified operation lifecycle (7.8.2)

The [operation runtime](../../runtime/async/async_operation_runtime.h)
contains no file-specific fields or conditional file logic. The private
`MeoIoBackend` descriptor selects the record size, queue, charging policy
and disposal hook. A custom result embeds the common operation header.

| Decision | Shared implementation |
|---|---|
| Admit | `meo_io_admit` checks allocation size, allocates one record, assigns a fresh ID and registers outstanding resource use under the publication lock. No backend can observe a partial submission. |
| Submit | The adapter installs its cleanup guard before exposing work. `meo_io_start` starts a flat transfer or readiness wait. A rejected submission with no remaining native access uses `meo_io_abandon`. |
| Publish | `meo_io_publish` accepts the first terminal notice from the matching provider. A cancelled record is discarded. A ready or already retired ID is stale. |
| Revoke | `meo_io_revoke_locked` handles cancellation and close. A queued job can retire immediately only if removal proves it cannot start. A running worker keeps its storage until acknowledgement. |
| Claim | `meo_io_claim` checks the owner, storage kind, stop state and readiness under the lock. Unlinking transfers sole cleanup responsibility to the claimant, including for a failed result. |
| Dispose | `meo_io_free` runs backend cleanup outside the lock, frees the record and retires outstanding resource use. Deferred release runs on the original isolate. |

A TCP watch or callback wait can retire locally once detached because
a racing event holds only the ID. This does not retire a callback
registration or permit a worker to keep using freed storage.

For a flat result, `capacity` bounds the contiguous bytes after the
operation record. A `MeoStreamJob` stores the request prefix inline and
charges its variable output separately. Completion signals readiness with
zero inline result bytes. Only the submitting stream backend can claim the
record. The owner replaces its ID guard with direct disposal before
delivery, so failed delivery still releases the private allocation.

The [operation probe](../../tests/fixtures/async_operation_probe.h) also
uses an independent storage type. It checks rejected submission, queued
and running cancellation, ready discard, wrong result shape, successful
and failed claims, overflow and repeated notices. Each accepted record
must be disposed exactly once with an empty registry and zero charged
operation bytes after the case.

## Private backend interface (7.8.3)

The [runtime](../../runtime/async/async_operation_runtime.h) registers
each `MeoIoBackend` once per executable scheduler. Registration is by
descriptor identity. Use a zero-initialized native descriptor with stable
storage through drain, including its context and any thread array. Configure
it before registration. Only the runtime changes queue links, counters
and thread state. A child isolate may register a provider that remains
available after that isolate exits. Its context must never contain a
managed owner or a reference to the registering task.

| Mode | Required adapter behavior | Final native access |
|---|---|---|
| `MEO_IO_READINESS` | Accept a zero-capacity watch through `submit`. A signal permits an owner-side retry. | Publish by provider and ID after detaching the watch. |
| `MEO_IO_COMPLETION` | Accept or reject a request through `submit`. Publish inline or later. | Call `meo_io_complete` once after the final access, including on error. |
| `MEO_IO_BLOCKING` | Supply `work`, a fixed native thread array and its size. The runtime starts workers lazily and owns the queue. | Return success or failure and the written count. The worker publishes after return. |

### Submission and delivery

`meo_io_submit` reserves a slot under the scheduler lock. The provider's
nonzero request limit covers admission, queued, running, ready and revoked
work until disposal. The worker count independently bounds parallel calls.
`MEO_IO_BUSY` reports saturation. Invalid requests return `MEO_IO_INVALID`.
A provider that refuses admission returns `MEO_IO_REJECTED`. Stop and
allocation failure have separate outcomes.
Failed admission unwinds its reservation. A rejecting provider must return
without retained access or a future notice.

A successful submission leaves the ID and its scope guard with the caller.
Keep both live through collection and release the guard on every exit.
A `MeoIoRequest` contains a fresh ID, operation-owned bytes, input length
and capacity. The runtime copies the input prefix before handing it to
the adapter. Copying a request never extends native access. Only the
owning isolate may consume the result. A completion from another backend,
a stale ID or a repeated terminal notice cannot deliver a result.

### Cancellation and draining

A queued blocking job can be removed under the scheduler lock. A worker
that has taken the job must return before its bytes can be freed. For
outstanding work the optional `cancel` hook receives only stable context
and an ID. It may race with completion or acknowledge synchronously.
It must tolerate an already finished ID. Hook calls run outside the
scheduler lock. Returning from `cancel` alone cannot authorize reclamation.

After scheduler turns end, the runtime calls all registered `stop`
hooks before joining any registered pool or calling its `drain` hook.
Stop initiates shutdown without blocking. Drain must wait for all native
calls and possible notifications to finish, including outstanding
acknowledgements. Readiness and completion providers require drain.
For blocking work the runtime joins the pool before optional adapter
cleanup. Registration ends only after the pending count reaches zero.
An uncooperative provider can still delay shutdown.

The [independent adapters](../../tests/fixtures/async_backend_probe.h)
exercise admission failure, inline completion, an acknowledgement inside
cancellation, wrong-provider notices, queue saturation, queued removal,
running cancellation and a timeout acknowledged during drain. The
[stream pool](../../runtime/async/async_stream_runtime.h) shares the queue,
worker startup and join implementation. Files retain their own result
format and budgets. See [package operations](#package-operations-789) for the Meo interface.

## Responsibilities

| Layer | Responsibilities |
|---|---|
| Language and compiler | Enforce ownership, weak access, isolate restrictions and transitive suspension effects, including through generics and callables. Reject suspension in atomic blocks and non-suspending cleanup. |
| Runtime | Own operation records and staging storage, account for memory, guard scope exits, arbitrate delivery, park and wake tasks, enforce deadlines and drain releases. |
| Native adapter | Submit work, interact with the OS, request cancellation when supported, report errors and establish when native access has ended. |
| Meo package | Define typed inputs, result interpretation, domain errors and retry policy. Keep protocol-specific behavior here. |

Reuse the current task scheduler. Keep the registry, worker queues and
native handles private. Start with a single scoped wait per operation.
A backend needs submission, a way to publish completion, optional stop
support and a way to drain outstanding access. Add hooks only where a
real backend needs them. One operation may use a readiness signal, a
bounded byte result or adapter-owned data with a defined cleanup action.

Existing synchronous `extern "C"` arguments retain their current lifetime.
No adapter may extend a borrowed C argument across a suspension. Preserve
the public C ABI, the executable scheduler requirement and existing
built-in call signatures. Defer package extraction to Phase 8. This step
introduces no syntax, public futures, arbitrary C callbacks, asynchronous
iteration, zero-copy managed buffers or new network protocols.

## Ownership and lifetime

1. The initiating scope owns the sole right to receive the result. Install
   its cleanup guard before any submission can escape or suspend. The
   runtime owns the record and native storage until retirement. An ID
   identifies work and grants no ownership or cross-isolate authority.
2. Keep strong bindings in their permitted scopes. Embedded children stay
   in their ownership tree. Never retain a managed owner, closure, weak
   slot, task stack address or managed destination in backend storage.
   Scheduler-only wait records may refer to a parked task until unlinked.
3. For a resource operation, validate the active runtime, isolate, open
   handle, generation and dependency restrictions before admission. Record
   outstanding use before exposing the native token. Reject consumption
   and new dependencies while busy. Continue excluding dependent handles
   and providers with active dependents from the private native path.
4. Scope exit, close or replacement revokes delivery for affected work.
   Closing invalidates views immediately. A reopened handle has a fresh
   generation. Old completions cannot write into it. Retain only native
   state required by outstanding work and its release contract.
5. After the final operation retires, queue one deferred release on the
   original isolate. Run release outside the scheduler lock. Keep that
   isolate available until the release queue drains. Mandatory cleanup
   must work without further allocation.

## Operation lifecycle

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

## Backend compatibility matrix

| Work model | Cancellation and final access | Delivery |
|---|---|---|
| Inline or deferred completion | A rejected start retains nothing. An accepted start publishes one terminal notice after its last access. | The same receive path handles early and parked results. |
| OS readiness watch | Unregister before retiring the watch. Local acknowledgement is valid only when queued events can carry an ID alone. | Retry on the owner with the original deadline. A retry may need another watch. |
| Queued blocking work | Removing an unstarted job under the queue lock proves it cannot run. Exactly one party acknowledges retirement. | Refund the reservation once. |
| Running blocking work | Cooperative stop may be advisory. The worker acknowledges after completing all native access. | Discard revoked results. Keep storage charged while running. |
| Retained event source | Close stops admission. Wait retirement and registration retirement are separate. Provider acknowledgement must cover all in-flight calls. | Copy bounded messages. Only the owning task runs the handler. |
| Resource-bound operation | Apply the selected model plus per-generation accounting. Closing prevents new admission. | Check the original generation and isolate at commit. |

## Scheduling, failure and shutdown

- Use monotonic absolute deadlines across retries. Check readiness and
  park under the same lock used for publication. Only the pinned worker
  resumes its task. Unlink stack-backed waits before unwinding.
- At deadline collection a published result wins over timeout. Otherwise
  expiry revokes delivery. Task cancellation, isolate stop or generation
  invalidation observed before commit prevents delivery even after a
  wakeup. A later cancellation cannot reverse committed work.
- Snapshot outgoing bytes before handing work to a backend. Stage incoming
  bytes outside managed storage. Recheck destination liveness, identity,
  view epoch, offset, capacity and actual byte count before copying.
  Check size arithmetic for overflow. Fully prepare any fallible result
  before publishing it. Failed, stale and revoked reads leave the
  destination and written count unchanged.
- A successful partial read commits only its valid prefix. Preserve
  operation-specific partial progress and native errors where the API
  supports them. Cancellation cannot undo bytes already sent to an
  external system. Never automatically replay a potentially partial write.
- Bound admitted operations, retained bytes and worker concurrency.
  Charge queued, running, ready and cancelled-but-still-accessible work.
  Refund each reservation once on retirement or failed admission.
  Reuse existing file and callback limits while generalizing accounting.
  Keep new limits configurable and determine defaults from tests.
- Distinguish overload, invalid input, timeout, closed resource, native
  failure and allocation failure internally. Preserve existing public
  results and exceptions. Route cancellation and fatal unwinding through
  existing task machinery. Follow [release priority](ownership.md#release-and-failure-priority).
  Secondary cleanup errors use bounded reporting, never mask a primary
  outcome and never authorize a release retry.
- On shutdown stop admission, revoke delivery, request stop and continue
  processing completions and owner-side releases. Keep notification and
  completion services available until their last users finish. Drain
  registrations, join backend workers and verify empty registries,
  queues, reservations and deferred releases before teardown.

**Blocking worker entry.** Cancellation removes queued work under the queue
lock. After dequeue the worker checks cancellation and shutdown again
before calling the adapter. If either is visible, the worker skips the
call and publishes one terminal acknowledgement. Once the check passes,
cancellation can still race with native entry. Adapters should poll
between blocking steps or use cancellable host operations where available.
Keep the record, leases and charges until the worker acknowledges.

**Unresponsive backend.** A shutdown warning should identify the backend,
operation ID, age and outstanding access without exposing payloads. A
warning or timeout cannot establish that native access ended. If a
provider never acknowledges, safe shutdown can wait indefinitely. Do
not force-free the buffer, close a live token or silently abandon charges.
The cleanup guarantee assumes the adapter honors its contract. Bounded
termination of arbitrary native work is outside this design.

### Provider isolation (L33)

Close prevents delivery. Only the provider can acknowledge the end of
native access. A retained callback may still own its prepaid queue after
its waiter disappears. Once `MEO_SHUTDOWN_WARNING_MS` elapses, the drain
warning reports the pending registration count and retained queue bytes.
The snapshot excludes registration metadata and provider allocations.
The runtime keeps waiting and refunds each reservation exactly once.

If a provider cannot guarantee acknowledgement, run it in a directly
owned helper process from the start. A Meo isolate shares the runtime
and its shutdown path. Moving a live pointer to another isolate cannot
contain a provider that stops responding.

1. Keep callback contexts, buffers and handles inside the helper. Pass
   bounded, copied values through arguments or pipes. Use a known helper
   executable and account for both stdout and stderr.
2. Keep one local `std.process.ChildProcess` owner. Use `waitAsync` with
   finite deadlines. Limit output and drain both streams for larger
   protocols. Treat any reply as provisional until validated and the
   helper exits successfully.
3. On expiry, discard the reply and leave the owning scope.
   [Process cleanup](../records/audits/console-process-audit.md#process-cleanup) targets the
   Windows job or POSIX group. Before launch the package reserves a Windows
   completion wait or POSIX reaping capacity. The 250 ms cleanup wait
   budget is per child. OS completion can take longer. Forced exit
   cannot run arbitrary provider cleanup or undo external effects.

The [executable regression](../../tests/fixtures/modules/async_provider/main.meo)
uses a one-byte reply and a bounded warning. It intentionally withholds
acknowledgement inside the first helper, observes the missed exit deadline,
then runs a cooperative helper. This is an opt-in package pattern. Existing
C calls and registrations continue to execute in process.

## Verification matrix

The [runtime harness](../../tests/harness/run_runtime_cases.py) selects
the asynchronous cases with `--async-audit`. The normal regression suite
also checks exact diagnostics and outputs.

| Area | Fixtures | Checks |
|---|---|---|
| Completion and deadlines | `async_operation`, `async_backend` | Early and parked completion, rejection, stale IDs, expiry, cancellation and delayed acknowledgement. |
| Handle lifetime | `async_operation`, `async_library` | Generation changes, busy transfer rejection, release on the owner and final native handle balance. |
| Worker scheduling | `async_backend` | Three synthetic isolate identities, 256 rounds under continuous backlog, queue withdrawal and slot and byte charges during a real worker timeout. |
| Files | `async_file`, `async_file_pool`, `async_worker_error` | Native and fallback reads, worker startup failure, cancellation, rollback, limits and slot reuse. |
| Staging memory | `async_stream`, `tcp_flow`, `async_library` | 1 MiB stream under a 1.5 MiB process heap limit, 8 MiB TCP transfer with a one-byte staging budget and 65 small appends under a 128-byte isolate ceiling. |
| Readiness | `async_socket`, `tcp`, `tcp_async`, `tcp_flow` | Destination lifetime, deadlines, partial writes, backpressure and cancellation. |
| Callbacks | `retained_callback`, `callback_int64`, `async_provider` | Bounded queues, handler failure, retained charges during delayed acknowledgement and containment of a missing acknowledgement. |
| Composition | `async_mixed` | Callback and TCP reservations compete with file work. Cancellation restores capacity. |
| Package independence | `async_library` | Typed package wrappers, prefix-only commit, invalid results, timeout and task cancellation. |

The separate rejection suite covers direct and indirect suspension in atomic
blocks and cleanup, adapter signatures, ownership and resource compatibility.
The native interoperability suites cover the unchanged external ABI.

For every supported exit, verify balanced operation IDs, waits, native
handles, buffers, callbacks, queue entries and byte charges. Inject single
and persistent allocation failures across acquisition, registration,
submission, result construction and shutdown. Run race tests, runtime
validation, sanitizers and leak checks on Linux WSL and macOS. A clean
heap alone cannot establish that handles were released or that a
cancelled operation never wrote to its former destination.

## Scheduler and deadlines (7.8.4)

Task waits, blocking channels, yields and asynchronous operations check
cancellation, atomic regions and cleanup before linking a waiter. Once
linked, a task switches stacks without another throwing check. The pinned
worker detaches its waiter before resumption. The first checkpoint on
return processes cancellation before user code can observe a result.

| Event | Decision |
| --- | --- |
| Completion before registration | The owner observes readiness under the publication lock and skips parking. |
| Completion between registration and stack switch | The notification queues the owning isolate. Only its worker can resume the task. |
| Published completion and elapsed deadline at collection | The published result wins. Delivery still requires a successful owner claim. |
| Deadline collected while pending | Revoke delivery. A late completion discards the result and releases staging storage after final access. |
| Cancellation or isolate stop before claim | No delivery. The existing scope guard withdraws the operation. |

Finite delays saturate at one millisecond below the infinite sentinel.
Retries keep the same absolute monotonic deadline. Every worker queues
all due isolates in deadline order, with FIFO registration for ties.
Runnable peers share cooperative turns. A native call that holds its
worker can still delay collection. No new source syntax, native contract
or public C entry point is required.

## Cancellation and shutdown (7.8.5)

Cancellation removes permission to deliver a result. Only evidence of
final native access permits reclamation. The scheduler detaches the wait
under the publication lock. A timeout or task cancellation withdraws
registered work immediately, even if the task has yet to resume.

| State at withdrawal | Who finishes cleanup |
| --- | --- |
| Queued | The party removing the job under the queue lock disposes of it. The worker cannot start it. |
| Running | The runtime requests cancellation once outside the lock. The worker or adapter publishes after final access. A late result is discarded. |
| Ready and unclaimed | The withdrawing owner disposes of the completed record. |
| Local readiness watch | The guard unregisters the watch before local acknowledgement. Later events can carry only the stale ID. |
| Closed native resource | The last disposal queues physical release on the original isolate. Closing a handle never transfers ownership to a worker. |

A synchronous cancellation hook may acknowledge before it returns.
The runtime keeps only the stable descriptor and ID across this call.
Duplicate notifications cannot release a second time. The reservation
covers disposal and retirement bookkeeping.

Shutdown stops admission and unwinds tasks on their pinned workers.
After the last scheduler turn, all registered providers receive stop
requests before drains and joins. The runtime waits for reservations
to clear before removing a registration. A scheduler worker remains
available to report a stuck drain without allocating during shutdown.
The warning does not authorize forced cleanup.

### Native cancellation contract (R3.1.2)

The publication lock decides delivery. A terminal result already published
when the scheduler checks expiry wins over that deadline. Explicit task
cancellation or owner loss can still revoke an unclaimed result. Once the
owner claims a result, validation and commit run without suspension. A
withdrawn operation cannot become deliverable again.

| Race | Required action |
| --- | --- |
| Cancel before dispatch | Remove queued work under lock. If a worker already took it, the worker owns final acknowledgement. |
| Cancel during setup or submission | Check liveness before a new read. A request accepted during that race must still be drained. |
| Cancel while waiting | Withdraw delivery immediately. Request native cancellation at most once per outstanding read. A failed or late cancellation request leaves the original completion obligation intact. |
| Completion during cancellation | Consume the original terminal result even if the read succeeded. Drain any separately submitted cancellation completion too. Discard revoked output. |
| Submission unavailable | Fall back only after proving that the request never started. Never repeat accepted work through another backend. |
| Shutdown or owner destruction | Preserve handles, storage and charges through final access. Close package resources before the worker returns. Retire the runtime record exactly once. |

The [filesystem adapter](../architecture/filesystem-adapters.md#native-read-cancellation-r3134)
owns platform state within the existing bounded worker call. OS completion
allows that worker to reuse a chunk. Only its subsequent return acknowledges
the whole job to the scheduler. No native callback retains a managed
pointer. An operation ID is never reassigned to another runtime request.

## Fair worker admission (R3.3)

Capacity checks still happen at submission. A full backend, process or
isolate returns the existing busy result immediately. No caller waits
for a reservation. Once accepted, blocking operations can wait for a
worker. Each backend pool gives each nonempty isolate one dispatch per
turn. Multiple workers take turns under the same scheduler lock.

Each isolate has a FIFO. A newly active isolate joins the back. After a
dispatch, an isolate with more jobs moves to the back. A cancellation
removes the job without consuming a turn. An empty queue disappears.
Consequently, if there are N active isolates when a job reaches the
front of its FIFO, at most N−1 other dispatches can precede its turn.
New arrivals cannot overtake it. This requires workers to keep taking
jobs. It gives no deadline, completion order, equal CPU time or reserved
capacity to callers that have yet to secure a slot.

The FIFO head stores the tail and next isolate links in the existing
operation record. Queues allocate no additional objects and introduce
no owner. Each queued job holds its existing slot, bytes and resource
leases. Withdrawal unlinks before clearing the owner. A job already
taken must acknowledge final access before disposal. Readiness watches,
completion callbacks and task scheduling keep their existing policies.

## Bounded worker relief (L18)

The fixed-size library pool and default stream pool each start up to two
ordinary workers on demand. If both are executing jobs and accepted work
remains queued, the scheduler includes a relief deadline in its next sleep.
New arrivals cannot postpone it. Dispatch by a returning worker resets
the delay, and removing the last queued request disarms it.

After `MEO_IO_RELIEF_MS` (default 50 ms), the scheduler can start one
more worker in that pool. Zero disables relief. `MEO_IO_WORKERS` still
caps each pool. Explicit `MEO_FILE_WORKERS` or `MEO_STREAM_WORKERS`
select fixed concurrency. Private providers must explicitly reserve the
last slot in their own thread array to use this policy.

The extra worker uses the same fair queue, charges and acknowledgement
rules. It stays available until joined at shutdown. Failed startup leaves
accepted work queued, with no repeated attempts during the same stall.
A scheduler turn is required. If every slot blocks, progress still requires
a worker to return. No cancellation can detach a live worker.

## Buffers and resource transfers (7.8.6)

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
defers physical release until final access. See [resource ownership](ownership.md#outstanding-asynchronous-operations).

## Operation limits and failure semantics (7.8.7)

The [runtime settings](../architecture/runtime.md#asynchronous-operation-limits)
include process limits and per-isolate ceilings. The scheduler
checks both and the provider limit together under the pool lock. A caller never waits
for capacity while holding another reservation. It can retry after work
retires. Failed allocation or rejection unwinds any partial reservations.

| Internal outcome | Meaning |
| --- | --- |
| `MEO_IO_BUSY` | No capacity. The rejected request did not start. |
| `MEO_IO_INVALID` | Invalid input, range, provider or reported transfer count. |
| `MEO_IO_CLOSED` | A handle was already closed at admission. |
| `MEO_IO_REJECTED` | The adapter refused submission and retained no access. |
| `MEO_IO_FAILED` | Worker creation or native execution failed. |
| `MEO_IO_NOMEM` | Counter or operation allocation failed. Existing entry points preserve their OOM handling. |
| `MEO_IO_STOPPED`, `MEO_IO_GONE` | Admission stopped or delivery is unavailable. Cancellation unwinds through the scheduler. |
| `MEO_IO_TIMEOUT` | The deadline won at collection. Native access can still be outstanding. |

`meo_io_submit_code` reports a refusal or worker creation code before
cleanup. Blocking workers capture `errno` on POSIX or `GetLastError()` on
Windows immediately after failure. An asynchronous provider can supply
the original code to `meo_io_publish`. The owner retrieves it with
`meo_io_receive_code`. Zero means no native code was supplied. No status
crosses the public C ABI. File and TCP adapters retain their own error
records and the existing priority of primary failures over close errors.

Removing a queued job, withdrawing delivery and refunding reservations
need no new allocation. Disposal preserves native error state. Revoked
work retains its charges through final access, including asynchronous
cancellation. Shutdown verifies empty counters alongside the registry.

### Shared capacity (L19)

Default per-isolate limits leave at least a quarter of shared slots
and bytes available to peers when the process limit exceeds one unit.
The ceiling is fixed even with only one active isolate. Explicit ceilings
override the defaults independently. There is no reserved share for a
particular peer. Several isolates together can fill the process budget,
and smaller provider limits can still reject work.

All submissions and stream growth use the same locked counters. A prepaid
callback waiter reuses its registration slot. Cancellation revokes delivery
while outstanding access stays charged. A detached counter holds no
managed references and the last refund releases it.

The [capacity regression](../../tests/fixtures/async_capacity.meo) holds
three cancelled requests and six bytes under four-slot and eight-byte
process limits. It checks the byte ceiling before filling the remaining
slots. A second isolate uses the last slot and two bytes. The first can
reuse its full share after acknowledgement.

## Existing backends (7.8.8)

The scheduler installs the enabled built-in descriptors before its first
turn. They share the registry with dynamically registered providers.
Each operation has a provider. Publication checks the provider and the
non-reused ID under the pool lock. Admission reserves the provider's
capacity and the shared budget together. A single disposal path refunds
both after final access.

| Backend | Shared path | Adapter responsibility |
| --- | --- | --- |
| Simulated and native resource operations | Native completion descriptor and contiguous bytes | Report final access. A resource generation also delays physical release until its last operation retires. |
| Package adapters | Scoped blocking wait, cancellation and disposal | Validate the signed result and copy only a committed prefix. |
| File reads | Blocking queue, worker limits, dequeue, growth accounting and join | Own path, read blocks, UTF-8 checks and file errors. Only the file descriptor can claim its custom result. |
| TCP | Readiness descriptor and shared wait | Register and remove OS watches. Retire locally after unregistering because late events carry only IDs. |
| Retained callbacks | Readiness descriptor with a prepaid waiter | Detach the waiter under lock. The registration and queue stay charged until the provider acknowledges stop. |
| Socket test adapter | Completion descriptor and cancellation hook | Keep native buffers until the reactor or completion port confirms final access. |

The [mixed test](../../tests/fixtures/modules/async_mixed/main.meo) fills its two
isolate slots with a callback and a TCP watch under a three-slot process limit. A file read reports `busy`. After
the watch is cancelled a file read succeeds and the original callback
still delivers exactly once. Shutdown drains each registered provider and
checks both outstanding records and retained bytes.

## Implementation order

## Package operations (7.8.9)

An ordinary module defines the public types, encodes its input in a strong
local `NativeBuffer` and decodes the completed prefix. See the
[byteops package](../../tests/fixtures/modules/byteops/byteops.meo) and its
[native provider](../../tests/fixtures/async_library_provider.c). Neither
needs scheduler headers, registration or an operation-specific compiler hook.

```meo
extern "C" int64 increment(c_inout uint8 v_data, int64 v_length);

public int64 nextByte(int64 v_value) {
    NativeBuffer s_data = new NativeBuffer(1);
    s_data[0] = v_value;
    unsafe {
        int64 v_result = s_data.runAsync(increment, -1);
        if (v_result != 1) { return v_result; }
    }
    return s_data[0];
}
```

The receiver must be a strong local and can be empty. The first two
parameters of a direct `extern "C"` adapter are the staged bytes and their
length. Never dereference a zero-length range. Fixed-output adapters can
then take, in order,

1. Zero or more `c_in T` handles. Supply one distinct strong local
   `NativeResource` or [owning field](syntax.md#direct-resource-field-construction)
   per handle with the matching pointee type. Each must
   be open, independent, idle and owned by this isolate. Each remains
   unavailable to synchronous borrows and moves until final access ends.
2. An optional `c_inout uint8` and `int64` pair for error bytes and capacity.
   Supply one distinct strong local `NativeBuffer` of at least four bytes.
   The worker receives a zeroed staging area. Only a package failure
   (`-6` or lower) commits it, after identity, epoch and bounds checks.
3. After handles or error storage, an optional final `NativePtr` supplies
   a runtime cancellation probe. In C, read the first slot as
   `typedef int (*Poll)(void *);` and call `(*(Poll *)context)(context)`.
   Zero means stop work, release provider temporaries and return. Neither
   the context nor its callback may escape. The runtime supplies this
   parameter automatically.

For example, the [pair fixture](../../tests/fixtures/modules/byteops/byteops.meo)
uses `s_data.runAsync(pair_step, s_first, s_second, s_error, v_ms)`.
The timeout is always last. Failed admission unwinds any handles already
attached. A close revokes delivery and defers physical release of each
handle independently. Cancellation never releases storage under a worker.

For a field argument, the calling isolate observes the original resource
and its generation before evaluating later arguments. It checks the field
again before admission. For a valid nonzero timeout, an expired receiver,
closed field or changed generation returns `-3` without starting the worker.
The worker cannot access the parent. A pending worker also blocks synchronous
access through an existing native view or bounded string copy. Closing and
reopening the field cannot deliver an earlier operation's bytes to the new
generation.

A lone third `NativePtr` preserves the [streaming contract](native-packages.md#scoped-outputs-and-streaming-workers).
It accepts an optional local error buffer before the timeout for worker
startup errors only. Both forms write a failed worker creation code as
four little-endian bytes and clear any remaining error bytes. The runtime
does this before any suspension. Success, timeout, cancellation, admission
failure and invalid adapter counts leave the error buffer unchanged.

This call is a suspension point, including through wrappers. Atomic blocks
and cleanup cannot reach it. Use `-1` to wait indefinitely, zero to expire
without submitting or a positive cooperative timeout in milliseconds.
Task cancellation unwinds the caller and revokes delivery.

| Result | Meaning |
| --- | --- |
| 0 through buffer length | Commit this many leading bytes after checking destination identity and epoch. |
| -1 | Resource or admission capacity busy. |
| -2 | Timeout. |
| -3 | Resource closed or delivery lost. |
| -4 | Invalid request, oversized result or reserved adapter result. |
| -5 | Worker submission failed. |
| -6 or lower | Package-defined native failure. |

Errors leave the primary buffer unchanged. Allocation failure uses the existing
`OutOfMemoryException` path. The unsafe adapter must respect the byte
bound, retain no pointers, never reenter Meo and return only after all
native access ends. All handles must support off-thread reads.
Timeout cannot undo native effects. A provider that never returns can
delay shutdown indefinitely. Readiness and external completion registration
remain private. See the [7.8 checklist](../history/legacy-roadmap.md#phase-78--general-asynchronous-runtime-interface).

## Final consolidation and verification (7.8.10)

File and package jobs shared admission and worker scheduling but duplicated
the transition from cancellation to result ownership. `meo_io_run_scoped`
now installs the ID guard before queueing, abandons rejected starts, parks
with the supplied deadline and claims the record for the original backend.
On successful claim the caller owns one disposal guard before any fallible
result conversion. The timeout path already withdrew the wait. Late results
remain the worker's responsibility. Readiness watches and callback waits
retain their separate unregister and acknowledgement rules.

For each fixture the audit measures allocation attempts on a successful
run. It injects one failure and then persistent failure starting at each
measured position in separate processes. Successful recovery does not end
a sweep. The file-pool fixture checks for failed admission before waiting
at its worker gate. Native handles are counted independently of the heap.
Shutdown checks pending operations, waits, outstanding charges and queues.

The count covers the measured trace. Network scheduling can change the
number of readiness retries between runs. No test enumerates every possible
interleaving or forces an uncooperative native provider to return.

The non-network quick smoke
[`async_smoke_tests.py`](../../tests/harness/async_smoke_tests.py) runs task,
channel, atomic, async operation/backend and async file fixtures in the CI
quick tier without allocation-fault sweeps. It also covers expected secondary
`OutOfMemoryException` diagnostics from allocation failures inside `finally`
and the shutdown-stage diagnostic that precedes a delayed backend
acknowledgement.
