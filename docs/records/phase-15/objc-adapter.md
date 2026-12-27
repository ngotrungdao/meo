# Phase 15.2F — Objective-C behind a C interface

> **Historical record.** See the [package guide](../../language/native-packages.md#objective-c-behind-a-c-interface)
> and [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for current instructions. The [test results](objc-adapter.json) include
> native library and compiler hashes, output, diagnostics and rollback hashes.

## Delivery and behavior

The [badge example](../../../tests/fixtures/objc152f/badge.meo) presents
a synchronous Meo operation. It sets a badge value to 7, copies the badge,
closes the original and reads the copy. The [C interface](../../../tests/fixtures/objc152f/badge.h)
contains no Apple types. The [common implementation](../../../tests/fixtures/objc152f/badge.c)
owns the handles and the entry-thread registration list. An author links
either [the Objective-C implementation](../../../tests/fixtures/objc152f/apple.m)
or [the portable C control](../../../tests/fixtures/objc152f/control.c).
No compiler, runtime, standard library, language or manifest change was needed.

The Mac ran macOS 27.2.1 arm64 with Apple Clang 21.0.0 and SDK 27.2.
The adapter's minimum load command was 11.0. Execution on older versions
was not tested. The install name was `@loader_path/libbadge.dylib`.
The Objective-C image linked Foundation, CoreFoundation, libobjc and
libSystem. The C control linked libSystem. The Meo application referenced
the adapter with no direct Foundation import. Only the author compiled `.m`
source. The application needs the matching dylib beside its executable.

The checked test build exported ten C operations and two test hooks.
The separate sample build omitted `BADGE_TESTING`. Its ten C symbols
included neither the fault control nor the counter accessor. A fresh
consumer unpacked the four-file package, created a CLI application, built
offline in release and debug and printed `7` in both modes and via `meo run`.

## Ownership and failure contract

| Resource | Acquisition and use | Final release |
| --- | --- | --- |
| Meo owner | `new NativeResource` prepares one owner before each create or copy. A null factory result leaves it closed. A source borrow expires at call return. | Close invalidates the owner. Repeating close on that owner does no work. Return, exception and fatal cleanup release any remaining owner. A C caller clears its slot and must never reuse a consumed pointer. |
| Native badge | A zeroed C allocation owns a retained Objective-C instance or an independent C payload. Construction transfers the retain before the next fallible action. | Partial construction and ordinary close use the same reverse cleanup. After detachment the byte view is cleared, ARC consumes the retain and C frees the handle. The class counts its own deallocation. |
| Label and copy | Foundation copies borrowed bytes into immutable data inside the pool. The instance owns that data. Copy reads the source only during the call. No managed address enters the payload. | The private byte view expires with its own payload. Mutating the original C string and closing the source left the copied bytes readable. |
| Registration | One monotonically assigned ticket names a live owner. A native block captures only a non-owning C pointer. It never enters Meo. Dispatch completes on the entry thread before return. | Cancel or close unlinks the registration and clears the block before release. The list owns no badge. No delegate, pending queue or background operation needs draining. A revoked ticket cannot reach a replacement. |
| Thread and errors | The Mac verifies the main thread. The control binds the entry thread before a worker starts. A joined worker tried creation, copy, use, notification, cancellation and teardown. | Wrong-thread access fails before touching the owner. A refused close leaves ownership with the entry thread. Its release has no allocation, pool creation, user callback or task posting. |

The adapter catches Objective-C exceptions inside its scoped pools before
returning to C. Errors use negative results for invalid input, allocation,
registration, exception, wrong thread, cancellation, stale tickets and
exhausted counters. A failed factory returns null and records the error
on that thread. An injected exception after block attachment exercised
real Objective-C unwinding. The control returned the equivalent code.
Other probes failed before allocation, after retaining the payload and
during registration. Failed copy left the source usable.

## Host evidence

| Host | Provider | C and Meo outputs | Managed allocation sites | Additional instrumentation |
| --- | --- | --- | ---: | --- |
| Windows x64 | C DLL | matched | 19 | Runtime and native counters |
| WSL Linux x64 | C shared object | matched | 19 | ASan, UBSan, LSan |
| Experimental macOS arm64 | C dylib | matched | 19 | ASan, UBSan |
| Experimental macOS arm64 | Objective-C dylib | matched | 19 | ASan, UBSan, independent deallocation counter |

Each normal client reported snapshot `7`, check result `0`, eight native
handle allocations and eight frees, eight payload creations and eight
destructions, seven registrations and seven detachments, one delivered
event and zero active deliveries. Counts include deliberately failed
construction. The [C caller](../../../tests/fixtures/objc152f/client.c)
tested entry-thread enforcement and input mutation. The [Meo checks](../../../tests/fixtures/objc152f/checks.meo)
tested unwinding a live owner through a Meo exception. Both tested
duplicate close, cancellation, a stale ticket and repair.

The [runtime probe](../../../tests/fixtures/objc152f/probe.c) combined
Meo's allocation ledger with the provider counters. It failed allocation
at each observed site and continued failing subsequent allocations in
that invocation. Each exit checked zero live tracked bytes, balanced native
owners, objects and registrations, and zero active deliveries. Sanitizers
covered the POSIX native clients. The Mac used explicit lifecycle counts
with ASan and UBSan. These checks cannot enumerate every internal OS or
Foundation allocation.

Each host passed the quick tier and distribution check. The [project test](../../../tests/harness/native_objc_project_tests.py)
ran `check` and LSP without the native provider or Clang, compared the
project snapshot, created a lock, relocated the consumer and built with
`--locked --offline`. Each release and debug run rejected a missing
provider and an image with the wrong machine field, preserved all prior
product hashes, reran the old program and built successfully after repair.
Staging was empty after each rejection and repair.

The older Linux distribution unconditionally passed a linker option during
header validation and failed the quick tier. Packaging the current launcher
and extracting a fresh installation resolved it. The Windows harness now
checks analysis before creating the lock and records the specific library
diagnostic. No final targeted suite failed. Windows and Linux ran the C
control only. No interactive GUI, stress, live TCP or Swift tests ran.

## Reproduce and roll back

Use the [installation guide](../../guides/installation.md). Run one host
at a time. Apple developer tools are needed only to author and inspect the
Mac fixture. Add `--sanitize` to the final command on the two POSIX hosts.

```text
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B scripts/distribution.py --verify <install> --source-root .
python -B tests/harness/native_objc_project_tests.py --compiler <meo> --report <out>/badge.json
```

Restore the previous wrapper, manifest, header and dylib as a unit. Restore
the matching runtime copy beside each previously published executable too.
Validate the lock and test the old image before retiring the new version.
