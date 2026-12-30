# Phase 31 — Ownership and memory safety hardening

> **Status:** complete · **Authority:** implementation record · **Owner:** language and compiler

The [V1 rule hierarchy](docs/language/specification.md#which-rule-governs)
and [roadmap](docs/roadmap.md#phase-31--ownership-and-memory-safety-hardening)
govern this work. Strong roots remain scoped, embedded children remain
with the parent and weak observations never extend lifetime. The prefixes
`v_`, `s_`, `w_` and `e_`, native ABI and standard library revision 70 stay unchanged.

## What changed

- Scoped buffer conflicts are checked in either argument order.
- The compiler rejects more weak and callable returns that can only
  refer to departing owners. This includes both examples below.
- Constructors enforce the existing V1 restrictions, including calls
  through helpers. Scheduling stays deferred through base construction,
  field initialization and the constructor body.
- New offline projects measure cancellation, replacement, native release,
  isolate shutdown and channel copies. Two older async fixtures now
  exercise their intended paths.

Binding expiry, withdrawal of delivery, native completion and physical
release can occur at different times. The tests count these events
separately. A zero allocation balance only describes the tracked run.
An arbitrary C provider can still allocate memory outside that accounting.

## 31.1 Native buffer arguments

**Completed in the working tree.** [Buffer argument validation](compiler/src/sema/sema.c)
compares earlier accesses to the same backing storage in either order.
When either argument is scoped, a writer conflicts with another access.
Shared scoped reads and distinct buffers remain legal. Calls using only
direct owners at an unsafe C boundary retain the existing native contract.
Windows x64 and WSL Linux x64 passed the 42-case scoped-buffer project
regressions, including both argument orders and executable rollback.

The [project regression](tests/harness/phase30_4.py) compiles each call
separately so the first rejection cannot mask the second.

```meo
extern "C" void pair(nativebuffer v_a, nativebuffer v_b);
void main() {
    NativeBuffer s_data = new NativeBuffer(100);
    NativeBuffer w_data = s_data;
    unsafe {
        pair(s_data, w_data); // Rejected
        pair(w_data, s_data); // Rejected since 31.1
    }
}
```

**Where the guarantee ends.** [Unsafe operations](docs/language/io-and-native.md#unsafe-responsibilities)
require lexical permission. The [parser](compiler/src/frontend/parser_expressions.c)
starts a fresh unsafe scope for a closure, task or isolate. The
[native regression](tests/harness/phase30_3.py) checks that the enclosing
block grants no permission to those bodies and that final, owner, read-only
and bounds checks still apply. The provider remains responsible for the
actual address range, constness, call lifetime and matching release. A
raw address held across a yield has no managed lifetime guarantee.
Keep scoped buffer access synchronous. Verify typed adapters separately
from ordinary Meo forwarding and C export copies.

## 31.2 Native worker lifetime

**Existing evidence.** [Closing a resource](docs/language/ownership.md#outstanding-asynchronous-operations)
immediately invalidates that generation and its views. Cancelling a task
withdraws delivery. The worker may still need its staging area and native
handle. The [operation runtime](runtime/async/async_operation_runtime/00_meo_async_operation_runtime.inc)
retires that access before deferred release. A provider that never reports
completion can delay shutdown indefinitely.

The [field fixture](tests/fixtures/phase28d/lifetime.meo) changes a generation
during argument evaluation, reopens an active field, removes its parent and
cancels a task. It checks lost delivery (`-3`), unchanged destination bytes
and ten releases. The [offline TLS test](tests/harness/phase30_7.py) holds
an operation across reconnect with cleanup budgets 10,000 and zero.
With zero budget, user `finally` work can be skipped. A disconnected session
may still own the old handle until close, reconnect or destruction. The
test checks two releases and zero pending operations after drain.

**Verification.** The [worker suite](tests/harness/phase31_workers.py)
runs the field project with both budgets. Each run checks ten releases,
an expired owner and zero pending operations. With budget zero, the
user cleanup marker is absent but mandatory release still runs.

The [two-resource retry](tests/fixtures/phase31/submission.meo) forces
one [worker creation failure](tests/fixtures/allocation_probe.c). It
checks the [submission error](docs/language/async-runtime.md#package-operations-789)
`-5`, zero provider starts, unchanged primary bytes and all six error
bytes. A retry uses both leases, starts exactly once and delivers the
new byte. Two acquisitions have two releases. This test uses a local
provider and a one-shot failure hook confined to the test build.

## 31.3 Weak receivers across suspension

The [weak access rule](docs/language/ownership.md#32-weak-access-and-revalidation)
protects the identity selected before argument evaluation. The
[method lowering](compiler/src/lowering/emit_c_methods.c) holds a temporary
weak handle and checks it before dispatch. Optional indexed writes check
again between the key and the right side. [Stored calls](compiler/src/lowering/emit_c_callable.c)
distinguish eager invocation from `?.()`. The [callable](tests/fixtures/phase30_9.meo)
and [index](tests/fixtures/indexed_expiry.meo) examples cover synchronous
expiry. A check before a yield cannot establish liveness after it.

The [receiver project](tests/fixtures/phase31/receivers.meo) replaces an
embedded target while an argument, key or assigned value yields. It
checks skipped arguments on an absent optional target, completed effects
on expiry, eager stored calls and the replacement's unchanged state.
A method also resumes after its own receiver expires. The tracked run
covers cleanup of temporary strings and handles.

### Repaired async cleanup fixtures

1. [Captured values during unwind](tests/fixtures/task_capture_unwind.meo)
   now initializes mutable locals from the read-only captures before
   entering the task's `try`. The catch and finalizer see those locals.
   The [capture rejection cases](tests/harness/phase30_9.py) still apply.
2. [Independent cleanup budgets](tests/fixtures/task_budget_independent.meo)
   records entry into both finalizers with flags. The parent prints the
   markers after cancellation so console calls do not spend the child's
   allowance. At budget four, each cancellation reaches both flags, skips
   the extra assignment and expires the local owner. The harness checks
   both exhaustion warnings and the original output.

## 31.4 Return lifetimes through calls

```meo
class Item {}
weak Item identity(Item w_item) { return w_item; }
weak Item create() {
    Item s_item = new Item();
    Item w_item = s_item;
    return identity(w_item);
}
```

Before this phase, the caller received an expired handle. The
[direct return check](compiler/src/sema/sema_flow.c) already followed
local aliases, casts and owned children. The new
[return analysis](compiler/src/sema/sema_lifetimes.c) uses declaration
identities recorded during [discovery](compiler/src/sema/sema_specialization.c).
After specialization and dispatch resolution it summarizes which
parameters or receiver can supply a result. Calls substitute the actual
arguments, including named arguments, into that summary.

`identity` remains legal. The return in `create` now reports
`cannot return a weak reference whose owner expires on return`.
A bound callable with the same lifetime receives the corresponding
callable diagnostic. Forwarding chains, known callable targets, branches,
virtual implementations and specialized generic calls all participate.

Every possible result at the return site must depend on a local owner.
Unknown callees, unresolved cycles, mixed lifetimes and unrelated static
storage supply no such proof. Analysis stops following a call chain at
64 frames. Ordinary runtime expiry still applies whenever proof is
incomplete. See the [positive controls](tests/fixtures/phase31_lifetimes.meo)
and [diagnostic matrix](tests/harness/phase31_lifetimes.py).

## 31.5 Return lifetimes through collections

```meo
class Item {}
weak Item create() {
    Item s_item = new Item();
    Item w_item = s_item;
    List<weak Item> s_items = new List<weak Item>();
    s_items.add(w_item);
    return s_items[0];
}
```

This return now receives the same source diagnostic. A weak list owns
the slot. The observed item still belongs to its original owner. Replacing
the local target with a caller's weak parameter keeps the return legal.

For a fresh, unaliased local container, the compiler joins possible
origins of inserted elements. It keeps distinct map key and value
origins for lookups and direct iteration returns, including weak set
iteration. It does not infer a particular element from a constant index.
A replacement can combine old and new origins or invalidate the proof.
Removal, exposure through an alias, unknown operations and uncertain
control flow discard facts. A previous read keeps its own origin.
[`swapContents`](docs/language/syntax.md#scoped-list-parameters) accepts
matching value lists only. No new operation on weak lists was added.

## 31.6 Atomic blocks and cancellation

**Decision.** The [construction rule](docs/language/ownership.md#construction-cd)
governs. The former positive control with `yield()` in a base constructor
contradicted V1. The [Phase 30.2 controls](tests/harness/phase30_2.py)
now exercise suspension in caller-side argument evaluation. Those
expressions remain subject to the caller's restrictions. This also
applies to a copy fallback selected by the caller.

[Effect analysis](compiler/src/effects/sema_effects.c) rejects suspension and
isolate creation in constructors, including through helpers, overrides and
callbacks. It tracks isolate creation separately from the native
`atomic_safe` promise so ordinary constructors can still call unmarked C
inside `unsafe`. [Lowering](compiler/src/lowering/emit_c_functions.c)
enters a scheduling guard before base initialization. Normal owner
cleanup restores the previous depth on success and unwind. A new task
can start after construction finishes.

**Existing behavior.** [Atomic blocks](docs/language/concurrency.md#using-atomic-blocks)
suppress task switches within one isolate. They provide neither rollback
nor mutual exclusion with other isolates. Two successful `trySend` calls
can be observed separately. Cancellation checkpoints still run.
The [task runtime](runtime/concurrency/task_runtime/00_meo_task_runtime.inc)
tracks nesting. [Atomic cleanup tests](tests/harness/phase30_3.py) include
implicit native releases on replacement, removal, scope exit and exceptions.
`atomic_safe` is a provider promise that also covers callbacks and releases.
It grants no unsafe permission and guarantees neither prompt completion
nor protection from synchronous reentry.

The [atomic project](tests/harness/phase31_atomic.py) checks nested return,
break, continue, throw, failed construction and self-cancellation. It
distinguishes an owner destroyed inside the block from an outer owner
whose task can run afterward. It covers implicit and explicit base calls,
field initializers, helpers, indirect isolate creation and ordinary
`finally` permissions. The native probe counts 11 releases and tests
allocation failure and retry.

## 31.7 Isolates and native state

**Capture and delivery are different permissions.** The
[type matrix](docs/language/type-capabilities.md#capture-suspension-and-communication)
and [capture checks](compiler/src/sema/sema_capabilities.c) distinguish
same-isolate tasks from child isolates.

| Data | Local async task | Child isolate |
| --- | --- | --- |
| Eligible scalars and strings | Copied | Copied |
| Ordinary weak class observation | May expire while suspended | Rejected |
| Strong owner, scoped buffer, borrowed resource or raw pointer | Rejected as a capture | Rejected as a capture |
| Pointer-free imported C record | Eligible by value | Rejected |
| C record containing a native pointer at any depth | Rejected | Rejected |
| Channel endpoint | Direct capture, no completion result | Direct capture, no completion result |
| Boundary record | Send a snapshot through a channel | Send a snapshot through a channel |

The [project](tests/harness/phase30_6.py) checks separate managed static
lists, repeated awaits, endpoint use and rejected captures. The
[failure](tests/fixtures/isolates.meo) and [cancellation](tests/fixtures/isolate_cancel.meo)
fixtures exercise separate exits. The new [root project](tests/fixtures/phase31/channels/roots.meo)
initializes managed statics in a parent, a successful child, a failing
child and a cancelled branch with a descendant. A native gate keeps
worker access active across cancellation. Parent state stays intact.
The [native ledger](tests/fixtures/phase31/channels/account.c) checks
the five releases, remaining descendants and pending work after drain.

**Native state inventory.** Meo isolates separate managed storage. Native
globals belong to the process. A Meo `atomic` block cannot serialize
access across isolates. The following are existing package obligations.

| Boundary reviewed | Responsibility to preserve |
| --- | --- |
| [SDL](docs/guides/sdl.md#ownership-and-api) and [workbench](docs/guides/phase-28.md#choose-a-pattern) | Serialize display operations on the actual entry thread. Keep SDL and Nuklear there. The database isolate owns its connections and exchanges copied commands and results. |
| [Genann](packages/genann/native/model.c) | Serialize initialization of the shared sigmoid table. Each inference isolate owns its model. |
| [Console](stdlib/console/native/console.h) | The adapter admits one reader and protects its worker pool with native synchronization. |
| [Network reactor](stdlib/net/native/reactor.h) and [Windows reactor](stdlib/net/native/windows/reactor.h) | Account for readiness work and worker shutdown before releasing backend state. |
| [Retained callbacks](docs/language/io-and-native.md#unsafe-responsibilities) | Logical close stops new delivery. Native registration storage survives until the provider finishes admitted invocations and acknowledges once. |

The [native state inventory](docs/guides/phase-31-native.md) records owner,
thread, synchronization, initialization failure and shutdown obligations
for the standard adapters and external bindings. Vendor internals are
outside the audit. No package restrictions changed.

## 31.8 Channel snapshots

**Two different memory bounds apply.** [Channel capacity](docs/language/concurrency.md#using-channels)
limits accepted messages and their charged bytes. Each pending sender
can already hold a deep snapshot outside that queue against the runtime
heap limit. Even a zero-capacity rendezvous can retain pending data.
Applications that need a bound on total message memory must also bound
outstanding producers and message size.

The [channel runtime](runtime/concurrency/channel_runtime/01_meo_channel_runtime.inc)
links existing operations at enqueue. Measure allocation failures during
snapshot construction and delivery, and check queue transitions separately.

| Transition | Required observation |
| --- | --- |
| Cancel before commitment | Unlink the waiter and dispose of its pending storage. No message was accepted on behalf of that send. |
| Cancel after commitment | Preserve an accepted send. A committed delivery cannot return to the queue or be delivered twice. |
| Close with queued data | Drain accepted messages before reporting `Closed`. Only `Received` authorizes access to the same result's value, even for nullable payloads. |
| Destroy the owner | Expire remaining endpoints, retire waiters and release unread payloads. |

The [transition cases](tests/fixtures/phase31/channels/transitions.meo)
check both sides of commitment for senders and receivers, closure,
endpoint expiry and unread payload destruction. The
[copy project](tests/fixtures/phase31/channels/transfer.meo) uses a
child isolate with a parked sender and receiver while a nested payload
is copied. The [channel suite](tests/harness/phase31_channels.py)
denies allocations once and persistently during both snapshot creation
and delivery. It checks queue contents and waiter retirement, then retries.
It also runs with one and two workers and both cleanup budgets.
The earlier [30.6 sweep](tests/harness/phase30_6.py) remains in the
offline regression suite.

## 31.9 Verification

Use the matching compiler, installed standard library, Clang and
`meo-bind`. Run the [quick tier](tests/harness/run_quick.py), all 15
[Phase 30 groups](tests/harness/phase30_12.py) and all six
[Phase 31 groups](tests/harness/phase31.py) sequentially on Windows x64,
then WSL Linux x64. The [verification guide](docs/guides/verification.md)
lists the prerequisites. Use the installed Linux compiler path on WSL.

```sh
python -B tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/harness/phase30_12.py --compiler dist/meo.exe
python -B tests/harness/phase31.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
python -B scripts/check_docs.py
```

The [published project checks](tests/harness/phase30_rollback.py) compare
the first source diagnostic from `check`, `build` and `build --debug`
and compare both images byte for byte after each rejection. The new
projects also run positive controls in both profiles. The low-level
fixtures account separately for compiler allocations, managed payloads,
native releases, worker completion and queued data.

### Current results

Both builds used standard library revision 70. Windows x64 ran first,
then WSL Linux x64 built from a fresh copy of the working tree.
The complete offline runs passed on both hosts.

| Check | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Quick tier, including CLI, LSP and distribution checks | Passed | Passed |
| Phase 30, including installed packages, final values and rejections | 15 groups passed | 15 groups passed |
| Phase 31, including release and debug rollback | 6 groups passed | 6 groups passed |
| Runtime smoke probes within Phase 31 | 19 passed | 19 passed |
| Architecture and documentation | Passed | Passed |

The projects cover 42 buffer, 27 return lifetime, 34 constructor and
atomic, 20 isolate and channel rejections, plus the direct task capture
rejection. The buffer project is shared with Phase 30. Both examples
above now receive a source diagnostic. Controls exercise caller-owned
results, static roots and legal expiry when a result is uncertain.

At cleanup budgets 10,000 and zero, the direct field provider balanced
10 acquisitions and releases. The failed submission and retry balanced
two. Neither left pending native work. The atomic suite counted 11
releases and exercised 40 allocation sites. Each of four isolate runs
per host balanced five native owners, with no pending work or descendants.
The channel probes observed up to 780 accepted bytes and 780 pending
bytes separately. The samples measure payload charges. The heap limit applies separately.
The copy tests covered 16 snapshot sites and 16 delivery sites, each
denied once and persistently with a successful retry. The tracked runs
ended with zero live bytes.

The first Linux Phase 30 run stopped at package inspection because
the source installation lacked the companion Clang executable.
After staging and [checking the bundled toolchain](tests/harness/check_bundled_toolchain.py),
the isolated inspection test and full 15-group rerun passed. No required
group remains failed or skipped. Linux ASan reported partial
support for `makecontext` and `swapcontext`. Allocation ledgers and
native counters supply independent evidence. macOS was outside this
two-host run. Stress tests, live TCP and the 10.10 rerun were excluded
under the working guide.

### Evidence from the post-Phase 30 review

The review used the Windows x64 installation and then a fresh WSL Linux
x64 build from the working tree at `bfd46000` plus the existing 31.1
changes. Both used standard library revision 70. The results below apply
to those builds. This review changed only this work order.

| Check | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Selected [offline groups](tests/harness/phase30_12.py) | 9 passed | 9 passed |
| Temporary CLI projects for the two examples in 31.4 and 31.5 | Both accepted, both expired in release and debug | Both accepted, both expired in release and debug |
| Additional [runtime probes](tests/harness/run_runtime_cases.py) | 14 passed, 2 failed | 14 passed, 2 failed |
| Offline TLS cancellation, per budget | 2 opens, 2 releases, 0 pending, 0 live tracked bytes | 2 opens, 2 releases, 0 pending, 0 live tracked bytes |

The offline selection was `--only 30.4 30.2 30.3 30.7 workers 30.6 30.1 30.9 30.5`.
The seven numbered rejection matrices in this selection checked
42, 45, 30, 36, 15, 20 and 12 cases respectively, plus the separate
TLS owner-argument check. [Rollback checks](tests/harness/phase30_rollback.py)
compare the first diagnostic and the bytes of both published images.
The native destruction test balanced nine acquisitions and releases.
The field-worker sweep covered 32 allocation sites, the nested snapshot
sweep 165. Both single and persistent denials were exercised with retry.

At that point both examples printed `true` when the caller tested
`create() == null`. The two failed runtime probes were
`task_capture_unwind` and `task_budget_independent`. The current
[offline runner](tests/harness/phase31.py) includes both, the other
14 original runtime probes and three additional cases for iterators
and static initialization. Smoke mode omits allocation sweeps. The
separate focused harnesses inject allocation failures.
