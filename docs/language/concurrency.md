# Concurrency

> **Status:** current · **Authority:** normative language design · **Owner:** concurrency

Code fragments that call `print` assume `import std.console { print };` at the top of the file.

**Status:** executable programs support cooperative tasks within each isolate
and parallel isolates on a bounded pool of pinned workers. Typed channels
connect tasks and isolates. Atomic blocks suppress task switches within one isolate.
Worker migration remains planned.
The design below also records longer-term goals, not just shipped behavior.

## Design

- [Coroutines, tasks, and atomic blocks](#10-coroutines-tasks-and-atomic-blocks).
- [Isolates and communication](#11-isolates-and-communication),
  including message snapshots, bounded channels, cancellation, and cleanup.
- [Static state, events, timers, and I/O](io-and-native.md#12-static-state-events-timers-and-io).
- [Open issues and approval gates](../history/legacy-roadmap.md#17-open-issues-and-approval-gates)
  and [historical detailed rules](../history/decisions.md#appendix-a-numbered-rules-from-the-design-conversation).

## Implementation boundary

Desktop packages provide suspending [console operations](syntax.md#built-in-console-input),
[child stream readiness waits](syntax.md#streaming-child-processes) and
[text reads and writes](syntax.md#asynchronous-text-reads). A child readiness wait
does not move the entire process API onto a worker. [TCP](syntax.md#built-in-tcp)
connect, accept, read and write have variants that suspend only the calling task.
See the [package audit](../guides/concurrency-audit.md) for provider limits
and the [concurrency examples](../guides/phase-28.md) for bounded pipelines,
stream buffers, timers and shutdown. The executable runtime implements concurrency. Python
scripts build and test it.

### Using tasks

```meo
import std.console { print };
void main() {
    int64 v_base = 20;
    Task<int64> s_work = async {
        yield();
        return v_base + 1;
    };
    Task<int64> w_work = s_work;
    Task<void> s_reader = async {
        print(await w_work);
    };
    await s_reader;
    print(await s_work + await s_work);
}
```

`async` queues a block; it does not start a thread. `yield()` gives other
runnable tasks a turn. `await` can suspend through ordinary calls. Use
`Task<void>` for work without a result. Results can also be eligible values, including strings.
Each successful await
copies the retained result. `TaskResultCopyException` affects only the
failed copy; another await may retry.

An `s_` local owns its task. A class can own an `e_` task field, initialized
or replaced with `parent.e_work = async { ... };`. Clearing it with `null`,
replacing it or losing the parent cancels unfinished work. Bare launches and
ownership transfers are rejected. [Captured bindings](functions-and-closures.md#callable-ownership)
are read-only. Values are copied at launch. For mutable work, initialize a
fresh task local from the captured value before the `try` so its `catch`
and `finally` blocks can observe updates. Use an explicit `w_` reference
to observe a managed object without capturing its strong owner.
Multiple tasks can await the same weak reference. An already expired
weak reference yields null for a non-void result; cancellation during a
pending wait raises `TaskCancelledException`. A committed delivery survives
owner destruction. A task cannot catch its own cancellation.

An unhandled task exception is retained and raised again on each await.
Each observer adds its own [await locations](functions-and-closures.md#exception-diagnostics-and-stack-traces)
without changing the stored throw trace or another observer's history.
Destroying an unobserved failure reports it. Cyclic waits are fatal rather
than silently hanging. `finally` cannot suspend. Each cancelled task, including
an isolate's root task during termination, gets 10,000 cleanup checkpoints
by default. Nested calls and finalizers spend the same allowance. The
first checkpoint beyond the limit reports exhaustion once for that task.
Ordinary handlers cannot catch exhaustion. The runtime skips remaining
user cleanup and still releases owned values and pending returns.

Set the environment variable `MEO_CLEANUP_BUDGET` to a decimal integer
from 0 through 4294967295 to change the allowance. The scheduler reads it
once before starting user code or worker threads. Invalid values produce
a diagnostic and startup failure. Zero skips user cleanup on cancellation.
Normal execution and fatal cleanup are exempt. Checkpoints measure work
in Meo code and cannot interrupt a blocked native call.

The root and each unfinished task reserve 1 MiB by default. On desktop,
each starts with a 64 KiB accounting charge that grows with observed stack
depth. The per-isolate and process-wide soft budgets both default to 64 MiB,
separate from the temporary 256 MiB virtual reservation cap. These charges
are estimates, not measurements of physical memory. Exceeding either
budget or reaching the low-stack threshold triggers fatal cleanup in the
affected isolate. See [stack limits](../architecture/runtime.md#stack-reservations-and-growth).

### Suspension in cleanup

The compiler rejects a call in `finally` if it can reach an operation
that may suspend the current task. For example, this program is rejected
at the call to `clean`, even when the body of `pause` is declared later.

```meo
void clean() { pause(); }
void pause() { yield(); }
void main() {
    try {} finally { clean(); }
}
```

Suspension points include `yield()`, `await`, blocking channel send and
receive, asynchronous file reads, asynchronous TCP operations and retained
callback dispatch. A ready result or a zero timeout does not exempt a
potentially blocking operation. Use `trySend` or `tryReceive` for nonblocking
channel access. Launching a separate task does not run its body inline.

These checks apply even when the program has no other runnable task.
User-defined enum methods participate in the same analysis as ordinary
functions. The [restricted call tests](../../tests/harness/phase30_2.py)
cover expressions passed to constructors in both `finally` and `atomic`.
An ordinary caller may suspend while computing an argument to `new`.
[Construction](ownership.md#construction-cd) itself always excludes
suspension and isolate creation. The [construction tests](../../tests/harness/phase31_atomic.py)
cover field initializers and base calls, including `super(...)` arguments,
implicit calls and compiler-supplied constructors.

#### Callable targets in cleanup

Two values of the same callable type can have different suspension behavior.
This program is accepted. The first call to `run` can yield. The second
receives a copy of `finish` made before the reassignment.

```meo
import std.console { print };
alias Action = void Function();
void finish() { print("done"); }
void pause() { yield(); }
void run(Action v_job) { v_job(); }

void main() {
    Action v_job = finish;
    Action v_copy = v_job;
    v_job = pause;
    try { run(v_job); }
    finally { run(v_copy); }
}
```

Changing the last call to `run(v_job)` makes the program invalid.
The [compiler analysis](../../compiler/src/effects/sema_effects.c)
tracks callable assignments, parameters, return values and captures by
value. It follows calls through constructors, generic specializations and
recursion. It combines possible targets at branches and repeats loop
analysis until no new targets reach the next iteration. A finalizer must
be safe on exceptional exits too. Cancellation can occur between two
assignments even if the second assignment restores a safe target.

A strong local constructed with a known class selects its actual method.
For a dynamic receiver the check includes the possible implementations
of its virtual or interface method.

The compiler tracks each callable field separately on a fresh, strong
local object with no base class. The field must be an instance field
without an initializer. Constructors can assign simple names other than
`this` directly to fields and branch on simple names or literals. Both
arms contribute possible targets. A missing assignment retains the incoming
state, which starts unknown. Calls and loops in constructors disable this
proof. Each construction uses its own bound arguments, including reordered
named arguments. See the [constructor example](../../tests/fixtures/suspension_constructor.meo).

A direct assignment can replace a target independently of other fields
and owners. See the [field example](../../tests/fixtures/suspension_fields.meo).

Meo rejects direct strong arguments. A weak alias exposes the owner,
so the compiler conservatively treats a callback read through it as
potentially suspending. Copy the callable value before exposing the owner
when a non-suspending target must be proven. See the
[callback example](../../tests/fixtures/suspension_weak.meo) and
[rejected weak call](../../tests/fixtures/reject_suspend_weak_alias.meo).

Calling an instance method
or binding it as a callback also exposes its receiver. The method may
replace a callback field or publish a weak alias. A later read of the
field therefore cannot rely on the previously assigned function.
This conservative rule applies only to suspension analysis. Weak lifetime
and resource checks are unchanged.

For a bound virtual method, a fresh local constructed with its exact
declared class identifies the implementation to check. A base-typed
owner of a subclass still requires the compiler to consider overrides.

Untracked reads have unknown targets. Both cleanup and atomic blocks reject
invocations when a target remains unknown. The compiler limits specialization of
the analysis to 128 distinct input combinations per function and 128
capture combinations per closure. Beyond those limits it treats additional
inputs or closures as unknown. These limits affect compilation only.
The [L24.4 evaluation](callable-contracts.md) explains why checked
non-suspending callable syntax remains deferred.

During cleanup, the scheduler suppresses implicit task switches across
nested calls. Cancellation checkpoints and the cleanup budget still apply.
An external C call can block its thread. This check makes no guarantee
about native blocking, reentry or failure handling.

### Using isolates

```meo
import std.console { print };
void main() {
    int64 v_base = 21;
    Isolate<int64> s_worker = isolate {
        return v_base * 2;
    };
    v_base = 0;
    print(await s_worker); // 42
}
```

An isolate has its own statics and task scheduler. It may launch tasks and
child isolates. The parent copies eligible values, strings and
direct channel endpoints before launch. Class references, callables,
native pointers and header-backed C structs cannot cross this boundary.
To pass a group of values, capture a typed sender or receiver and use
the [channel](#using-channels) to copy a record. A raw record cannot
be a task or isolate capture or completion result.
Endpoints are permitted only as direct captures. Use `Isolate<void>` for no result.
Result restrictions apply to weak task and isolate declarations as well
as launches. A callable alias, sender or receiver cannot be a completion
result, even after generic substitution. A task can return a pointer-free
header-backed C record within the same isolate. An isolate cannot return
a C record. See the [type matrix](type-capabilities.md#capture-suspension-and-communication).
`await` parks only the calling task. Multiple waiters and repeated awaits
receive independent copies. A result-copy failure raises
`TaskResultCopyException` locally and can be retried.

An `s_` local or `e_` class field owns the isolate. A `w_` reference does
not keep it alive. As with tasks, an expired weak await yields null for
non-void results. Losing the owner before completion requests cooperative
termination of the subtree and wakes pending waiters with
`IsolateCancelledException`. Committed results survive owner loss.
Unhandled worker errors become `IsolateException` in the awaiting isolate;
the original exception object does not cross threads. Unobserved failures
produce a bounded diagnostic. Bare launches and ownership transfers are
not supported.

### Native blocking and shutdown

Workers do not migrate live stacks. A synchronous native call can stall
every isolate on its worker. Cancellation takes effect when control returns
to a runtime checkpoint. Neither `unsafe` nor `atomic_safe` makes a call
interruptible. Do not depend on another isolate running on a different worker.

An asynchronous deadline limits how long the caller waits. A completion
published before the scheduler checks expiry takes priority. After a
timeout or cancellation, the runtime retains storage still accessible to
the backend until it acknowledges final access. A late result is discarded.

The build setting `MEO_SHUTDOWN_WARNING_MS` defaults to 5000 milliseconds.
The scheduler can report a delay while it waits for isolates or backends.
It continues waiting so that it can release resources safely and join
workers. A native call that never returns or a backend that never
acknowledges cancellation can prevent shutdown indefinitely. A blocked
scheduler may also be unable to issue the warning. See
[worker limits and shutdown](../architecture/runtime.md#pinned-isolate-workers)
and [backend cancellation](async-runtime.md#cancellation-and-shutdown-785).

### Using channels

```meo
import std.console { print };
void main() {
    Channel<string> s_jobs = new Channel<string>(0, 1024);
    Sender<string> v_tx = s_jobs.sender();
    Receiver<string> v_rx = s_jobs.receiver();
    Isolate<void> s_worker = isolate {
        v_tx.send("ready");
    };
    final ReceiveResult<string> v_result = v_rx.receive();
    if (v_result.status == ChannelStatus.Received) {
        final string v_item = v_result.value;
        print(v_item);
    }
    await s_worker;
    s_jobs.close();
}
```

The strong local owns the channel. Give other tasks or isolates copies of
the sender or receiver, not the owner. Only the owner can close it.
The channel owner must be a strong local. Static channel fields are
prohibited. Sender and receiver tokens can be copied through generic
functions and used as keys. Equality and hashing use the token, so lookup
remains stable after owner destruction. A copy cannot keep a channel alive.

`close()` returns `ChannelStatus.Closed` even on repeated calls. Receivers
drain accepted messages before seeing `Closed`. Destroying the owner instead
discards buffered messages and wakes pending operations with `Expired`.

`send(value)` and `receive()` suspend only the calling task when
necessary. Neither is allowed in `finally`. The `trySend` and `tryReceive`
variants never suspend. Sends return `ChannelStatus`. Both receive methods
take zero arguments and return `ReceiveResult<T>`. Its `status` field reports
the outcome.

| Status | Meaning |
| --- | --- |
| `Sent`, `Received` | The message was accepted or delivered, respectively. |
| `Full`, `Empty` | A nonblocking operation could not proceed immediately. |
| `TooLarge` | One message exceeds the byte limit, even for a rendezvous. |
| `Closed` | Sending has ended, or the closed channel has drained. |
| `Expired` | No live owner exists for the endpoint. |

Bind the result to an initialized `v_` local. The binding is immutable
even when `final` is omitted. Check that same local's `status` against
`ChannelStatus.Received` in an `if` or `switch` before reading `value`.
For a record payload, call `receive()` or `tryReceive()` in a top-level
function. The result contains the record even when only status is used.
Methods can pass an endpoint to that function and consume a scalar result.
Check `ChannelStatus.Received` on the same result before reading its value.

A received `T?` can itself be null. `Empty` is specific to `tryReceive()`.
`Closed` follows draining and `Expired` indicates loss of the owner.
None of these three statuses supplies a payload.

Use explicit assignment inside the success branch to update an existing
mutable local. The old `receive(destination)` and `tryReceive(destination)`
forms are rejected. Keep the wrapper local and copy an eligible payload
before capture. Leaving scope releases any unread message.

Send snapshots eligible primitive, enum, flags, string
and nullable values. For a message with multiple fields declare a `record`.
Its public `v_` fields can include nested records. Its `e_` collections
are copied recursively. The entire message must be free of object
references, endpoints, callables, exceptions and native handles. Snapshot
allocation failure raises a runtime fault.

Both `send` and `trySend` take one positional value matching the message
type. Receivers take no arguments. Channel owners provide `sender()`,
`receiver()` and `close()`. The compiler checks the endpoint direction,
argument count and message type before generating C.

The sender can reuse a record after sending. This example prints `42`
even though the sender clears its list before the receiver reads it.

```meo
import std.console { print };

record Batch {
    string v_name;
    List<int64> e_rows;
}

void main() {
    Channel<Batch> s_batches = new Channel<Batch>(1, 65536);
    Sender<Batch> v_tx = s_batches.sender();
    Receiver<Batch> v_rx = s_batches.receiver();
    Batch v_batch = Batch("scores", new List<int64>());
    v_batch.e_rows?.add(42);
    if (v_tx.send(v_batch) == ChannelStatus.Sent) {
        v_batch.e_rows?.clear();
        ReceiveResult<Batch> v_delivery = v_rx.receive();
        if (v_delivery.status == ChannelStatus.Received) {
            Batch v_result = v_delivery.value;
            print(v_result.e_rows?.[0] ?? 0);
        }
    }
    s_batches.close();
}
```

See the [nested collection fixture](../../tests/fixtures/channel_collections.meo)
for an isolate producer, a cancelled sender and destination replacement.

The first constructor argument bounds buffered message count; zero requires
a sender and receiver to rendezvous. The second is a positive queued-byte
limit. Strings use UTF-8 length; other values use the generated value size
plus charged deep-copy allocations. Pending sends hold snapshots against
runtime heap limits, outside the accepted queue. Waiters are FIFO. A send
commits when buffered or paired; a receive commits when assigned a message.
Cancellation before commitment removes the waiter. After commitment it
cannot retract a send or return a delivery to the queue.

## 10. Coroutines, tasks and atomic blocks

- Stackful coroutines, Go-like suspension through ordinary call stack, no async function coloring. Explicit `async { ... }` launches task; await explicit, no implicit await. One executing coroutine per isolate at a time. Strong locals survive suspension.
- Task single owner strong local or embedded parent; no transfer/detach, weak no lifetime extension. Owner destruction cancels unfinished task. Scheduler execution is not ownership. Await suspends current task, not isolate. Completed task releases stack/locals, retains value result/error until owner destruction.
- Cooperative two-phase cancellation: immediate public invalidation, mark cancelling, retain active stack until safe unwind, reclaim off-stack. Checkpoints function entry/return, loop backedges, before/after suspension/I/O and potentially destroying operations. No normal resume or catch swallowing cancellation. Cleanup all scopes, no suspension, exactly once, pending reclaim tracked, safe completion IDs.
- Scheduler per-isolate FIFO round robin, waiting no CPU, automatic and explicit yield, hybrid time/counter budgets, compiler checkpoints, no arbitrary preemption. Intrusive queues, no allocation per switch, cancellation priority. The bounded pool pins each isolate to one worker with a per-worker runnable queue. Synchronized migration and a global runnable queue remain design goals. Work stealing and affinity optimization are deferred. Native affinity must be respected.
- Stable independent coroutine stacks; reserve virtual memory where supported, demand-backed, guard pages, compiler capacity checks, configurable max and total budget. Overflow detection/emergency cleanup; fixed fallback. No relocation/segmented stack V1. Smaller initial commitments, including 8–16 KiB, remain candidates for constrained targets. ABI/TLS/migration and overflow recovery pending.

### Using atomic blocks

An `atomic` block prevents the current isolate from switching tasks, even
inside a helper or a loop. Other isolates can still run. For example, a
task in the same isolate cannot run between these two updates.

```meo
atomic {
    s_account.v_balance = s_account.v_balance - v_amount;
    s_account.v_count = s_account.v_count + 1;
}
```

Blocks nest. Return, break, continue, exceptions and cancellation restore
the previous depth. Changes already made remain visible after an exception.
Cancellation and termination checkpoints stay active. A new `async` task
waits for a scheduling opportunity after the outermost block. If its owner
leaves scope first, it can be cancelled before it starts. The
[nested exit example](../../tests/fixtures/phase31_atomic.meo) checks both
lifetimes and counts native releases after each exit.

The compiler checks direct and indirect calls using the same target analysis
as cleanup. Both forbid suspension. An atomic block also forbids isolate
creation and calls to native functions without `atomic_safe`. Use `trySend` and
`tryReceive` for nonblocking channel operations. Other isolates can observe
each operation separately. Runtime checks guard suspension paths. In task
builds with runtime validation, an outermost block that exceeds one second
of C `clock()` time produces a warning. There is no time limit.

Native functions require an explicit unsafe promise on each declaration.

```meo
import std.console { print };
extern "C" atomic_safe int64 atomic_increment(int64 v_value);
void main() {
    atomic {
        unsafe { print(atomic_increment(41)); }
    }
}
```

The author promises that the native implementation can execute without
suspending or switching tasks, including through callbacks. The compiler
cannot verify the C implementation. The promise also applies to native
release functions that can run as part of cleanup in the block.

The compiler checks explicit close, replacement, removal, clearing and
scope exit. It follows inherited and embedded owners, including elements
owned by lists and maps. An embedded slot can hold a subclass, so the
check includes possible subclass releases even when the slot could be
empty. A directly constructed local uses its actual construction type. Reading `isOpen()` directly or through a
borrow and removing a weak reference do not invoke a release. Native
callback registration and retirement each need their own promise inside
an atomic block. A closure, task or isolate body needs its own `unsafe`
block for external calls, even when created inside one.

Keep calls short. Blocking C code can stall the worker, and an atomic block offers
no protection against synchronous reentry.

## 11. Isolates and communication

- Independent heaps/schedulers, no shared mutable managed heap, parallel execution. Single owner strong/embed; main runtime-owned. No detached isolates, no transfer. Any isolate may own child isolates, tree recursive termination, unrelated isolates unaffected.
- Owner destruction requests termination without suspension, immediately invalidates public handle. Cooperative checkpoints, termination priority over atomic, cancel tasks/I/O/channels, destroy objects/children, track terminating until safe reclamation, exactly once. Not catchable. Await suspends the caller task. Repeat awaits are allowed and isolates cannot restart. Unhandled worker exception isolated; bounded copied error record, local IsolateException, unobserved diagnostics, cancellation distinct.
- Isolates may return void or one copied result from the plain-value subset of existing channel message types, including primitives, enums, flags, eligible distinct and nullable values, and strings. Callable references, native handles, records and object references cannot cross via isolate completion. Use a channel for a record with multiple fields.
- Lower function results using existing C value lowering and string cleanup. For a task or isolate, the runtime prepares one owner-bound completion result before publishing it. Each await receives its own value copy. Isolates use the existing message snapshot copy rules for the completion payload. A failed or cancelled preparation frees partial storage. A failed or cancelled await frees its temporary copy. A copy failure affects only that waiter. After commitment the delivered value belongs to the awaiting scope. Owner destruction releases the retained result after any active runtime access ends. Charge result storage and copies to the existing runtime budgets.
- Capture eligible values, strings and direct endpoint tokens. Class references, raw records, tasks, closures and isolates are excluded. Prepare captures before launch and release partial results on failure. No mutable state is inherited.
- Configurable isolate count, per-isolate and process memory, parallelism limits. Initializing/terminating count until reclaimed, thread-safe reservation, creation fails rather than waits, runtime allocations count.
- When main returns, the runtime stops accepting new tasks, isolates and channels, requests termination, unwinds tasks, drains asynchronous work and joins workers. The [shutdown warning](#native-blocking-and-shutdown) does not force termination.
- Channel sends copy eligible values before suspension. A successful receive returns an independent payload and releases the message buffer. Snapshots run without callbacks.
- Channels single logical owner, bounded message count and bytes, zero-capacity rendezvous, no unbounded buffers. Endpoint tokens ID/generation/permissions, copyable, nonowning, send/receive-only, explicitly distributed at isolate creation, no global named channels, no endpoint transfer in messages. Thread-safe registry and internal operation protection; expired tokens do not retain storage.
- Full send/empty receive suspend current task; trySend/tryReceive nonblocking. Graceful close stops sends and drains queue, wakes waiters, closed-empty status, idempotent/no reopen. Destruction invalidates endpoints, discards queue, wakes waiters, reclaims after active ops; registry removal exactly once.
- Send snapshot before suspend, source mutation/destruction independent. Commit synchronized with cancellation; before commit cancel removes pending and reclaims, after commit message unaffected, exactly once/no duplicates. Pending snapshots count toward limits.
- Receive currently targets a local on the receiving task. Future object destinations would require temporary weak references and revalidation before commitment. Expired destinations must not consume a message. Final delivery has no suspension or callbacks; only the receiving isolate modifies its destination.
- FIFO accepted messages and eligible waiting senders/receivers; no bypass, remove cancelled/expired; simultaneous cross-isolate ordering unspecified, no priorities. Large binary copied, no zero-copy/shared binary, chunking and limits.
