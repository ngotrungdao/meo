# Phase 15.2F.G — Thread authority, cancellation and shutdown

> **Historical record.** See the [author guide](../../language/native-packages.md#bridge-a-reviewed-block)
> for the current contract and the [three-host evidence](objc-verification.json)
> for the measured results and hashes.

The [thread rules](../../architecture/runtime.md#pinned-isolate-workers)
and [native last-use rules](../../language/native-results.md#36-async-completion)
apply unchanged. The generated provider checks `pthread_main_np` on
macOS. The explicit C controls record the loader thread at process
startup and compare the actual Windows thread ID or POSIX thread.
That comparison is for the linked test process only.

| Operation | Admission and use | Cancellation and release |
| --- | --- | --- |
| Open, retain, copy, snapshot, transfer | Entry thread. Reject before acquisition or a consuming call | The existing resource stays on its pinned owner. An uncommitted transfer leaves it open |
| Synchronous block | Entry thread, immediate native reply, reject recursive entry | No escaping state |
| Start one-shot or repeated work | Entry thread prepares native state before registration, including startup posts | A failed start returns after discarding native access. Only a successful start installs a stop |
| Post and dispatch | Worker or entry thread posts an integer from its own live block copy. Dispatch runs on the owning task | Stop new admissions and suppress revoked delivery. An admitted call may finish |
| Detach and release | Entry thread stops and releases the registration. No task creation, queue admission or waiting | Final copy release may occur on a worker. Acknowledge once after the last post returns, then never access the context |
| GPU work | Entry thread submits native buffers and a copied completion | Stop can release a held command. Completion frees its buffers and operation before dropping the copied result |

The [owner client](../../../tests/fixtures/objc152fd/client.c) starts a
real native thread, checks acquisition status -5 and the transfer
preflight sentinel, joins, then rereads 7 with zero transfers. The
[notification client](../../../tests/fixtures/objc152ff/client.c) checks
wrong-thread start and reply, rejects recursive entry, and uses events
or a condition variable to hold a post open. Stop returns while the
worker still holds the final copy. Resuming and joining the worker
proves acknowledgement was deferred. A delayed old callback cannot
reach a replacement registration.

The [Meo scenarios](../../../tests/fixtures/objc152ff/probe.meo) test
a different isolate, failure before submission, completion before
close, double close, a handler that throws, cancellation while the
handler yields, cancellation with all four slots full, automatic scope
cleanup and fatal buffer bounds failure. The fatal diagnostic must
remain visible. The native exit check compares registration, provider,
capture, pool and block balances as well as the runtime callback and
I/O counters. All tracked bytes must return to zero, including each
injected allocation failure.

The required release route is part of provider review. A private stop
called directly on a foreign thread violates its C preconditions.
Packages cannot use this route if cleanup requires allocation, waiting
for the owner, a new task, synchronous managed reentry or an unbounded
promise of eventual completion.
