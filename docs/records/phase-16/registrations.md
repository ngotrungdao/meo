# Phase 16.2 — Independent event registrations

> **Historical record.** See the [author guide](../../guides/native-review.md#use-independent-registrations)
> for current usage and [retained callbacks](../../language/syntax.md#retained-native-callbacks)
> for the ownership and shutdown contract.

## Reproduction and decision

The [single-owner control](../../../tests/fixtures/events161/bounds.c)
opens A and tries a second start on the same binding. B receives a null
handle before provider entry. The [shutdown control](../../../tests/fixtures/events157/probe.c)
also observes the reservation after A has closed and a foreign post is
still in flight. Both controls passed with the old Windows adapter before
this change and with the compatibility generators on all three hosts.

The runtime already allocates a separate registration, waiter and
four-message queue per strong local. The generated adapter selected one
current channel per binding. Its reservation survived removal of the
current channel until final native acknowledgement. The FIFO and overflow
bits lived on that channel. Version 1 shared a serial across opens and
turns. Version 2 also had a binding-wide last ticket. Both dispatchers
implicitly selected the current channel.

Version 3 is a private offline generation choice. [Shared queue code](../../../scripts/native_event_queue.c.in)
still signals one head at a time. A [bounded registry](../../../scripts/native_event_registry.c.in)
routes tickets without passing addresses to Meo or changing the public C
ABI, language, manifests or runtime. The provider keeps the same
subscribe, validate and detach signatures. It must support independent
handles. These are executable entry-thread bindings.

- The entry thread reserves a free record, burns its next generation
  and initializes the channel before calling the provider. An immediate
  post already has a session. Only the entry thread reads the current
  channel or changes generations. Foreign threads can post to their
  channel or make the last release.
- Claim the sole pending handoff once after successful construction and
  before yielding. Another start is refused until the handoff is claimed
  or closed. No table pointer escapes. Session identifiers are local to
  their binding. For zero-based record `i` the first session is `i + 1`.
  Each reuse adds the configured record count. Retire a record if the
  next value would exceed `INT32_MAX`.
- A positive ticket holds the session in the upper 31 bits and the
  channel's nonzero sequence in the lower 32. At `UINT32_MAX` a new
  ticket is refused. The identity probe seeds the last usable values
  and consumes `INT64_MAX` without looping to exhaustion.
- Take checks the live registration, turn availability and exact head,
  copies the snapshot and rearms the next head. The provider checks the
  object identity and generation on that handle before dispatch. The
  ticket doubles as the turn key. Finish, byte access and cancellation
  require the matching session and turn. Handler cleanup runs in
  `finally`. Mandatory owner destruction also ends the turn on fatal
  unwind. The sole consumer owns the strong local throughout dispatch.
- A cancel request revokes the channel before detach and preserves the
  active copy through handler exit. An inline provider acknowledgement
  drops only its reference. Close removes lookup and drops the owner
  reference. If the acknowledgement comes later, only that record stays
  reserved. The last reference frees the channel, clears its reservation
  and acknowledges the runtime exactly once. No teardown allocation,
  blocking detach or wait on another Meo task is needed.
- A rejected native start promises synchronous quiescence. It retains no
  pointer and gets neither stop nor acknowledgement. Release the channel
  immediately and let the runtime discard any early post and refund its
  charge. A failed allocation also releases the reservation. Shared
  request or message exhaustion skips native start entirely.

## Independent progress and cleanup

The [Meo consumer](../../../tests/fixtures/events162/api.meo) uses identical
object keys on two streams. It fills A and delivers B first, checks copied
bytes and separate overflow bits, throws in A and services one ready
event per source per round. It invalidates an object, merges adjacent
state separately and cancels A. B keeps running through A's replacement
and replay of an expired ticket. A second pair closes B then A and
acknowledges A then B. Reopening A while B is still retiring works.
A child owning B is cancelled during its handler and again while parked.
Progress depends on polling or scheduling each owner. A blocking handler
can still delay other work on its task.

The [worker probe](../../../tests/fixtures/events162/barriers.c) pauses a
foreign post on A inside the real runtime. A competing writer sets only
A's contention bit. B dispatches before and after A closes. At drain,
A still has one provider reference, one request and 64 message bytes.
The worker returns from the post before acknowledging. Both successful
starts have exactly one stop and one acknowledgement. The worker joins
and no requests, waiters, registrations or tracked allocations remain.

| Resource in the two-owner fixture | One | Both |
| --- | ---: | ---: |
| Registry records, static bytes | 24 | 48 |
| Queue and active payload bytes per allocated channel | 592 | 1,184 |
| Total configured native budget in bytes | 616 | 1,232 |
| Runtime registration bytes, including message storage | 112 | 224 |
| Runtime request units | 1 | 2 |
| Runtime message bytes charged within the registration | 64 | 128 |

The table stays allocated for the binding's lifetime. The [accounting probe](../../../tests/fixtures/events162/account.c)
checks outstanding reservations at one and two owners and after each
delayed acknowledgement. Each stream completed three starts, three
stops and three acknowledgements. One additional start posted then
failed quiescently. All seven channels were freed. A request limit of
one and a byte limit of 64 independently denied B before native entry.
A stayed usable and its refund enabled a retry.

## Verification

The [registration harness](../../../tests/harness/native_event_registration_tests.py)
creates a CLI consumer, checks and builds it, runs it with `meo run` and
executes the debug build. Both return the expected 42. Ten invalid
settings are rejected, including a one-byte budget shortfall. Rejected
review leaves the previous package intact. Separate library builds check
the first diagnostic and source line for exporting a callback owner and
for using dispatch without an executable scheduler. Both failures preserve
the previously built library.

The [host reports](registrations.json) include generated file hashes,
tool identities and counters. Tracked peak bytes are separate from the
seven native channel allocations counted by the accounting probe.
The worker probe includes channel storage in its allocation tracker.

| Host | Runtime allocation attempts per mode | Tracked peak bytes | Worker probe peak bytes | Final tracked bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 56 | 2,632 | 1,960 | 0 |
| WSL Linux x64 | 56 | 3,640 | 1,960 | 0 |
| Experimental macOS arm64 | 56 | 2,864 | 1,960 | 0 |

Each reported runtime attempt was denied once and persistently. The
two native allocation positions were denied separately in both modes.
When a failed child task cannot be awaited under persistent failure, the
test checks that its out-of-memory diagnostic precedes the weak-handle
failure. During fatal unwind the test provider acknowledges already
stopped streams at drain if the task cannot send its manual release
signal. This models the provider's independent release obligation.
Normal runs require the explicit reverse order.

Run the following against the matching extracted toolchain and the host's
verified 15.11 widgets archive.

```text
python -B tests/harness/native_events_tests.py --compiler <meo> --report v1.json
python -B tests/harness/native_event_queue_tests.py --compiler <meo> --widgets <widgets.zip> --report v2.json
python -B tests/harness/native_event_registration_tests.py --compiler <meo> --report v3.json
```

Add `--sanitize` to all three commands on Linux and macOS. Windows used
allocation and resource accounting. Linux used ASan and UBSan with leak
detection. Experimental macOS used ASan and UBSan with leak detection
disabled. Linux ASan warned that its support for coroutine context
switching via `makecontext` and `swapcontext` is incomplete.
These tools cover the instrumented probes. Internal allocations
in prebuilt third-party code are outside the tracked ledger.

The quick tier and three event suites ran sequentially. Both older
package images matched their [16.1 hashes](event-queues.json) on each
host. The headless LVGL consumer again delivered eight queued clicks,
rejected the ninth and matched its saved RGB frame. No interactive
desktop, stress, live TCP or 10.10 run was included.

For rollback, restore a complete previous package image or re-review
the matching version 1 or 2 decision and restore its single-owner Meo
handler and polling calls. No runtime replacement is needed.
