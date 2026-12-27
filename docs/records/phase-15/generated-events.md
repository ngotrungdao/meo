# Phase 15.7 — Bounded native events

> **Historical record.** See the [author guide](../../guides/native-review.md#generate-bounded-events)
> and [installation guide](../../guides/installation.md) for current instructions.

## Results

Release and debug printed `42` on every host. The published package
files were identical across hosts. The [measurements](generated-events.json)
include package, tool and fixture hashes and both probe results.

| Host | Consumer peak bytes | Barrier peak bytes | Final tracked bytes | Sanitizer coverage |
| --- | ---: | ---: | ---: | --- |
| Windows x64 | 1,856 | 1,064 | 0 | Allocation ledger only |
| WSL Linux x64 | 2,864 | 1,064 | 0 | Address, undefined behavior and leak detection |
| Experimental macOS arm64 | 2,088 | 1,064 | 0 | Address and undefined behavior |

The barrier probe on each host recorded three channel allocation attempts,
two provider starts, one stop, one final acknowledgement and two channel releases. One start
returned null after posting and required no stop. No worker, request,
registration or queue charge remained at shutdown.

Quick, distribution, retained callback, resource generation, SQLite,
author review, configured discovery, header comparison, constants,
delivery, lifetime, planning and analysis checks passed. Native planning
covered 75 allocation failures on Windows and 96 per POSIX host. Native
analysis covered four per host. Both returned to zero tracked allocations.
No stress, live TCP or interactive GUI tests ran. The Mac remains
experimental and LeakSanitizer was enabled only on Linux.

## Reproduce

Run the [generated event harness](../../../tests/harness/native_events_tests.py)
against an extracted desktop installation. Use separate output paths.
Run Windows, WSL Linux and macOS in sequence. Append `--sanitize` to
the first command on Linux and macOS and to the second on Linux only.

```text
python -B tests/harness/native_events_tests.py --compiler <meo> --report <out>/events.json
python -B tests/harness/native_retained_tests.py --compiler <meo>
```

The test uses a local [C provider](../../../tests/fixtures/events157/provider.c)
with no graphical toolkit. It creates a project with `meo create cli`,
publishes the reviewed package, copies the published files into a
separate consumer and exercises check, build, run and debug execution.
The raw control recompiles the generated declarations and implementation
with the runtime allocation ledger. The recorded peaks measure tracked
allocations, excluding operating-system and uninstrumented provider
memory. The production provider uses a static stream. The second probe
routes allocation of the generated channel through the ledger as well.

## Delivery checks

The [consumer](../../../tests/fixtures/events157/api.meo) registers one
named handler. The provider posts during start, changes stack data after
each callback and revokes an object while the queue is full. Only four
approved integers are copied. The borrowed text pointer is omitted.
Each queued integer is a ticket for a private snapshot.

- The fifth event is refused. Earlier tickets keep their order. A
  throwing handler consumes its own event and releases its turn.
- Deleting and replacing an object at the same slot suppresses all
  older generations. After draining stale tickets the next generation
  delivers successfully. A replay from a prior registration cannot
  claim the new registration's first event.
- A suspended handler excludes a competing task. The current handler
  can revoke a full subscription. Rejected tokens and repeated close
  do not detach twice. Cancellation during a suspended handler releases
  the registration through mandatory owner cleanup.
- Invalid event shapes, non-void replies, missing companions, altered
  overflow or release rules, a missing Meo handler and a changed header
  cannot replace the last working package or application. The original
  consumer still prints `42`.

## Native lifetime checks

The [barrier probe](../../../tests/fixtures/events157/probe.c) uses the
real runtime post and shutdown hooks. Its [Meo caller](../../../tests/fixtures/events157/barriers.meo)
attempts allocation failure, a rejected start after a post and a successful
registration. A rejected start retains no callback, stop or acknowledgement
obligation. Both failure paths refund the existing runtime reservation.

The worker pauses after its first ticket is admitted and before the
provider call returns. A competing producer reports contention. The
dispatcher can read the prepared snapshot. Polling only
reports fully committed events. The next post pauses before admission.
The entry thread closes its owner and returns without waiting for that
post. A fresh start is refused until the old acknowledgement arrives.

The shutdown hook verifies one closed registration, one charged request
and one prepaid queue. It releases the worker only after checking that
the pending delivery was discarded. The worker returns from the final
post and acknowledges once. Shutdown joins the worker and checks all
allocation and runtime counters. The deadline diagnoses missing signals.
No sleep determines the order.

## Scope

One binding supports one active entry-thread registration in a desktop
executable. Its provider may post from other threads. The provider must
validate identity, invalidate objects independently of delivery, quiesce
on failed start and acknowledge its last use exactly once. Immediate
replies and library-specific hooks remain native. No asynchronous buffer
retention, public byte callback, language feature or ABI change was added.
