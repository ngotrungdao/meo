# Phase 15.2F.D — Objective-C object ownership

> **Historical record.** See the [author guide](../../language/native-packages.md#review-objective-c-object-ownership)
> for the current contract and the [host reports](objc-ownership.json)
> for measured counters and artifact hashes.

## What the author approved

The [inspection tool](../../../scripts/objc/inventory.py) and
[owner generator](../../../scripts/objc/ownership.py) use the existing
author review workflow. The [fixture](../../../tests/fixtures/objc152fd/ticket.h)
has two sealed direct subclasses of `NSObject`. Twelve decisions enable
`DemoTicket`. Four exclude `UnknownTicket`. An unannotated return, a
misleading prefix such as `newspaper`, a conflicting copy attribute
and a method-family override cannot authorize a binding. The generator
uses the [Clang ownership conventions](https://clang.llvm.org/docs/AutomaticReferenceCounting.html#retained-return-values)
for method families, initializers and consumed parameters. The provider
uses manual reference counting.

| Operation | Generated route | When ownership ends |
| --- | --- | --- |
| Factory and initializer | Prepare a closed typed output and a private box before dispatch. The initializer consumes its fresh receiver. Publish only a successful non-null result. | Release the actual returned object. A nil result leaves no owner. A replacement initializer retires the original object itself. |
| Retain | Verify the borrowed or autoreleased result and retain explicitly inside the pool. | Each handle discharges one obligation. Other aliases survive until their own close. |
| Copy | Require a new owned result and reject the source identity. | The copy survives source mutation and close. Release a rejected +1 result immediately. |
| Consume | Check class and method before transfer. Use a widened result with a distinct pre-entry rejection code. | Following dispatch the callee consumes on success, error or throw. Retire the box without a second release. |
| Snapshot | Read length and data in one pool. Check representability and nonempty null data before copying. | The borrow ends in the call. The byte owner frees its independent copy. |
| Scalar methods | Use the existing fixed-signature dispatch library on an open typed handle. | The receiver borrow ends on return. No native object escapes as a scalar. |

There are four scalar dispatches, six generated object or transfer
adapters and one generated snapshot adapter covering two selectors.
The generator also supplies the matched object release, byte release
and byte count. No operation needs a handwritten Apple bridge.
The [native fixture](../../../tests/fixtures/objc152fd/ticket.m) implements
the library being wrapped. The [portable backend](../../../tests/fixtures/objc152fd/control.c)
supplies method behavior for the same generated ownership code.
The [private support](../../../scripts/objc/owners.h) contains pool,
exception, receiver and signature checks. No Apple types enter Meo,
the compiler, runtime or standard library.

## Failure and lifetime evidence

The [harness](../../../tests/harness/native_objc_ownership_tests.py)
checks seven invalid reviews or settings and rejects both a weak transfer
and a missing `transfer` while preserving the prior output. The independent
[badge control](../../../tests/harness/native_objc_project_tests.py)
creates a value of 7, copies it, closes the source and reads 7 from the
copy. The [generated project](../../../tests/fixtures/objc152fd/tokens.meo)
also changes the source to 8 before closing it. The copy reports 7,
the retained alias reports 8 and the live balance returns to 0.

The direct [C caller](../../../tests/fixtures/objc152fd/client.c) injects
failure at every observed preparation, acquisition, retain, byte
allocation, publication and transfer checkpoint. An inner temporary
may fail independently without invalidating the outer result. The
test rejects a copy that returns a retained alias and breaks a native
self-cycle explicitly before releasing its last external owner.
On Apple it also throws in a factory, a consuming initializer and a
consuming class method. Exceptions end inside the native boundary.

The [Meo probe](../../../tests/fixtures/objc152fd/probe.meo) keeps
allocation failure active through teardown. A separate set of runs
makes each close consume its owner and report failure. Child 2 closes
before parent 1 on normal return, a caught exception carrying 77,
task cancellation and a fatal attempt to close the parent early.
Explicit close returns -13 once, then null. Moving a byte buffer keeps
its source view usable. Replacing the destination or closing and
reopening it at the same address invalidates its old view. The fatal
view diagnostic survives cleanup. The fixture includes an empty
snapshot, embedded NUL, a missing nonempty pointer and length overflow.

## Verification

Run the suites sequentially with an isolated installation on each host.
Add `--sanitize` to the three Objective-C harnesses on POSIX.

```text
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B tests/harness/native_objc_project_tests.py --compiler <meo> --report <out>/badge.json
python -B tests/harness/native_objc_binding_tests.py --compiler <meo> --report <out>/bindings.json
python -B tests/harness/native_objc_ownership_tests.py --compiler <meo> --report <out>/owners.json
```

| Host | Direct C caller, made / destroyed | Bridge retains / releases / consumes | Ownership pool entries | Native checks |
| --- | ---: | ---: | ---: | --- |
| Windows x64 | 32 / 32 | 6 / 17 / 2 | 37 | Portable C control and counters |
| WSL Linux x64 | 32 / 32 | 6 / 17 / 2 | 37 | Portable C control, ASan, UBSan, LSan |
| Experimental macOS arm64 | 34 / 34 | 6 / 17 / 3 | 41 | Generated Objective-C, Apple SDK 27.2, ASan, UBSan |

These counts describe different events. An initialized object can be
replaced or die without becoming a Meo owner. The native callee releases
a consumed object. Bridge releases also include discarded acquisitions.
The extra Apple cases throw in native code. The pool counter covers
ownership operations, excluding the separate scalar dispatch library.
Only the Mac exercises Objective-C autorelease behavior. The original
Apple test build identified a name collision with the SDK's `audit`
function. The fixture now prefixes its exported test functions.

Each host passed the quick tier and distribution verification. The POSIX
bundled toolchain probe applies to WSL and macOS. All hosts passed the
independent badge and scalar regressions with 19 and 7 managed allocation
failure sites respectively. The new suite covered 27 native checkpoints
and 17 managed allocation failures per host. The successful Meo probe
recorded 13 fixture allocations and 13 deallocations, two explicit
retains, nine bridge releases and two transfers. Every measured exit
returned to zero live tracked bytes and zero live fixture objects,
boxes, pools and buffers. Each project passed offline release and debug
builds, `meo run`, read-only checking and LSP diagnostics without the
provider, failed replacement and repair.

Windows used counters and the Meo allocation probe without sanitizers.
Apple LeakSanitizer was disabled. The POSIX sanitizers instrumented
the separate native client and provider. These results cannot establish
cleanup for arbitrary framework internals. The binding requires a
reviewed nonthrowing release that needs no allocation, no new pool,
no callback and no deferred task. A violating provider, a hidden strong
cycle or native code that retains a borrow can still leak. Reject such
bindings. This milestone adds no general weak promotion, delegate or
callback support.
