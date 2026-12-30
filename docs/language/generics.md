# Generic declarations, constraints and inference

> **Status:** current · **Authority:** language rules · **Owner:** language design

An explicit type argument supplies a type that the compiler would otherwise
infer. Both paths check the concrete arguments. Each used specialization
has its own body checks. An unused body can contain a type error that appears
only when a caller specializes it.

```meo
// error: incompatible collection argument
module sample;
void take<T : value>(List<T> w_items) {}
void main() {
    List<string> s_names = new List<string>();
    List<string> w_names = s_names;
    take<int64>(w_names);
}
```

Use `take(w_names)` to infer `string`, or supply `string` explicitly.

## Generic functions

Callable signature aliases can declare constrained type parameters:

```meo
alias Transform<T : value> = T Function(T);

class Labels {
    static string apply(Transform<string> v_transform, string v_input) {
        return v_transform(v_input) ?? "unavailable";
    }
}
```

Each specialization is a concrete callable type; `Transform<string>` is distinct from `Transform<int64>`. Generic alias parameters support the same constraints as generic functions. Aliases can be used in functions, static and instance methods, callable fields and local variables, and imported through modules. A generic function can infer type arguments from a typed generic callable argument, the signature of a function or bound method, or typed lambda parameters. A single direct return expression can also supply result evidence. Callable ownership and capture rules remain unchanged: strong closure owners are local or embedded, while copied callable handles do not extend their lifetime. This does not make an individual closure polymorphic. See [52_callbacks](../../examples/52_callbacks/main.meo).

