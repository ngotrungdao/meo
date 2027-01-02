# Class copies and field ownership

> **Status:** current · **Authority:** memory rules · **Owner:** ownership

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — A copied child must have complete storage. Release a partially copied tree on failure. Preserve explicit fresh-root copy fallback. The earlier examples below describe the Phase 47 baseline.

## Class copies

If `Base baseView` observes a live `Derived`, `new Base.copy(baseView)`
throws `InvalidCastException`. It cannot slice off the derived fields.
For eligible classes, narrow first with `Derived d = baseView as Derived;`
then use `Derived dOwner = new Derived.copy(d) ?? new Derived();` if a
default object is the desired fallback for absence. The live source must
match the requested type exactly. See [narrowing](../language/interfaces.md).

An eligible class can be copied into a fresh strong local with
`new Class.copy(source)`:

```meo
// stdout:
class Engine {
    int64 power;
}

class Car {
    embed Engine engine = new Engine();
}

void main() {
    own Car originalOwner = new Car();
    originalOwner.engine?.power = 100;

    weak Car observed = &originalOwner;
    own Car copyOwner = new Car.copy(observed) ?? new Car();
    copyOwner.engine?.power = 250;
}
```

The source must be an explicit weak local or parameter of exactly the
destination class. A same-class fallback is required.

The destination must be a fresh strong local. The fallback is evaluated only
when the weak target is null or expired. Use a fresh constructor of the same
class, with any arguments that match its signature. Evaluate those arguments
only on the fallback path. A live weak source produces an independent copy, not a strong
owner for the original object. The form is not available for weak destinations,
embedded fields, static properties, returns, or ordinary function arguments;
assignment still never copies a class.

Copying creates a new independently owned object. Scalars, enums, flags and strings are copied with their
normal value semantics. Owned collections are copied recursively, including empty collections. An embedded child is duplicated with a
fresh identity and a new owner. Weak fields in the copy still observe the
original targets, even when those targets are also copied as children.
Static properties are not copied, and no user constructor runs. The copy
includes the complete base-class field layout. Generic classes and concrete
classes derived from generic bases are eligible; virtual dispatch and
interface implementations remain those of the concrete destination class.
The live source and each copied embedded object must match the destination
class exactly at runtime. A mismatch throws `InvalidCastException` at the
copy site. Neither mismatches nor allocation failures select the fallback.

