# Phase 15.2F.E — Inherited dispatch and native delegates

> **Historical record.** See the [author guide](../../language/native-packages.md#bind-an-inherited-method-or-native-delegate)
> for the current contract. The [three-host reports](objc-delegates.json)
> include source and product hashes, compiler profiles and resource counts.

## What was generated

The [fixture header](../../../tests/fixtures/objc152fe/panel.h) declares
a base class and two sealed subclasses. The [author review](../../../tests/fixtures/objc152fe/config.json)
selects one superclass and one delegate relationship for each owner.
The [generator](../../../scripts/objc/delegates.py) creates two private
native delegate classes. The 16 bindings cover ten fixed scalar instance
calls, two fresh factories and four registration or removal adapters.
The matched releases use the same removal path. Both subclasses share
the inherited property and its accessors. No handwritten Objective-C
bridge per selector or change to the compiler, standard library, runtime,
manifest, Meo ownership rules or public ABI was needed.

The [Apple provider](../../../tests/fixtures/objc152fe/panel.m) includes
independent listener implementations and direct reference calls. The
[portable C provider](../../../tests/fixtures/objc152fe/control.c)
supplies a control for lifecycle behavior. Its direct path shares the
portable listener helpers. Only the Mac ran Objective-C inheritance,
protocol metadata lookup, zeroing weak storage and exception handling.

| Check | Observed result |
| --- | --- |
| Inherited property | Set the value to 7 through a typed subclass handle and read 7. |
| Dynamic dispatch | The weak provider's override calls its superclass and returns 17 for input 7. The retained provider inherits 7. |
| Required notification | The active delegate observes argument 7. A missing required implementation fails validation before native registration. |
| Absent optional method | The provider checks availability and returns its absent sentinel of -20 without invoking the method. |
| Present optional method | The active native delegate returns the reviewed constant 42 synchronously. |
| Created application | Release and debug consumers print 7, 17, -20, 42 and a final balance of 0. |

Clang's JSON method nodes omit the protocol requirement marker.
The inventory checks literal gaps between two AST declarations and
rejects an ambiguous layout. At registration the [runtime checks](../../../scripts/objc/delegates.h)
compare the protocol descriptions with the concrete implementations.
The first Mac run exposed a missed case where an implementation
inherited conformance. The corrected check walks the superclass chain
to find adoption and still checks each selector on the actual class.

The [test harness](../../../tests/harness/native_objc_delegate_tests.py)
rejects ten invalid review, configuration and header cases. These
include an altered retention contract, incomplete attach and detach
selection, missing required declaration, unsupported optional result,
incompatible override and incorrect superclass. It verifies source map
entries and keeps the previous publication. A separate Meo compile
rejects the wrong typed owner and preserves the previous C output.
Apple tests also reject an unrelated runtime instance, a mismatched
method encoding and an observer that claims conformance without
implementing its required selector.

## Registration lifetime

1. A closed typed resource and a native box are prepared before acquiring
   the provider. An active box owns its listener. Listeners hold copied
   values and no pointer to the owner, provider or Meo heap.
2. The candidate is inactive during attachment. A construction failure
   never reaches the provider. A rejected or throwing attachment leaves
   no new registration. The previous listener stays usable.
3. After successful attachment, revoke the previous delegate, remove its
   subscription synchronously and release the box's old reference.
   Only then activate the candidate. The retained provider takes an
   additional reference while registered and releases it on removal.
   The weak provider relies on the box. On Apple the slots use
   `__weak` with manual reference counting and `-fobjc-weak`.
4. An explicitly queued native call owns a separate reference. Reusing
   a slot cannot redirect the old call to a different object. The old
   delegate ignores the call and the queue releases its reference.
   The test repeats this after the whole owner has been replaced.
5. Explicit removal is idempotent. Owner close, replacement, return,
   throw, cancellation and fatal unwind use the same allocation-free
   revocation and removal protocol. The provider retires its oldest
   subscription without a weak load during mandatory cleanup.

The [direct C caller](../../../tests/fixtures/objc152fe/client.c)
compares the reference and generated paths over three successive
registrations for each provider. Each path creates and retires two
providers and six delegates, delivers six active notifications, and
suppresses six attachment callbacks, six removal callbacks and two
queued calls. Each sees three present and three absent optional
selectors. There are no outstanding observers, provider references,
pending calls, native boxes or pools after either path.

## Verification

Run the suites serially against each isolated installation. Add
`--sanitize` to the four Objective-C harnesses on POSIX.

```text
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B tests/harness/native_objc_project_tests.py --compiler <meo> --report <out>/badge.json
python -B tests/harness/native_objc_binding_tests.py --compiler <meo> --report <out>/bindings.json
python -B tests/harness/native_objc_ownership_tests.py --compiler <meo> --report <out>/owners.json
python -B tests/harness/native_objc_delegate_tests.py --compiler <meo> --report <out>/delegates.json
```

| Host | Provider creation / destruction | Delegate creation / deallocation | Native instrumentation |
| --- | ---: | ---: | --- |
| Windows x64 | 10 / 10 | 22 / 22 | Portable C control and counters |
| WSL Linux x64 | 10 / 10 | 22 / 22 | Portable control with ASan, UBSan and LSan |
| Experimental macOS arm64 | 10 / 10 | 23 / 23 | Apple SDK 27.2 with ASan and UBSan |

The totals include the reference, generated path, failure injection,
repeat removal and late calls after slot reuse. The extra Apple
delegate tests a native exception during attachment. The prior listener
continues to answer. The C and Apple fixtures count an attachment
attempt separately from construction. Owner preparation, publication,
listener allocation and provider refusal fail independently.

The [Meo probe](../../../tests/fixtures/objc152fe/probe.meo) exercises
transfer, explicit removal, automatic close and exception unwinding.
The normal run creates and destroys four providers and six delegates.
Each of eight managed allocation failures per host leaves zero live
tracked bytes and balanced native state while subsequent allocations
continue to fail. Cancellation and fatal closed-owner access each
detach one active observer and preserve the original outcome.
The [created consumer](../../../tests/fixtures/objc152fe/main.meo)
passed read-only checks and LSP diagnostics without the provider,
offline release and debug builds, `meo run`, incompatible library
rollback and repair.

All three installations passed distribution verification, the quick
tier and the original badge, scalar binding and object ownership
regressions. The POSIX installations also passed bundled Clang checks
without system Clang on PATH. The native sanitizer checks use a
separate instrumented build. Windows used allocation accounting and
native counters. Apple LeakSanitizer was disabled.

This verifies the selected providers and signatures. Nonthrowing detach,
no remaining provider access after failed registration and independent
retention of queued work remain obligations of the reviewed library.
There is no foreign-thread delivery, managed callback, general protocol
hierarchy, UI session or asynchronous detach in this milestone.
