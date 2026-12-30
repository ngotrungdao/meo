# Ownership roles and prefixes

> **Status:** current · **Authority:** memory rules · **Owner:** ownership

## Ownership and visibility prefixes

Ownership and visibility are encoded in the identifier prefix.

```text
s_ = strong
w_ = weak
e_ = embed
v_ = value
_  = private
```

Examples:

```text
s_con_chó   strong public
_s_con_chó  strong private

w_con_chó   weak public
_w_con_chó  weak private

e_con_chó   embed public
_e_con_chó  embed private
```

A strong local or static owner cannot be an argument to a Meo function,
constructor, method or callable. This includes collection methods and class
copy. Create a compatible weak observation first. Arguments already weak
can be forwarded. An owner may still receive a method call, initialize a
weak reference or participate in an explicit unsafe C adapter contract.
There is no implicit conversion from a strong owner at a Meo call site.

The prefix remains part of the identifier. The compiler uses it to determine ownership and visibility.

Meo declarations reserve the standalone prefixes `s_`, `w_`, and `e_`. External C symbols retain their native spelling.

Use classes to group application fields. See [migrating struct behavior](../language/records.md#migrating-struct-behavior).
Use [records](../language/records.md#boundary-records) for typed messages and supported C boundaries.

## Ownership and lifetime

Initialize a strong local at its declaration. The binding stays with that owner for its lifetime. A function cannot return the owner. To fill several results, let the caller construct a destination and pass a weak view.

Never pass a strong owner or embedded child directly. Inside a method, use `Item w_child = this?.e_item;` then `use(w_child);`. See the [ordinary argument table](../language/type-capabilities.md#passing-arguments). The owner remains responsible for destruction. To duplicate data, construct
a fresh owner explicitly with [class copying](copying.md)
when the class is eligible. For results with several fields, see the
[caller-owned result example](../guides/migration.md).

- Every managed object has exactly one logical owner. A function-local root is owned for its lexical scope; a class static strong property is an isolate-owned root, initialized lazily and destroyed at isolate shutdown. An embedded child is owned by its parent, without a separate user-visible strong pointer. Strong parameters, returns, and top-level strong globals are prohibited.
- Strong binding is permanent; no copy, move, reassignment, transfer, adoption or reparenting. Fresh construction occurs directly in the intended owner. Instance class object-reference properties are weak or explicitly embedded; strong instance fields are prohibited. A static strong property is the sole class-level ownership exception and must initialize from a fresh constructor. Value fields can include `int64` and `string`. An embedded property is an ownership slot, not a transferable strong pointer.
- An eligible class can be explicitly copied with `new Class.copy(w_source) ?? new Class(...)` into a fresh strong local. This creates a separate ownership tree: inherited and own fields, owned fields and embedded children are copied, while weak observations still refer to their original targets. Generic classes and concrete classes derived from generic bases are eligible; each copied object has the concrete destination class and its dispatch behavior. It is not an ownership transfer or a second owner for the source. A weak source requires the explicit `?? new Class(...)` fallback; it still creates a new owner and never promotes the observed target. See [class copies](copying.md#class-copies).
- The [explicit resource transfer rules](../interop/native-resources.md#explicit-resource-transfers) apply only to native resource ownership slots inside `unsafe`. Between Meo slots, a transfer preserves the handle identity and its live views. The compiler still checks the release contract and ownership flow. Even inside `unsafe`, these rules do not permit strong managed-object fields, general managed-object moves or reparenting, or native resource handles in exported C signatures.
- A [list parameter](../interop/native-views.md#scoped-list-parameters) uses `w_`. Create an explicit weak observation before calling a function or method. `swapContents` exchanges values and preserves both lists’ separate allocations, growing only as needed.
- [Scoped buffer parameters](../interop/native-views.md#scoped-buffer-parameters) preserve the caller's single local owner. A synchronous callee can read or update bytes within its access mode. It cannot resize, retain or release the backing buffer.
- [Weak resource parameters](../interop/native-resources.md#weak-resource-parameters) use `w_` and `?.`. The caller keeps ownership. Only the pointee can be modified through a mutable parameter. A `const` parameter permits shared reads. Neither form can escape or suspend.
- Dynamic embedding uses separately allocated stable identities, not inline class storage. Explicit creation prevents eager recursive allocation. Removal destroys the embedded object; parent destruction destroys its descendants. Ownership is a tree and cannot form cycles.
- Weak references never extend lifetime. Weak access always uses `?.`, even after a null check. Expired reads produce null; writes/calls are skipped. Strong access uses `.`. No force unwrap. Ordinary class methods have a weak `this`. Class constructors have a restricted `this`.
- Compiler may optimize validated regions but must not retain raw addresses across calls, suspension, callbacks or potentially invalidating operations. Retain temporary weak handles and revalidate immediately before final access. No suspension/reentrancy between final validation and primitive access. Cleanup temporaries on all exits.
- Self-destruction through an owning parent is permitted. Active execution storage is retained only as necessary for safe unwinding, not to extend public object lifetime.
- Ordinary functions may return value types, callable values, weak object references, or void. Returned weak references and bound-method receivers do not extend their targets' lifetimes. Strong and embedded managed-object ownership and capturing closure owners cannot be returned.

### Ownership examples and illegal cases

```meo
// stdout: true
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

Creating a new object directly in an embedded slot or embedded collection is supported. See [embedded fields](../language/classes.md#embedded-class-fields) for current syntax. The following operations are **not** supported: adopting an already-owned object into a parent, returning strong or embedded ownership, extracting an embedded child as an owner, moving a strong reference, promoting weak to strong, or assigning a new object to an already-bound strong variable. A weak observation can be returned when the target is not known to die with the function. See [weak object returns](../language/classes.md#weak-object-returns).

```meo
// stdout:
class Person { int64 v_age; }

void fill(Person w_destination) {
    w_destination?.v_age = 30;
}

void main() {
    Person s_result = new Person();
    Person w_result = s_result;
    fill(w_result);
}
```

No need for a new `out`, `ref`, move, region, or borrow language feature to implement this pattern.

## Regression coverage

- [Class and record tests](../../tests/language/records/struct_data_tests.py)
- [Lifetime checks](../../tests/memory/ownership/ownership_audit_lifetimes.py)

---

[Memory and ownership](README.md) · [Documentation index](../README.md)