Use `noncopyable class` to prohibit structural copying, including the
weak-source form with a fallback. This reserved modifier follows
`public` when present and can appear on either side of `abstract`.
The restriction applies to every generic specialization, every subclass
and any class that embeds such an object directly or transitively.
Weak references to the object remain eligible for copying. See
[identity and copying](#identity-and-copying).

Abstract classes, interface declarations, generated capture/task/channel/isolate
types, and classes with an ineligible field are not copyable. Every instance
field, including inherited fields, must be recursively copyable. Callable
fields, native resources, buffers, pointers, tasks, isolates, and owned
collections of class instances are rejected. Recursive embedded class layouts
and copies exceeding 64 embedded/base levels are rejected. These checks apply
to embedded children and base classes too.

**Status — implemented.** Eligible classes support an explicit
fresh copy with `new Class.copy(source) ?? new Class(...)`. The source
must be a named weak local. Write `weak Class source = &original;` before
copying an owner.

## Decision

The language keeps explicit ownership roles and adds a separate class
copy operation. A copy creates a new, independently owned object; it is not
a second owner for the source and does not make ordinary class assignment
copy. This preserves the single-owner rule while avoiding repeated manual
field-by-field reconstruction for simple data classes.

```meo
weak Car observed = &aOwner;
own Car bOwner = new Car.copy(observed) ?? new Car();
```

## Implemented copy contract

The destination must be a fresh strong local. The source must be a weak
local or parameter of exactly the same class. Pass one positional name.
There are no named labels, null literals, expressions, or temporary results.
The form is accepted only in the initializer of a fresh `own` owner. It is not
available for an embedded field, static property, assignment, return, or weak
destination.

An explicit `?? new Class(...)` fallback is required. The fallback
must construct the same class with a matching argument list. It is evaluated only when
the weak target is null or expired; then its fresh object becomes the
destination. If the weak target is live, the fallback is not needed and the
destination is an independent copy of that live target. Copy allocation
failure is still an error and never triggers the fallback.

A live source or embedded child whose concrete type differs from the
destination raises `InvalidCastException`. Copying a derived instance
through a base view cannot silently discard its derived state.

The weak target is looked up immediately before creating the destination.
The copy operation does not suspend or run user code, so the target cannot be
destroyed by another task between that lookup and the field copy. No weak
reference is promoted: a live weak source produces a new object with its own
owner; it never makes the target object strongly owned.

### Identity and copying

A private `final` field can still be duplicated by a structural copy.
For example, if a registry assigns each ticket a unique ID, prevent a
second ticket from acquiring the same ID through `copy`.

```meo
noncopyable class Ticket {
    final int64 _id;
    constructor(int64 idValue) { this._id = idValue; }
}
class Order {
    embed Ticket ticketChild;
    constructor(int64 id) { this.ticketChild = new Ticket(id); }
}
class View { weak Ticket ticketView; }
```

The compiler rejects `new Ticket.copy(...)` and `new Order.copy(...)`
even when a weak source has expired.
The weak field in a copied `View` observes the same ticket and expires with it.
The modifier leaves construction and weak observation unchanged.
The registry remains responsible for issuing unique IDs to constructors.

If a copyable base field holds an instance of a noncopyable subclass,
the existing exact-type check throws `InvalidCastException` during a
copy. The same check applies at the root. A weak fallback runs only on
expiry or null.

### Eligible layouts

The copied class must have a copyable data layout. In particular:

- inherited instance fields are copied, including fields declared by generic
  base-class specializations and fields that are private to a base class;
- a class with a custom constructor is copyable, but the copy bypasses all
  constructors and copies the already-live source fields directly;
- a concrete class derived from a generic base and a generic class
  specialization are both copyable; each specialization gets its own typed
  copier;
- interface implementations and virtual overrides do not prevent copying.
  The new root has the same concrete class, so dispatch and interface checks
  behave exactly as they do on a freshly constructed instance;
- abstract/interface declarations themselves and generated capture, task,
  channel, or isolate support classes remain ineligible;
- every instance field, including inherited fields and fields reached through
  embedded children, must itself be recursively copyable.

Every instance field must be recursively copyable. The following are rejected:

- callable fields and capturing closures;
- native resources, buffers, pointers, and other native-only storage;
- tasks, isolates, and channel-only types;
- owned collections containing class instances (including nested forms);
- recursive embedded class layouts or copy depth over 64 through embedded
  children and the base-class chain.

These checks cover private fields as well as public and protected fields.
Methods and static declarations do not choose the instance layout. Static
state is not copied.

## What the copy contains

| Source field or child | Result in the new object |
| --- | --- |
| Scalar, enum, flags, including inherited fields | Normal value copy |
| `string` | Normal value copy and cleanup; owned string data is independent, while immutable literals may share storage |
| Owned collection, map, or set (`embed`) | Fresh owned storage with recursive value copying; absent stays absent and present-empty stays an independently present empty collection |
| Embedded class child (`embed`) | Fresh child identity owned by the copy; copied recursively |
| Weak field or weak collection entry (`weak`) | A weak observation of the same original target, not a redirect to the copied child |
| Static property | Untouched; remains isolate-owned and outside the instance copy |

The copy does not invoke any class constructor, base-class constructor, or
constructor prologue. It is an explicit structural copy of an already live
object. Weak fields in the copy keep observing the source's original
targets. Existing observers outside the copy never redirect to its fresh
children. A weak-source fallback is ordinary fresh construction. It evaluates
its arguments and runs the selected constructor only for a missing target.

## Implementation and failure behavior

The parser recognizes the `.copy` qualifier while preserving qualified
constructors such as `new models.Car.copy(source)`. The keyword `copy` cannot name a class or module. For a weak
source it also parses the required `?? new SameClass(...)` fallback. Semantic
discovery validates the source, destination, class shape, weak fallback and
recursive field eligibility in both build and check-only paths. The C backend
emits a typed field copier per eligible concrete class and generic
specialization, and fresh collection-copy helpers only for owned collection
fields used by copies. A derived copier copies its immediate base portion
first (which recursively copies the complete base chain) and then its own
fields; it never copies object headers or class descriptors with `memcpy`.
A weak-source declaration tests
`meo_weak_target` once, then either copies that live target or constructs the
default fallback owner.

The new strong root is registered before field work. Embedded children and
collections are attached to it as they are copied. A failed allocation or
copy therefore unwinds the partially initialized destination with the normal
cleanup mechanism, including weak handles, strings, collections and
already-created children. All tracked allocations return to zero after both
success and failure; the source remains untouched.

The main implementation points are:

- [parser statements](../../compiler/src/frontend/parser_statements.c) for the
  fresh-local syntax and `.copy` recognition;
- [semantic capabilities](../../compiler/src/sema/sema_capabilities.c) and
  [specialization discovery](../../compiler/src/sema/sema_specialization.c)
  for eligibility and check-only validation;
- [generated typed copiers](../../compiler/src/codegen/c/emit_c_struct.c) and
  [binding lowering](../../compiler/src/lowering/emit_c_statement_bindings.c)
  for the new root, field copy and cleanup.

## Verification

The regression harness is [class_copy.py](../../tests/language/classes/class_copy.py).
It covers the runnable [example](../../examples/100_class_copy/main.meo),
nested owned collections, static state, strings, weak observations,
live weak sources, live weak parameters, null and expired fallback sources,
unwinding, rejection of ineligible layouts, output preservation, qualified
constructors, custom constructors, generic specializations, inherited
generic fields and generic-interface dispatch on copied instances. Each
positive case also injects every allocation failure once and persistently
and requires zero final tracked bytes. The harness is part of the normal
Windows, Linux WSL and macOS CLI test entry points.

The [copy policy project](../../tests/language/records/record_copy.py) covers
`noncopyable` across package imports, generic specializations, inherited
and embedded state, weak fallback and runtime exact-type checks.

Custom copy implementations, remapping weak references, duplicating native resources
and copying into existing storage remain separate design work.

---

[Memory and ownership](README.md) · [Documentation index](../README.md)
