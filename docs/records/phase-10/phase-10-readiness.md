# Phase 10.4 source declarations for native readiness

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Decision approved by the project owner under [section 17](../../history/legacy-roadmap.md#17-open-issues-and-approval-gates).**
The [10.5 implementation](phase-10-readiness-implementation.md) accepts the following module-level form. The contextual words
introduce no global reserved names. Keep manifest-only packages and existing
callers compatible. The earlier 10.3 compiler used for the experiment below accepts metadata only.

```meo
extern "C" readiness {
    provider signal_provider;
    owner Signal;
    open Signal empty() signal_empty;
    openWait Signal waitFor(int64, bool, string) signal_create;
    query Signal value signal_value;
    close Signal close;
}
```

The block declares the public owner and operations. The provider and step
symbols are private C bindings. The package still supplies the Meo exception
and checked [error adapter](../../language/native-packages.md#package-error-adapters-r4).
The manifest selects C inputs, dependencies and targets. Ordinary packages
have the same capabilities as installed ones.

## 10.4.1 Signature mapping

Recognize the context only at a module declaration beginning with
`extern "C" readiness {`. Retain ordinary extern parsing elsewhere. Parse
the same clauses as [the current metadata reader](../../../compiler/src/core/compiler_modules.c#L501).
One provider precedes the owner declarations and operations. Each clause
ends in a semicolon. Closing the block requires no trailing semicolon.
The table uses O for an owner, R for a result owner, f for the source name,
step for a C symbol and D for an optional final positional int64 timeout
in milliseconds. These letters and brackets are explanatory notation.

| Clause | Existing source call and result | Can suspend |
| --- | --- | --- |
| open O f step | f(string, int64) creates O | No |
| openWait O f step | f(string, int64[, D]) creates O | Yes |
| derive O f R step | O.f([D]) creates independent R | Yes |
| query O f step | O.f() returns int64 | No |
| close O f | O.f() returns void through the provider release slot | No |
| read O f step | O.f(NativeBuffer, int64 offset, int64 length[, D]) returns int64. Writable destination | Yes |
| write O f step | O.f(const NativeBuffer, int64 offset, int64 length[, D]) returns int64. Read-only source | Yes |

Only open and openWait may put a positional type list immediately after f.
Omitting the list preserves legacy text, size and number fields. Explicit
`()` passes NULL and count zero. An explicit list accepts any order of
int64, bool and string. Pass tagged [arguments](../../language/native-packages.md#typed-opening-factories-99)
even when the types match the legacy pair. A counted string can contain
zero bytes. The optional openWait timeout follows the declared parameters
and never enters the argument array. For a final declared int64, bind it
before considering an additional timeout. Preserve positional calls and
reject extra, missing or incorrectly typed arguments.

The [TCP mapping](phase-10-native-audit.md#1013-tcp-trace) keeps both owners,
all eight operations and their C symbols unchanged. The seven shapes above
cover two separate close declarations. Keep the current nonblocking
`MeoReadyResult step(MeoReadyCall *)` and `MeoReadyProvider` contracts.
No new C ABI, public raw pointer or privilege for a package name is needed.

## 10.4.2 Executable V1 experiment

Compare [the original provider](../../../tests/fixtures/ready_signal.h) and
[caller](../../../tests/fixtures/ready_signal.meo) with the
[V1 wrapper](../../../tests/fixtures/ready_v1.meo),
[private C adapter](../../../tests/fixtures/ready_v1.h) and
[scalar caller](../../../tests/fixtures/ready_v1_app.meo).
The harness removes the readiness key for the second compilation. Both use
one staged compiler, a single-isolate test provider and one live handle at
a time. The prototype uses static native state solely to check lifetimes.

- Ordinary [interop](../../language/io-and-native.md) provides a checked acquisition and
  drop pair, a borrowed counted view and a synchronous prepare step.
  A strong local registers via waitReady. The zero-ID withdrawal must finish
  access before return. An internal typed transfer moves the result into
  the wrapper, which reads the value and closes it. An empty call relies on
  scope cleanup. Follow [native results](../../language/native-results.md) on all exits.
- Both print 9, then argument markers 1, 2, 3, result 42, partial failure 5,
  timeout 4, cancellation cleanup and final 9. A wake during registration,
  failure after acquisition and cancellation before notification exercise
  the cleanup path. Both abort on unbalanced release or registration.
- The V1 wrapper returns an integer. It closes the resource before the
  caller can use it. Its explicit deadline argument lacks the manifest
  operation's optional timeout. A class could wrap a resource but would
  bring ordinary class identity and storage rules. A private typed transfer
  alone cannot declare a new public, module-specific direct-only owner.
  An ordinary extern call also lacks the shared phase protocol, derived
  owner relation, per-retry argument reconstruction, transfer direction and
  deferred release semantics. A package could hand-code parts of these
  rules. V1 cannot require them for arbitrary wrappers while retaining the
  current callers. Keep the successful local wait API for its own uses.

## 10.4.3 Alternatives and integration

| Option | Diagnostics and tooling | ABI, cost and third-party use |
| --- | --- | --- |
| Existing declarations and manifest | Working signature checks. Source-only tools must consult the manifest to find owners and methods. | Existing ABI and performance baseline. Renamed transport already works. Remains supported. |
| Ordinary V1 wrapper | Source navigation and ordinary type checks work. Atomic diagnostics can point to a nested unsafe call. | Uses existing interop. More wrapper code and a different public result in the experiment. Useful for scoped state. |
| Approved source block | Give declarations file and token spans for lookup, diagnostics, completion and navigation. Derive effects from shapes. | Reuse the existing checked model, scheduler and ABI for all packages. Parse cost and C parity must be measured in 10.5. |

Resolve names in the declaring module across all source units before
binding callers. Preserve alias identity, visibility, existing C symbol
rules and isolation of renamed packages. Normalize either input to one
checked description containing module, provider, owners, operation shape,
receiver, result, parameter mode and types, step symbol and source origin.
Keep selection lazy. A module has one authoritative provider declaration.
Reject duplicate blocks, duplicate owners, conflicting factories, duplicate
methods on one receiver and simultaneous metadata and source definitions.
Point to the conflicting declaration and identify the first origin. Never
silently prefer an input. Preserve compatible sharing across *different*
modules under the [provider rules](../../language/native-packages.md#package-readiness-declarations).

## 10.4.4 Ownership and effects

- Require an exact module-qualified owner and a direct strong local
  initialized by its factory or a compatible derive call. The source owner
  remains independent of the derived owner. Reject copies, reassignment
  from an owner, weak observation, fields, containers, captures, ordinary
  parameters and returns, and indirect construction via a callable.
- Apply the same checks after inference and generic substitution. Reject
  any instantiation storing, passing or returning a readiness owner. Never
  erase its module identity or treat it as an ordinary scalar or class.
- Propagate possible suspension through helpers, callbacks, dispatch and
  specializations. Reject waits in atomic blocks, mandatory cleanup and
  other restricted contexts, including a wait reached through an argument.
  Zero timeout and immediate completion do not change the static effect.
  Keep synchronous operations subject to existing independent atomic and
  cleanup checks. See [ownership](../../language/ownership.md) and [syntax](../../language/syntax.md).

## 10.4.5 Registration and release

1. Evaluate operands once left to right. A throwing operand stops evaluation.
   Retain managed values, validate receiver identity and isolate and install
   the fresh owner guard with its invalid sentinel before acquisition.
   Invalid timeouts below -1 fail before the first step. Omitted or -1
   means no deadline. Zero permits an immediate attempt. Compute one
   absolute deadline for all waits, retries and partial writes.
2. Run phase zero synchronously. Rebuild borrowed arguments for each step.
   Never save pointers to views, arguments or buffers in a reactor.
   Before acquisition failure leaves the sentinel, with nothing to release.
   Every acquired handle must be recorded in created even on error. Guard
   that handle through failure, timeout or cancellation until committed.
3. Interest requests a watch. Check single-watch ownership and admission,
   reserve an operation ID, install unwind cleanup and arm. Mark partial
   registration so a failed arm still disarms. Publish IDs outside the
   scheduler lock. [Wait registration](../../../runtime/async/async_operation_runtime.h#L816)
   checks completion under the lock before parking. A wake during arm
   therefore survives. Ignore stale IDs. Notification alone publishes no result.
4. Ordinary wakeups withdraw the registration before retry. An opening
   step requesting arm first receives phase one immediately while registered.
   If still pending, retain that watch through the phase-two completion step.
   Revalidate transfer bounds and liveness on each retry. Reject negative
   offsets, nonpositive lengths and ranges outside the current buffer.
   Commit a successful read prefix once. A write can continue after positive
   progress only. Advance the offset and never replay accepted bytes.
5. Cancellation or expiry revokes delivery. Serialize with completion
   through the existing scheduler and honor its winning outcome. Disarm
   synchronously, abandon the ID and retain leases, charges and storage
   until final access ends. Close invalidates the owner immediately.
   A live watch takes over the handle and wakes the waiter. Unwatch
   disarms before physical release. Repeated close is harmless.
6. Report explicit release failure once with the handle consumed.
   Mandatory and deferred failures go through the existing secondary
   diagnostic path. Preserve the primary exception or cancellation.
   Drain each provider once and join its workers. See the
   [runtime](../../../runtime/async/readiness_runtime.h#L295) and
   [lifetime rules](../../language/native-packages.md#1024-ownership-and-failure-protocol).

## 10.4.6 Examples and diagnostic locations

Existing accepted caller, valid under both declaration paths since 10.5.

```meo
module app;
import std.signal as sig;
void main() {
    sig.Signal s_a = sig.waitFor(42, true, "abc", 5000);
    int64 v_value = s_a.value();
    s_a.close();
}
```

Replace the body with one row below. The [design probe](../../../tests/harness/check_ready_design.py)
checks the line, diagnostic substring and preservation of the prior emitted C.

| Rejected line 4 of main.meo | Revision 46 diagnostic |
| --- | --- |
| `sig.Signal s_a = sig.waitFor(42, 42, "abc", 5000);` | expected bool, got int64 |
| `sig.Signal s_a = sig.waitFor(42, true, "abc", false);` | expected int64, got bool |
| `sig.waitFor(42, true, "abc", 5000);` | waitFor requires a strong Signal local initializer |
| `sig.Signal s_a = sig.empty(); sig.Signal s_b = s_a;` | Signal requires a direct factory initializer |
| `sig.Signal w_a = sig.empty();` | Signal is currently supported only as a strong local |
| `atomic { sig.Signal s_a = sig.waitFor(42, true, "abc", 5000); }` | waitFor is not allowed in atomic blocks |

The V1 scalar alternative rejects a wrong bool, an atomic call and a
missing fourth argument at line 4. The latter reports too few arguments.
For the proposed block above, an unknown owner in query should point to the
owner on line 6, an unsupported parameter to its token on line 5 and a
duplicate owner to its second declaration. These are acceptance criteria
for 10.5. The [source fixture](../../../tests/fixtures/ready_source.meo) adds a module header before the block, shifting its line numbers by one.

### Three-host evidence

Use the [revision 46 installations](phase-10-unicode.md#1035-packaging-and-rollback)
with `--compiler` and `--cc`. Run `tests/harness/check_ready_design.py`,
`tests/harness/check_ready_factory.py`, `tests/fixtures/package_independence_tests.py --readiness-only`
and `tests/harness/run_runtime_cases.py --scratch DIR --async-audit --test-case tcp tcp_async tcp_flow`.
All passed. Measurements below are emitted C bytes and median fresh-process
emission milliseconds after one warmup and five samples per variant.
They include temporary paths and host load. They compare different caller
programs and provide no speed estimate for the proposed parser.

| Host | Manifest bytes / ms | V1 bytes / ms | tcp / tcp_async / tcp_flow positions per mode |
| --- | --- | --- | --- |
| Windows x64 | 370968 / 52.693 | 382617 / 56.194 | 94 / 122 / 189 |
| Linux WSL x64 | 369112 / 9.153 | 380181 / 9.915 | 94 / 122 / 194 |
| macOS ARM64 | 372440 / 6.797 | 384549 / 7.565 | 96 / 122 / 245 |

On each host the manifest exercised 100 allocation positions and the
prototype 113, each singly and persistently with runtime validation.
The providers required zero live handles and registrations at drain.
The ordinary package test changed and restored a callback with one
compiler. Windows used allocation ledgers and fixture counters. WSL and
macOS also passed the design probe with `--sanitize` (ASan and UBSan),
with leak detection enabled on WSL. Separate macOS `--leaks` runs
reported zero leaked bytes for both programs. Context switching has
limited ASan support. These probes use no actual OS signal handles.
The full race, release-error and negative source matrix belongs to 10.5.

All installations remain unchanged. The harness stages disposable copies.
Rollback requires only selecting the existing revision 46 pair. Approval
covers the block shown above and compatibility path. It does not authorize
new generic owner storage, changed caller syntax or removal of manifests.
