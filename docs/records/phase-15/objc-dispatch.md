# Phase 15.2F.B — Typed Objective-C dispatch

> **Historical record.** See the [package guide](../../language/native-packages.md#private-typed-dispatch-trial)
> and [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for current support. The [three-host evidence](objc-dispatch.json)
> records the direct call sites, native and Meo output, fault exits,
> import checks and preserved product hashes.

## Scope and actual calls

The [author library](../../../scripts/objc/dispatch.m) implements six
fixed prototypes without a method-specific C function. The package
chooses the reviewed class, receiver kind and selector in a
[private table](../../../tests/fixtures/objc152fb/trial.c). The
[header](../../../scripts/objc/dispatch.h) contains no fixture or framework
names. Consumers receive a native image, a C header and Meo source. All
Objective-C behavior stays outside the compiler, core runtime and standard
library. The public compiler API, language syntax and ABI are unchanged.

The Mac used the sealed class implementation from the
[15.2F.A reference](../../../tests/fixtures/objc152fa/reference.m).
The harness copied only the implementation and its declarations into the
author build. It compiled the original message expressions separately,
then compared actual results from the [C client](../../../tests/fixtures/objc152fb/client.c)
and [Meo project](../../../tests/fixtures/objc152fb/main.meo) with that
fresh reference. The harness compared the six compiled call sites in LLVM IR with the
independent [baseline](objc-baseline.md) signature expectations.

| Receiver and selector | Fixed prototype after receiver and selector | Encoding | Observed |
| --- | --- | --- | --- |
| `+defaultValue` | `int(void)` | `i16@0:8` | 21 |
| `-value` | `long(void)` | `q16@0:8` | 21, then 41 after mutation |
| `-setValue:` | `void(long)` | `v24@0:8q16` | No value. A separate read verified 41. |
| `-add:to:` | `long long(int, long long)` | `q28@0:8i16q20` | −1 + 43 gave 42 |
| `-matchesNumber:` | `BOOL(long)` | `B24@0:8q16` | 1 and 0, both present |
| `-scale:by:` | `double(float, double)` | `d28@0:8f16d20` | 1.625 × 2 gave 3.25 |

Each direct send uses an explicitly typed function pointer with an `id`
receiver and a real `SEL`, following [Apple's calling convention guidance](https://developer.apple.com/documentation/uikit/managing-functions-and-function-pointers).
This profile is specific to macOS arm64. The class method uses the exact
resolved class. An instance must be live and have that exact class.
Package code checks the signed sum for overflow before calling the fixture.
The C tests include both overflow directions and a valid 64-bit result.

## What prevents an unsafe call

- The six requests are package constants. Admission requires a fixed
  scalar review, class lookup, selector registration, the correct class
  or instance method and a full encoding match. The review must cover
  deployment, source-level types and ownership. Neither a registered
  selector nor a matching encoding proves availability or rules out
  variadics. There is no caller-provided class, signature or selector.
- A failed bind leaves its destination intact. The client tried a missing
  class, missing selector, wrong receiver kind, wrong scalar result,
  wrong argument shape, a variadic, an aggregate, an unreviewed object
  result and deliberately mislabeled object and record returns. Nil,
  wrong-class and wrong-thread receivers failed before dispatch. Old
  entries and the receiver's value remained usable.
- The [native guards](../../../tests/fixtures/objc152fb/guarded.in) are
  generated only for two frozen cases by the test harness. `maybe:`
  compares a nullable +0 result with the live receiver and discards
  it in scope. `checkedValue:` catches an exception and returns −4.
  Success with a present zero, false, absence and failure remain distinct.
  Staged native outputs stay unchanged on direct-call error. The C facade
  returns a separate status and clears result fields on failure.
- Native catches are inside the autorelease pool, so a caught throw
  follows a normal pool exit. [Clang's pool rules](https://clang.llvm.org/docs/AutomaticReferenceCounting.html)
  make this distinction important. Each guarded call also creates a
  counted autoreleased marker. Its deallocation is checked before return
  on success and exception. No new Meo callback or exception path exists.

## Ownership and recovery

The [Meo wrapper](../../../tests/fixtures/objc152fb/trial.meo) prepares a
strong `NativeResource` before calling the typed factory. The native owner
allocates its storage, acquires one private +1 receiver and allocates six
entries. Each entry borrows process-owned class and selector identities.
Entries hold no managed pointer, object retain, implementation address or
compiler state. The owner frees its table, releases its receiver once and
frees itself. Closing the Meo owner twice and throwing past an open owner
both left zero balances.

The test injected owner allocation failure, partial receiver construction
on the Mac, table allocation failure, a missing fourth selector and missing
class. It checked cleanup after each failure, reopened successfully,
initialized twice and exercised two owners with independent state. A single
worker attempted access and close on the wrong thread. The owner thread
joined it, confirmed the receiver was unchanged and performed final release.
The [allocation probe](../../../tests/fixtures/objc152fb/probe.c)
checks managed live bytes and the native owner, table, object and pending
marker balances even when a fatal allocation failure skips normal return.
No pending registration, callback or worker is required for cleanup.

## Host verification

| Host | Executed reference and provider | Allocation and sanitizer evidence |
| --- | --- | --- |
| Windows x64 | Fixed-width C under bundled Clang 23.1.5 | 10 dispatch sites and 19 badge sites. Explicit ledgers. |
| WSL Linux x64 | Fixed-width C under Ubuntu Clang 21.1.8 | Same counts. ASan, UBSan and LSan on the native clients. |
| Experimental macOS arm64 | Apple Clang 21.0.0 with SDK 27.2 and minimum 11.0 on macOS 27.2.1. Actual Objective-C reference and typed sends. | 10 dispatch sites and 19 sites per original badge provider. ASan, UBSan and explicit native counts. |

All hosts passed the quick tier, distribution check, original badge,
independent baseline and new dispatch tests. Windows and WSL exercised
portable behavior and no Apple imports. Only the Mac executed the Apple
ABI, runtime rejection paths and native exceptions. Its provider imported
the runtime lookup functions and `objc_msgSend`, exported only the six
fixture C functions and kept Foundation and libobjc out of the Meo
application's direct dependencies.

Each native client ran at `-O0` and `-O2`. The [project test](../../../tests/harness/native_objc_dispatch_tests.py)
created a CLI project, performed read-only `check` and LSP analysis
without the provider or Clang, updated the lock and relocated the project.
It ran both locked offline build modes, the published binaries and release
`meo run`. Every client printed `21 21 41 42 1 0 3.25 1 0 -4 0 0`, one
value per line. Replacing the library with a wrong-architecture image
failed both builds, preserved previous products and left staging empty.
The old program ran and each repaired build passed. Each allocation
injection failed at the requested site and continued refusing allocations
through shutdown. All exits had zero live tracked bytes and no outstanding
fixture resources.

During verification the Windows header needed plain consumer declarations
for use with the import library. The test uses `addapp` to match the
existing LSP helper. On the Mac, `meo run` can report replacement of a
temporary executable's signature. The harness accepts only that specific
single signing line with successful exit and exact program output.

## Reproduce and limits

Use the [installation guide](../../guides/installation.md) and run one
host at a time. Add `--sanitize` to the last three commands on POSIX.
The new test builds its own reference and can run independently.

```text
python -B scripts/distribution.py --verify <install> --source-root .
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B tests/harness/native_objc_project_tests.py --compiler <meo> --report <out>/badge.json
python -B tests/harness/native_objc_baseline.py --compiler <meo> --report <out>/abi.json
python -B tests/harness/native_objc_dispatch_tests.py --compiler <meo> --report <out>/dispatch.json
```

The native owner and the reviewed method definitions must remain valid
through the last call. Dynamic replacement, forwarding, swizzling,
untrusted runtime input and arbitrary classes are outside this trial.
The [remaining selector decisions](objc-baseline.md#selector-decisions)
still apply. Byte spans, aggregate returns, nullable object handling,
throwing calls and retained results need native adapters or further
review. The two guard cases expose only values. Header-driven generation
is 15.2F.C. Escaping Objective-C results remain disabled until 15.2F.D.
No interactive, GPU, stress or live TCP checks ran. The lifecycle counts
do not enumerate private framework allocations.
