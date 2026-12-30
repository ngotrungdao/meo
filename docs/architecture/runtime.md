# Runtime and verification

> **Status:** current · **Authority:** current architecture · **Owner:** runtime

This page contains the runtime memory and verification design. Current
implementation behavior must be checked against the runtime and tests.
For current build/test commands use the [installation guide](../guides/installation.md)
and the [verification tiers](../guides/verification.md).

## Implementation and evidence

- [Runtime fragments](../../runtime) are embedded in generated C.
- [Allocation probe](../../tests/fixtures/allocation_probe.c),
  [cleanup probes](../../tests/harness/run_probes.py), and
  [ASan runner](../../tests/harness/run_asan_tests.py) exercise failure and
  cleanup paths; they do not prove memory safety.
- Internal library-runtime groundwork groups ownership, exception, process,
  console and generated static state by runtime instance. Probes exercise
  independent instances, parallel execution, lifecycle exclusion, and fatal
  cleanup; the normal executable still uses one default instance. Experimental
  generated wrappers and headers have been exercised with separate C consumers
  on Linux, Windows, and an Android x86-64 emulator. Standalone library package
  builds are experimental and the ABI is not yet stable. A caller must prevent all future or racing use of a
  context pointer when destroying it; a busy result alone cannot make a
  destruction race or a stale pointer safe.

### Ownership validation

With `MEO_RUNTIME_VALIDATE` enabled, the validator checks owner links,
weak controls and collection entries against the live registries. A
validation pass builds a temporary index from those registries before
following cross-links. Bucket collisions require exact pointer matches.
The registry walks remain bounded and the index uses no heap allocation.
The pass drops its index before returning. This keeps validation usable
when one document owns many separate objects. The
[class and record tests](../../tests/harness/struct_data_tests.py)
exercise collisions and expiry with 257 objects and weak map keys.

### Experimental coroutine-state groundwork

The generated runtime contains opt-in internal coroutine-state bookkeeping
under `MEO_INTERNAL_COROUTINE_STATE`; task programs enable it. It saves
and restores owner and exception pointers, tracks lifecycle transitions, and
registers suspended owners with the debug validator. Parking is rejected
while weak invalidation or pending expiration work is active. The caller must
serialize the isolate, retain the stack and state, switch immediately after
parking, and finish only after switching off the completed stack. The helper
does not independently verify the stack switch.

Each stack enters `meo_co_run` once. Cancellation can be requested for a
ready or suspended stack. Entry and the checkpoint immediately after a switch
back to that stack deliver the request before normal work. Control unwinds
use the existing frame chain without allocating an exception record. Typed
and catch-all handlers require a record; generated `finally` blocks still run.
An ordinary exception escaping a cleanup block is reported and dropped.
A fatal failure supersedes cancellation or a saved exception. Parking during
control unwind is rejected.

With this boundary active, a runtime fatal latches the isolate failure.
The caller must drain `meo_co_fatal_peer()` on each peer's own stack, finish
off-stack and retire every registered state before `meo_co_shutdown()` can
release statics. No forced interruption or stack disposal occurs during a
blocked native call. The [generated-stack probe](../../tests/harness/run_coroutine_state_probe.py)
supplies the switch backend and test scheduler. This is not arbitrary
preemption, production task scheduling or recovery from runtime corruption.

L34 records the entry frame for each running coroutine. If the runtime
detects a missing boundary, cyclic cleanup links, mismatched frames or
incomplete ownership invalidation during unwind, it attempts a fixed
diagnostic without heap allocation and calls `_Exit(125)`. This ends the
whole process, including a library host, without further destructors or
exit hooks. The OS reclaims process memory. These checks require readable
links and a working stack. Diagnostic output can block.

