# Class fields, constructors and inheritance

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Give each embedded field a real child at declaration or on every successful constructor path. Reject explicit null, empty exits and early publication. Use a list of children for recursive trees. Failed replacement keeps the old child. Ordinary methods keep weak `this?.`.

## Embedded class fields

An `own` binding owns the root of an ownership tree and is declared inside a function or as a class static strong property. Its binding is permanent; a local's scope controls its lifetime, while a static root is lazily initialized and reclaimed at shutdown. An `embed` class field owns a child beneath that root. Fresh construction in the field gives the child one parent for its lifetime. Class fields that refer to existing objects use `weak`, which leaves ownership with the existing owner. A weak back-reference to a parent is valid and creates no ownership cycle.

An `embed` field holds one child object owned by its containing object. A leading underscore makes the field private, as in `embed Item _child;`. Initialize the field at its declaration or on every successful constructor path. Assign `new ClassName()` to replace its current child. Replacement destroys the old subtree and invalidates its weak handles. A recursive tree uses an initialized collection so leaves can have zero children.

Use `?.` to call a method on a child. Pass `&parent.child` to a weak parameter when the parent is an owner. For a weak parent, pass `parent?.child` directly. See [passing arguments](type-capabilities.md#passing-arguments). The containing object retains ownership. A failed replacement allocation leaves the previous child in the slot until the normal error cleanup runs.

```meo
// stdout: 7\ntrue
import std.console { print };
class Nút {
    int64 giá_trị;
}
class Cây {
    embed Nút con = new Nút();
}

void main() {
    own Cây gốcOwner = new Cây();
    gốcOwner.con?.giá_trị = 7;
    weak Nút conView = &gốcOwner.con;
    print(conView?.giá_trị ?? 0);
    gốcOwner.con = new Nút();
    print(conView == null);
}
```

## Class methods

Declare a method inside its class using the ordinary function declaration form. A method name starting with `_` is private to the class. Methods may access private fields and methods of their own class.

Call a method on a strong owner with `.`, or on a weak reference or embedded child with `?.`. Inside an ordinary instance method, the implicit receiver is always weak. Use `this?.` for field access and calls, including when the caller used a strong owner. Method parameters follow the function rules for values and weak references.

A call through `?.` skips argument evaluation if the receiver is absent. The receiver is checked again after argument evaluation. If the call is skipped, a value-returning method yields null. Use `??` to supply a non-null fallback.

```meo
// stdout: 3
import std.console { print };
class ConChó {
    int64 _tuổi;

    void đặt_tuổi(int64 tuổi_mới) {
        this?._tuổi = tuổi_mới;
    }

    int64 tuổi() {
        return this?._tuổi ?? 0;
    }
}

void main() {
    own ConChó chó = new ConChó();
    chó.đặt_tuổi(3);
    weak ConChó chóView = &chó;
    print(chóView?.tuổi() ?? 0);
}
```

Direct reads of non-null value fields through `this?.` can be used as non-null values while the compiler can prove the receiver is alive. A string getter can use `return this?.tên;`. Calls, embedded ownership changes, and loops can make the compiler lose that proof. Use `??` when a potentially absent read needs to produce a non-null value.

## Constructors

A class can declare one `constructor(...)` per argument count. Its parameters follow the usual values and weak references rules. Call it with `new ClassName(...)` for a strong local or an embedded field. Use `list.add(new ClassName(...))` to construct an embedded list element. A class with no constructor supports default initialization with no arguments.

Fields start with their type defaults. Mutable and `final` instance value
fields may have declaration initializers. Each constructor runs these in
declaration order after base construction and before its remaining body.
A class with initializers and no written constructor has an implicit
zero-argument constructor. Every overload must initialize all final fields. Inside a constructor, `this.` accesses the object being initialized. The compiler prohibits passing, storing, or converting constructor `this` to a weak reference, and prohibits calling ordinary methods on it. Ordinary instance methods use weak `this?.`.

An embedded replacement is published after its constructor succeeds. A failed constructor cleans up the partial object and its children. The previous child stays installed until replacement succeeds.

```meo
// stdout:
class ConChó {
    string _tên;

    constructor(string tên) {
        this._tên = tên;
    }
}

void main() {
    own ConChó chó = new ConChó("Mực");
}
```

## Single class inheritance

Declare one base class with `extends`. Public and protected fields and methods are inherited. An underscore-prefixed member stays private to the class that declared it. Different classes can use the same private name independently.
An inherited method at the same argument count requires a valid override.
Another argument count adds an overload.

Instance fields and static properties share the same name checks. Neither can
hide a public or protected field, static property or method in the base chain.

A strong local, embedded field or embedded class element of a list, map or
set may construct a concrete subclass directly. For example,
`Animal petOwner = new Dog();` is valid when `Dog extends Animal`, even if
`Animal` is abstract. The binding exposes the declared type. Construction,
virtual dispatch and destruction use the concrete type. A base view shares
the original weak control block. Existing owners cannot move into these
slots. Collection types themselves remain invariant.

A derived constructor may place `super(...);` first. Its arguments can use constructor parameters. The base constructor completes before the derived constructor body runs. If the base accepts zero arguments, the compiler supplies an omitted `super();`. A derived class can also use default construction when its base can be constructed without arguments.

Every instance starts with its [field defaults](../../tests/language/classes/runtime/construction_defaults.meo),
including inherited defaults, even when no constructor is declared. For
example, an enum field starts at its first member in a local object, an
embedded child and an embedded list element alike.

During [embedded replacement](../../tests/language/classes/runtime/construction_partial.meo),
the new child has a temporary owner until construction succeeds. If a base
or derived constructor throws, cleanup releases the unfinished object and
its attached children. A failed replacement leaves the previous child in
place unless user code changed it or destroyed its owner. A successful
replacement expires weak references to the previous child and its descendants.

```meo
class ĐộngVật {
    string tên;

    constructor(string tên) {
        this.tên = tên;
    }
}

class ConChó extends ĐộngVật {
    int64 tuổi;

    constructor(string tên, int64 tuổi) {
        super(tên);
        this.tuổi = tuổi;
    }
}
```

A base-typed weak variable, field, or parameter can observe a derived object. All views share the same owner and weak control block. Cleanup invalidates weak views before reclaiming the object and releases fields from derived to base.

Concrete and generic classes can extend a specialized generic class. A generic derived class can forward its own type arguments:

```meo
class Item {}
class Box<T : object> {}
class ItemBox extends Box<Item> {}
class TaggedBox<T : object> extends Box<T> {}
```

Base constructors, protected members, virtual dispatch, inherited interfaces, and weak references use the ordinary inheritance rules for each specialization. Type arguments remain invariant. Cycles are rejected, and expanding specialization is limited by the compiler's generic class specialization limit. Extending a type parameter directly, such as `extends T`, is not yet supported.

## Protected and virtual members

Use `protected` before a field or method declaration to allow access from the declaring class and its subclasses. The member uses its usual ownership modifier or plain value type. A protected member uses a name without the private underscore.
Outside the declaring class, protected instance access requires a receiver
typed as the accessing subclass or one of its descendants.

Methods use static dispatch by default. Declare a base method with `virtual` and its replacement with `override`. An override matches the base return type, parameter types and named labels. It may widen protected access to public. For a protected virtual method, write `protected virtual` and `protected override`. Private methods cannot be virtual.

Use `super?.method(...)` in a derived instance method to call the base
implementation directly. The method selected in the base chain must have a
body. The current receiver stays weak. An expired receiver skips argument
evaluation and the receiver is checked again before the call.

```meo
class ĐộngVật {
    protected string tên;

    virtual string mô_tả() {
        return this?.tên;
    }
}

class ConChó extends ĐộngVật {
    override string mô_tả() {
        return `Chó: ${this?.tên}`;
    }
}
```

See [suspension through overrides](../concurrency/atomic.md#virtual-dispatch) before calling a virtual method from a restricted context.

A virtual call selects the most-derived override on the live receiver, including when the caller holds a base-typed weak reference. The receiver stays weak throughout dispatch and the call.

## Weak object returns

Functions and methods can return a weak class or interface reference with an explicit `weak` result type. Callable aliases use the same spelling:

```meo
weak T observe<T : object>(weak T valueView) { return valueView; }
alias Finder<T : object> = weak T Function(weak T);
```

The result is a non-owning weak handle. It can be null or expire when the
target's owner is destroyed or replaces a child. Meo rejects a return
when it can prove that the target belongs to the returning function.
This includes direct returns, local aliases, embedded children and
forwarding calls whose possible targets all return observations of local
owners. A fresh weak collection can also carry a proven local observation.
The compiler tracks the target independently of the collection's owner.
Returning a weak parameter is legal because the caller may still own
the target. See [callable ownership](closures.md#callable-ownership)
for examples and the corresponding rule for bound methods.

Generic arguments can be inferred from parameters or an expected weak result type, or supplied explicitly. Function, method, and callable signatures must agree on the result's class or interface. Cleanup also applies on exceptions and runtime failures. See [52_callbacks](../../examples/52_callbacks/main.meo).

## Object casts

`value is Type` returns `true` when the live object has the given class or implements the given interface. It returns `false` for a mismatch, null, or an expired weak reference. It evaluates its source once and does not keep the object alive. A constructor may test `this` without letting it escape.

`value as? Type` checks the live object's runtime class or implemented interface and returns a weak `Type` reference, or `null` for a mismatch, null, or an expired reference. `value as Type` performs the same check but throws the catchable `InvalidCastException` on failure.

Sources may be strong owners, embedded children, weak references, or `null`; targets are classes or interfaces, including qualified and specialized generic types. Generic specializations have distinct identities. The source is evaluated once. A successful cast shares the weak control block and never owns or extends the object's lifetime, so access still uses `?.`:

```meo
weak Dog dogView = animal as? Dog;
weak Named named = animal as Named;
print((animal as? Dog)?.name() ?? "not a dog");
```

---

[Language reference](README.md) · [Documentation index](../README.md)
