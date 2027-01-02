# Keeping accepted sockets local

> **Status:** current · **Authority:** usage guide · **Owner:** applications

V1 rules out moving an accepted stream into a handler task.
The [ownership rules](../memory/ownership.md)
bind a strong local permanently to its declaring scope. The
[TCP rules](../stdlib/networking.md) require the accepting
function to construct the stream directly in that local. Even if the
function awaits the handler before returning, the move itself would
change the owner.

The [note service](../../meow/applications/note_service/src/note_service/main.meo)
keeps both streams in the accepting function. It closes the listener
before draining, sends copied jobs to the database isolate and writes
the replies through its own streams. The [audit](concurrency.md#why-the-note-service-alternates-reads)
describes the capture restriction.

The [static TCP map trial](../stdlib/networking.md#static-tcp-stream-maps)
constructs accepted streams directly in their final owner. It does not
move an existing strong local. The note service still uses local streams.

## Operation ruled out for V1

This fragment illustrates the proposed syntax. It is invalid Meo.

```meo
own net.TcpStream peerOwner = listener.acceptAsync(250);
own Task<void> job = async (transfer peerOwner) {
    own NativeBuffer bytesOwner = new NativeBuffer(2048);
    int64 nValue = peerOwner.readAsync(bytesOwner, 0, 2048, 1200);
    // Parse only the returned prefix here.
};
await job;
```

The experiment tested whether a single owner could close the stream
exactly once across a change of ownership. V1 also requires that the
original strong binding remain permanent.

## Cleanup experiment

The [test program](../../tests/concurrency/tasks/scheduler/handoff.meo) opens a
loopback pair. A [test-only C harness](../../tests/concurrency/tasks/scheduler/handoff.c)
simulates the move on the existing task runtime. It locates the accepted
stream on this fixture's owner stack. A compiler implementation would
need the exact source slot from ownership analysis. No syntax, implicit
capture or ABI change is enabled.

An initial attempt unlinked the parent's owner record. The runtime stopped
with `missing cleanup boundary` because a surrounding scope still used its
address. The revised harness kept an empty cleanup entry in that slot
and attached the stream to the task environment. Preserving the slot
fixed the cleanup failure, but the stream still changed owners.

The [runner](../../tests/concurrency/tasks/scheduler.py) checks each run independently.

| Path | Expected move | Handler enters | Read registration |
| --- | --- | --- | --- |
| Deny handle, environment, task or result allocation | No | No | None |
| Cancel before entry | Yes | No | None |
| Success and final retry | Yes | Yes | None |
| Cancel while parked, deadline, early peer close, allocation failure in handler | Yes | Yes | Exactly one arm and disarm |

Require one successful release of the accepted descriptor, a failed
descriptor lookup with `EBADF`, no deferred close or pending I/O and
zero tracked bytes. The client also checks EOF on successful paths where
it remains open. A failing child propagates its error through the await.

WSL Linux x64 and experimental macOS arm64 each passed all 11 runs,
including the final retry, using AddressSanitizer, UndefinedBehaviorSanitizer,
runtime validation and allocation accounting. Linux ASan warns about partial
support for `makecontext` and `swapcontext`. The explicit counters and
descriptor checks run independently of sanitizer diagnostics. Windows
live networking was excluded.

The results establish cleanup behavior for the simulated paths only.
The compiler continues to reject capture of the strong stream.

---

[Application guides](README.md) · [Documentation index](../README.md)
