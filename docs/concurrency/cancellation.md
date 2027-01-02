# Cancellation, deadlines and shutdown

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Release all staged fallbacks and partial child construction on cancellation, including cleanup through finally. The earlier examples below describe the Phase 47 baseline.

## Cancellation and shutdown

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

The [filesystem adapter](../internals/filesystem-adapters.md#native-read-cancellation-r3134)
owns platform state within the existing bounded worker call. OS completion
allows that worker to reuse a chunk. Only its subsequent return acknowledges
the whole job to the scheduler. No native callback retains a managed
pointer. An operation ID is never reassigned to another runtime request.

## Operation limits and failure semantics

The [runtime settings](../internals/runtime.md#asynchronous-operation-limits)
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

### Shared capacity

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

The [capacity regression](../../tests/concurrency/tasks/providers/async_capacity.meo) holds
three cancelled requests and six bytes under four-slot and eight-byte
process limits. It checks the byte ceiling before filling the remaining
slots. A second isolate uses the last slot and two bytes. The first can
reuse its full share after acknowledgement.

---

[Concurrency](README.md) · [Documentation index](../README.md)