The experiment
rejects library-runtime builds; this is not a permanent library restriction.
See [platform evidence](../records/platform/coroutine-platform.md#step-2-coroutine-state-groundwork).

### Single-isolate task scheduler

Programs using `Task<T>` include the [task runtime](../../runtime/concurrency/task_runtime.h).
The executable entry runs as a root coroutine. One scheduler stack dispatches
an intrusive FIFO queue, giving cancellation priority. Explicit yield and
compiler polls at block boundaries, including loop iterations, switch stacks;
polling uses a counter and periodic CPU-clock checks. Waiting tasks are linked
only to their target until completion or cancellation. The scheduler retires
and frees stacks after switching away, including tasks cancelled before entry.

The public handle is an ordinary owned object. Its release cancels unfinished
work without freeing an active stack. Separate execution and delivery references
protect internal storage, not public liveness. A waiter pins storage with a
cleanup owner before parking. Completion commits pending deliveries before
requeueing waiters; owner loss before commitment instead wakes them cancelled.
The environment is a separate managed root until execution ends. Managed
results are dropped on last release; immutable exception records are shared
across repeated awaits. Fatal failure drains the isolate before static cleanup.

### Stack reservations and growth

Windows fibers and Linux and Apple Silicon mapped stacks keep stable
addresses. The generated C define `MEO_TASK_STACK_MAX_KIB` sets both the
reservation and maximum per stack (default 1024, minimum 128, multiple of
64). The temporary aggregate reservation caps count usable reserved bytes,
including roots, not guard pages, host stacks, OS metadata or heap allocations.
For example, a 1 MiB reservation budget fits two 512 KiB stacks.

The scheduler separately charges an estimate of stack usage. Windows
requests the initial charge as the fiber's commit size. POSIX mappings
remain demand-paged; the initial charge does not force pages into RAM.

| Policy | Initial charge | Default per-isolate and process soft budgets |
| --- | ---: | ---: |
| Desktop | 64 KiB | 64 MiB each |
| Android / iOS | 32 KiB | 16 MiB each |
| ESP / Pico | 16 KiB | 1 MiB each |

Mobile and embedded values are provisional policy defaults, not evidence
of working stack backends on those targets. Each generated function entry
samples stack depth, adds 8 KiB of slack and rounds up to 16 KiB. Only
increases count; returning from a function or suspending a task does not
lower its charge. These high-water estimates are not OS commit or RSS
measurements. Native code can exceed them between checks.

Admission and growth check both budgets before changing either counter.
With workers, the pool lock serializes these updates. Failed stack creation
refunds the initial charge. Retirement refunds the whole charge only after
freeing the stack off-stack, independently of retained results. Exhaustion
triggers fatal unwind in the affected isolate rather than waiting for capacity.

Generated function entries check a real callee frame against the stack base
plus 64 KiB of cleanup headroom. Windows uses the fiber allocation base;
mapped stacks use the start of the writable region. Low space initiates
coordinated fatal cleanup. This is a soft check after the function prologue,
not recovery from a guard fault. Large individual frames, native calls and
runtime code can still exhaust the stack between checks.
Worker migration and C library contexts are
not enabled. See [language examples](../language/concurrency.md#using-tasks).

### Pinned isolate workers

Executables using `Isolate<T>` add the [isolate runtime](../../runtime/concurrency/isolate_runtime.h).
The main isolate runs on the entry thread. Child isolates are assigned
round-robin to lazily created workers. Each worker dispatches one task turn
per runnable isolate before requeueing it. A waiting isolate occupies no
worker turn, so nested awaits can progress even with one worker. The worker
restores the isolate's runtime (including stack counts and charges) and ready queue before entry.
The OS thread and scheduler stack stay fixed throughout a live stack's lifetime.

The pool lock protects admission, queue links, notifications and completion.
The child has exclusive use of the prepared capture snapshot. It writes a
result or bounded failure description before publishing completion under
the lock. Only the parent manipulates its local proxy and waiter list.
Cancellation and publication use the same lock to determine which wins.
No lock is held across user execution or cleanup. Termination drains tasks
and descendants and releases statics before the parent reclaims the child.
Main shutdown requests cooperative termination and joins the workers.
It warns once if still waiting for workers; it never kills a blocked thread.

Generated C build settings:

| Define | Default | Meaning |
| --- | --- | --- |
| `MEO_WORKERS` | 0 (logical CPUs) | Maximum worker threads, excluding the entry thread |
| `MEO_ISOLATE_LIMIT` | 256 | Main plus initializing, running and terminating isolates |
| `MEO_TASK_STACK_BUDGET_MIB` | 256 | Per-isolate stack reservation limit |
| `MEO_PROCESS_STACK_BUDGET_MIB` | Per-isolate limit | Aggregate stack reservation limit |
| `MEO_TASK_STACK_CHARGE_KIB` | 65536 on desktop | Per-isolate soft stack budget, including root |
| `MEO_PROCESS_STACK_CHARGE_KIB` | 65536 on desktop | Independent process-wide soft stack budget |
| `MEO_ISOLATE_HEAP_BYTES` | `SIZE_MAX` | Per-isolate generated heap allocation limit |
| `MEO_PROCESS_HEAP_BYTES` | `SIZE_MAX` | Aggregate generated heap allocation limit |
| `MEO_SHUTDOWN_WARNING_MS` | 5000 | Delay before reporting a pending worker drain |

Allocation charges include the accounting header and remain with the
allocating isolate until freed, including capture and retained result
storage released on another thread. The proxy keeps the child's accounting
state alive through final delivery. Reservations roll back on failed
allocation. These limits do not measure RSS, OS thread stacks, allocator
overhead or memory obtained independently by native code. Native libraries
and external resources are process-wide and must support concurrent use.

### Channel ownership and delivery

The pool lock protects the channel registry, FIFO waiters, buffered messages
and each isolate's completed-operation queue. Tokens are never reused.
Destroying the owner unregisters its token and unlinks waiters under the
lock, then releases the discarded buffer outside it. A parked task owns
its operation on its stack. Cancellation removes the operation from its
wait queue or completion queue before that stack can unwind. Only the
task's own worker moves it onto the ready queue.

Each send builds a guarded snapshot before parking. The envelope uses a
process-lifetime channel ledger; deep allocations use a ledger inside the
envelope. Both count toward the process heap limit, including during
construction and while pending. Neither retains the sender's heap ledger.
Validation builds detach snapshot object registrations after copying and
restore them in the releasing runtime before destruction. Commitment moves
the snapshot pointer under the lock. The receiving task copies into its
local outside the lock. Its guard releases the snapshot even on cancellation
or a failed copy. Shutdown checks the registry and heap balances after joins.

### Async operation lifetime pilot

The simulated backend, file reads, TCP watches and callback waits share
the [operation runtime](../../runtime/async/async_operation_runtime.h).
The [7.8.2 lifecycle](../language/async-runtime.md#unified-operation-lifecycle-782)
separates contiguous transfer bounds from adapter storage and charges.
An operation and its native storage are charged to a process-lifetime
ledger and the process heap. The registry holds no pointer
to a managed destination or task stack. A parked operation temporarily
records its owning isolate for notification under the pool lock. The owner must
install a cleanup guard before suspension. A rejected submission must retain no access. For accepted work, the
backend must report one terminal result **after** its last buffer access. Later notifications may carry only the never-reused ID.

The pool lock serializes these decisions:

- The owner either observes a ready result or registers a wait. Completion
  before registration requires no wakeup; completion after registration
  queues the owning isolate, even if the task has not yet switched stacks.
- Cancelling a pending operation gives up delivery, not native access.
  The terminal notification then removes and frees the operation. If the
  result was already ready, cancellation removes and frees it instead.
- Only the owner can claim a ready result with the matching storage type.
  A flat receive checks both lengths and copies without suspension.
  A stream claim guards private storage until handoff. Failed results leave
  the destination and written count unchanged. Later cancellation or
  duplicate completion cannot repeat the copy or free.

The pilot uses a worker as the simulated backend. Its shutdown case keeps
native access alive past task cleanup and checks for an empty registry and
zero charged bytes after worker join. Real backends must provide the same
last-access guarantee; a cancellation request alone is not proof of it.

### Scheduler wakeups and deadlines

The internal `MEO_ASYNC_OPERATIONS` pilot uses the existing isolate queue.
Only the pinned worker moves a task to its ready queue. Each scheduler
thread, including the entry thread, keeps a deadline-ordered list of wait
records on suspended stacks. Registration, completion and removal share
the pool lock. Cancellation unlinks the wait and clears its notification
target before the task unwinds. No allocation is required to park or wake.

Each scheduler turn queues every due isolate, even with runnable peers.
Equal deadlines retain registration order. Each stack record points back
to its incoming link so cancellation can remove it without scanning other
waiters. The runtime clamps long platform sleeps and rechecks the original
monotonic deadline after each wake. Idle schedulers wait on the pool condition until notified or until
the next deadline, also respecting the main shutdown warning. Windows uses
`GetTickCount64` and relative waits, Linux uses a `CLOCK_MONOTONIC` condition
variable, and macOS uses monotonic time and relative pthread waits.
When the scheduler collects a wait,
an already published completion wins. Otherwise an expired wait cancels
delivery without freeing a buffer still in native use. This is a cooperative
deadline, not a guarantee that native work stops at a particular instant.

### Registered asynchronous backends

The [private interface](../language/async-runtime.md#private-backend-interface-783)
supports readiness, completion and bounded blocking work. The scheduler
installs [built-in descriptors](../language/async-runtime.md#existing-backends-788)
at startup. Only the matching provider can publish a result. The descriptor
selects custom storage and disposal, local acknowledgement and any prepaid
wait. The operation itself carries the provider identity and its charge. Registration
lasts through scheduler shutdown. A single queue implementation handles
file workers and registered blocking providers. Both remove pending work
under the scheduler lock and run blocking calls outside it. Queues and
limits remain independent. Adapter hooks are private to the generated
runtime. Existing C imports and public library headers are unchanged.

The [package interface](../language/async-runtime.md#package-operations-789)
uses a shared blocking pool for fixed-size adapters. Its two ordinary workers
and optional reserve respect `MEO_IO_WORKERS`. A fixed request reserves the input length,
one native lease record per handle and any diagnostic capacity. It reuses
the snapshot for output. The compiler emits a typed forwarding
function per adapter. The job holds only that function, native bytes, length,
result, optional cancellation probe and native leases alongside the operation record.
Publication acknowledges final native access. Only the waiting isolate can
claim the result and resolve the weak destination.

File and package work share the [scoped wait](../language/async-runtime.md#final-consolidation-and-verification-7810).
For the counted audit, create a scratch directory. The runner copies the
allocation probe into a temporary subdirectory for each case and removes
that case's files on exit. Run `python3 tests/harness/run_runtime_cases.py`
with `--compiler ./meo --cc /usr/bin/clang --scratch scratch --async-audit`,
adjusting paths for the local toolchain. Use `--test-case async_file_pool`
to restrict the audit to one fixture.

### Asynchronous operation limits

These are positive integer preprocessor definitions when compiling generated
C. They apply only to executables with asynchronous operations.

| Definition | Default | Scope |
| --- | ---: | --- |
| `MEO_IO_REQUESTS` | 1024 | Outstanding request slots across the process |
| `MEO_IO_BYTES` | 67108864 (64 MiB) | Shared native staging and queue storage in bytes |
| `MEO_IO_ISOLATE_REQUESTS` | 768 | Outstanding slots for one isolate, derived from the process limit |
| `MEO_IO_ISOLATE_BYTES` | 50331648 (48 MiB) | Staging and queue bytes for one isolate, derived from the process limit |
| `MEO_IO_WORKERS` | 8 | Worker ceiling per blocking pool, including the file pool |
| `MEO_IO_RELIEF_MS` | 50 | Delay before starting a reserve worker in a stalled pool. Zero disables it. |

Each isolate defaults to three quarters of each process limit, rounded
down with a minimum of one. For example, a shared limit of four slots
and eight bytes allows one isolate three slots and six bytes. A one-unit
limit cannot be shared simultaneously. The ceiling applies even when
the isolate runs alone, so a large request can return busy earlier.
Override either isolate setting independently up to its process limit.
Setting both equal to their process limits restores the previous policy
and avoids allocating a separate counter.

[Admission limits](../language/async-runtime.md#shared-capacity-l19) apply
before round-robin worker dispatch. A native counter belongs to the
isolate from its first reservation attempt until shutdown. Outstanding
work retains it until the last refund, even after the isolate is gone.

Each pool uses the smaller of its configured size and the worker ceiling.
The default stream and fixed-size adapter pools each allow one extra thread
when [all ordinary workers are busy](../language/async-runtime.md#bounded-worker-relief-l18).
A successful reserve stays in the pool until shutdown. Explicit file or
stream worker counts keep their fixed sizes.
An adapter can impose a lower pending limit. The scheduler worker count
and native threads managed independently by a provider are separate.

A request occupies a slot until disposal, even when its result is unread
or cancelled. A retained callback reserves one slot and its fixed queue
until final acknowledgement. Its sole dispatch waiter reuses that slot.
TCP borrows bytes on the owner and charges a slot when it registers a watch.
File paths and stream capacity count against both shared and file limits.
Operation headers, allocator metadata, task stacks and final managed results
remain governed by their existing heap or stack limits.

Saturation returns immediately. A file request reports `busy`. TCP reports
`watch` for watch exhaustion with `ENOBUFS` or
`WSAENOBUFS`. Callback registration leaves a closed owner without invoking
the provider. The queue's full and closed return codes are unchanged.
The [failure contract](../language/async-runtime.md#operation-limits-and-failure-semantics-787)
explains how to recover capacity and preserve native errors.

### Cancellation and shutdown diagnostics

The [cancellation rules](../language/async-runtime.md#cancellation-and-shutdown-785)
apply to task loss, timeout and shutdown. The first dynamically registered backend
ensures a scheduler worker exists, starting one within the worker limit
if necessary. Registration fails if that worker cannot start. Worker zero
monitors the entry thread during provider shutdown. It runs no user code
during this phase.

After `MEO_SHUTDOWN_WARNING_MS`, shutdown reports the outstanding count
and snapshots up to eight operations, newest first. Each row includes
the backend kind, registration number (zero for internal operations),
operation ID, age in milliseconds and delivery or acknowledgement state.
The snapshot uses fixed stack space under the lock. Printing happens after
unlock and excludes addresses, paths and payloads. The display limit
does not constrain admission or release. A provider that never acknowledges
can keep shutdown waiting indefinitely.

### Bounded file workers

`readTextAsync` uses the generic stream pool. The package maps
`MEO_FILE_WORKERS`, `MEO_FILE_REQUESTS` and `MEO_FILE_BYTES` to its limits.
The defaults are two ordinary workers, one reserve, 64 requests and 16 MiB. The request cap
includes queued, running and completed but uncollected work. Admission
charges the copied request and all reserved output capacity. The [filesystem contract](filesystem-adapters.md#849-asynchronous-reads)
describes exact sizes and error handling.

The initiating isolate validates the destination and commits output after
acknowledgement. Cancellation removes queued work. Running work retains
storage through terminal publication. Shutdown joins workers and checks
the registry. If a native call blocks, the runtime warns after
`MEO_SHUTDOWN_WARNING_MS` and continues waiting.

### Internal TCP loopback

The [socket pilot](../../runtime/concurrency/socket_pilot.h) is compiled only by
the `async_socket` probe. The fixture establishes a local TCP pair synchronously;
only connected reads and writes are asynchronous. One reactor services one
read and one write slot, each accepting up to 64 KiB per operation. A second
submission in the same direction while native access continues returns busy.

Writes snapshot the source before returning from submission. Reads accumulate
in operation storage until full or EOF. Only the owning isolate resolves the
weak `NativeBuffer` target and checks its resize epoch and range immediately
before commit. A cancelled read cannot copy later; cancellation does not
undo bytes already sent or consumed on the wire.

Windows keeps each `OVERLAPPED` and buffer alive through IOCP dequeue,
including after `CancelIoEx`. Linux epoll and macOS kqueue use nonblocking
transfers and remove watches under the pool lock. Events carry operation IDs,
so stale readiness cannot address a reused slot. Task guards cancel abandoned
operations, including timed-out sends. Shutdown drains native slots, wakes
and joins the reactor, then closes the pair before registry and heap checks.

### Public TCP

For the [static stream map experiment](../language/syntax.md#static-tcp-stream-maps),
the compiler guards the unpublished socket until the embedded map insert
commits. It keeps no entry address across a suspension. Indexed access
uses a temporary weak observation during argument evaluation, rechecks
the target and rejects concurrent I/O on a parked stream. If the map
drops a parked stream, the existing readiness guard takes responsibility
for closing its descriptor after disarming the wait. An operation never
uses an integer map key to resume a pending transfer.

The [std.net adapter](../../stdlib/net/native/reactor.h) starts one lazy
readiness thread per native provider. The [shared runtime](../../runtime/async/readiness_runtime.h)
keeps managed buffer access inside each nonblocking step. Windows uses
`WSAEventSelect` and one wait set (63 simultaneous watches plus shutdown;
exhaustion raises `NetworkError` with `watch` and `WSAENOBUFS`). This
limits concurrent waits, not open sockets. Linux uses one-shot epoll,
macOS uses kqueue with `EV_DISPATCH`. The Windows driver links `ws2_32`;
include `-lws2_32` when compiling emitted C manually with MinGW.

The reactor publishes only non-reused operation IDs. The owning isolate
performs nonblocking socket calls, checks connection completion and retries
short sends against the original monotonic deadline. Each parked task
owns a watch guard. Cancellation, timeout and normal completion remove the
watch before socket cleanup. An already dequeued ID cannot notify a later
operation. Shutdown signals and joins the reactor before tearing down the
operation registry. Runtime validation checks the live socket count.

TCP uses [exclusive buffer leases](../language/async-runtime.md#exclusive-buffer-leases-r32).
A scoped weak guard survives suspension. Only the owner resolves the range,
and each raw pointer expires before a readiness wait. TCP uses no payload
staging. The socket pilot still stages data for asynchronous submission.
See [public TCP syntax](../language/syntax.md#built-in-tcp).

### Retained callback pilot

The [shared adapter](../../runtime/concurrency/retained_callback_runtime.h)
backs both the internal byte probe and [public int64 callbacks](../language/syntax.md#retained-native-callbacks).
The provider receives a C function pointer, opaque registration pointer
and completion function. Posting takes the pool lock and copies one value
into a four-entry FIFO. The 256-byte payload and invalid-buffer checks
are probe-only. Posting never allocates, waits for space or runs Meo.
Acceptance means queued, not guaranteed delivery. Only the owning Meo
object stores the handler. Dispatch removes a value and releases the lock
before invoking the handler, so suspension and exception cleanup stay
on the owning task.

One task consumes the queue on its pinned isolate. The consumer rechecks
the queue under the publication lock before parking. Only a non-reused
operation ID crosses into the wakeup path. The task's cleanup guard closes
delivery, drops queued messages, retires any wait and requests native stop
outside the lock. The provider must keep its own state alive independently
of the task. Stop may acknowledge inline if already quiescent or arrange
later acknowledgment without waiting for the scheduler.

Registration storage uses the process-lifetime I/O heap. Only the provider's
final acknowledgment releases a successfully registered queue. Shutdown
drains outstanding acknowledgments before destroying scheduler synchronization,
warning once after `MEO_SHUTDOWN_WARNING_MS` rather than freeing live state.
A provider that never acknowledges can prevent shutdown.

### Call-scoped scalar replies

Only calls to the [approved extern form](../language/syntax.md#synchronous-scalar-replies)
select the [reply runtime](../../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc).
The emitter instantiates one typed bridge per reachable input/output
pair. Each bridge has the exact C callback and Meo handler types. It
shares a guard with the other pairs. The guard matches the dispatch
function before accessing typed slots, even when two pairs have the
same C representation. A private result slot delays publication until
the last cancellation checkpoint succeeds.

The runtime keeps one stack record per active call. A thread-local pointer
and a non-reused 64-bit ticket identify that record. The provider gets the
ticket and a fixed C function pointer. It gets no managed address. Compare
the ticket before consulting runtime, coroutine, owner or exception state.
Expiry clears the thread-local pointer before any saved failure propagates.

An entry pushes a local exception frame. In task builds the existing atomic
owner also protects generated polls, with cancellation checks at entry and
exit. A failure unwinds to this frame, records stop and leaves the outcome
pending. Only the enclosing call forwards it, after the provider returns.
The runtime allocates no registration or queue. The compiler separately
checks direct helper targets for recursion and unverified effects, and
tracks calls into reply providers through `finally`. See the
[provider obligations](../language/io-and-native.md#synchronous-callback-feasibility)
and [fault-injection results](../records/phase-16/synchronous-replies.md).

### Reentrant cleanup during weak invalidation

When a weak map entry expires, dropping its value can request destruction
of another subtree, for example when a weak key has an embedded class value.
The [object runtime](../../runtime/memory/object_runtime.h) uses a
per-runtime guard while weak invalidation walks the ownership links. A nested
destruction request uses the existing pending-expiration queue without
allocating, unlinking, or reclaiming the requested subtree during that walk.
After the walk finishes, cleanup drains the queued subtrees synchronously.
This is an internal ordering safeguard, not a change to the ownership rules
or a guarantee of general reentrancy. See the
[focused platform checks](../records/platform/native-runtime-and-abi.md#reentrant-weak-invalidation-cleanup).

## 14. Runtime memory and verification

- Independent logical heap/allocator state per isolate, stable addresses, no relocating compaction. Start system allocator; size-class pools, dedicated weak-block pool, large allocation bypass and bounded page caches later. Internal arenas permitted; no new user-visible arena mechanism approved in final design. Reclaim empty pages, enforce budgets, no allocation in mandatory cleanup.
- Heap class allocation first. Compiler may stack-allocate when proven safe, no new syntax; stable across suspension, weak metadata separate, invalidate before reuse, capacity checks, heap fallback for large/uncertain/deferred cases.
- Compact header target 16 bytes on 64-bit (type info pointer and weak block pointer), not finalized ABI. Compiler-generated ownership metadata via embedded fields/collection records; no universal parent/sibling pointers unless required. Partial init tracking and allocation-free destruction outrank header size.
- Built-in per-isolate memory stats, debug allocation tracking/stack traces, ownership and weak-count validation, memory poisoning, snapshots and leak assertions, allocation failure injection, randomized tests, sanitizer testing where supported, debug shutdown leak reporting. Release essential safety remains; optional expensive diagnostics.
- Distinguish live allocations, expired weak metadata, pending reclamation, native buffers/handles, coroutine stacks, channel snapshots, allocator cached/reserved pages. Quiescent leak tests account for intended survivors and pending native operations. Validate ownership tree, counts, exactly-once cleanup, no cross-isolate refs.
- Test failed allocations, partial construction, exceptions, cancellation, deep trees, self-destruction, weak expiry/reuse, channel commit races, shutdown. ASan/LSan/UBSan/TSan where supported; custom allocator hooks as needed. Tests do not constitute a proof of leak freedom.