Captured bindings are read-only in closures, tasks and isolates. To change
a snapshot, initialize a fresh local from it. A captured weak handle can
still be used to call methods on its live target. Meo rejects a returned
handle known to depend on a local closure owner or local method receiver.
See [callable ownership](closures.md#callable-ownership).

Closures may be nested. Values referenced only by an inner closure are carried through the enclosing closures as needed: each closure snapshots its values when it is created, while captured weak references remain weak. An inner closure cannot capture an outer strong owner or embedded object, even indirectly. To reference an outer closure, [copy its callable handle](closures.md#callable-ownership) into a `w_` or `v_` binding before capture. A catch binding cannot be captured. Copy eligible fields first. An embedded inner closure may outlive the invocation that created it; a copied callable handle, including one in a static field, does not keep its owner alive.

Instance methods can be used as callable values with an expected matching signature: `Transform<string> v_format = s_menu.format;` or `w_menu?.format` for a weak receiver. The bound receiver is always weak, even when created from a strong local. The callable can be copied, stored, passed, or returned without extending the receiver's lifetime. Calls through it return null if the receiver is null or expired; void calls are skipped. An ordinary call evaluates arguments before checking availability. An explicit `?.(...)` checks availability both before argument evaluation and before dispatch. Virtual and interface methods dispatch normally. Generic methods can be specialized from the expected callable signature or with explicit type arguments, such as `s_menu.identity<string>`. See [52_callbacks](../../examples/52_callbacks/main.meo).

```meo
// stdout: 42\nBình
import std.console { print };
T identity<T : value>(T v_input) {
    T v_copy = v_input;
    return v_copy;
}

void main() {
    print(identity<int64>(42));
    print(identity("Bình"));
}
```

- A top-level generic function declares one or more type parameters, each with a constraint such as `T : value`. A call can omit the type arguments, as in `identity("Bình")`, or supply the full list explicitly, as in `identity<string>("Bình")`. For an explicit call, place `<` immediately after the function name.
- A nested pattern such as `Pair<T>` can infer `T` from a `Pair<int64>` argument or an expected `Pair<int64>` result. Matching recurses through specializations of the same declaration, including its module.
- Inference matches positional and named arguments to their parameter types. A typed argument provides its value type. An expected result type can fill an unresolved parameter, as in `string v_text = default_value();` for a function returning `T`. Numeric literals use a type already determined by the call when possible and otherwise default to `int64` or `float64`. A bare `null` needs another source of type information. Missing or conflicting inference produces a compiler error.
- Nested calls share type information before literal defaults are chosen. Given `T echo<T : value>(T v_input)`, `int8 v_n = echo(echo(3));` uses the same specialization as `echo<int8>(echo<int8>(3))`. Numeric arithmetic and switch arms made entirely of numeric literals also accept a contextual width. A fractional literal selects `float64` when a slot has no stronger evidence.
- A nullable result context can lift an integer or numeric result into nullable storage. The type argument itself still satisfies the numeric constraint. The left operand of `??` receives a nullable context. Inference preserves the declared ownership of each argument and never converts an owner into a copyable value.
- A `value` type argument can be a supported primitive, string, nullable value, enum, flags type or callable alias. Value parameters use `v_` or `_v_`. A generic function may also return `void`.
- `Sender<T>` and `Receiver<T>` satisfy `value`, `unmanaged` and `hashable` in explicit and inferred calls. A token preserves its direction and generation. Copying it leaves channel ownership unchanged.
- A parameter such as `Sender<T> v_tx` infers the message type from a sender, including inside `List<Sender<T>>`. Receivers preserve their own direction. A sender's message type supplies the expected argument type to `send` and `trySend`. Endpoint tokens cannot themselves be sent as messages, even inside a collection in a record.
- Collection inference matches each nested ownership qualifier. For example, `Map<string, embed List<T>>` can infer `T` from `Map<string, embed List<int64>>`. A map of weak lists cannot substitute for a map of embedded lists.
- A complete C record may be a generic value argument when its by-value fields contain no native pointers. The restriction follows nested records and nullable payloads, including borrowed `cstring` fields. It does not change the record layout or direct C calls.
- Function and method parameters can also use `unmanaged`, `numeric`, or `integer`. `unmanaged` accepts supported numeric and boolean values, `char4`, enums, and their nullable forms; it rejects strings and objects. The implemented `numeric` constraint accepts all signed and unsigned integer widths plus `float32` and `float64`; `integer` accepts all signed and unsigned integer widths. Neither constraint includes `bool` or `char4`. Nullable type arguments do not satisfy `numeric` or `integer`; a parameter of type `T?` may nevertheless use an underlying non-nullable `T` satisfying the constraint.
- `T : hashable` accepts exactly the supported `Map` key and `Set` element value types, including nullable hashable values. This includes all fixed-width integer types and `char4`; it rejects floating-point types (including nullable floats), callable values and objects. Functions, methods, classes and interfaces can use `hashable` directly or combine it with `unmanaged`, for example `T : unmanaged & hashable`.
- A function, method, class, or interface type parameter may name a class or interface constraint, such as `T : Base` or `T : Reader<int64>`. A class bound accepts that class or a subclass. An interface bound accepts that interface or a class implementing it directly or through a base class. Generic interface and base specializations are invariant. A constraint can refer to other type parameters, as in `T : Reader<U>`. Type names follow the declaration's module visibility rules.
- `T : message` accepts value arguments eligible for channel snapshots, including strings and eligible nullable and nested records. The recursive check excludes object references, callable handles, endpoints and C records. Numeric types satisfy `message`. Isolate results follow separate rules. This constraint gives no new ownership rights.
- Join constraints on one parameter with `&`, for example `T : Base & Reader` or `T : numeric & integer`. The argument must satisfy every constraint. Object constraints, including named classes and interfaces, cannot be combined with value constraints. Classes and interfaces can mix value and object constraints on separate parameters.
- A named constraint restricts the class type, not ownership. Function parameters still use weak references, and generic class fields use the usual weak or embedded rules. An interface type satisfies `object` and its own named bound. Its instances are weak views. A specialization requiring embedded interface storage is invalid.
- Generic functions follow the existing module visibility and import rules. One generic declaration per name per module is supported. For a call without explicit type arguments, an ordinary function of the same name and arity takes precedence under the current overload rules.
- The compiler checks the body for each used type tuple and emits one concrete C function per tuple. Recursive calls reuse an existing specialization with the same arguments. The compiler allows 1,024 distinct specializations per build in each of three groups. Functions and methods share one group, classes and interfaces share another, and callable aliases use the third. A repeated use of an existing specialization is valid at the limit. A new tuple beyond the limit produces a diagnostic with the request site and up to eight preceding specializations when available. These compiler budgets do not limit runtime calls.
- Explicit and inferred calls share the same specialization for the same type tuple. It uses normal value copying and scope cleanup, including cleanup of live string values in both caller and callee when an allocation fails.
- Partial type-argument lists and other function constraints are future milestones.

### Generic methods

Classes, including generic classes, can declare generic methods with the
same constraints, explicit arguments, inference and specialization rules
as generic functions. Class methods may also be `static`.

```meo
// stdout: Quantity: 3\nPaid: true
import std.console { print };
class Report {
    string line<T : value>(string v_label, T v_value) {
        return `${v_label}: ${v_value}`;
    }
}

void main() {
    Report s_report = new Report();
    print(s_report.line("Quantity", 3));
    print(s_report.line<bool>("Paid", true));
}
```

On a generic type, the owner type arguments are fixed by the receiver and the method's own arguments are explicit or inferred independently. Static calls use `GenericClass<Concrete>.method<T>(...)`. A method type parameter cannot reuse an enclosing type parameter's name. Class instance methods use a weak receiver. Generic method calls use the existing value and weak-reference cleanup rules, including exception and allocation-failure cleanup. Generic instance methods support `virtual`, `abstract` and `override`. Each override must preserve the base signature, maintain or widen visibility and accept every type tuple allowed by the base. Dispatch selects the implementation on the actual receiver for the requested tuple. Static methods remain nonvirtual. Generic enum methods are unsupported.

### Generic interfaces

```meo
// stdout: 42
import std.console { print };
interface Reader<T : value> { T read(); }
class Counter implements Reader<int64> {
    int64 read() { return 42; }
}

void main() {
    Counter s_counter = new Counter();
    Reader<int64> w_reader = s_counter;
    print(w_reader?.read());
}
```

Generic interfaces accept one or more parameters with any value or object constraint, including named class and interface bounds. Each explicitly supplied type tuple defines a distinct, invariant interface type; `Reader<int64>` and `Reader<string>` are not interchangeable. An object-constrained parameter can be used as a weak method parameter under the usual object rules. Ordinary and generic classes can implement a concrete interface specialization, including one formed from the generic class's own type parameters. Implementations must match the substituted signature and follow the same visibility and dispatch rules as non-generic interfaces.

Interfaces, including generic interfaces, can declare generic methods:

```meo
interface Converter { T convert<T : integer>(T v_value); }
class Example implements Converter {
    T convert<T : numeric>(T v_value) { return v_value; }
}
```

An implementation must be public and match the type-parameter count and the substituted parameter and result types, including ownership, nullability, and named parameter labels. Its constraints may be broader: `numeric` accepts every argument permitted by `integer`. The compiler proves supported built-in and named-bound relationships, including dependent bounds and generic inheritance; it reports an error when it cannot prove the relationship. Calls through interface views use explicit or inferred method type arguments and dispatch to the corresponding concrete specialization.

Interface views remain weak and share the object's weak control block. They may also be stored in weak lists or maps; they never own or extend the lifetime of the target. Inference can follow an implemented generic interface through the static class and its base classes. When several specializations are visible, inference checks fixed arguments, repeated parameters and evidence from other arguments or the expected result. It retries unresolved views after another view supplies a binding. If more than one specialization still fits, supply explicit type arguments. A cast uses the exact runtime specialization.

For example, given a class that implements both `Tag<int64, string>` and `Tag<string, int64>`, a parameter `Tag<int64, T> w_view` infers `T = string`. A parameter `Tag<K, V> w_view` alone leaves two choices. A second parameter `K v_key` supplied with a string selects the second view. The order of interface declarations does not decide the result.

### Weak parameters constrained by object

```meo
// stdout: false\ntrue\ntrue
import std.console { print };
class Note {}

bool expired<T : object>(T w_item) {
    return w_item == null;
}

void main() {
    Note w_saved;
    {
        Note s_note = new Note();
        w_saved = s_note;
        print(expired(w_saved)); // false
    }
    print(expired(w_saved));     // true
    print(expired<Note>(null));  // true
}
```

- A class or interface argument supplies the static reference type for `T`. The parameter uses `w_` or `_w_` to specify weak ownership. A `T : object` type parameter can appear as a weak parameter or be forwarded to another generic call.
- Generic functions and methods can also take a named weak parameter such as `Note w_note`, `Box<T> w_box` or `Reader<T> w_reader`. After substitution the ordinary weak argument rules apply. A matching weak class or interface view can supply nested arguments. The nested arguments remain invariant.
- Inference uses the static class of the argument, including an expired weak reference. A bare `null` supplies no class. A matching weak result destination can determine a missing class argument. Supply it explicitly when neither inputs nor the destination determine it. Conflicting inferred classes produce a compile-time error. Explicit calls can use the ordinary weak upcast rules.
- Use a weak observation of an owner as the argument. A direct `s_` argument is rejected. The call uses the ordinary weak-reference lifetime rules, so it releases its temporary handles on return or runtime failure and cannot extend the object's lifetime. Access through `?.` skips expired targets.
- Function signatures support class type arguments in weak parameters and weak returns. Embedded or strong parameters and ownership returns are outside the supported syntax.

A collection, native resource, buffer, view, native callback, I/O handle,
task, isolate or channel owner cannot itself be a generic type argument.
A concrete weak parameter may still refer to a supported owner type.
For example, `List<T> w_items` infers the element type without copying
the list owner. A channel endpoint is a non-owning token. See the
[type capability table](type-capabilities.md#generic-eligibility).

## Generic callable references

```meo
// stdout: live\nexpired
import std.console { print };
alias Transform<T : value> = T Function(T);
T echo<T : value>(T v_input) { return v_input; }
class Worker {
    T pass<T : value>(T v_input) { return v_input; }
}
void main() {
    Transform<string> v_free = echo;
    Transform<string> v_explicit = echo<string>;
    Transform<string> v_bound;
    {
        Worker s_worker = new Worker();
        v_bound = s_worker.pass;
        print(v_bound("live") ?? "missing");
    }
    print(v_bound("after") ?? "expired");
}
```

The expected alias supplies the concrete parameter and result types. Free
functions, imported functions and static methods need no receiver. A bound
method stores a weak receiver and preserves interface dispatch. In this
example the second call produces `"expired"` after the worker leaves scope.

Ordinary functions take precedence by arity, including when referenced as
values. A mismatch with that overload is an error. Supply an explicit tuple
to select a generic declaration of the same name. Named parameters cannot
be represented by a positional alias. When neither the callable signature
nor other arguments determine a type parameter, provide explicit arguments.
Lambda parameter types remain explicit. A lambda with multiple statements
needs independent evidence for any unresolved result type.

## Generic classes with embedded and weak fields

```meo
// stdout: 42\ntrue
import std.console { print };
class Note {
    int64 v_value;
    constructor(int64 v_value) { this.v_value = v_value; }
}

class Owner<T : object> {
    T e_item;

    constructor(int64 v_value) {
        this.e_item = new T(v_value);
    }
}

void main() {
    Note w_note;
    {
        Owner<Note> s_owner = new Owner<Note>(42);
        w_note = s_owner.e_item;
        print(w_note?.v_value ?? -1);
    }
    print(w_note == null);
}
```

- A class can combine value and object parameters, as in `class Store<T : value, U : object> { T v_item; U w_view; U e_child; }`. Each specialization has independent static storage. Declare every class type argument explicitly. A matching constructor can reuse the declared arguments, as in `Store<string, Note> s_store = new Store();`. The same rule applies to static owners and embedded fields. A constructor for another class or module cannot inherit this tuple. A fully specialized generic class can serve as a class argument, as in `Owner<Owner<Note>>`.
- Use `e_` or `_e_` for an embedded child of an object parameter. Initialize the field with `new T(...)` under the ordinary embedded-field rules. The compiler checks the constructor arguments against the concrete class.
- The compiler emits one concrete class per type tuple. Each instance owns its embedded children. Destroying the owner destroys those children and expires weak observers. If a constructor fails, unwinding releases the child being constructed, any children already attached to the owner, and the owner itself.
- Generic classes currently support constructors, abstract and ordinary methods, interface implementations, inheritance from class specializations, and module imports.

### Weak fields

```meo
class Observer<T : object> {
    T w_item;
}
```

- `T w_item` and `T _w_item` specialize to weak fields of the supplied class. A newly created weak field defaults to `null`. Assign a compatible reference or `null` using the ordinary weak assignment rules.
- When the target is destroyed, the field reads as `null` and `?.` skips access. Replacing or clearing the field releases its previous weak handle. Destroying the observer, including unwinding a failed constructor, releases its handles without destroying any live target.
- One specialization can use both `T e_item` and `T w_alias`. The embedded field owns its child, and the weak field can observe that child.

## Regression coverage

- [Explicit and inferred call tests](../../tests/language/generics/collection_arguments.py)
- [Generic argument matrix](../../tests/language/generics/generic_matrix.py)

---

[Language reference](README.md) · [Documentation index](../README.md)
