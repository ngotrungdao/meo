# Type capabilities and compatibility

> **Status:** current · **Authority:** language rules · **Owner:** language design

Use this document to decide whether a concrete type can be used in a
particular position. The same decision must hold after generic substitution.
Proposed extensions remain unavailable until implemented and verified.

| Question | Reference |
|---|---|
| Where can this binding live, and who destroys it? | [Storage](#storage-and-ownership) |
| Can it be copied, replaced or moved? | [Operations](#copying-assignment-and-transfer) |
| What can cross a function boundary? | [Calls](#parameters-and-results) |
| What can replace a type parameter? | [Constraints](#generic-eligibility) and [declarations](#declaration-rules) |
| What may a container hold? | [Collections](#collection-elements) |
| What can outlive a call or cross an isolate boundary? | [Concurrency](#capture-suspension-and-communication) |

See 11.8 implementation and three-host checks for declaration identity, shared capability decisions and storage encoding.

## Decision rule

1. Resolve the concrete declaration, module, type arguments and nullability.
   Generic specializations are invariant. An individual weak upcast does
   not convert a collection or another generic specialization.
2. Check **every** constraint. Then check the binding mode, storage location,
   operation and lifetime independently. A constraint alone never grants
   ownership, construction, escape, suspension or C ABI permission.
3. Compare the result with the equivalent handwritten concrete declaration.
   Require the same copy, initialization, cleanup and failure behavior.
   Reject an operation whose required safety conditions cannot be established.

**Reading the tables.** Yes and no describe the design. A named condition
restricts permission to that case. **Open** means a design decision is still
needed. Preserve existing supported uses and do not infer new permissions
from an open entry. **Planned** identifies a target beyond current support.
The [ownership specification](../memory/ownership.md), [syntax](README.md),
[concurrency rules](../concurrency/README.md) and [native contracts](../interop/README.md)
remain the detailed contracts for existing programs.

## Storage and ownership

Every managed object has one destruction responsibility. A local root ends
with its lexical scope, a class static root with its isolate, and an embedded
child with removal or parent destruction. Weak observations never prolong
those lifetimes. A value may need allocated storage and cleanup without
being an object owner. A binding's prefix alone cannot describe its lifetime.

| Category | Local binding | Class instance field | Class static |
|---|---|---|---|
| Scalars, enums, flags, strings and eligible nullable values | `v_` | Value | Value |
| Boundary record, including nullable forms | `v_` | No | No |
| Concrete class, including `native.Utf8Decoder` and `process.ChildProcess` | `s_` or `w_` | `e_` or `w_` | Fresh `s_` or weak |
| Interface | Weak | Weak | Weak |
| Abstract class | Weak or fresh concrete subtype owner | Weak or embedded concrete subtype | Weak or fresh concrete subtype |
| List, map, set | `s_` or `w_` | Embedded or weak | Fresh strong or weak |
| Capturing closure environment | Strong | Embedded | No owner |
| Callable handle, including bound method | Value or weak handle | Value handle | Value handle |
| NativeResource | Strong | Embedded with exact typed contract | No |
| NativeBuffer, NativeView, NativeCallback | Strong local | No | No |
| TCP listener | Strong local | No | No |
| TCP stream | Strong local | No | Only direct acceptance into an [embedded static map entry](../stdlib/networking.md#static-tcp-stream-maps) in the experimental compiler |
| NativePtr, NativeConstPtr | Opaque address value | No | No |
| Task, Isolate | Strong or weak | Embedded or weak | No owner |
| Channel | Strong only | No | No |
| Sender, Receiver | Non-owning value token | Token only | Token only |
| [`ReceiveResult<T>`](../concurrency/channels.md#using-channels) | Initialized immutable `v_` | No | No |
| Exception | Catch binding | No | No |
| void | No | No | No |

- Strong object roots require fresh construction in their destination.
  Top-level strong globals and strong instance fields are prohibited.
  A static value field is distinct from a static strong root.
- A class owns its embedded fields and observes weak fields. An explicit
  class copy duplicates eligible children and preserves weak targets.
  See [class migration](../guides/migration.md).
- A strong NativeView local owns the view descriptor only. Its source can
  expire. Header-backed C structs have separate field rules for native
  addresses. An opaque C tag has no ordinary by-value storage.
- A channel endpoint carries direction, identity and generation. Copying it
  leaves the channel owner and its shutdown obligation unchanged.

## Copying, assignment and transfer

| Binding or slot | Copy | Replace or reassign | Explicit transfer | Cleanup or expiry |
|---|---|---|---|---|
| Boundary record | Recursive value copy | Mutable unless final | No | Release owned strings and collections on replacement or exit |
| Primitive, enum, flags, eligible C record | Yes | Mutable slot | No | Inline value |
| String | Value copy | Mutable slot | No | Clean old value and partial copies |
| Nullable value | Copy presence and present payload | Mutable slot | No | Clean present payload only |
| Strong object, collection or closure | No ordinary copy; an eligible plain-data class may use explicit `new Class.copy(source)` | No | No | Scope or isolate cleanup |
| Weak reference or callable handle | Handle only | Mutable slot | No | Target may expire independently |
| Embedded object | No | Fresh child or removal where supported | No | Destroy displaced subtree |
| NativeResource owner slot | No | Checked acquisition or transfer | Inside `unsafe` with matching contract | Close once per generation |
| Weak resource parameter | No escape | No | No | Caller retains release duty |
| Buffer, view, callback or I/O owner | No | No ordinary rebinding | No | Type-specific close or invalidation |
| Task, isolate or channel owner | No | No ordinary rebinding | No | Cancellation or shutdown protocol |
| Endpoint | Token only | Mutable value | No | Expired token retains no channel |
| Raw native pointer | Address only | Compatible address | No ownership | External lifetime |

Changing a field or collection's contents is independent of rebinding its
owner. A resource move leaves the source closed. A permitted move preserves
live views of the moved handle. Close invalidates old views before release.
Outstanding backend access may defer physical release and delay shutdown.
An independent field can acquire a [fresh factory result](../interop/native-resources.md#direct-resource-field-construction)
while closed. A worker may use the open handle under a checked
[`runAsync` borrow](../interop/readiness.md#package-operations). The field keeps
its release obligation. See [explicit transfers](../interop/native-resources.md#explicit-resource-transfers) and
[outstanding operations](../memory/lifetime.md#outstanding-asynchronous-operations).

The explicit exception is a fresh class copy, not a second owner for the
source. It requires eligible plain-data classes and recursively
copyable fields. A `noncopyable class` blocks structural copying through
inheritance and embedded fields. See [class copies](../memory/copying.md#class-copies).

## Expression compatibility

Assignment, comparison and generic eligibility are separate questions.
Use the [conversion rules](types.md#numeric-conversions) for exact ranges.

| Input | Assignment and conversion | Equality and inference |
| --- | --- | --- |
| Fixed-width integers | Literals can take a contextual type. Use explicit methods between widths. | Matching types compare by value. Integer satisfies numeric. |
| Floating point | Widen `float32` to `float64` or explicitly narrow the other way. Same-width float conversion methods are undefined. | IEEE comparison. Floating-point values do not satisfy hashable. |
| `bool`, `char4` | Both support `toString()`. Only `char4` has numeric scalar conversions. | Both support equality. Neither satisfies numeric or integer. |
| Nullable value | A present value fits matching optional storage. A read needs proof of presence or explicit handling before use as a non-null value. | Compare presence first. Infer the full optional type until refined by a guard or proven present store. Preserve the declared slot type for later writes. |
| Weak object | Preserve class or interface compatibility. No promotion to an owner. | Null tests observe liveness. A weak result can expire before use. |
| Callable | Preserve the exact signature. Only the local closure owner guarantees direct availability. | A potentially skipped value call has one nullable layer. Weak results retain weak semantics. |
| Constructed generic type | Check all constraints and invariant arguments. | A legal upcast of a single reference does not imply generic covariance. |

[Primitive method resolution](../../compiler/src/sema/sema_expressions.c)
supplies the exact result for inference, exception flow and lowering.
Indexing a list preserves its element type. Map lookup also permits
absence. For a nullable map value, `containsKey` distinguishes a stored
null from a missing entry. A guard on one lookup cannot promote another
lookup. Copy the result into a stable local before testing it.

A `tryTo` result remains nullable even when that particular conversion
always succeeds. A contextual hint can use its underlying type. The same
callable availability rule governs inference and code generation.
[Regression cases](../../tests/language/expressions/runtime/type_consistency.meo) compare
explicit and inferred calls, nullable equality, callable results and weak
interface expiration. The [generic matrix](../../tests/language/generics/generic_matrix.py)
checks type arguments independently of expression conversion.

Runtime-backed collection tags still require separate classification in
8.1. Native ABI types retain their own representation and lifetime checks.

## Parameters and results

| Category | Ordinary Meo parameter | Ordinary Meo result |
|---|---|---|
| Values, including supported nullable and managed values | Value | Value |
| Boundary record | By value in a top-level function | By value from a top-level function |
| Class or interface | Weak | Explicit weak result |
| Collection | Weak with matching shape and ownership | No general collection result |
| Callable | Handle | Handle, never a capturing environment owner |
| NativeResource | Synchronous weak access under a concrete contract | Explicit transfer inside `unsafe` under a matching contract |
| NativeBuffer | [Scoped read-only or mutable access](../interop/native-views.md#scoped-buffer-parameters) | No owner result |
| NativeView | Only a read-only [reply handler view](../interop/callbacks.md#ordered-synchronous-replies) during dispatch | No owner result |
| NativeCallback, I/O owner | No ordinary owner parameter | No owner result |
| NativePtr, NativeConstPtr | Address value | Address value |
| Task, Isolate | Weak | No owner result |
| Channel | Pass an endpoint | No owner result |
| Sender, Receiver | Direction-specific token | Token subject to channel lifetime |
| `ReceiveResult<T>` | No | Only the built-in receive methods |
| Exception | Catch binding only | Throw or rethrow |
| void | No | Yes |

### Passing arguments

Ordinary Meo functions, methods, constructors and callable invocations
accept values and weak references. Never pass an owner directly. The
same check applies to generic specializations and private names. A receiver
is separate from the arguments inside the parentheses.

| Expression | As an argument | Example or correction |
| --- | --- | --- |
| Value local or value expression | Yes, if compatible | `print(v_count)` |
| Weak local, parameter, field or weak result | Yes, if compatible | `use(w_item)` |
| Strong local or class static root | No | `Item w_arg = Store.s_item;` then `use(w_arg)` |
| Embedded class or collection field | No | `Item w_arg = s_box.e_item;` then `use(w_arg)` |
| Embedded field on a weak parent | No, even with optional access | `Item w_arg = this?.e_item;` then `use(w_arg)` |
| Capturing closure owner | No | Pass a compatible weak callable view |

An empty slot gives a null view. Replacing a child expires observers of
the old child. The view cannot keep the parent or child alive. In a regular
method, `this.e_item` has a separate receiver error because `this` is weak.
See [working calls](functions.md#borrowing-an-object) and [weak access](../memory/lifetime.md).

An indexed observation of an owned element is already a weak result.
Constructing a fresh child in an owning collection slot is an insertion
operation. It cannot adopt an existing owner. C imports and native handle
transfers have separate [native contracts](../interop/native-resources.md).

Collection parameters use ordinary
weak semantics. A `NativeBuffer w_data` reference grants synchronous
access to caller storage. The caller alone destroys it. A callee can
forward a compatible reference but cannot capture it or suspend while
holding it. A throw ends the call and preserves writes already made.

Buffer arguments can
share a buffer only when all scoped accesses are read-only. A local view
inherits read-only access from its backing buffer. A `const NativeView`
reply parameter instead borrows provider bytes for one dispatch and cannot
be supplied by an ordinary call.

At a [C export](../interop/c-export.md#c-library-exports), the adapter owns a temporary
copy of each input buffer. The C caller gets separate output only on
success. Meo rejects direct strong arguments and scoped forwarding to a resizable export.

A class cannot store a [boundary record](records.md#boundary-records) or a
collection containing one, even through a weak view. Constructors and
methods also exclude these types in their signatures and bodies. A
top-level function may take both an object and a participating record.
A class may hold a sender or receiver handle. A receive result containing
a record follows the record restriction even if only its status is read.
Scalar receive results remain legal in methods.

Use an explicit weak argument. A weak result may already have expired on return. A resource
parameter cannot escape, close, replace, transfer or suspend. A mutable
parameter permits only supported pointee operations. See
[weak resource parameters](../interop/native-resources.md#weak-resource-parameters).

Native consuming parameters, borrowed buffers, callback registration and
export adapters have their own C contracts. An ordinary Meo call cannot
consume a resource just because a native binding can. Generic C exports
remain prohibited. No row grants a new C representation.

## Generic eligibility

The columns describe the **actual type argument**. `message` implements the snapshot rule
from the [original design](classes.md).
Generic arguments pass the ordinary storage checks first. A
[boundary record](records.md#boundary-records) is eligible as a direct
channel payload and as data within another record. It cannot be a type
argument to a user-defined generic, including one constrained by `message`.

| Argument | value | unmanaged | numeric | integer | hashable | object | message |
|---|---|---|---|---|---|---|---|
| Signed or unsigned integer | Yes | Yes | Yes | Yes | Yes | No | Yes |
| float32, float64 | Yes | Yes | Yes | No | No | No | Yes |
| bool, char4, enum, flags | Yes | Yes | No | No | Yes | No | Yes |
| string | Yes | No | No | No | Yes | No | Yes |
| Nullable eligible value | Yes | Payload | No | No | Payload | No | Payload |
| Callable handle | Yes | No | No | No | No | No | No |
| Class declaration | No | No | No | No | No | Yes | No |
| Interface declaration | No | No | No | No | No | No | No |
| Owner of collection, closure, resource, buffer, view, callback, I/O, task, isolate or channel | No | No | No | No | No | No | No |
| Sender or Receiver | Yes | Yes | No | No | Yes | No | No |
| Raw pointer or opaque C tag | No | No | No | No | No | No | No |
| Boundary record | No | No | No | No | No | No | No |
| Complete pointer-free C record | Yes | Yes | No | No | All fields | No | No |
| Record containing a native pointer by value | No | No | No | No | No | No | No |
| Exception or void | No | No | No | No | No | No | No |

[Generic iteration](iteration.md#generic-iteration) has a separate
source constraint. A weak `S : iterable<T>` parameter can observe a list,
map, set, iterable class or iterable interface. The table still governs
the element `T` and both map or cursor slots in `S : iterable<K, V>`. Generic methods
and free functions share these rules. Embedded object items yield weak slots.

**Payload** applies only where nullable storage exists. For `T : integer`,
the formal parameter `T?` can hold an absent integer with `T = int64`.
The substitution `T = int64?` fails the constraint. A weak reference is
already expirable and does not use nullable value storage.

**All fields** includes nested fields. A native pointer disqualifies
an otherwise eligible record, including through nested fields. This
includes native constant pointers and C string addresses.
Endpoints compare and hash by token identity. Copying an endpoint does
not give the holder an additional permission or extend the channel lifetime.

### Generic compatibility matrix

The [matrix runner](../../tests/language/generics/generic_matrix.py) tests the table
above against all seven built-in bounds. It forces explicit substitutions
in free functions, static methods, callable aliases, classes and interfaces.
Additional cases exercise named class and interface bounds, inherited
implementations, generic interfaces and intersections.

Each case compiles separately. Success requires C output. Rejection
requires a type or declaration diagnostic and no output. The import
control guards the network and process owner cases. A closure's owning
environment has no separate type argument syntax. Its callable handle is
tested here, with capture and lifetime covered by runtime tests.
The runner checks the specific ownership diagnostic for every built-in
owner family, including qualified network, process and decoder types.
The nesting cases exercise repeated uses at depths 64 and 128 and
require a depth diagnostic at 129. These parser limits are separate from
the per-family specialization limits.

`validate_generic_layout` checks pending uses after fields are ordered.
Early and late substitutions share `satisfies_layout_bound` for unmanaged
storage and hashability. The first pending use supplies the error location.
This does not change copy, release or native calling conventions.

### Constraint implications

| Given | Safe conclusions |
|---|---|
| integer | numeric, unmanaged, hashable, value and message |
| numeric | unmanaged, value and message |
| unmanaged | value |
| hashable | value |
| message | value, eligible for a channel snapshot |
| Named class bound | object and the required subtype relationship |
| Named interface bound | object and implementation of that interface |
| Multiple bounds | Intersection of all requirements after substitution |

A float is numeric and fails the hashable test. A string is hashable and
requires managed storage. Both `Reader<int64>` and a class implementing it satisfy
that interface bound and `object`. An accepted subtype need not be constructible. Check construction
separately. Reject mixed object and value requirements. An implementation
of a generic interface method must accept every type tuple the interface
permits. Reject narrower or unprovable contracts.

### Shared compiler rules

- [Constraint handling](../../compiler/src/frontend/parser_constraints.c) expands
  built-in implications for declarations, concrete numeric types and interface
  proofs. Named bounds use the complete argument tuple, including enclosing types.
  Repeating a bound or adding one already implied by the other bounds
  does not change the accepted types. For example, `integer & numeric`
  requires an integer. `numeric & hashable` implies `integer` while floating
  types are ineligible as map keys. Neither `unmanaged` nor `hashable`
  proves `message` because endpoints satisfy both but cannot be sent.
- [Named bound checks](../../compiler/src/frontend/parser_generic_validation.c)
  use the same class and interface relationships for fixed and substituted
  arguments. Declarations reject unrelated base classes, wrong arity and
  incompatible object and value requirements even on unused templates.
  Given `T : Payload<U?>` and `Payload<P : hashable & message>`, an
  implementation can require `U : hashable & message`. Nullable storage
  preserves these payload requirements but cannot satisfy `numeric`,
  `integer` or `object`. An interface implementation must accept every
  tuple permitted by its contract.
- Open arguments on the same inheritance chain may coincide. Check
  invariant arguments after substitution, including enclosing and later
  parameters. Layout checks can wait until forward-declared fields are known.
  These proofs never change ownership or extend a weak lifetime. See the
  [combined constraint test](../../tests/language/generics/runtime/generic_unified_constraints.meo)
  and [compiler cleanup test](../../tests/memory/allocations/runtime/generic_unified_cleanup.meo).
- [Semantic inference](../../compiler/src/sema/sema_inference.c) binds arguments
  and matches type patterns for ordinary calls, methods and callable signatures.
  Collections supply element types and ownership from their storage descriptors.
  [Expression typing](../../compiler/src/sema/sema_expressions.c) provides
  contextual hints and full value types. Generic arguments and switch
  results use the full types, including nullable storage, weak access
  and map lookup results. Pattern bindings are scoped to each switch arm.
  The [standalone semantic test](../../tests/language/expressions/providers/semantic_expression_probe.c)
  links without the C backend. The [runtime cases](../../tests/language/generics/runtime/generic_expression_types.meo)
  check single evaluation, receiver lifetime and managed values.
- [Specialization](../../compiler/src/frontend/generic_instances.c) keys each
  declaration by its ordered argument tuple. Forward-declared value types use
  module-qualified names until their declarations are available. Each class
  and value instance links back to its entry for nested matching.
- [Specialization discovery](../../compiler/src/sema/sema_specialization.c)
  visits concrete bodies and static initializers, including bodies introduced
  by generic interface dispatch. Each implementation must match its specialized
  interface signature. Once discovery finishes, lowering can reuse instances
  but cannot create new ones. The standalone test inspects the resolved calls
  before emitting C. The [runtime test](../../tests/language/generics/runtime/generic_discovery.meo)
  covers nested dispatch and a list element supplying a generic result type.
- The [shared type test](../../tests/language/generics/runtime/generic_shared_types.meo) combines
  explicit and inferred calls, a class, an interface, a bound method,
  a callable alias and a list.

**7.5.5 — Callable and method consistency.** The
[signature checks](../../compiler/src/sema/sema_callable.c) and [capture checks](../../compiler/src/sema/sema_capabilities.c)
select ordinary overloads by arity and validate full signature identity.
Generic references use the [same inference rules](../../compiler/src/sema/sema_inference.c)
as calls. A specialized method retains its enclosing type arguments.
Capture analysis selects only free bindings and clears ownership on copied
callable handles. [C generation](../../compiler/src/lowering/emit_c_closure.c)
constructs the environment and emits cleanup. See the
[callable tests](../../tests/language/generics/runtime/generic_callable_context.meo)
and [module tests](../../tests/language/modules/projects/generic_callable_app/main.meo).

### Declaration rules

| Declaration | Current entry requirement | Guideline for 7.5 |
|---|---|---|
| Function, method, callable alias | Any implemented constraint family | Share constraint evaluation and inference |
| Class | Value and object bounds can appear on separate parameters | Check each field, constructor, method and static property after substitution |
| Interface | Any value or object constraint family | Check each concrete argument against all bounds |

The [generic class and copy test](../../tests/language/generics/runtime/generic_class_struct.meo)
checks nested nullable storage, deep collection copies, child replacement,
weak expiry and embedded child destruction. The
[managed lifetime test](../../tests/language/generics/runtime/generic_managed_lifetime.meo)
checks closure expiry, partial construction, replacement and static storage
per specialization. The [native checks](../../tests/interop/providers/native_type_capability_tests.py)
apply the same pointer restrictions to generic classes and C records.

Generic resource ownership transfer remains a separate design decision.
No inferred type may bypass the explicit argument checks.

## Collection elements

| Element | List or map value | Map key or set element | Ownership rule |
|---|---|---|---|
| Ordinary value or supported nullable value | Yes | Only if hashable | Value copy |
| Callable handle | Handle only | No | Environment may expire |
| Class | Explicit weak or embed | Supported weak or embedded identity form | Weak observation or exclusive child |
| Interface | Weak | Weak identity where supported | No embedded instance |
| Nested collection | Explicit weak or embed | Supported identity forms only | Validate each level |
| Sender, Receiver | Token | Token identity | Non-owning |
| Boundary record | Yes, in boundary data | All fields hashable | Recursive value copy |
| Complete C record | Supported value forms | All fields hashable | Existing native contract |
| Native owner, raw pointer, task, isolate, channel, exception, void | No | No | No implicit owner storage |

A literal null cannot occupy weak storage in a list, map or set. This
includes weak keys on insertion and indexed writes. A weak expression must
still designate a live target at runtime. Identity searches and removals
accept null and report a miss. Nullable value storage still accepts null.
Collection parameters keep the exact element types, ownership and
nullability after substitution, whether type arguments were inferred or
supplied explicitly.

Identity keys have a separate lifetime protocol. They do not make a class
satisfy `hashable`. Ownership qualifiers must match at every level. A class
that owns a resource can itself be embedded where classes are legal.

**7.5.7 — Collections and messages.** The shared
[collection shape](../../compiler/src/types/sema_types.c) exposes each
member's type, nested collection and class referent. Inference, argument
discovery, class copying and channel validation use this information.
A weak reference can be copied locally but cannot travel in a channel.
All collection positions inside a record exclude object references,
including class instances and weak links to nested collections.
A class field cannot store a record inside a collection either.
Value keys and `hashable` use `map_key_supported`. A channel and both
endpoint directions validate their payload through the same recursive
check as `message`. See the [snapshot test](../../tests/concurrency/channels/runtime/channel_collections.meo).

## Capture, suspension and communication

| Category | Same-isolate closure capture | Across suspension in declaring scope | Channel payload | Isolate capture / result |
|---|---|---|---|---|
| Scalar, enum, string, eligible nullable value | Snapshot | Yes | Copy | Copy / copy |
| Strong root or embedded owner | No. For a closure, [create a handle first](closures.md#callable-ownership) | While owned | No | No / no |
| Weak object or callable handle | Handle only | Revalidate target | No | No / no |
| Weak resource parameter or scoped native access | No | No | No | No / no |
| Native owner or view | No owner capture | While owned, revalidate views | No | No / no |
| Raw pointer | No | External lifetime only | No | No / no |
| Sender, Receiver | Token | Check generation | No | Explicit endpoint / no |
| `ReceiveResult<T>` | No | Yes | No | No / no |
| Boundary record | No | Yes | Recursive snapshot | No / no |
| Pointer-free C record, including nested | Snapshot | Yes | No | No / no |
| C record containing a native pointer at any depth | No | External addresses require valid lifetimes | No | No / no |
| Exception | Copy eligible fields instead | Unwinder rules | No | No / no |
| void | No | No payload | No | No / empty result |

An operation may still be prohibited in an atomic block or during cleanup.
Task and isolate results exclude boundary records, references, embedded collections,
endpoints and callable handles. Strings are permitted. An ordinary
task can capture or return a header-backed C record only if its entire
by-value layout is pointer-free. The same capture restriction applies
to closures and includes nullable records and nested collection elements.
Copy an eligible field into a local first. An isolate cannot capture or
return any C record. See [communication checks](../../tests/concurrency/channels/completion_types.py). A raw address stored
across a yield has no runtime lifetime guarantee. A scoped native access
cannot be extended this way.

For example, assume the C header declares the following layouts.
Reading only the ID inside the task still captures the entire outer record.

```meo
extern "C" struct Address { NativePtr v_ptr as "ptr"; }
extern "C" struct Request { Address v_address as "address"; int64 v_id as "id"; }

void inspect(Request v_request) {
    // Rejected even in unsafe. Request contains Address.v_ptr.
    // Task<int64> s_bad = async { return v_request.v_id; };
    int64 v_id = v_request.v_id;
    Task<int64> s_ok = async { return v_id; };
    int64 v_result = await s_ok;
}
```

The same extraction works before creating a closure. Copying a C pointer
would copy its address without keeping the pointed-to storage alive.

---

[Language reference](README.md) · [Documentation index](../README.md)
