# Abstract classes, interfaces and narrowing

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Abstract classes and interfaces

An interface switch pattern must pass the same compatibility test as
`is`. An impossible type is rejected even in a later case. A live match
binds a weak reference in the arm. Reassigning the subject loses its
narrowing. Inside a closure, test the captured subject again before using
a derived member. See [switch syntax](control-flow.md).

Use `abstract class` for a class that supplies shared state or behavior without allowing direct construction. An abstract class can have fields, constructors, ordinary methods, and bodyless `abstract` methods. Abstract methods are implicitly virtual. Concrete descendants must implement them with `override` before they can be constructed.

Generic classes may also be abstract, for example `abstract class Box<T : object>`. Each specialization follows the same construction, override, weak-reference, and cleanup rules. Abstract methods may declare their own type parameters under the [generic method rules](generics.md#generic-methods).

An `interface` lists public method signatures without bodies. A class declares interfaces with `implements` after its optional `extends` clause. Separate multiple interfaces with commas. A concrete class must supply a matching public implementation, which may be inherited. An ordinary method can implement an interface signature. Use `override` when replacing a virtual or abstract class method.

An abstract class may leave an interface method for a descendant to implement.
If several interfaces require the same method name and arity, one method must satisfy
them all. Incompatible signatures, including different named parameter labels,
are rejected when the abstract class combines the interfaces. Generic bounds
may differ if the implementation accepts every type each interface permits.
See [shared interface dispatch and weak lifetime](../../tests/language/expressions/runtime/inheritance_contracts.meo).

```meo
// stdout: Gâu!
import std.console { print };
interface CóÂmThanh {
    string âm_thanh();
}

abstract class ĐộngVật implements CóÂmThanh {
    abstract string âm_thanh();
}

class ConChó extends ĐộngVật {
    override string âm_thanh() {
        return "Gâu!";
    }
}

void main() {
    ConChó s_chó = new ConChó();
    CóÂmThanh w_âm_thanh = s_chó;
    print(w_âm_thanh?.âm_thanh());
}
```

An interface view is a `w_` reference to an object whose class declares that interface directly or inherits the declaration. Calls dispatch to the concrete implementation through `?.`. The interface view shares the object's owner and weak control block with its class views.

### Smart-cast examples

A smart cast lets code use a weak local or parameter as the tested type inside a direct `if` true branch, without a separate cast:

```meo
// stdout: Rex
import std.console { print };
class Animal {}
class Dog extends Animal {
    string name() { return "Rex"; }
}

string describe(Animal w_animal) {
    if (w_animal is Dog) {
        return w_animal?.name() ?? "expired";
    }
    return "not a dog";
}

void main() {
    Dog s_dog = new Dog();
    Dog w_dog = s_dog;
    print(describe(w_dog)); // Rex
}
```

Nested direct tests on the same weak binding keep compatible types together.
For example, inside `if (w_base is Score<int64>)` followed by
`if (w_base is Label)`, the inner branch can call both `w_base?.score()`
and `w_base?.label()` and still read fields declared by `Base`. A function
taking `Score<T>` can infer `int64` there. Multiple matching specializations
require enough evidence to distinguish them or explicit type arguments.
See the [working example](../../tests/language/nullable/runtime/smart_views.meo).

The declared type still controls assignment. Assigning a new `Base` to
`w_base` clears all the old proofs. The inner proof survives a join only when every
continuing path establishes it.

An explicit cast remains available when preferred:

```meo
string describeExplicit(Animal w_animal) {
    Dog w_dog = w_animal as? Dog;
    return w_dog?.name() ?? "not a live dog";
}
```

The smart-cast reference remains weak: the owner can destroy the object even within the branch, so `?.` and an expiration fallback are still needed. For example, given a live kennel containing a dog:

```meo
class Kennel { Dog e_dog; }

void showExpiration(Kennel w_kennel) {
    Animal w_pet = w_kennel?.e_dog;
    if (w_pet is Dog) {
        w_kennel?.e_dog = null;
        print(w_pet?.name() ?? "expired"); // expired
    }
}
```

An unchanged local keeps its tested type across `yield()` and `await`.
For example, after `w_pet is Dog`, you can still call
`w_pet?.name() ?? "expired"` when execution resumes. The owner may have
removed the dog while you waited. A closure or task that captures
`w_pet` starts with its declared type and must repeat the test.
See [suspension, captures and mutation](../internals/semantic-analysis.md#suspension-captures-and-mutation).

Assigning the local invalidates its smart cast; test it again before using the new type:

```meo
class Cat extends Animal {}

void showReassignment(Animal w_animal, Cat w_cat) {
    if (w_animal is Dog) {
        print(w_animal?.name() ?? "expired");
        w_animal = w_cat;
        if (w_animal is Cat) {
            print("Now a cat");
        }
    }
}
```

After an `if`, the compiler keeps facts that hold on every path reaching
the next statement. A missing `else` contributes the false outcome. A path
that returns, throws, rethrows, breaks or continues does not participate
in that join. A write on a continuing path clears the old proof, including
when the write occurs inside another `if`.

```meo
string describeGuarded(Animal w_pet, string? v_prefix) {
    if (!(w_pet is Dog)) { return "other"; }
    if (v_prefix == null) { return "unnamed"; }
    return v_prefix + (w_pet?.name() ?? "expired");
}
```

Both guards leave a single continuing path. The string is present and the
weak reference can still expire. Separate branches can also establish
compatible views, such as two subclasses sharing a base or interface.
See [guard clauses](../../tests/language/control/runtime/branch_guards.meo) and
[control transfers](../../tests/language/expressions/runtime/branch_exits.meo).

A `while` test narrows the body on every iteration. After the loop, a
proof must hold both when the test fails and on every reachable `break`.

```meo
int64 countOrDefault(int64? v_n) {
    while (v_n == null) { v_n = 3; }
    return v_n;
}
```

A `continue` sends the current facts back to the next iteration. A `for`
source may be empty, so the body alone cannot guarantee a value after
the loop. Each switch arm starts with the facts available after evaluating
the subject. A call in one arm cannot invalidate the receiver in another.
After a switch expression, the receiver must still be live on every arm
to keep that guarantee. A switch statement joins local facts from reachable
arm exits and any unmatched path.

A catch can use a proof that holds on every failure path that can reach that handler.
For example, if `fetch()` throws before replacing a present local, the
catch can still read its old value. A later failure after a successful
replacement sees the new value.

```meo
exception Missing {}
exception Ready {}
int64 checked(int64? v_number) {
    try {
        if (v_number == null) { throw Missing(); }
        throw Ready();
    } catch (Missing v_missing) { return 0; }
    catch (Ready v_ready) { return v_number; }
}
```

Only the second throw can reach the `Ready` handler, so `v_number` is
present there. An earlier call with unknown exceptions could also reach
that handler and would require a fresh guard.

A `finally` block runs before a pending return, break, continue or exception
leaves the region. Its writes affect the resumed path. The finalizer itself
can also run during cancellation or fatal unwinding, so a value established
partway through the protected body may need another guard inside `finally`.
See [exception and cleanup control flow](../internals/semantic-analysis.md#exception-and-cleanup-control-flow).

A short-circuit expression uses the facts that let execution reach its right operand.
Both of these expressions can call `ok()` on a `Dog` when `w_pet` is declared as `Animal`.

```meo
bool v_matches = w_pet is Dog && (w_pet?.ok() ?? false);
bool v_allowed = !(w_pet is Dog) || (w_pet?.ok() ?? false);
```

Negation swaps the true and false branches. Comparing a Boolean condition
with `true` or `false` has the corresponding effect, in either operand order.
For example, the `else` branch of `if (!(w_pet is Dog))` can use the Dog
view. A failed type test alone cannot establish a live target or a different
class. When multiple paths reach a branch, only shared type proofs survive.
The [Boolean examples](../../tests/language/nullable/runtime/smart_boolean.meo) also show
why repeated type tests must still check for weak expiration.

Smart casts do not propagate into closure captures or apply to fields or collection elements. Constructor `this` cannot escape through a cast. See [83_object_casts](../../examples/83_object_casts/main.meo).

---

[Language reference](README.md) · [Documentation index](../README.md)
