# Closures and callable values

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Resolve absent values before capture or return. Preserve weak environments and the different argument evaluation order for optional and ordinary calls.

A callable stores a function, a bound method or a closure. Choose its
binding by the lifetime of the captured state. See [function declarations](functions.md)
for parameter and overload rules and [task capture](../concurrency/tasks.md)
for the restrictions that apply when work can suspend.

Lambda bodies require braces. The arrow `=>` belongs to switch expressions. Parameter and argument lists follow the [comma rule](lexical.md#keywords-and-separators).

## Member access inside closures

A closure uses the access rules of the declaration that contains it, including
when nested inside another closure. A class method can use its own private
members and inherited protected members inside a closure. Calling the closure
from elsewhere grants no additional access to the caller.

The usual ownership rules still apply. Class references captured through
`weak` remain weak. Enum receivers are copied by value. See the
[closure visibility example](../../tests/language/functions/runtime/closure_visibility.meo).

## Callable ownership

An ordinary Meo call cannot take an inline capturing lambda. Declare an
`own` closure owner, copy its callable handle to a compatible value or `weak`
binding and pass that handle. This applies to each result arm of a switch.
Named function references, capture-free literals and legal bound methods
retain their existing argument behavior. Assignment to a callable handle
copies an existing target; it cannot create a fresh closure environment.

Selective and qualified imports of a callable alias follow the same owner,
handle and lifetime rules as a local alias. Declaration order does not turn
an imported callable owner into a class constructor.

An optional invocation evaluates its target once. When that target is
absent or expired, `fn?.(next())` skips `next()`. If the target expires
while evaluating arguments, the argument effects remain and dispatch is
skipped. A skipped call produces null or, for a void call, no action.
An ordinary stored call `fnValue(next())` still evaluates `next()` before checking availability.

```meo
alias Read = int64 Function();
class Item {
    int64 idValue;
    int64 read() { return this?.idValue; }
}
weak Item identity(weak Item itemView) { return itemView; }
Read reader(weak Item itemView) { return itemView?.read; }
// Rejected because the owner dies at function exit.
// weak Item bad() { Item itemOwner = new Item(); return itemOwner; }
// Read badReader() { Item itemOwner = new Item(); return itemOwner.read; }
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
int64 seedValue = 9;
own Read readOwner = () {
    int64 localValue = seedValue;
    localValue = localValue + 1;
    return localValue;
};
```

See the [call and lifetime tests](../../tests/language/nullable/optional_calls.py).

A strong callable local such as `Reader readOwner = () { return textValue2; };`
keeps its original environment until scope exit. Reassignment is rejected
for every callable signature, including generic specializations. To change
targets, assign a callable copy to a value or `weak` local. Copies of a closure
observe its environment weakly and expire when its owner leaves scope.

An inner closure or task cannot capture the strong name `readOwner`. Create
a handle **before** the inner body. Assigning a handle inside that body
would still capture the owner. A direct call in the owner's own scope
remains valid.

```meo
alias Reader = string Function();
exception Failure { string message; }

void example() {
    try { throw Failure("missing"); }
    catch (Failure errorValue) {
        string textValue2 = errorValue.message;
        own Reader readOwner = () { return textValue2; };
        weak Reader readView = readOwner;
        own Reader innerOwner = () { return readView() ?? "expired"; };
    }
}
```

The catch binding belongs to the handler. Even a closure invoked immediately
cannot capture `errorValue` or read `errorValue.message` through a capture.
Copy eligible fields into locals in the handler first. Captured copies keep
their ordinary value semantics through return, rethrow and unwinding.
A handle to a closure still expires when its owner leaves scope, including
on a throw. See the [capture and expiry tests](../../tests/language/functions/capture_payloads.py).

- Callable signatures use aliases such as `alias Unary = int64 Function(int64);`; a named function reference and a lambda such as `(int64 valueData) { return valueData + deltaValue; }` have that callable type. Calls use `callback(args)`, and weak callbacks use `callback?.(args)`. A call that may be skipped because the callback is weak/expired requires a fallback for value results; invoking a live strong local closure produces its declared result type.
- Capturing lambdas are compiler-generated callable objects. Capture primitives and value types by copy (a snapshot at closure creation) and weak references as weak references; strong owners and embedded objects cannot be captured, and locals cannot be captured by reference. Nested closures capture values through each enclosing closure as needed, and take their own snapshots when created. A capturing closure is owned by a function-local strong callable (`Callback callbackOwner = lambda`) or created directly in an embedded callable field (`this?.callbackChild.create(lambda)`); it cannot be transferred or returned. Captured weak fields use normal validation. Invocation keeps its execution frame independent if the closure destroys itself.
- A generic function or method reference acquires one concrete signature from its destination. An explicit tuple selects the generic declaration. Otherwise an ordinary top-level overload of the required arity takes precedence and must match exactly. A class method referenced through its class must be static. Instance method references retain a weak receiver.
- Ordinary noncapturing function references and weak bound instance method references are copyable callable values and may be passed or returned. Bound methods retain only a weak receiver, use normal virtual/interface dispatch, and become unavailable when the receiver expires. Callable aliases support concrete specializations of generic signatures and require an exact signature with no variance in V1; a non-suspending function is assignable to an unrestricted signature. Polymorphic callable values, effect-constrained callable signatures, and capturing-closure owner returns are not implemented.

---

[Language reference](README.md) · [Documentation index](../README.md)
