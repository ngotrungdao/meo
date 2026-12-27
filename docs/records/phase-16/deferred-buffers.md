# Phase 16.5 — Deferred native storage

> **Historical record.** See the [author guide](../../guides/native-review.md#generate-a-deferred-worker)
> for the reviewed hook contract, [V1](../../language/async-runtime.md)
> for worker semantics and the [host reports](deferred-buffers.json) for counts.

## Lifetime decision

A C function returning early after submitting a borrowed Meo buffer would
break the synchronous contract. The [worker](../../../scripts/native_worker.c.in)
instead remains on a library worker thread through final acknowledgement.
Only a private native slot can outlive submission. This costs one blocked
worker until the provider drains. Use a different adapter if the provider
cannot bound that interval.

| Transition | Sole responsibility and exit condition |
| --- | --- |
| Admission | The runtime owns the request, snapshot, weak destination, poll context and exclusive resource lease. Zero timeout skips submission. Partial admission unwinds prior leases. |
| Reservation | The provider owns a bounded slot. The worker checks alignment, non-overlap and range arithmetic before using it. Reservation failure leaves nothing live. Rejected submission retires an idle slot. |
| Submission | Only the provider's slot and ID can survive the submit call. A partial start requests cancellation and drains. Never retain the worker parameters or call back into Meo. |
| Result | A matching notice supplies a tentative count. Duplicate or stale IDs cannot claim a later operation. An oversized count discards the result. A notice need not end access. |
| Revocation | Close, timeout and task cancellation revoke runtime delivery. The worker polls between steps and cancels unfinished work once. The lease survives owner unwind. |
| Acknowledgement | Drain establishes quiescence, including acknowledgement inside cancel. Only then can a still-active worker copy a successful prefix to runtime staging and retire the slot. |
| Return | Worker return allows publication. The runtime alone claims or discards, rechecks isolate, weak identity, epoch and full destination range, commits without suspension and refunds charges. Deferred release runs on the owning isolate. |

The compiler checks worker shape, distinct strong locals, matching
resources, scoped borrows and moves. These checks now share the same
resolver during diagnostics and lowering. The compiler cannot prove
what arbitrary C retained, the actual allocation extent, exclusivity,
poll latency or the honesty of drain. Those remain package review
obligations. No new runtime ABI, escape permission or source syntax.

## Measurements

The [control and generated probe](../../../tests/fixtures/deferred165/reference.c)
uses four input bytes and a one-byte result. The synchronous in-place
control copies zero bytes. For inout the bridge copies four bytes in and
one out, and the [runtime](../../../runtime/async/async_library_runtime/00_meo_async_library_runtime.inc)
copies another four in and one out. The fixture reserves four active bytes
in a preallocated 16-byte payload per port, plus the four-byte runtime
snapshot. Its extra misalignment guard byte and protocol metadata are
excluded from payload counts. Input-only and output-only bridges copy
four and one bytes respectively. The native-only path uses all 16 native
bytes and an empty receiver, with no payload copies. It exposes no Meo
alias. Sharing a mutable or resizable Meo buffer directly remains excluded.

The [harness](../../../tests/harness/native_deferred_tests.py) exercises
both clients through real CLI projects, diagnostics and failed-build
rollback. The provider probe checks matching traces, 25 starts and drains,
12 cancellations, four cancellation probes with inline or delayed
acknowledgement, peak one active slot
and 31 opens and closes. The separate shutdown probe requires one
cancellation, retirement and physical release. Each allocation in the
success/rejection run is denied once and persistently, with zero tracked
allocations and no outstanding requests at exit. The non-network quick
tier also covers early delivery, stale IDs, cancellation, range and epoch
checks. These bounded fixtures cannot certify an arbitrary C library.

## Host results

Both clients passed in release and debug on Windows x64, WSL Linux x64
and experimental macOS arm64. The same six invalid owner, scope and
signature cases were rejected by check, build and the language server.
The first Linux build exposed unavailable sleep declarations in the test
provider. Its POSIX branch now waits with an empty descriptor set.
The 21-position allocation probe peaked at 1,024 tracked bytes on Windows
and 1,032 on Linux and macOS. Each host ended with zero live tracked
bytes, two ports released on success and no pending requests. The POSIX
C probes passed AddressSanitizer and UndefinedBehaviorSanitizer.

## Reproduction

Run the [offline control](../../../tests/harness/native_worker_tests.py)
and the following command against each installed compiler. The sanitizer
flag applies to the C probes on POSIX. The Linux probe enables leak
detection. The Mac probe disables LeakSanitizer. Windows relies on the
allocation ledger and native counters.

```text
python -B tests/harness/native_deferred_tests.py --compiler <meo> --report workers.json
```

Reinspect and review the six hooks after changing any provider signature
or final-access promise. Preserve the old publication and restore the
previous matching package and review if the new hook contract fails.
