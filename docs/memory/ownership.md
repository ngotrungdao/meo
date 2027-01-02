# Ownership roles

> **Status:** current · **Authority:** memory rules · **Owner:** ownership

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — A live class field declared embedded cannot be cleared. Replacement expires old observers. Direct projection uses `&` once. Guarded selections already observe. The earlier examples below describe the Phase 47 baseline.

## Declarations and visibility

In the [Phase 45 development compiler](../../plans/phase-45.md#target-syntax),
a declaration determines ownership. A leading underscore still marks a
private member. Renaming a binding cannot change its role.

| Declaration | Role |
|---|---|
| `own Person person = new Person();` | Strong local owner |
| `weak Person observer = &person;` | Observation that can expire |
| `embed Person child;` | Child slot owned by its parent |
| `int64 age;` | Value |

Pass `show(&person)` to a weak parameter. This observes the person without
transferring ownership. The call releases its temporary handle even if a
later argument or the callee throws. A stored weak copy expires when the
owner is destroyed. Pass an existing observation directly as `show(observer)`.

An owner can receive method calls directly. A weak argument requires an
explicit projection of the owner or embedded field. Direct selection of an embedded
element requires `&items[i]` for a weak observation. Guarded selections
such as `parent?.item` and `parent?.items?.[i]` already yield observations. Native buffers,
resources and callable handles have their own access rules.

Use classes to group application fields. See [migrating struct behavior](../language/records.md#migrating-struct-behavior).
Use [records](../language/records.md#boundary-records) for typed messages and supported C boundaries.

## Ownership and lifetime

Initialize a strong local at its declaration. The binding stays with that owner for its lifetime. A function cannot return the owner. To fill several results, let the caller construct a destination and pass a weak view.

Never pass a strong owner or embedded child directly. Inside a method, use `use(this?.item);`. See the [ordinary argument table](../language/type-capabilities.md#passing-arguments). The owner remains responsible for destruction. To duplicate data, construct
a fresh owner explicitly with [class copying](copying.md)
when the class is eligible. For results with several fields, see the
[caller-owned result example](../guides/migration.md).

- Every managed object has exactly one logical owner. A function-local root is owned for its lexical scope; a class static strong property is an isolate-owned root, initialized lazily and destroyed at isolate shutdown. An embedded child is owned by its parent, without a separate user-visible strong pointer. Strong parameters, returns, and top-level strong globals are prohibited.
- Strong binding is permanent; no copy, move, reassignment, transfer, adoption or reparenting. Fresh construction occurs directly in the intended owner. Instance class object-reference properties are weak or explicitly embedded; strong instance fields are prohibited. A static strong property is the sole class-level ownership exception and must initialize from a fresh constructor. Value fields can include `int64` and `string`. An embedded property is an ownership slot, not a transferable strong pointer.
- An eligible class can be explicitly copied with `new Class.copy(sourceView) ?? new Class(...)` into a fresh strong local. This creates a separate ownership tree: inherited and own fields, owned fields and embedded children are copied, while weak observations still refer to their original targets. Generic classes and concrete classes derived from generic bases are eligible; each copied object has the concrete destination class and its dispatch behavior. It is not an ownership transfer or a second owner for the source. A weak source requires the explicit `?? new Class(...)` fallback; it still creates a new owner and never promotes the observed target. See [class copies](copying.md#class-copies).
- The [explicit resource transfer rules](../interop/native-resources.md#explicit-resource-transfers) apply only to native resource ownership slots inside `unsafe`. Between Meo slots, a transfer preserves the handle identity and its live views. The compiler still checks the release contract and ownership flow. Even inside `unsafe`, these rules do not permit strong managed-object fields, general managed-object moves or reparenting, or native resource handles in exported C signatures.
- A [list parameter](../interop/native-views.md#scoped-list-parameters) uses `weak`. Create an explicit weak observation before calling a function or method. `swapContents` exchanges values and preserves both lists’ separate allocations, growing only as needed.
- [Scoped buffer parameters](../interop/native-views.md#scoped-buffer-parameters) preserve the caller's single local owner. A synchronous callee can read or update bytes within its access mode. It cannot resize, retain or release the backing buffer.
- [Weak resource parameters](../interop/native-resources.md#weak-resource-parameters) use `weak` and `?.`. The caller keeps ownership. Only the pointee can be modified through a mutable parameter. A `const` parameter permits shared reads. Neither form can escape or suspend.
- Dynamic embedding uses separately allocated stable identities, not inline class storage. Explicit creation prevents eager recursive allocation. Removal destroys the embedded object; parent destruction destroys its descendants. Ownership is a tree and cannot form cycles.
- Weak references never extend lifetime. Weak access always uses `?.`, even after a null check. Expired reads produce null; writes/calls are skipped. Strong access uses `.`. No force unwrap. Ordinary class methods have a weak `this`. Class constructors have a restricted `this`.
- Compiler may optimize validated regions but must not retain raw addresses across calls, suspension, callbacks or potentially invalidating operations. Retain temporary weak handles and revalidate immediately before final access. No suspension/reentrancy between final validation and primitive access. Cleanup temporaries on all exits.
- Self-destruction through an owning parent is permitted. Active execution storage is retained only as necessary for safe unwinding, not to extend public object lifetime.
- Ordinary functions may return value types, callable values, weak object references, or void. Returned weak references and bound-method receivers do not extend their targets' lifetimes. Strong and embedded managed-object ownership and capturing closure owners cannot be returned.

### Ownership examples and illegal cases

```meo
// stdout: true
import std.console { print };
class Person { int64 age; }

void main() {
    own Person owner = new Person();
    weak Person observer = &owner;
    {
        own Person temporary = new Person();
        observer = &temporary;
    }
    print(observer == null);
    observer?.age = 10;
}
```

```meo
class Button {}
class Window {
    embed List<embed Button> buttons;
    weak Button selected;
    string title;
    int64 width;
    // own Button bad;  // Rejected strong instance field.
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

Creating a new object directly in an embedded slot or embedded collection is supported. See [embedded fields](../language/classes.md#embedded-class-fields) for current syntax. The following operations are **not** supported: adopting an already-owned object into a parent, returning strong or embedded ownership, extracting an embedded child as an owner, moving a strong reference, promoting weak to strong, or assigning a new object to an already-bound strong variable. A weak observation can be returned when the target is not known to die with the function. See [weak object returns](../language/classes.md#weak-object-returns).

```meo
// stdout:
class Person { int64 age; }

void fill(weak Person destination) {
    destination?.age = 30;
}

void main() {
    own Person result = new Person();
    fill(&result);
}
```

No need for a new `out`, `ref`, move, region, or borrow language feature to implement this pattern.

## Regression coverage

- [Class and record tests](../../tests/language/records/struct_data_tests.py)
- [Lifetime checks](../../tests/memory/ownership/ownership_audit_lifetimes.py)

---

[Memory and ownership](README.md) · [Documentation index](../README.md)
