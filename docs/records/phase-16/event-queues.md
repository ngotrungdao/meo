# Phase 16.1 — Configurable native event queues

> **Historical record.** See the [author guide](../../guides/native-review.md#configure-a-larger-queue-or-a-counted-payload)
> for current settings and the [retained callback rules](../../language/syntax.md#retained-native-callbacks)
> for ownership and shutdown.

## What limits delivery?

The [original generated FIFO](../../../scripts/native_event_fifo.c.in)
holds four native snapshots. Its fifth notice sets the full bit without
calling the runtime. The [C callback control](../../../tests/fixtures/callback_int64_provider.c)
independently posts four values directly to the runtime, observes 1 on
the fifth and 2 after close. A successful post returns 0. The runtime
reserves one request and 64 message bytes for the four slots. The
registration including those slots measures 112 bytes on each test host.
The old generated channel with four integer fields measures 216 bytes.

[Dispatch](../../../runtime/concurrency/retained_callback_runtime/00_meo_retained_callback_runtime.inc)
consumes an integer ticket and calls a named handler on the owning task.
The generated pending check reports 1 for ready, 0 for empty, -1 for
wrong thread or overlapping access and -2 for inactive delivery. Stop
revokes delivery. Refund follows final acknowledgement. A failed start
must already be quiescent.

## Decision

| Option | Consequence |
| --- | --- |
| Increase only the native snapshot count | The fifth runtime ticket still fails. |
| Change runtime registration storage | Requires capacity negotiation, changed accounting and a decision about the public four-value contract. Every registration would still transport one ticket per snapshot. |
| Signal one queue head at a time | The package reserves a bounded channel. Existing runtime admission, waiting, dispatch and refund work unchanged. |

We chose the third option for explicitly versioned author decisions.
The [shared owner](../../../scripts/native_event_owner.c.in) retains the
provider and owner references until both have finished. The new channel
reserves its checked size once per generated binding before calling C.
A failed allocation or quiescent rejection releases the reservation.
The runtime charges its own registration separately. The native budget
does not cap allocations inside the provider or across other bindings.

The [queue](../../../scripts/native_event_queue.c.in) has one admitted
writer and one entry-thread consumer. The atomic count includes the head
until the consumer finishes copying it. The previous count determines
who supplies the next wakeup.

1. An append to an empty queue posts the head ticket. A consumer already
   waiting may take that ticket before post returns. A polling consumer
   sees readiness only after a successful post.
2. When an append precedes retirement of the last head, retirement sees
   more than one item. The consumer posts the next ticket before checking
   object validity or invoking the handler. A stale key or throw cannot
   strand the next head.
3. When retirement empties the queue first, the next append observes
   zero and posts. A post inside a handler can reuse the released slot.
   The active copy stays readable until the handler finishes.

Only adjacent replaceable state with matching identity and discriminator
can merge. The writer fills an inactive copy and attempts to switch the
selector atomically. If the consumer has claimed the item, the writer
uses ordinary bounded admission. It never spins or overwrites a claimed
copy. A competing producer is rejected. The provider must supply stable
readable input and invalidate deleted identities before reuse. Native
threads copy data and post tickets. All liveness checks and Meo delivery
stay on the owner thread.

## Verification

The [legacy test](../../../tests/harness/native_events_tests.py) checks
ordinary dispatch, rejection and rollback. We compared each generated
package file with its archived 15.11 digest. Previously generated consumers
keep working. The updated author tools have new digests and require fresh
review before regeneration.

The [configured test](../../../tests/harness/native_event_queue_tests.py)
creates a CLI project, builds and runs it in release and debug and checks
the following cases.

- Fifteen invalid reviews include the wrong payload type, excessive
  capacity, unsupported overflow policy and a one-byte budget shortfall.
  A failed review preserves the previous package.
- A [bounded C control](../../../tests/fixtures/events161/bounds.c)
  fills and wraps each selected queue, checks exhaustion and reopens
  with a stale ticket. It injects single and persistent channel allocation
  failure before native start. It tests null with zero length, embedded
  zero, the highest Unicode scalar, overlong and truncated sequences,
  surrogates and invalid leading bytes. Raw bytes preserve those octets.
- The [worker probe](../../../tests/fixtures/events157/probe.c) waits
  for the real dispatch waiter, pauses a successful post before its
  return, rejects a competing writer, and holds the last native access
  through close. A delayed acknowledgement releases the charge. No
  worker, waiter, request or registration survives shutdown.
- The [typed consumer](../../../tests/fixtures/events161/api.meo) queues
  eight clicks, rejects the ninth, posts during dispatch, throws, merges
  adjacent updates, changes generation and cancels with a pending item.
  The independent four-slot version 2 run also cancels a suspended handler.
- The [GUI consumer](../../../tests/fixtures/events161/burst.meo) uses
  the target's verified [15.11 archive](../phase-15/publication.json).
  It regenerates the binding with eight slots and no coalescing. It checks
  eight actual LVGL click deliveries, one rejected click, a balanced
  teardown and the original 320 × 240 RGB digest in both modes.
  These checks are headless and use the existing native backend.

## Measurements

[Machine-readable results](event-queues.json) include per-host tool
identities, file hashes, size checks, allocation counts and timings.

| Host | Legacy peak bytes | Version 2 peak bytes | Typed Meo peak bytes | Failure sites per mode | First dispatch (µs) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 1064 | 1152 | 857 | 30 | 11.3 |
| WSL Linux x64 | 1064 | 1152 | 857 | 30 | 99.687 |
| macOS arm64 | 1064 | 1152 | 857 | 30 | 91 |

The first two peak columns use the same four integer fields and four
slots in the worker probe. That probe tracks the native channel with
the runtime. Its channel grew from 216 to 304 bytes. The typed probe
counts the 1,024-byte native channel separately from the Meo peak.
Each successful allocation had a matching free, including the channel
for a failed start. Every probe ended with zero tracked live bytes.
The two failure modes fail one runtime allocation or all allocations
from that site forward. Each case runs in a fresh process. Separate
tests deny the channel allocation and verify that the provider never
starts and the reservation returns to zero.

The [typed ledger](../../../tests/fixtures/events161/account.c) observed
16 accepted notices. Twelve reached handlers, two superseded earlier
state, one stale generation was discarded and one pending click was
revoked. Five further posts were rejected, four for malformed payloads
and one for capacity. The adapter copied 64 payload bytes at admission.
That count excludes internal snapshot copies. The first-delivery sample
measures the interval from the first valid submission through the start
of owner validation, including the burst before dispatch. A single
instrumented observation is unsuitable as a performance threshold.

| Slots | Native bytes including the active copy | Data in the boundary test |
| ---: | ---: | --- |
| 1 | 240 | UTF-8 |
| 4 | 576 | Raw bytes |
| 8 | 1,024 | UTF-8 |
| 1,024 | 114,816 | UTF-8 |

## Reproduction and scope

Use a matching installation and the verified 15.11 `widgets.zip` for
the host. From the source checkout run

```text
python -B tests/harness/native_events_tests.py --compiler <meo> --report legacy.json
python -B tests/harness/native_event_queue_tests.py --compiler <meo> --widgets <widgets.zip> --report queue.json
```

Add `--sanitize` to both commands on Linux and macOS. Windows used
allocation and resource counters. Linux ran ASan, UBSan and leak detection.
The experimental Mac ran ASan and UBSan with leak detection disabled.
Sanitizers cover the independent instrumented probes. The LVGL package
uses the prebuilt archive and native resource checks. These results
cannot account for all third-party allocations.

The quick tier, architecture, distribution and both event suites passed
sequentially on Windows x64, WSL Linux x64 and macOS arm64. Documentation
checks ran on Windows. No desktop focus, stress, live TCP or 10.10 tests
were requested. This work keeps one active registration per generated
binding and leaves synchronous replies in C.

To roll back, restore the prior complete package image or regenerate a
version 1 decision with a fresh review. Restore the matching handler
signature if it had used a counted payload. No compiler or runtime
replacement is required.
