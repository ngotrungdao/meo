# Ownership and lifetime

> **Status:** current · **Authority:** normative language design · **Owner:** ownership

[Final values](syntax.md#final-values) retain the same ownership and
cleanup rules as their mutable counterparts. Constructor failure still
releases initialized storage. A final field is copied as part of
fresh explicit class construction without rerunning its initializer.

Code fragments that call `print` assume `import std.console { print };` at the top of the file.

**Scope:** strong roots, weak references, embedded objects, construction,
destruction, and cleanup. The corrected design includes class static strong
roots as an approved exception; older historical descriptions may not.

## Design and syntax

- [Ownership and lifetime](#3-ownership-and-lifetime),
  including [weak revalidation](#32-weak-access-and-revalidation).
- [Construction, destruction, and weak metadata](#4-construction-destruction-and-weak-metadata).
- [Static roots and initialization](io-and-native.md#12-static-state-events-timers-and-io).
- [Ownership prefixes](syntax.md#ownership-and-visibility-prefixes),
  [embedded fields](syntax.md#embedded-class-fields), and
  [weak object returns](syntax.md#weak-object-returns).
- [Runtime memory and verification](../architecture/runtime.md#14-runtime-memory-and-verification)
  and [open issues](../history/legacy-roadmap.md#17-open-issues-and-approval-gates).

## Implementation and evidence

- Runtime: [objects](../../runtime/memory/object_runtime.h) and
  [embedded ownership](../../runtime/collections/embedded_runtime.h).
- Tests: [weak lifetimes](../../tests/runtime/weak_lifetime),
  [weak returns](../../tests/runtime/weak_returns),
  [allocation probe](../../tests/fixtures/allocation_probe.c), and
  [runtime and compiler cleanup probes](../../tests/harness/run_probes.py).
- [Historical overview](../history/strong-weak-embedded.md): useful context, but its
  prohibition on all static strong properties is superseded.

## 3. Ownership and lifetime

An application aggregate is a class instance with one owner. Passing an
embedded child to a weak parameter lets the callee observe that child.
The owner remains responsible for destruction. To duplicate data, construct
a fresh owner explicitly with [class copying](class-copy-and-field-prefixes.md)
when the class is eligible. For results with several fields, see the
[caller-owned result example](../guides/class-migration.md).

- Every managed object has exactly one logical owner. A function-local root is owned for its lexical scope; a class static strong property is an isolate-owned root, initialized lazily and destroyed at isolate shutdown. An embedded child is owned by its parent, without a separate user-visible strong pointer. Strong parameters, returns, and top-level strong globals are prohibited.
- Strong binding is permanent; no copy, move, reassignment, transfer, adoption or reparenting. Fresh construction occurs directly in the intended owner. Instance class object-reference properties are weak or explicitly embedded; strong instance fields are prohibited. A static strong property is the sole class-level ownership exception and must initialize from a fresh constructor. Value fields can include `int64` and `string`. An embedded property is an ownership slot, not a transferable strong pointer.
- An eligible class can be explicitly copied with `new Class.copy(w_source) ?? new Class(...)` into a fresh strong local. This creates a separate ownership tree: inherited and own fields, owned fields and embedded children are copied, while weak observations still refer to their original targets. Generic classes and concrete classes derived from generic bases are eligible; each copied object has the concrete destination class and its dispatch behavior. It is not an ownership transfer or a second owner for the source. A weak source requires the explicit `?? new Class(...)` fallback; it still creates a new owner and never promotes the observed target. See [class copies](syntax.md#class-copies).
- The [explicit resource transfer rules](syntax.md#explicit-resource-transfers) apply only to native resource ownership slots inside `unsafe`. Between Meo slots, a transfer preserves the handle identity and its live views. The compiler still checks the release contract and ownership flow. Even inside `unsafe`, these rules do not permit strong managed-object fields, general managed-object moves or reparenting, or native resource handles in exported C signatures.
- A [list parameter](syntax.md#scoped-list-parameters) uses `w_`. Create an explicit weak observation before calling a function or method. `swapContents` exchanges values and preserves both lists’ separate allocations, growing only as needed.
- [Scoped buffer parameters](syntax.md#scoped-buffer-parameters) preserve the caller's single local owner. A synchronous callee can read or update bytes within its access mode. It cannot resize, retain or release the backing buffer.
- [Weak resource parameters](syntax.md#weak-resource-parameters) use `w_` and `?.`. The caller keeps ownership. Only the pointee can be modified through a mutable parameter. A `const` parameter permits shared reads. Neither form can escape or suspend.
- Dynamic embedding uses separately allocated stable identities, not inline class storage. Explicit creation prevents eager recursive allocation. Removal destroys the embedded object; parent destruction destroys its descendants. Ownership is a tree and cannot form cycles.
- Weak references never extend lifetime. Weak access always uses `?.`, even after a null check. Expired reads produce null; writes/calls are skipped. Strong access uses `.`. No force unwrap. Ordinary class methods have a weak `this`. Class constructors have a restricted `this`.
- Compiler may optimize validated regions but must not retain raw addresses across calls, suspension, callbacks or potentially invalidating operations. Retain temporary weak handles and revalidate immediately before final access. No suspension/reentrancy between final validation and primitive access. Cleanup temporaries on all exits.
- Self-destruction through an owning parent is permitted. Active execution storage is retained only as necessary for safe unwinding, not to extend public object lifetime.
- Ordinary functions may return value types, callable values, weak object references, or void. Returned weak references and bound-method receivers do not extend their targets' lifetimes. Strong and embedded managed-object ownership and capturing closure owners cannot be returned.

### Ownership compliance audit

Each managed allocation has one destruction responsibility. A local root is
released on leaving its lexical scope, including by return, loop jumps or
unwinding. The isolate releases class static roots at shutdown. A parent
releases its embedded children. Weak observations never keep the target alive.

| Binding or resource | Who is responsible for destruction? |
|---|---|
| Strong object, collection or closure local | The declaring scope. The binding is permanent even when a closure has callable value storage. |
| Callable copy in a value or weak local | The copy releases its own reference. The original scope or embedded parent still owns the environment. |
| Generic specialization | The same rules as for the concrete type, including closure owners and embedded collections. |
| Task or isolate handle | Its owner initiates cancellation on destruction. The scheduler retains execution storage until safe retirement and releases it separately. |
| Native resource | Exactly one owner holds the release obligation for each open handle. Explicit moves change that owner and leave the source closed. |
| Exported native buffer | The adapter owns a temporary copy. The C caller releases the returned buffer with the library's release function. |

The [assignment check](../../compiler/src/lowering/emit_c_assignment.c)
uses the closure owner flag as well as object type. This matters because
[direct calls](../../compiler/src/lowering/emit_c_callable.c) assume that
the strong closure is live. Rebinding it to a shorter-lived environment
would invalidate that assumption. Copies remain assignable and may expire.

### Ownership verification (7.9.2)

Acyclic ownership is a global property. The original validation checked a
child's membership in its parent's list. A pair of allocations could each
be the other's only child and pass that test. The
[internal probe](../../tests/fixtures/native_view_runtime_probe.c) constructs
that invalid state directly in C. No source-level way to construct it was
found. A second case omits a child from its parent's list.

With `MEO_RUNTIME_VALIDATE`, the [validator](../../runtime/collections/embedded_runtime.h)
checks live child pointers, sibling order and back-links, then walks each
parentless allocation's tree without recursion or allocation. The total must
equal the live registry count. A separate check rejects a strong cleanup
record pointing at a child or a second strong registration for the same
allocation across active, suspended and static owners. A parentless
allocation may be held by a managed value or temporary. Reachability alone
cannot prove every root has a matching cleanup action. The allocation
ledger and native handle accounting check final release independently.

The [unlink operation](../../runtime/memory/object_runtime.h) clears
parent and sibling links in one place. Reordering a dependent resource,
replacing a native field, clearing a collection and retiring expired weak
entries use the same operation. It preserves the detached node's children.

The [combined lifetime case](../../tests/fixtures/ownership_interactions.meo)
checks a closure observing a child replaced during suspension. A second
task owns a generic object with an embedded resource while a separate
resource is used by a worker. Cancellation must run cleanup and let the
worker finish before releasing its handle. The
[provider](../../tests/fixtures/async_library_provider.c) checks acquired
and released handles at exit, including injected allocation failures.

### 3.1 Ownership examples and illegal cases

```meo
import std.console { print };
class Person { int64 v_age; }

void main() {
    Person s_owner = new Person();
    Person w_observer = s_owner;
    {
        Person s_temporary = new Person();
        w_observer = s_temporary;
    }
    print(w_observer == null);
    w_observer?.v_age = 10;
}
```

```meo
class Button {}
class Window {
    List<embed Button> e_buttons;
    Button w_selected;
    string v_title;
    int64 v_width;
    // Button s_bad;  // Rejected strong instance field.
}
```

An ownership tree starts at a function-local or class static root. Every embedded object has exactly one parent. Weak edges can point arbitrarily within the same isolate and can form cycles without creating ownership cycles.

```text
function scope: strong Window
    |
    +-- embedded List
    |       +-- embedded Button A
    |       +-- embedded Button B
    +-- embedded other child

Window.w_selected --weak--> Button A
Button A --weak--> Window (allowed; not an ownership cycle)
```

Creating a new object directly in an embedded slot or embedded collection is supported. See [embedded fields](syntax.md#embedded-class-fields) for current syntax. The following operations are **not** supported: adopting an already-owned object into a parent, returning strong or embedded ownership, extracting an embedded child as an owner, moving a strong reference, promoting weak to strong, or assigning a new object to an already-bound strong variable. A weak observation can be returned when the target is not known to die with the function. See [weak object returns](syntax.md#weak-object-returns).

```meo
class Person { int64 v_age; }

void fill(Person w_destination) {
    w_destination?.v_age = 30;
}

void main() {
    Person s_result = new Person();
    fill(s_result); // caller keeps ownership; parameter is weak.
}
```

No need for a new `out`, `ref`, move, region, or borrow language feature to implement this pattern.

### 3.2 Weak access and revalidation

A null check never turns a weak pointer into a strong one or a permanently valid raw address. For an expression such as `button?.text = window.reset()`, retain a temporary weak handle, validate the target, evaluate the right side only if appropriate, revalidate before the final assignment, perform a non-reentrant commit if still live, and release the temporary on all paths. If the reset destroyed the button, skip the assignment and clean up the temporary value. Compiler-proven non-invalidating regions can eliminate redundant validations without extending object lifetime.

## 4. Construction, destruction and weak metadata

### Construction (CD)

- Fields have valid initial values before access; track partial initialization and embedded ownership immediately. Failed construction cleans up all initialized resources.
- Constructors cannot suspend, switch coroutines, create isolates or publish partial objects. Restricted `this` permits field initialization and embedded creation, but not copying, storing, passing, capturing, weak conversion or ordinary instance calls. Non-suspending static calls allowed.
- Base constructor precedes derived constructor; explicit super or implicit parameterless base construction. No virtual calls during construction. Publish only after full chain succeeds.
- Parent destruction during construction invalidates affected subtree immediately, cancels affected constructors, unwinds partial state, and defers storage reclamation if active execution requires it. No resurrection.

The caller evaluates arguments to `new`, including those of a selected
`?? new` copy fallback, under the caller's own restrictions. Once the
constructor starts, the rule covers `super(...)` arguments, the entire
base chain, instance field initializers and calls through helpers or
callbacks. A local `async` launch queues its body for a later scheduling
opportunity. Cancellation checkpoints remain active throughout construction.
Ordinary native calls still require `unsafe`. An enclosing
[`atomic` block](concurrency.md#using-atomic-blocks) or static initializer
also requires the native `atomic_safe` promise. See the
[construction and cancellation tests](../../tests/harness/phase31_atomic.py).

### Destruction (OD)

- Automatic exactly-once destruction; no user-defined destructors. Two phases: invalidate all affected weak references, then physically reclaim child before parent by default.
- Iterative traversal, no unbounded recursion, no new allocation during mandatory cleanup, no coroutine switching or user callbacks. Exceptions/cancellation cannot interrupt mandatory cleanup.
- Synchronous logical destruction; deferred physical reclamation only for active execution/native access safety, tracked until complete. Cleanup includes strings, weak handles, collections, subscriptions, timers and resources. Derived-to-base generated cleanup.
- O(N) traversal target excluding resource-specific costs. Allocation-free traversal metadata takes priority over compact headers; exact layout remains unresolved.

#### Composite destruction order

After weak invalidation, reclaim each subtree in postorder, visiting the
most recently linked child first. Finish a child subtree before moving to
the next sibling. At each object, run generated field cleanup from derived
class to base class. A throwing constructor follows the same rules for
children already attached. Empty slots have no handle to release.

[Dependent native fields](syntax.md#resource-dependencies) are siblings
under one owner. Opening a dependent places it ahead of its provider,
including when a closed slot is reused. Each provider counts live dependents
solely to block invalidation. This count never prolongs the owner's lifetime.
Closing a dependent clears its relationship. Destruction needs no sorting,
recursion or extra allocation.

The [scratch library](../../examples/96_scratch_library/README.md) shows a
constructor transferring an opaque native stream into an embedded field.
The exported function returns a value. Both the ordinary return and a thrown
exception end the local wrapper's lifetime within the call.

#### Outstanding asynchronous operations

The standard packages use [direct acquisition](syntax.md#direct-resource-field-construction)
when the owner is a resource field. For example, a TLS session owns the
same resource throughout connection, reads, writes and shutdown.
[`runAsync`](async-runtime.md#package-operations-789) may borrow the open
field for one operation. The worker receives no managed pointer to the
session and has no authority to release its handle.

A TLS operation owns a local marker. The session holds only a weak
reference to it and rejects overlapping calls while the marker lives.
Cancelling the task destroys the marker even if the cleanup budget skips
`finally`. The session stays disconnected. With a skipped cleanup the
session still owns its previous handle until explicit `close()`, reconnect
or session destruction. Reconnect closes that handle before acquiring
another one. Call `close()` promptly if the session will sit idle.

Scope exit destroys the sole managed owner. Closing invalidates the handle
and its views immediately, including when an operation is still running.
Reopening starts a separate generation. An unread result from the old
generation is discarded and cannot reach the new owner.

Cancellation withdraws delivery. The backend can still be using its own
buffer until it reports completion. A file operation owns its staging
storage. A TCP watch unregisters before closing a detached descriptor.
For independent native handles the runtime counts operations per generation.
After close, only the native token, release contract and operation bookkeeping
survive until the last operation retires. No strong reference to a managed
owner escapes its scope.

Only the owning isolate can receive or cancel an operation. A backend may
signal completion by ID. The owning isolate runs deferred release once,
outside the scheduler lock, and drains releases before shutdown. A backend
that never signals completion can therefore delay shutdown indefinitely.
Deferred failures follow mandatory cleanup reporting.

The private native path excludes dependent handles and providers with live
dependents. Outstanding work prevents native consumption, moving the
source into a local, field or return slot, and creation of new dependencies.
Validate the source before releasing an existing destination. A completed
but unread result still counts until disposal. Closing and reopening a slot
retains the separate generation rules above. External C calls remain synchronous.

#### Release and failure priority

A release has one logical commit point. Validate liveness, dependencies
and any pending operation before consuming the handle. A rejected request
such as closing a busy child input stream leaves the handle open. Once
release begins, the owner becomes closed before invoking the platform or
native operation. A reported failure does not authorize retry. Reopening
creates a new generation. Views of the old generation stay invalid.

| Resource | Explicit operation | Mandatory cleanup |
| --- | --- | --- |
| Native handle | A void release returns no status. A status release returns the signed C result or `null` when already closed. | Report a nonzero result once, then continue. Replacement follows this rule. |
| TCP socket | Deliver the existing close error to the caller. Repeated close succeeds without another OS call. | Report close failure and retire the live owner even on OS error. |
| Child input | Return the existing process result. A busy stream remains available. | Finish pending I/O before releasing storage. Report secondary close errors. |
| File or directory | Preserve an earlier operation failure and record the close error separately in the file result. | Retire the staged handle and report failure without retry. |
| Retained callback | Clear the registration before requesting stop. | The provider's completion protocol governs final reclamation. |

Automatic release errors never turn a successful return into an exception
or override a pending exception, cancellation, fatal exit or library result.
Release diagnostics use fixed storage and best-effort writes. A broken
diagnostic pipe cannot cancel remaining releases. This rule covers ordinary
release errors. It does not make an unsafe native callback recoverable if
it blocks, crashes or violates its release contract. If the runtime cannot
establish that an I/O worker has stopped, the existing fail-stop safeguards
still apply.

### Weak control blocks (CB)

- Lazy control block allocated only when needed; one current block per object. Ownership metadata separate. Count weak copies and compiler temporaries; decrement on every exit. Prevent overflow/underflow.
- Invalidate object pointer before destruction. Reclaim block when weak count is zero and runtime no longer needs it, even while object is alive (clear object's block pointer first). This supersedes the earlier destroyed-object-only rule.
- Isolate-local counters are non-atomic. Failed weak allocation preserves existing state. No allocation during mandatory cleanup. Compiler may eliminate provably unnecessary weak handles.
