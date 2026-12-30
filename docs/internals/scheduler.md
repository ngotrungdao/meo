# Scheduler and backend contracts

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

## Unified operation lifecycle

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

The [operation probe](../../tests/concurrency/tasks/providers/async_operation_probe.h) also
uses an independent storage type. It checks rejected submission, queued
and running cancellation, ready discard, wrong result shape, successful
and failed claims, overflow and repeated notices. Each accepted record
must be disposed exactly once with an empty registry and zero charged
operation bytes after the case.

## Private backend interface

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

The [independent adapters](../../tests/concurrency/tasks/providers/async_backend_probe.h)
exercise admission failure, inline completion, an acknowledgement inside
cancellation, wrong-provider notices, queue saturation, queued removal,
running cancellation and a timeout acknowledged during drain. The
[stream pool](../../runtime/async/async_stream_runtime.h) shares the queue,
worker startup and join implementation. Files retain their own result
format and budgets. See [package operations](../interop/readiness.md#package-operations) for the Meo interface.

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
built-in call signatures. See the [package boundary](library-boundary.md). This step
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
  existing task machinery. Follow [release priority](../memory/lifetime.md#release-and-failure-priority).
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

### Provider isolation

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
   Process cleanup targets the
   Windows job or POSIX group. Before launch the package reserves a Windows
   completion wait or POSIX reaping capacity. The 250 ms cleanup wait
   budget is per child. OS completion can take longer. Forced exit
   cannot run arbitrary provider cleanup or undo external effects.

The [executable regression](../../tests/language/modules/projects/async_provider/main.meo)
uses a one-byte reply and a bounded warning. It intentionally withholds
acknowledgement inside the first helper, observes the missed exit deadline,
then runs a cooperative helper. This is an opt-in package pattern. Existing
C calls and registrations continue to execute in process.

## Scheduler and deadlines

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

## Bounded worker relief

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

## Existing backends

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

The [mixed test](../../tests/language/modules/projects/async_mixed/main.meo) fills its two
isolate slots with a callback and a TCP watch under a three-slot process limit. A file read reports `busy`. After
the watch is cancelled a file read succeeds and the original callback
still delivers exactly once. Shutdown drains each registered provider and
checks both outstanding records and retained bytes.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
