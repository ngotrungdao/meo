# Closures and callable values

> **Status:** current · **Authority:** language rules · **Owner:** language design

A callable stores a function, a bound method or a closure. Choose its
binding by the lifetime of the captured state. See [function declarations](functions.md)
for parameter and overload rules and [task capture](../concurrency/tasks.md)
for the restrictions that apply when work can suspend.

## Member access inside closures

A closure uses the access rules of the declaration that contains it, including
when nested inside another closure. A class method can use its own private
members and inherited protected members inside a closure. Calling the closure
from elsewhere grants no additional access to the caller.

The usual ownership rules still apply. Class references captured through
`w_` remain weak. Enum receivers are copied by value. See the
[closure visibility example](../../tests/language/functions/runtime/closure_visibility.meo).

## Callable ownership

An ordinary Meo call cannot take an inline capturing lambda. Declare an
`s_` closure owner, copy its callable handle to a compatible `v_` or `w_`
binding and pass that handle. This applies to each result arm of a switch.
Named function references, capture-free literals and legal bound methods
retain their existing argument behavior. Assignment to a callable handle
copies an existing target; it cannot create a fresh closure environment.

Selective and qualified imports of a callable alias follow the same owner,
handle and lifetime rules as a local alias. Declaration order does not turn
an imported callable owner into a class constructor.

An optional invocation evaluates its target once. When that target is
absent or expired, `w_fn?.(next())` skips `next()`. If the target expires
while evaluating arguments, the argument effects remain and dispatch is
skipped. A skipped call produces null or, for a void call, no action.
An ordinary stored call `v_fn(next())` still evaluates `next()` before checking availability.

```meo
alias Read = int64 Function();
class Item {
    int64 v_id;
    int64 read() { return this?.v_id; }
}
weak Item identity(Item w_item) { return w_item; }
Read reader(Item w_item) { return w_item?.read; }
// Rejected because the owner dies at function exit.
// weak Item bad() { Item s_item = new Item(); return s_item; }
// Read badReader() { Item s_item = new Item(); return s_item.read; }
```

Local alias tracking follows ownership through embedded fields and owned
collection elements. A weak field can point outside its container.
The [return analysis](../../compiler/src/sema/sema_lifetimes.c) also
follows a receiver or argument through forwarding functions, specialized
generics, bound methods and known callable values. All possible dispatch
targets must support the proof. When a caller-owned result remains possible
or a recursive call cannot be resolved, normal weak expiry applies.

For a fresh local collection, the compiler can track the origins of weak
entries. It considers map keys and values separately. A list filled from a
weak parameter may return that parameter. Filling it only from local owners
and returning an element would produce a dead observation. The compiler
discards uncertain facts after aliases, unknown mutations or conflicting
stores. Returning a handle never prolongs ownership.

Captured bindings are read-only, including native copyback destinations.
Use a fresh local inside the invocation to perform a calculation.

```meo
int64 v_seed = 9;
Read s_read = () {
    int64 v_local = v_seed;
    v_local = v_local + 1;
    return v_local;
};
```

See the [call and lifetime tests](../../tests/language/nullable/optional_calls.py).

A strong callable local such as `Reader s_read = () { return v_text; };`
keeps its original environment until scope exit. Reassignment is rejected
for every callable signature, including generic specializations. To change
targets, assign a callable copy to a `v_` or `w_` local. Copies of a closure
observe its environment weakly and expire when its owner leaves scope.

An inner closure or task cannot capture the strong name `s_read`. Create
a handle **before** the inner body. Assigning a handle inside that body
would still capture the owner. A direct call in the owner's own scope
remains valid.

```meo
alias Reader = string Function();
exception Failure { string v_message; }

void example() {
    try { throw Failure("missing"); }
    catch (Failure v_error) {
        string v_text = v_error.v_message;
        Reader s_read = () { return v_text; };
        Reader w_read = s_read;
        Reader s_inner = () { return w_read() ?? "expired"; };
    }
}
```

The catch binding belongs to the handler. Even a closure invoked immediately
cannot capture `v_error` or read `v_error.v_message` through a capture.
Copy eligible fields into locals in the handler first. Captured copies keep
their ordinary value semantics through return, rethrow and unwinding.
A handle to a closure still expires when its owner leaves scope, including
on a throw. See the [capture and expiry tests](../../tests/language/functions/capture_payloads.py).

- Callable signatures use aliases such as `alias Unary = int64 Function(int64);`; a named function reference and a lambda such as `(int64 v_value) { return v_value + v_delta; }` have that callable type. Calls use `callback(args)`, and weak/nullable callbacks use `callback?.(args)`. A call that may be skipped because the callback is weak/expired produces a nullable result; invoking a live strong local closure produces its declared result type.
- Capturing lambdas are compiler-generated callable objects. Capture primitives and value types by copy (a snapshot at closure creation) and weak references as weak references; strong owners and embedded objects cannot be captured, and locals cannot be captured by reference. Nested closures capture values through each enclosing closure as needed, and take their own snapshots when created. A capturing closure is owned by a function-local strong callable (`Callback s_callback = lambda`) or created directly in an embedded callable field (`this?.e_callback.create(lambda)`); it cannot be transferred or returned. Captured weak fields use normal validation. Invocation keeps its execution frame independent if the closure destroys itself.
- A generic function or method reference acquires one concrete signature from its destination. An explicit tuple selects the generic declaration. Otherwise an ordinary top-level overload of the required arity takes precedence and must match exactly. A class method referenced through its class must be static. Instance method references retain a weak receiver.
- Ordinary noncapturing function references and weak bound instance method references are copyable callable values and may be passed or returned. Bound methods retain only a weak receiver, use normal virtual/interface dispatch, and become unavailable when the receiver expires. Callable aliases support concrete specializations of generic signatures and require an exact signature with no variance in V1; a non-suspending function is assignable to an unrestricted signature. Polymorphic callable values, effect-constrained callable signatures, and capturing-closure owner returns are not implemented.

---

[Language reference](README.md) · [Documentation index](../README.md)
