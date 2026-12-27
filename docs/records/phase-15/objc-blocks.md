# Phase 15.2F.F — Native replies and copied notifications

> **Historical record.** See the [author guide](../../language/native-packages.md#bridge-a-reviewed-block)
> for the current contract and the [three-host evidence](objc-verification.json)
> for the measured results and hashes.

The [author fixture](../../../tests/fixtures/objc152ff/config.json)
pairs a sealed class with three reviewed operations. The package tool
generates private Objective-C and C entry points, declarations and Meo
externs. No language syntax, manifest setting, compiler API or runtime
queue change was needed.

| Selector | Delivery and deadline | Rejection and recovery | Last use |
| --- | --- | --- | --- |
| `+reply:` | A single synchronous invocation returns the native integer 42 immediately | A managed reply, reentry and worker entry are rejected. Retry on the entry thread | No escape or registration |
| `+newOnce:` | A copied 9 is admitted once, including during start | A duplicate returns closed. The original remains available to its owner | Release the provider copy after invocation. Close releases the bridge registration |
| `+newFeed:` | Repeated posts enqueue -7, 2, 3 and 4 in order. The fifth returns full | Failed registration discards a startup post. After a throwing handler the owner drains 2, 3 and 4. A fresh registration ignores stale deliveries | Revoke, invalidate, release, then acknowledge on final capture destruction |
| `-invalidate` | Private nonblocking disarm on the entry thread | A late post observes closed. Repeated Meo close never repeats native stop | Detached worker copies remain valid until released |

[Inspection](../../../scripts/objc/blocks.py) requires an exact, non-null
`int (^)(long)` parameter and reviews escape, response, thread, cardinality,
cancellation and the final-copy guarantee. A changed signature, unsealed
provider, invalid disarm, unknown kind or last use, or modified review
stops generation. The previous image and package hashes remain intact.

The [capture](../../../scripts/objc/blocks.h) stores only native state,
a runtime registration token and the runtime post and acknowledgement
functions. The block holds a counted sink. Its provider field represents
one explicitly managed +1. Stop clears that field before disarm and
release. Each provider must independently balance copies, including
work that never calls the block. A failed start has no outstanding
access, stop or acknowledgement. A successful one keeps the sink
alive through the last returning post. No code reads the token after
acknowledgement.

The [native client](../../../tests/fixtures/objc152ff/client.c) injects
capture and block copy failures, provider rejection with and without
a startup post, reentry, early stop and delayed completion. The
[managed probe](../../../tests/fixtures/objc152ff/probe.meo) uses the
actual four-slot runtime, including task cancellation during delivery.
The [exit check](../../../tests/fixtures/objc152ff/probe.c) checks live
callbacks, I/O reservations, copy counts, provider instances and pools
on normal and exceptional exits. See [affinity](objc-affinity.md).

No foreign thread runs managed code. A native API that requires a
computed synchronous Meo reply or a payload outside the integer
contract remains excluded. The selected APIs revealed no need to
change the synchronous callback decision in 15.10.
