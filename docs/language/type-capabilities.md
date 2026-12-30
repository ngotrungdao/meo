# Type capabilities

> **Status:** current · **Authority:** normative language design · **Owner:** type capabilities

**Phase 7.5.1 · Design guideline and compiler audit**

Use this document to decide whether a concrete type can be used in a
particular position. The same decision must hold after generic substitution.
The [audit](#compiler-audit) records where the compiler differs. Proposed
extensions remain unavailable until implemented and verified.

| Question | Reference |
|---|---|
| Where can this binding live, and who destroys it? | [Storage](#storage-and-ownership) |
| Can it be copied, replaced or moved? | [Operations](#copying-assignment-and-transfer) |
| What can cross a function boundary? | [Calls](#parameters-and-results) |
| What can replace a type parameter? | [Constraints](#generic-eligibility) and [declarations](#declaration-rules) |
| What may a container hold? | [Collections](#collection-elements) |
| What can outlive a call or cross an isolate boundary? | [Concurrency](#capture-suspension-and-communication) |
| What needs compiler work? | [Findings and reproductions](#compiler-audit) |

See [11.8 implementation and three-host checks](../records/phase-11/phase-11-capabilities.md) for declaration identity, shared capability decisions and storage encoding.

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
The [ownership specification](ownership.md), [syntax](syntax.md),
[concurrency rules](concurrency.md) and [native contracts](io-and-native.md)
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
| TCP stream | Strong local | No | Only direct acceptance into an [embedded static map entry](syntax.md#static-tcp-stream-maps) in the experimental compiler |
| NativePtr, NativeConstPtr | Opaque address value | No | No |
| Task, Isolate | Strong or weak | Embedded or weak | No owner |
| Channel | Strong only | No | No |
| Sender, Receiver | Non-owning value token | Token only | Token only |
| [`ReceiveResult<T>`](concurrency.md#using-channels) | Initialized immutable `v_` | No | No |
| Exception | Catch binding | No | No |
| void | No | No | No |

- Strong object roots require fresh construction in their destination.
  Top-level strong globals and strong instance fields are prohibited.
  A static value field is distinct from a static strong root.
- A class owns its embedded fields and observes weak fields. An explicit
  class copy duplicates eligible children and preserves weak targets.
  See [class migration](../guides/class-migration.md).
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
An independent field can acquire a [fresh factory result](syntax.md#direct-resource-field-construction)
while closed. A worker may use the open handle under a checked
[`runAsync` borrow](async-runtime.md#package-operations-789). The field keeps
its release obligation. See [explicit transfers](syntax.md#explicit-resource-transfers) and
[outstanding operations](ownership.md#outstanding-asynchronous-operations).

The explicit exception is a fresh class copy, not a second owner for the
source. It requires eligible plain-data classes and recursively
copyable fields. A `noncopyable class` blocks structural copying through
inheritance and embedded fields. See [class copies](syntax.md#class-copies).

## Expression compatibility (7.9.3)

Assignment, comparison and generic eligibility are separate questions.
Use the [conversion rules](syntax.md#numeric-conversions) for exact ranges.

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
[Regression cases](../../tests/fixtures/type_consistency.meo) compare
explicit and inferred calls, nullable equality, callable results and weak
interface expiration. The [generic matrix](../../tests/harness/generic_matrix.py)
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
| NativeBuffer | [Scoped read-only or mutable access](syntax.md#scoped-buffer-parameters) | No owner result |
| NativeView | Only a read-only [reply handler view](syntax.md#ordered-synchronous-replies) during dispatch | No owner result |
| NativeCallback, I/O owner | No ordinary owner parameter | No owner result |
| NativePtr, NativeConstPtr | Address value | Address value |
| Task, Isolate | Weak | No owner result |
| Channel | Pass an endpoint | No owner result |
| Sender, Receiver | Direction-specific token | Token subject to channel lifetime |
| `ReceiveResult<T>` | No | Only the built-in receive methods |
| Exception | Catch binding only | Throw or rethrow |
| void | No | Yes |

Meo rejects direct strong arguments, including static owners and closure
owners. Create a weak reference first. Collection parameters use ordinary
weak semantics. A `NativeBuffer w_data` reference grants synchronous
access to caller storage. The caller alone destroys it. A callee can
forward a compatible reference but cannot capture it or suspend while
holding it. A throw ends the call and preserves writes already made.

Buffer arguments can
share a buffer only when all scoped accesses are read-only. A local view
inherits read-only access from its backing buffer. A `const NativeView`
reply parameter instead borrows provider bytes for one dispatch and cannot
be supplied by an ordinary call.

At a [C export](syntax.md#c-library-exports), the adapter owns a temporary
copy of each input buffer. The C caller gets separate output only on
success. Meo rejects direct strong arguments and scoped forwarding to a resizable export.

A class cannot store a [boundary record](syntax.md#boundary-records) or a
collection containing one, even through a weak view. Constructors and
methods also exclude these types in their signatures and bodies. A
top-level function may take both an object and a participating record.
A class may hold a sender or receiver handle. A receive result containing
a record follows the record restriction even if only its status is read.
Scalar receive results remain legal in methods.

Use an explicit weak argument. A weak result may already have expired on return. A resource
parameter cannot escape, close, replace, transfer or suspend. A mutable
parameter permits only supported pointee operations. See
[weak resource parameters](syntax.md#weak-resource-parameters).

Native consuming parameters, borrowed buffers, callback registration and
export adapters have their own C contracts. An ordinary Meo call cannot
consume a resource just because a native binding can. Generic C exports
remain prohibited. No row grants a new C representation.

## Generic eligibility

The columns describe the **actual type argument**. `message` implements the snapshot rule
from the [original design](classes-and-modules.md#8-oop-modules-and-generics).
Generic arguments pass the ordinary storage checks first. A
[boundary record](syntax.md#boundary-records) is eligible as a direct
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

The [matrix runner](../../tests/harness/generic_matrix.py) tests the table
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
  [combined constraint test](../../tests/fixtures/generic_unified_constraints.meo)
  and [compiler cleanup test](../../tests/fixtures/generic_unified_cleanup.meo).
- [Semantic inference](../../compiler/src/sema/sema_inference.c) binds arguments
  and matches type patterns for ordinary calls, methods and callable signatures.
  Collections supply element types and ownership from their storage descriptors.
  [Expression typing](../../compiler/src/sema/sema_expressions.c) provides
  contextual hints and full value types. Generic arguments and switch
  results use the full types, including nullable storage, weak access
  and map lookup results. Pattern bindings are scoped to each switch arm.
  The [standalone semantic test](../../tests/fixtures/semantic_expression_probe.c)
  links without the C backend. The [runtime cases](../../tests/fixtures/generic_expression_types.meo)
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
  before emitting C. The [runtime test](../../tests/fixtures/generic_discovery.meo)
  covers nested dispatch and a list element supplying a generic result type.
- The [shared type test](../../tests/fixtures/generic_shared_types.meo) combines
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
[callable tests](../../tests/fixtures/generic_callable_context.meo)
and [module tests](../../tests/fixtures/modules/generic_callable_app/main.meo).

### Declaration rules

| Declaration | Current entry requirement | Guideline for 7.5 |
|---|---|---|
| Function, method, callable alias | Any implemented constraint family | Share constraint evaluation and inference |
| Class | Value and object bounds can appear on separate parameters | Check each field, constructor, method and static property after substitution |
| Interface | Any value or object constraint family | Check each concrete argument against all bounds |

The [generic class and copy test](../../tests/fixtures/generic_class_struct.meo)
checks nested nullable storage, deep collection copies, child replacement,
weak expiry and embedded child destruction. The
[managed lifetime test](../../tests/fixtures/generic_managed_lifetime.meo)
checks closure expiry, partial construction, replacement and static storage
per specialization. The [native checks](../../tests/fixtures/native_type_capability_tests.py)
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
check as `message`. See the [snapshot test](../../tests/fixtures/channel_collections.meo).

## Capture, suspension and communication

| Category | Same-isolate closure capture | Across suspension in declaring scope | Channel payload | Isolate capture / result |
|---|---|---|---|---|
| Scalar, enum, string, eligible nullable value | Snapshot | Yes | Copy | Copy / copy |
| Strong root or embedded owner | No. For a closure, [create a handle first](functions-and-closures.md#callable-ownership) | While owned | No | No / no |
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
return any C record. See [communication checks](../../tests/harness/phase30_6.py). A raw address stored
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

## Compiler audit

Baseline `a59df8d`. Source review covers all table families. The same
105 temporary cases ran on Linux WSL and macOS. On each host 53 emitted C
and passed Clang C99 syntax checking, and 52 were rejected by Meo. The
outcomes and diagnostics agreed. Both totals include findings below.
These were compile checks only. No generated program was executed, and
neither runtime cleanup nor the entire Cartesian product of table cells was
tested at baseline.

**7.5.1.10 follow-up.** After the A1, A3 and A6 changes, the same checks
on each host produced 51 accepted and 54 rejected cases. Three explicit
endpoint forms now compile. Five previously accepted forms are blocked
across static channels, address-bearing generic records and isolate results.
Separate [token lifetime tests](../../tests/fixtures/channel_generic_tokens.meo)
exercise close, expiry and key lookup. [Record tests](../../tests/fixtures/native_type_capability_tests.py)
exercise the generic and isolate boundaries alongside ordinary task results.

### Implementation map

| Table | Code checked | Current evidence |
|---|---|---|
| Storage and ownership | [Bindings](../../compiler/src/frontend/parser_statements.c), [declarations](../../compiler/src/frontend/parser_declarations.c), [class checks](../../compiler/src/sema/sema_classes.c) | Strong instance field rejected. Weak interface field accepted, embedded interface rejected. Static native owner rejected, static wrapper with embedded typed resource accepted. See A1. |
| Copy, assignment and transfer | [Assignment policy](../../compiler/src/sema/sema_capabilities.c), [assignment lowering](../../compiler/src/lowering/emit_c_assignment.c), [record and class copy lowering](../../compiler/src/codegen/c/emit_c_struct.c), [return cleanup](../../compiler/src/lowering/emit_c_statement_jumps.c) | `require_reassignable` checks both object and closure ownership. Resource results use staging. Class copies preserve weak targets and recursively duplicate eligible children. See [ownership tests](../../tests/fixtures/native_owner_returns_tests.py). |
| Parameters and results | [Parameter parsing](../../compiler/src/frontend/parser_declarations.c), [specialization](../../compiler/src/frontend/generic_instances.c), [resource argument checks](../../compiler/src/sema/sema.c) | Weak class result and weak task/isolate parameters accepted. Weak list result rejected. Concrete typed resource parameter accepted. Capturing or suspending with it remains forbidden. See A2 and A7. |
| Argument eligibility | [Type argument parsing](../../compiler/src/frontend/parser_types.c), [concrete validation](../../compiler/src/frontend/parser_generic_validation.c), [layout checks](../../compiler/src/sema/sema_structs.c) | Nullable integer accepted for unmanaged, rejected for numeric. A boundary record is rejected as an ordinary generic argument. A callable satisfies value only among these three. See A3 and A6. |
| Implication and declarations | [Declaration gates](../../compiler/src/frontend/parser_generics.c), [constraint proofs](../../compiler/src/frontend/parser_constraints.c), [constraint kinds](../../compiler/src/frontend/parser_generic_internal.h) | Built-in implications are used for interface implementation checks. Declaration gates share the built-in proof rules. See A4 and A5. |
| Collection elements | [Member syntax](../../compiler/src/frontend/parser_types.c), [map and set validation](../../compiler/src/sema/sema.c), [hashability](../../compiler/src/types/sema_types.c), [referents](../../compiler/src/symbols/sema_lookup.c) | Value keys recurse through nullable storage and record fields. Identity keys follow a separate path. List of callables accepted, set of callables rejected. See A3. |
| Capture and communication | [Closure construction](../../compiler/src/sema/sema_callable.c), [capture, result and message policy](../../compiler/src/sema/sema_capabilities.c), [suspension analysis](../../compiler/src/lowering/emit_c_suspension.c) | Strings can cross channels. Class instances, weak observations and endpoints cannot be message payloads. |

### Findings and reproductions

Each example is independent. Where a line is marked as rejected, compile
it separately from its successful control. The findings describe the
baseline, including existing restrictions that should remain in force.

**A1 · Resolved — static channels.** An ordinary declaration inside `main` rejects
`Channel<int64> s_c = new Channel<int64>();` because two limits are
required. The following declaration previously compiled.

```meo
class Outer { static Channel<int64> s_c = new Channel<int64>(); }
void main() {}
```

Supplying `(2, 80)` previously produced a constructor arity error.
[Local lowering](../../compiler/src/lowering/emit_c_statement_bindings.c)
calls `meo_channel_init`. [Static lowering](../../compiler/src/codegen/c/emit_c_statics.c)
takes the ordinary class path. Static strong and weak channel declarations
are now rejected in the parser before either initializer can run.

**A2 · Resolved — weak top-level parameters.**

```meo
class Item { constructor() {} }
class Box<T : object> { constructor() {} }
void read<T : object>(Box<T> w_box) {}
void main() {
    Box<Item> s_box = new Box<Item>();
    read<Item>(s_box);
}
```

The explicit call now works for both a top-level function and a static
method. After substitution, `specialize_generic` resolves the named
referent in the declaration's module. Direct `T w_item` bindings keep
their already resolved class. A concrete weak parameter can also accompany
an unrelated inferred value parameter, as in `project(null, 1)`.

The [weak parameter cases](../../tests/fixtures/generic_weak_parameters.meo)
cover weak expiry during a call, interrupted returns, null, subclass and
interface arguments. The caller retains ownership. Incompatible classes,
strong parameters and conversion from `Box<Child>` to `Box<Base>` remain
invalid. A8 allows inference from `read(s_box)` alone.

**A3 · Resolved — channel endpoints.**

```meo
void inspect<T : hashable>(T v_data) {}
void main() {
    Channel<int64> s_ch = new Channel<int64>(1, 64);
    Sender<int64> v_tx = s_ch.sender();
    inspect(v_tx);
}
```

Inference and explicit `inspect<Sender<int64>>(v_tx)` both work with
`hashable`, `unmanaged` and `value`. Explicit arguments now use the
[endpoint parser](../../compiler/src/frontend/parser_types.c). The
[existing comparison and hash functions](../../compiler/src/codegen/c/emit_c_struct.c)
use the token even after the channel expires. Generic substitution leaves
the message and isolate-result exclusions intact.

**A4 · Resolved — equivalent constraints.** Numeric and integer bounds
imply unmanaged storage. An interface accepts value constraints without
an extra value marker. Generic classes accept mixed parameter families.
Neither `hashable` nor `message` alone proves unmanaged storage.

**A5 · Resolved — message.** Explicit and inferred arguments use the
recursive channel snapshot check. Numeric types satisfy `message`.
Unmanaged and hashable types can include endpoints, so neither constraint
proves message eligibility. Isolate results keep their own rules.

**A6 · Resolved — native records.** Native record layout propagates native pointer
storage through by-value fields. Argument checks use this information both
for early explicit uses and for later inference. Pointer-free records
remain eligible locally, including in ordinary tasks. Isolate capture
and result checks reject all C records recursively, matching the channel
exclusion. C declarations, field layouts and direct native calls retain
their existing contracts. A raw pointer in scope over `yield()` still has
no guarantee of pointee validity.

**A7 · Resolved — fixed resource contracts.** Internal generic functions
and concrete class methods can accept `const NativeResource<drop> w_r`
or `NativeResource<drop> w_r` with a fixed typed release function.
The caller retains ownership. The concrete specialization checks
release compatibility, access mode, aliasing, escape and suspension.
A type parameter cannot supply the release function. Resource owners
remain ineligible as generic type arguments. The
[native ownership tests](../../tests/fixtures/native_owner_returns_tests.py)
cover explicit and inferred calls, release accounting and failure paths.

**A8 · Resolved — nested arguments and results.**

```meo
class Box<T : unmanaged> { T v_x; }
void read<T : unmanaged>(Box<T> w_box) {}
void main() {
    Box<int64> s_box = new Box<int64>();
    read<int64>(s_box);
    read(s_box);
}
```

Both calls use the same specialization. A matching expected result can
also infer `T` for `T make<T : unmanaged>()`. A class argument can
supply a unique generic base or implemented interface view. Conflicting
inferences and ambiguous interface views fail. A bare null gives no
evidence. The [recursive matcher](../../compiler/src/sema/sema_inference.c)
uses declaration and module identity, preserving nested invariance and
ownership. See the [nested tests](../../tests/fixtures/generic_nested_inference.meo).

**7.5.4 — Contextual inference.** A nested call can supply part of a
result pattern before its remaining arguments are known. Match the
declaration and module at each level. Apply concrete argument evidence
and the expected result before choosing numeric defaults. A matching
class destination supplies its declared tuple. Explicit and
inferred calls use the same specialization cache and constraint checks.
The [context tests](../../tests/fixtures/generic_contexts.meo) cover named
arguments, partial tuples, nullable results and weak receivers. The
[semantic probe](../../tests/fixtures/semantic_expression_probe.c) checks
specialization identity without a C backend.

**7.5.10.2 — Inference verification.** The semantic probe compares seven
inferred calls with explicit calls before lowering. Each pair must share
the same function instance, including nullable, coalesced, numeric and
switch results. The [runtime pairs](../../tests/fixtures/generic_inference_pairs.meo)
check named arguments, nested constructors, callable targets and weak
results. A typed weak destination can supply the missing class for a null
argument. Without a destination or another source of evidence the call fails.

The compiler uses `complete_tuple` for calls, constructors and callable
references. A probe can defer a missing argument. A required use must
supply every type, even when the missing parameter is absent from the
callable signature. The cleanup probe compiles the valid program again
after each incomplete method, incomplete reference, named conflict,
callable conflict and untyped weak null rejection.

**7.5.6 — Interfaces and inheritance.** Match a specialized base or
interface only at the outer weak parameter. Compare nested arguments
invariantly. Check each candidate against a separate copy of the known
bindings. Only a unique match contributes new bindings. See the
[dispatch and cast tests](../../tests/fixtures/generic_inheritance_views.meo).

An interface argument can satisfy an object parameter in weak positions.
Reject an embedded field, collection element or key that requires a concrete
layout when the argument is an interface. Inference uses the static view
and never promotes it to a concrete owner.

Generic virtual class methods and interface methods share checked dispatch
for each requested specialization. Validate overrides against the full base
contract before accepting calls. A broader override can accept extra tuples
through the derived view without widening the base contract.

### Ownership after specialization

Ordinary declarations and
specializations share [parameter and contract resolution](../../compiler/src/sema/sema.c).
The [standalone probe](../../tests/fixtures/semantic_expression_probe.c)
checks that a concrete function records the release target, access mode
and suspension restriction before the backend runs.

| Category | Rule after substitution |
|---|---|
| Values, nullable values and records | Apply ordinary copy and cleanup rules. Reject hidden native pointers. |
| Class owners and weak views | A class argument supplies a referent. A weak parameter or result preserves identity and expires with its owner. |
| Embedded children and collections | Keep the parent's exclusive ownership and existing destruction order. Validate every nested qualifier. |
| Callable values and capturing closures | A handle can expire. A closure owner cannot escape through a return or capture a strong object. |
| Native resources and views | A fixed release contract allows read-only or exclusive weak access. Reject conflicting arguments, transfer, capture and suspension. A callable alias cannot erase this contract. |
| Tasks, isolates and channels | Preserve capture and cancellation rules. Only eligible snapshots and endpoint tokens cross isolates. |
| Native pointers, buffers and callbacks | Keep native storage and lifetime checks. Generic substitution grants no additional C permissions. |

[Specialization discovery](../../compiler/src/sema/sema_specialization.c)
checks known resource arguments and closure returns. Calls using transferred
fields or resource-returning calls can require the final local binding.
Lowering invokes the same semantic checks with those bindings. The
[suspension analysis](../../compiler/src/lowering/emit_c_suspension.c)
uses the concrete function's restriction and follows its direct, interface
and callable targets. Runtime checks still guard weak expiry, aliasing
through native code and exactly-once release.

### Specialization lifecycle

A specialization belongs to a declaration and an ordered tuple of concrete
type arguments. Each specialized owner has its own method declarations.
Explicit calls, inference and interface dispatch reuse the same record.
[Registration](../../compiler/src/frontend/generic_instances.c) assigns the
record's ID once. The compiler publishes the result before parsing the
body so a recursive reference can find it. Forward value type references use
a module-qualified table because the declaration may arrive later.
Comparing keys must never instantiate a new type.

The compiler queues type uses, dependent bounds and explicit calls.
[Discovery](../../compiler/src/sema/sema_specialization.c) also follows
inferred calls and interface implementations until no work remains.
Lowering consumes the sealed results. A fresh compilation resets caches,
counters and the request chain, including after an error.

The limit is 1,024 new entries per family per compilation. Functions and
methods, classes and interfaces, and callable aliases are the
three families. Expansion stops when the next distinct tuple would exceed
its budget. This can also reject a large finite program. The diagnostic
shows the most recent requests first, with an ellipsis for a longer chain.
The numbers identify compiler instances within a family.

### Final consolidation audit

The [implementation map](#implementation-map) covers the capability tables.
This follow-up traces where a concrete substitution takes the same path
as an ordinary declaration and where the language requires different checks.

| Rule | Shared implementation | Reason for a separate check |
|---|---|---|
| Declaration identity and argument eligibility | `same_declaration_name` compares module and spelling. `generic_type_parts` exposes concrete class, interface and alias arguments to pattern matching. | Unqualified built-in patterns such as `List` denote the same type across modules. A declaration must prove a bound for all substitutions. An instance checks one concrete argument. |
| Calls and results | `resolve_call_target` in `sema_inference.c` handles expected value and weak result types for functions and methods. Explicit specialization wins, then an ordinary free function of matching arity, then inference. | Method lookup first needs receiver visibility and dispatch. Local callable values have a declared signature. A type hint may defer an incomplete inference, but discovery must resolve it. |
| Function and method references | `resolve_callable_reference` in `sema_callable.c` checks the target against its callable signature for discovery and C emission. | A bound method needs a fresh receiver binding in the current scope. Only the function can be cached. C wrappers implement the calling convention. |
| Weak storage and assignment | `reference_assignable` in `sema_lookup.c` checks subclass and interface compatibility for bounds, narrowing, static fields and weak sources. | Writable collection references require identical storage and referents. Allowing subtype substitution could let a caller insert an incompatible element. |
| [User-defined indexing](iteration.md#user-defined-indexing) | Resolve the declared getter and optional setter as ordinary methods with concrete parameter types. | Values copy and object access stays weak. No implicit ownership transfer. |
| Built-in collection reads and writes | `resolve_index` projects the element or map value from `collection_shape` for expression typing, binding lookup and assignment discovery. | A missing map key may make a read nullable. Writes use the declared member and retain its weak referent. Sets have no index. Native buffers and views index bytes. |
| Class layout | `append_ordered_classes` orders both initial and discovered classes after their bases and rejects cycles. | Initial contracts run in the program validation pass. Late instances must validate their contracts as they join the ordered list. |
| Ownership, transfer, capture and communication | Specialized bodies use the ordinary binding, message, resource and cleanup paths in the map above. | A permitted type argument does not grant ownership or permission to cross an isolate. Transfer staging, release on exceptional exits and suspension checks still use live scope and call information during lowering. |

Discovery seals generic instances before C emission. Lowering still checks
concrete uses, including weak source compatibility. The audit found two
ways a weak destination could change the selected call. Indexed assignment
lost the referent needed for inference, and weak lookup could retry inference
after ordinary overload selection. Both are covered by
[successful calls and assignments](../../tests/fixtures/generic_consolidation.meo),
[wrong indexed referent](../../tests/fixtures/reject_generic_weak_index.meo)
and [ordinary overload priority](../../tests/fixtures/reject_generic_ordinary_priority.meo).
Weak replacement requires a live reference and introduces no strong owner.
Use `removeAt(index)` or `remove(key)` for explicit deletion. Stored weak
links still disappear automatically when their targets die.

### Follow-up criteria

Preserve paired positive and negative tests for A1–A8 before changing
behavior. Compare explicit and inferred substitutions, imported declarations,
late specializations and equivalent concrete code. For ownership-sensitive
changes, check release order and counts under return, exceptions, cancellation,
fatal cleanup and failed allocation on WSL and macOS. Recheck C compatibility.
The baseline audit does not close those implementation tasks.
