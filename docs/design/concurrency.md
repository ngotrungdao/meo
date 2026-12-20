# Concurrency

**Status:** executable programs support cooperative tasks within each isolate
and parallel isolates on a bounded pool of pinned workers.
Atomic blocks, worker migration and channels remain planned.
The design below also records longer-term goals, not just shipped behavior.

## Design

- [Coroutines, tasks, and atomic blocks](#10-coroutines-tasks-and-atomic-blocks).
- [Isolates and communication](#11-isolates-and-communication),
  including message snapshots, bounded channels, cancellation, and cleanup.
- [Static state, events, timers, and I/O](io-and-native.md#12-static-state-events-timers-and-io).
- [Open issues and approval gates](../roadmap.md#17-open-issues-and-approval-gates)
  and [historical detailed rules](../history/decisions.md#appendix-a-numbered-rules-from-the-design-conversation).

## Implementation boundary

The current process and filesystem APIs are synchronous. Python build and
test scripts do not implement language-level concurrency; consult the
[roadmap](../roadmap.md#16-implementation-roadmap)
and current tests for implementation status.

### Using tasks

```vo4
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
`Task<void>` for work without a result. Results can also be plain values,
strings and value structs without object references. Embedded collections
are excluded even in nested result structs because their copy operations
can still fail fatally. Every successful await
copies the retained result. `TaskResultCopyException` affects only the
failed copy; another await may retry.

An `s_` local owns its task. A class can own an `e_` task field, initialized
or replaced with `parent.e_work = async { ... };`. Clearing it with `null`,
replacing it or losing the parent cancels unfinished work. Bare launches and
ownership transfers are rejected. Captures follow closure rules: values are
copied at launch and updates remain local to the task across catches and
finalizers; use explicit `w_` references instead of capturing strong
owners. Multiple tasks can await the same weak reference. An already expired
weak reference yields null for a non-void result; cancellation during a
pending wait raises `TaskCancelledException`. A committed delivery survives
owner destruction. A task cannot catch its own cancellation.

An unhandled task exception is retained and raised again on each await.
Destroying an unobserved failure reports it. Cyclic waits are fatal rather
than silently hanging. `finally` cannot suspend. Cancellation permits 10,000
cleanup checkpoints across nested calls and finalizers. After that, the
runtime reports exhaustion once and continues mandatory cleanup only. This
is not a timeout for native calls or fatal cleanup.

The root and each unfinished task reserve 1 MiB by default. On desktop,
each starts with a 64 KiB accounting charge that grows with observed stack
depth. The per-isolate and process-wide soft budgets both default to 64 MiB,
separate from the temporary 256 MiB virtual reservation cap. These charges
are estimates, not measurements of physical memory. Exceeding either
budget or reaching the low-stack threshold triggers fatal cleanup in the
affected isolate. See [stack limits](../implementation/runtime.md#stack-reservations-and-growth).

### Using isolates

```vo4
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
child isolates. The parent copies captures before launch; only plain values,
strings and eligible unmanaged structs can cross this boundary. References,
callables and native pointers cannot. Use `Isolate<void>` for no result.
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

Workers do not migrate live stacks. Blocking native code can delay other
isolates on that worker and shutdown. Do not rely on a particular worker
count for progress. See [worker limits and shutdown](../implementation/runtime.md#pinned-isolate-workers).

## 10. Coroutines, tasks and atomic blocks

- Stackful coroutines, Go-like suspension through ordinary call stack, no async function coloring. Explicit `async { ... }` launches task; await explicit, no implicit await. One executing coroutine per isolate at a time. Strong locals survive suspension.
- Task single owner strong local or embedded parent; no transfer/detach, weak no lifetime extension. Owner destruction cancels unfinished task. Scheduler execution is not ownership. Await suspends current task, not isolate. Completed task releases stack/locals, retains value result/error until owner destruction.
- Cooperative two-phase cancellation: immediate public invalidation, mark cancelling, retain active stack until safe unwind, reclaim off-stack. Checkpoints function entry/return, loop backedges, before/after suspension/I/O and potentially destroying operations. No normal resume or catch swallowing cancellation. Cleanup all scopes, no suspension, exactly once, pending reclaim tracked, safe completion IDs.
- Atomic blocks isolate-local: no coroutine switch, no direct/indirect suspension, nested depth restored all exits, no rollback, other isolates continue. Cancellation/termination priority remains. New tasks cannot execute until exit/yield; locally owned task may cancel before running. Synchronous callbacks allowed but no reentrancy protection. Native explicitly atomic-safe only; no isolate creation/await; nonblocking channel operations allowed, not collectively atomic across isolates. No global lock/mutex exposed V1. Debug long-block warning, no mandatory time limit.
- Scheduler per-isolate FIFO round robin, waiting no CPU, automatic and explicit yield, hybrid time/counter budgets, compiler checkpoints, no arbitrary preemption. Intrusive queues, no allocation per switch, cancellation priority. Bounded worker pool default logical processors configurable; one worker per isolate at a time, synchronized migration, global runnable queue/bounded turns. Work stealing/affinity optimization deferred; native affinity respected.
- Stable independent coroutine stacks; reserve virtual memory where supported, demand-backed, guard pages, compiler capacity checks, configurable max and total budget. Overflow detection/emergency cleanup; fixed fallback. No relocation/segmented stack V1. Smaller initial commitments, including 8–16 KiB, remain candidates for constrained targets. ABI/TLS/migration and overflow recovery pending.

## 11. Isolates and communication

- Independent heaps/schedulers, no shared mutable managed heap, parallel execution. Single owner strong/embed; main runtime-owned. No detached isolates, no transfer. Any isolate may own child isolates, tree recursive termination, unrelated isolates unaffected.
- Owner destruction requests termination without suspension, immediately invalidates public handle. Cooperative checkpoints, termination priority over atomic, cancel tasks/I/O/channels, destroy objects/children, track terminating until safe reclamation, exactly once. Not catchable. Await suspends the caller task. Repeat awaits are allowed and isolates cannot restart. Unhandled worker exception isolated; bounded copied error record, local IsolateException, unobserved diagnostics, cancellation distinct.
- Isolates may return void or one copied result from the plain-value subset of existing channel message types: primitives, enums, flags, eligible distinct and nullable values, strings, and eligible unmanaged structs. Apply the existing recursive message-eligibility checks. Callable references, native handles and object references cannot cross via isolate completion. Use channels for structured messages containing embedded data.
- Lower function results using existing C value lowering and string cleanup. For a task or isolate, the runtime prepares one owner-bound completion result before publishing it. Each await receives its own value copy. Isolates use the existing message snapshot copy rules for the completion payload. A failed or cancelled preparation frees partial storage. A failed or cancelled await frees its temporary copy. A copy failure affects only that waiter. After commitment the delivered value belongs to the awaiting scope. Owner destruction releases the retained result after any active runtime access ends. Charge result storage and copies to the existing runtime budgets.
- Capture primitive/value/string copies, dedicated message snapshots and endpoint tokens; no ordinary class/weak/strong/embed refs, tasks/closures/isolate refs. Prepare before start; failure cleanup. No mutable state inheritance.
- Configurable isolate count, per-isolate and process memory, parallelism limits. Initializing/terminating count until reclaimed, thread-safe reservation, creation fails rather than waits, runtime allocations count.
- Main return shuts down: no new tasks/isolates/channels, terminate remaining, unwind tasks, reclaim safely, join workers. Configurable timeout, diagnostic then emergency process termination if needed; no forced thread kill. The selected fatal-cleanup direction is to keep waiting for a blocked native call or user cleanup still running even after this timeout, rather than terminate solely because the timeout expired. Other shutdown cases and more severe integrity failures remain separate.
- Dedicated message types: primitives/string/eligible structs copied, nested embedded message data/collections recursively validated; no ordinary classes, weak refs, tasks, closures, native handles or endpoint messages. Sender snapshot before suspension; receiver writes into existing destination, independent lifetimes, reclaim buffer. No callbacks during snapshot.
- Channels single logical owner, bounded message count and bytes, zero-capacity rendezvous, no unbounded buffers. Endpoint tokens ID/generation/permissions, copyable, nonowning, send/receive-only, explicitly distributed at isolate creation, no global named channels, no endpoint transfer in messages. Thread-safe registry and internal operation protection; expired tokens do not retain storage.
- Full send/empty receive suspend current task; trySend/tryReceive nonblocking. Graceful close stops sends and drains queue, wakes waiters, closed-empty status, idempotent/no reopen. Destruction invalidates endpoints, discards queue, wakes waiters, reclaims after active ops; registry removal exactly once.
- Send snapshot before suspend, source mutation/destruction independent. Commit synchronized with cancellation; before commit cancel removes pending and reclaims, after commit message unaffected, exactly once/no duplicates. Pending snapshots count toward limits.
- Receive retains temporary weak destination, revalidate before commit; expired destination does not consume; cancel before commit leaves message; final delivery no suspend/callback, destination isolate alone modifies it. Cleanup temps all exits.
- FIFO accepted messages and eligible waiting senders/receivers; no bypass, remove cancelled/expired; simultaneous cross-isolate ordering unspecified, no priorities. Large binary copied, no zero-copy/shared binary, chunking and limits. Detailed rendezvous reservation/status API pending.

