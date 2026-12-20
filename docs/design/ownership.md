# Ownership and lifetime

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
- [Runtime memory and verification](../implementation/runtime.md#14-runtime-memory-and-verification)
  and [open issues](../roadmap.md#17-open-issues-and-approval-gates).

## Implementation and evidence

- Runtime: [objects](../../compiler/runtime/object_runtime.h) and
  [embedded ownership](../../compiler/runtime/embedded_runtime.h).
- Tests: [weak lifetimes](../../tests/runtime/weak_lifetime),
  [weak returns](../../tests/runtime/weak_returns),
  [allocation probe](../../tests/fixtures/allocation_probe.c), and
  [runtime and compiler cleanup probes](../../tests/harness/run_probes.py).
- [Historical overview](../history/strong-weak-embedded.md): useful context, but its
  prohibition on all static strong properties is superseded.

## 3. Ownership and lifetime

- Every managed object has exactly one logical owner. A function-local root is owned for its lexical scope; a class static strong property is an isolate-owned root, initialized lazily and destroyed at isolate shutdown. An embedded child is owned by its parent, without a separate user-visible strong pointer. Strong parameters, returns, and top-level strong globals are prohibited.
- Strong binding is permanent; no copy, move, reassignment, transfer, adoption or reparenting. Fresh construction occurs directly in the intended owner. Instance class object-reference properties are weak or explicitly embedded; strong instance fields are prohibited. A static strong property is the sole class-level ownership exception and must initialize from a fresh constructor. Value properties (e.g. int, string, unmanaged struct) remain allowed. An embedded property is an ownership slot, not a transferable strong pointer.
- The [explicit resource transfer rules](syntax.md#explicit-resource-transfers) apply only to native resource ownership slots. A transfer preserves the handle identity and its live views. These rules do not permit strong managed-object fields, general managed-object moves/reparenting, or native resource handles in exported C signatures.
- [Weak resource parameters](syntax.md#weak-resource-parameters) use `w_` and `?.`. The caller keeps ownership. Only the pointee can be modified through a mutable parameter. A `const` parameter permits shared reads. Neither form can escape or suspend.
- Dynamic embedding uses separately allocated stable identities, not inline class storage. Explicit creation prevents eager recursive allocation. Removal destroys the embedded object; parent destruction destroys its descendants. Ownership is a tree and cannot form cycles.
- Weak references never extend lifetime. Weak access always uses `?.`, even after a null check. Expired reads produce null; writes/calls are skipped. Strong access uses `.`. No force unwrap. Ordinary method `this` is weak; constructors have restricted special `this`.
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

The [assignment check](../../compiler/src/codegen/c/emit_c_assignment.c)
uses the closure owner flag as well as object type. This matters because
[direct calls](../../compiler/src/codegen/c/emit_c_callable.c) assume that
the strong closure is live. Rebinding it to a shorter-lived environment
would invalidate that assumption. Copies remain assignable and may expire.

### 3.1 Ownership examples and illegal cases

```dart
void main() {
    strong Person owner = new Person();
    weak Person observer = owner;
    {
        strong Person temporary = new Person();
        observer = temporary;
    } // temporary destroyed; observer now behaves as null.
    observer?.age = 10; // skipped.
}
```

```dart
class Window {
    embed List<embed Button> buttons;
    weak Button selected;
    string title;
    int64 width;
    // strong Button bad; // ERROR: strong class property.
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

Window.selected --weak--> Button A
Button A --weak--> Window (allowed; not an ownership cycle)
```

Creating a new object directly in an embedded slot or embedded collection is supported. Exact create/access/destroy API spelling is provisional. The following operations are **not** supported: adopting an already-owned object into a parent, returning strong or embedded ownership, extracting an embedded child as an owner, moving a strong reference, promoting weak to strong, or assigning a new object to an already-bound strong variable. A weak observation can be returned.

```dart
void fill(weak Person destination) {
    destination?.age = 30;
}

void main() {
    strong Person result = new Person();
    fill(result); // caller keeps ownership; parameter is weak.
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

### Destruction (OD)

- Automatic exactly-once destruction; no user-defined destructors. Two phases: invalidate all affected weak references, then physically reclaim child before parent by default.
- Iterative traversal, no unbounded recursion, no new allocation during mandatory cleanup, no coroutine switching or user callbacks. Exceptions/cancellation cannot interrupt mandatory cleanup.
- Synchronous logical destruction; deferred physical reclamation only for active execution/native access safety, tracked until complete. Cleanup includes strings, weak handles, collections, subscriptions, timers and resources. Derived-to-base generated cleanup.
- O(N) traversal target excluding resource-specific costs. Allocation-free traversal metadata takes priority over compact headers; exact layout remains unresolved.

### Weak control blocks (CB)

- Lazy control block allocated only when needed; one current block per object. Ownership metadata separate. Count weak copies and compiler temporaries; decrement on every exit. Prevent overflow/underflow.
- Invalidate object pointer before destruction. Reclaim block when weak count is zero and runtime no longer needs it, even while object is alive (clear object's block pointer first). This supersedes the earlier destroyed-object-only rule.
- Isolate-local counters are non-atomic. Failed weak allocation preserves existing state. No allocation during mandatory cleanup. Compiler may eliminate provably unnecessary weak handles.

