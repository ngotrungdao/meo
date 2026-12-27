# Phase 15.10 — Synchronous callback decision

> **Historical record.** See the [package guide](../../guides/native-review.md#choose-where-a-callback-gets-its-answer)
> for current examples and the [language decision](../../language/io-and-native.md#synchronous-callback-feasibility)
> for the runtime requirements.

## Decision

Keep synchronous C-to-Meo entry deferred. None of the
[three selected workflows](workflows.json) needed application code to
run on a native callback stack. Some operations must still answer
immediately. The package can compute those results from native state,
or the application can request the next item after the native call
returns. These tests cover the selected workflows only. They cannot
establish that every library offers such a choice.

## What must finish before return

| Boundary | Answer or action due | State and last use |
| --- | --- | --- |
| [Nuklear font](../../../tests/fixtures/nuklear158/render.h) | `measure` returns width. `glyph` fills dimensions, advance, offset and texture coordinates. | Read the borrowed UTF-8 range during the call. The native atlas and layout outlive all panels. |
| [Nuklear editor](../../../tests/fixtures/nuklear158/generate.py) and drawing | `nk_filter_default` decides admission for the current rune. The renderer pulls draw commands in order. | Use the provider filter and the bounded editor. Consume borrowed draw data before clearing the frame. No custom Meo filter was tested. |
| [LVGL input and display](../../../tests/fixtures/lvgl159/provider.c) | `snapshot` fills position, button state and `continue_reading=false`. `flush` calls `lv_display_flush_ready` once after reading the final pixel. | The session owns input, draw and RGB storage. Defer teardown until flush and pump return. An asynchronous display would need its own last-use contract. |
| LVGL deletion and click | `deleted` retires a key before address reuse even with a full queue. `clicked` has no application reply. | Copy slot, generation and code before the event expires. Validate the subscription and key at dispatch. Stop revokes access before the final acknowledgement. |
| [Generated notifications](../../../scripts/native_events.c.in) | A native post reports admission, full or closed. The event callback itself returns void. | Only copied fields and an integer ticket survive. Release the pending charge after the last post and acknowledgement. |
| [Objective-C delegates](objc-delegates.md) and [blocks](objc-blocks.md) | Present optional method and nonescaping reply block return native 42. Absent optional method takes the provider's -20 path. Escaping blocks report admission. | Required notification stays native. Revoke before detach. Acknowledge a successful block registration after the last capture goes away. |
| [AppKit window control](../../../tests/fixtures/window152h/desktop.m) | Accept focus, draw, update native click state or revoke on close. | Key and click data can be polled. This is prior desktop evidence only. The focus-dependent 15.2H.4 work was outside this review. |
| [libcurl writer](../../../tests/fixtures/curl146/adapter.c) | Return the exact accepted byte count, short count or zero. | Check multiplication and remaining capacity. Copy into a five-byte native sink. Keep it through handle cleanup. Publish only on complete success. |
| [SQLite visitor](../../../tests/fixtures/replies1510/replies.c) | `sqlite3_exec` needs zero to continue or nonzero to stop. | A stack context lasts for one call. Convert each digit while its column is valid. Keep neither row pointers nor a managed callable. |

## Same input, different deadlines

The [comparison](../../../tests/harness/native_reply_tests.py) uses the
pinned SQLite 3.55.0 amalgamation and one ordered query yielding 2, 3,
5 and 7. The four-digit encoding is a test oracle for these rows.

- A native visitor always returning zero saw four rows. A fixed stop
  saw exactly one and `sqlite3_exec` returned `SQLITE_ABORT`. No statement
  remained after either call.
- The snapshot visitor copied at most four single digits and published
  `2357` after success. A fifth row or a null value after a valid row
  stopped the call. Both left the previous output intact. The
  [offline writer](../../../tests/harness/native_curl_tests.py) has the
  same publication rule. Its deterministic chunks force a second write
  of one accepted byte out of three. The real file-only transfer can
  split the input differently. A queue status cannot encode either
  provider's answer.
- The [pull loop](../../../tests/fixtures/replies1510/api.meo) uses the
  existing generated prepare adapter and direct step and column calls.
  The [application](../../../tests/fixtures/replies1510/main.meo)
  decides on each copied integer. A complete scan gives `2357`. Stopping
  at 5 gives `235`. This preserves early termination without buffering
  the whole result. A completed snapshot alone could not do that.
- A throwing predicate exits on the first row. A second task yields
  inside its predicate on the first value (2). Dropping the task owner
  requests cancellation.
  No C frame remains active in either predicate. Each scan owns its
  database and statement. Cleanup runs in reverse order without
  requiring another handler. A subsequent early-stop scan succeeds.

## What would reopen the decision

A separate proposal needs a minimal real provider whose required
operation cannot use a fixed policy, a bounded snapshot, later delivery
or an equivalent pull interface. Include the callback signature, exact
deadline, the provider's defined stop result and a native cleanup oracle.
A queue and a blocking wait for its handler cannot supply this contract.

Before any approval, prove all of the following.

1. Validate the active call, original thread, runtime and task before
   managed access. Keep owners and borrows valid. Neither callback nor
   context may escape. Refuse nested entry and entry during cleanup.
2. Prevent suspension through direct and indirect calls before linking
   a waiter, publishing work or switching stacks.
3. Contain exceptions, cancellation and allocation failure locally.
   Preserve the first failure, suppress further invocations and return
   the provider-defined stop result. Complete native cleanup and apply
   ownership transfers before resuming Meo propagation. No unwind may
   cross a C frame.
4. Test wrong-thread, stale and repeated invocation, indirect waits,
   failure and shutdown with exactly one release per acquisition and
   no live waiters, owners or allocations.

No such reproducer was required for the reviewed operations. No
syntax, callback ABI, scheduler or ownership rule changed.

## How failures were checked

The [project harness](../../../tests/harness/native_reply_tests.py)
uses the installed compiler, both public headers, the reviewed C package
generator and a separate `meo create cli` consumer. It checks read-only
analysis, a release build, `meo run` and debug execution. Only the
comparison visitor uses handwritten C in the package. The pull loop
uses the same [SQLite bindings](../../../tests/harness/native_generation_tests.py)
as the independent scalar control.

A separate [instrumented build](../../../tests/fixtures/replies1510/account.c)
counts calls from the emitted program and generated adapter. The test
build gives SQLite's internal implementations private test names so the
public imports remain real functions. Closing a database with a live
statement aborts the test. After teardown the handle counts must balance,
`sqlite3_shutdown` must succeed and `sqlite3_memory_used` must return zero.
The [runtime probe](../../../tests/fixtures/allocation_probe.c) checks
tracked blocks, bytes and total frees separately. It injects one failed
allocation and then, in a fresh run, sustained failure from the same
allocation onward. Injection targets Meo allocations. It does not replace
SQLite's internal allocator.

Injection initially exposed an unobserved child setup failure. Waiting
on the strong owner after the failure could itself require allocating
a weak handle. The consumer now creates `w_child` before yielding.
If setup fails before the predicate, the parent observes the error
through that handle. Successful suspension still tests cancellation by
owner destruction. The harness fails on an unobserved exception, an
unexpected success, an unbalanced ledger or a missing failure diagnostic.

The [libcurl project](../../../tests/harness/native_curl_tests.py)
rejects both a [callable parameter](../../../tests/fixtures/reject_sync_callback_parameter.meo)
and a [callable result](../../../tests/fixtures/reject_sync_callback_result.meo)
on line 3 of the created project. It checks the first error, read-only
`check` and LSP analysis, release, debug and `run` rejection, hashes of
all previous products and successful repair. The
[event tests](../../../tests/harness/native_events_tests.py) also reject
immediate delivery and non-void notification signatures before
publication. The [block tests](../../../tests/harness/native_objc_final_tests.py)
reject a managed synchronous response.

## Verification

[Recorded results](replies.json) include compiler and source hashes,
the SQLite comparison and selected control measurements. Each host
ran the quick tier, distribution verification and nine focused suites
sequentially. Linux and macOS also built a project using the bundled
Clang with no Clang on `PATH`.

| Host | SQLite probe peak tracked Meo bytes | Failed allocations tested | Final Meo / SQLite bytes | Additional instrumentation |
| --- | ---: | ---: | ---: | --- |
| Windows x64 | 1,117 | 74 single + 74 persistent | 0 / 0 | Runtime and native counters |
| WSL Linux x64 | 2,125 | 74 single + 74 persistent | 0 / 0 | ASan, UBSan, LSan |
| Experimental macOS arm64 | 1,349 | 74 single + 74 persistent | 0 / 0 | ASan, UBSan |

Each normal probe opened and closed five databases and prepared and
finalized four application statements. Ten step calls covered the
complete scan (five calls including end), throw (one), cancellation
(one) and early stop (three). Each failure run also had to balance
its own acquisitions. The release and debug clients printed `2357`,
`2357`, `1`, `2` and `235` on separate lines.

All nine suites passed on each host.

- The reply comparison, the real file-only libcurl writer and the
  [generated scalar control](../../../tests/harness/native_generation_tests.py)
  passed. The scalar query returned 42 and rejected a malformed prepare
  with no published statement.
- [Nuklear](../../../tests/harness/native_nuklear_tests.py) and
  [LVGL](../../../tests/harness/native_lvgl_tests.py) produced matching
  frame hashes across hosts for each package. LVGL recorded four clicks,
  33 flush completions, eight acknowledgements and zero live resources.
- [Retained callbacks](../../../tests/harness/native_retained_tests.py)
  and generated events passed full, closed, failure and shutdown checks.
  The event barrier ended with zero workers and pending operations.
- [Delegate](../../../tests/harness/native_objc_delegate_tests.py) and
  block suites used Objective-C on macOS and portable C controls on
  Windows and Linux. All nine native captures were released, and all
  six successful block registrations were stopped and acknowledged.
  All created delegates were released (22 on each portable control,
  23 on macOS).

The GUI runs were headless. No interactive windows, live TCP, stress
or 10.10 reruns were included. Sanitizer claims apply to instrumented
probes only. Windows used counters and the Mac ran without LeakSanitizer.
System libcurl allocator internals were outside the counters. No result
establishes cleanup for arbitrary third-party code.
