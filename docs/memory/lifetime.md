# Construction, destruction and weak lifetime

> **Status:** current · **Authority:** memory rules · **Owner:** ownership

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Revalidate weak targets after side effects and suspension. Initializing a child does not pin it across replacement. The earlier examples below describe the Phase 47 baseline.

## Weak access and revalidation

A null check never turns a weak pointer into a strong one or a permanently valid raw address. For an expression such as `button?.text = window.reset()`, retain a temporary weak handle, validate the target, evaluate the right side only if appropriate, revalidate before the final assignment, perform a non-reentrant commit if still live, and release the temporary on all paths. If the reset destroyed the button, skip the assignment and clean up the temporary value. Compiler-proven non-invalidating regions can eliminate redundant validations without extending object lifetime.

## Construction, destruction and weak metadata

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
[`atomic` block](../concurrency/atomic.md#using-atomic-blocks) or static initializer
also requires the native `atomic_safe` promise. See the
[construction and cancellation tests](../../tests/memory/ownership/ownership_audit_atomic.py).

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

[Dependent native fields](../interop/native-resources.md#resource-dependencies) are siblings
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

The standard packages use [direct acquisition](../interop/native-resources.md#direct-resource-field-construction)
when the owner is a resource field. For example, a TLS session owns the
same resource throughout connection, reads, writes and shutdown.
[`runAsync`](../interop/readiness.md#package-operations) may borrow the open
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

---

[Memory and ownership](README.md) · [Documentation index](../README.md)
