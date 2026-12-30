# Iteration and user-defined indexing

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Iterating lists

The runtime checks the collection itself. During traversal, `w_alias?.add(1)`
on the same integer list is still a structural change and fails. Updating
an existing value or live weak slot is allowed, including ordinary map
value updates. Replacing an embedded list child destroys an identity and
fails during traversal. Automatic cleanup of expired weak entries can
continue. See [collection operations](collections.md#built-in-method-index).

```meo
for (Nút w_nút in s_các_nút) {
    print(w_nút?.v_giá_trị ?? 0);
}
```

`for (T w_item in source)` works with `List<embed T>` and `List<weak T>`. Use `for (T v_item in source)` with `List<T>` to copy each value. The type must match the element type and the body must use braces. The source is evaluated once. Iteration follows index order. An empty or absent list runs no iterations. If the original list is destroyed or replaced during the body, iteration ends before the next element.

Each reference iteration creates a scoped weak binding. If its target dies during the body, that binding becomes null. A copy stored in another weak binding can outlive the loop and expires when its target is destroyed. Fallthrough, `continue`, `break`, and `return` clean up the iteration binding automatically.

Explicitly appending or removing elements in an actively iterated list raises a runtime error, including when a method or another weak reference attempts the change. Updating an object's fields and replacing a value or a live weak entry at an existing index are allowed. Nested loops may read the same list. Structural changes can resume once every loop over that list has exited.

## User-defined iteration

Declare `class Range iterates RangeCursor` to enable a single typed
binding in `for (int64 v_number in s_numbers)`. Each loop constructs
a fresh `RangeCursor` with `constructor(Range w_range)`. Its
`bool moveNext()` selects the next item and `int64 current()` reads it.
Adding an optional `string currentValue()` allows
`for (int64 v_number, string v_label in s_numbers)`. The one-binding form
never calls the second method. Both accessors must read the position
established by `moveNext()`. An interface can also declare `iterates`. See the
[complete range](../../examples/98_iterator_range/main.meo) and
[iterator protocol](#user-defined-iterator-protocol). The [collection examples](#collection-examples) combine traversal with indexed access and generic copying.

Keep the position in the cursor. During traversal, assigning a source
field or structurally modifying its owned collections raises a runtime
error, even through an alias. If automatic weak removal changes the
underlying collection, a custom loop stops before publishing another
item. See [active sources](#active-iteration-sources).

### Generic traversal

Generic functions and methods infer item types from weak iterable sources.
Use `S : iterable<T>` for one item or `S : iterable<K, V>` for map entries or paired custom cursors.
A source can also have a named bound, as in `S : Named & iterable<T>`.

```meo
void show<T : value, S : iterable<T>>(S w_source) {
    for (T v_item in w_source) { print(v_item); }
}
```

For a list of strings, both `show(s_words)` and
`show<string, List<string>>(s_words)` use the same list traversal.
See [generic iteration](#generic-iteration) for map keys,
weak object items and user-defined collections.

## Indexing syntax

Declare `indexed` on a class or interface to support `s_source[key]`
through `get(key)`. A matching `void set(key, value)` enables assignment.
Use `w_source?.[key]` for weak receivers. See the [indexing contract](#user-defined-indexing)
for examples, evaluation order and ownership rules.

## Source and binding compatibility

| Source | One binding | Two bindings | Order |
|---|---|---|---|
| Enum type | Exact enum value | No | Declaration order |
| Value list | Copy the element, including its nullable type | No | Index order |
| Weak or embedded list | Weak observation of the element | No | Index order |
| Nested list | Weak observation with matching nested shape | No | Index order |
| Map | Key | Key and value from the same entry | Insertion order |
| Set | Element | No | Insertion order |
| User-defined iterable | Exact `current()` result | With `currentValue()` | Defined by the implementation |
| Ordinary type with no iteration contract | No | No | None |
| Native handles, views, buffers and other runtime-only types | No implicit traversal | No | None |

For maps and paired cursors, apply the following rules to each component independently.
For a paired contract, single binding selects the key without evaluating
an unused value accessor. Reject two bindings on a single-item source.

| Declared component | Loop slot | Lifetime |
|---|---|---|
| Scalar, enum, flags or eligible value | Exact `v_` type | Independent value per step |
| String | Exact `v_` type | Existing managed copy and cleanup rules |
| Nullable value | Matching nullable `v_` type | Null is a valid item |
| Weak or embedded object | Matching `w_` type | May expire during the body |
| Supported nested collection | Matching `w_` shape | No change to the ownership tree |
| Strong owner, consuming or borrowed resource, native pointer or view | Ineligible | No implicit transfer or escape |

An eligible value copy retains its normal internal field semantics.
No iteration operation implicitly clones a class or transfers an embedded
child. Resolve concrete generic arguments before comparing the declared
bindings. Keep generic invariance. An ordinary weak upcast inside the body
does not change the collection's element type.

## User-defined iterator protocol

A class or interface opts in with `iterates Cursor` after any inheritance
clauses. Method names alone have no effect. Resolution uses the static
source type, preferring its nearest class declaration, then a unique
implemented interface contract. Ambiguous contracts are rejected.

The concrete cursor class takes one positional weak parameter of the
declaring source type. It supplies two public, non-generic instance
methods with no arguments, `bool moveNext()` and `T current()`.
An optional public, non-generic, parameterless instance method
`V currentValue()` enables a second binding. Each binding must match
its accessor's result. Values, including nullable values and strings, use ordinary value slots. A result such as
`weak Item current()` binds to `Item w_item`. Owners, resources, native
pointers and C records cannot be yielded.

1. Evaluate the source once and observe it weakly. A missing source skips
   construction. Replacing the original variable cannot redirect the loop.
2. Construct a fresh cursor in a strong local slot for each traversal.
   Nested loops have independent cursors.
3. Call `moveNext()` before each step. False ends the loop. On success,
   read `current()` once. Only a two-binding loop calls `currentValue()`,
   once after checking the first result. Null is a valid item.
4. Check source lifetime after construction, advancement and each accessor.
   Expiration stops traversal before entering the next body.
5. Ordinary scope cleanup releases each item and finally the cursor,
   including on early exits. Exceptions propagate through ordinary handlers.

### Paired cursor selection

`moveNext()` establishes the position. Store it on the cursor. A paired
loop observes the cursor weakly from successful advancement through step
cleanup. The next advance runs after that guard is released. Writes to the
guarded cursor or source fields, including fields on embedded children,
and structural edits to their owned collections trigger the active-source
diagnostic. A paired source keeps the guard even if the first accessor
alone could use a snapshot. Single-binding loops retain their existing rules.

After each accessor, the loop checks the source and cursor guards. A dead
source or automatic removal that invalidates the selection stops the loop.
If the second accessor throws or is cancelled, cleanup releases the first
binding before unwinding the cursor. Both methods follow ordinary suspension
rules. Preliminary exception analysis treats paired reads conservatively.

This guards the selected position. It does not freeze unrelated data behind
weak references, global state or external I/O. If both results depend on
such data, copy the required values into cursor fields in `moveNext()`.
See [paired traversal](../../tests/language/collections/runtime/cursor_pairs.meo),
[replacement during suspension](../../tests/language/collections/runtime/cursor_pair_resume.meo)
and [cancellation](../../tests/concurrency/tasks/runtime/cursor_pair_cancel.meo).

The [range example](../../examples/98_iterator_range/main.meo) snapshots
both bounds and prints 1 through 4.

```meo
Range s_numbers = new Range(1, 5);
for (int64 v_number in s_numbers) {
    print(v_number);
}
```

The range defines its bounds and order. The loop supplies scope and
cleanup. No special range type is required in the compiler.

## Collection examples

These standalone programs use ordinary Meo declarations. The runtime
suite compiles the examples directly and checks output and cleanup.

- [Range](../../examples/98_iterator_range/main.meo) visits integers from
  `start` up to but excluding `end`. Equal or reversed bounds yield no
  items. Two loops over the same range use independent cursors.
- [Stack and queue](../../examples/99_stack_queue/main.meo) share the
  `Sequence<T>` interface and one cursor implementation. Index zero is
  next to leave. Stack traversal starts at the newest entry and queue
  traversal starts at the oldest. Each instance owns its private list.
  An empty removal or out-of-range read yields null. Check `count()`
  first if null itself is a stored value. Removing the first list entry
  shifts the remaining queue entries and takes linear time.
- `copyTo` in the same program appends to a separate destination list.
  It uses only the `iterable<T>` constraint and works with both wrappers
  and a built-in list. The example removes or clears the originals before
  printing their copies.
- [Board and bookmarks](../../examples/100_object_collections/main.meo)
  share a read-only `Cards` view. Index a live view within its bounds.
  The board owns embedded cards. Bookmarks retain only weak references.
  Removing a card invalidates the active bookmarks traversal. A new loop
  sees the survivor. Leaving the board's scope empties the bookmarks.

## Generic iteration

A generic function or method can declare `S : iterable<T>`. The source must
appear as a weak parameter. The separate element parameter can precede
or follow it. Use `T : value` for value slots and `T : object` for weak
class slots. The usual element bounds still apply.

```meo
void show<T : value, S : iterable<T>>(S w_source) {
    for (T v_item in w_source) { print(v_item); }
}
void visit<T : object, S : iterable<T>>(S w_source) {
    for (T w_item in w_source) { print(w_item != null); }
}
```

| Source `S` | Inferred `T` | Loop binding |
|---|---|---|
| `List<string?>` | `string?` | Value, including null |
| `Set<int64>` | `int64` | Value |
| `Map<string, int64>` | `string` | Key |
| `List<weak Item>` or `List<embed Item>` | `Item` | Weak |
| Class or interface with an iterator | Exact value type or weak class from `current()` | Same as a direct loop |

For a `List<string>`, `show(s_words)` and `show<string, List<string>>(s_words)`
select the same specialization. The source shape remains part of the key,
including element ownership and both map components. Inference and explicit
checking use the same source shape, even if the body never loops.
Repeated uses of one source parameter must agree. A class may inherit a
contract or implement an iterable interface. An ambiguous choice fails.
To select a specific contract, pass a weak variable of that interface type.

The constraint grants traversal through a weak parameter. It does not
create an owner, convert an embedded item into a strong result, or make
collection types eligible for ordinary object bounds or class casts.
Combine the source bound with `object` or named class and interface bounds
in either order. For example, `S : Named & iterable<T>` requires a source
that satisfies both constraints. Built-in collections cannot satisfy a
named bound. A method implementation must preserve the source and item
parameter positions of its interface or virtual base, including their order.
A source can have only one iterable constraint. Nested collection items
and enum declarations as source objects are unsupported.

For maps and paired cursors, request both bindings with `iterable<K, V>`. The two slots come
from the same entry. Inference and explicit calls check each slot independently.
The usual loop cleanup applies on break, return and failure. Embedded and
weak objects bind as weak references. A single `iterable<K>` still sees keys.

```meo
void pairs<K : value, V : value, S : iterable<K, V>>(S w_source) {
    for (K v_key, V v_value in w_source) {
        print(v_key);
        print(v_value);
    }
}
```

Lists, sets and cursors without `currentValue()` supply one slot.
Custom pairs infer the first and second result types in declaration order.
See [method dispatch](../../tests/language/classes/runtime/iterator_methods.meo) and
[paired map traversal](../../tests/language/collections/runtime/iterator_pairs.meo).

See the [built-in](../../tests/language/generics/runtime/iterator_generic.meo),
[interface](../../tests/language/generics/runtime/iterator_generic_class.meo) and
[weak item](../../tests/language/generics/runtime/iterator_generic_weak.meo) examples.

## Mutation, expiration and effects

| Event | Required behavior |
|---|---|
| Source destroyed | End before another item is published. Already copied values remain usable. Weak bindings follow target lifetime. |
| Explicit structural change during built-in iteration | Preserve the existing runtime rejection before committing the change. |
| Permitted update of an existing value | Keep the current copy independent. Preserve collection order. |
| Weak target dies in a built-in collection | Preserve automatic removal and adjust every active position so surviving entries are visited in order. |
| User-defined source changes | Allow scalar and string writes only for proven snapshots after construction. Protect structural edits and invalidate selections on automatic removal. |
| Call, suspension or re-entry | Recheck the source and selection before further access. Never retain a raw storage address across the boundary. |

### Active iteration sources

The [loop expansion](../../compiler/src/sema/sema_iteration.c) evaluates
the source once. Its hidden weak slot registers with the original object
before cursor construction. A second loop registers independently.
[Scope cleanup](../../runtime/memory/object_runtime.h) unregisters each
loop, including after a failed constructor. Source destruction detaches
all registrations. Replacing the source through its owner ends existing
traversals. They never follow the replacement.

The [runtime](../../runtime/collections/embedded_runtime.h) uses the existing
weak cleanup entry and iterator links. Registration needs no extra heap
allocation. Validation checks the links, live source count and weak slots.

- During construction every registration blocks writes. After construction
  the compiler can mark the cursor as a snapshot. A primitive scalar or
  string field (including a nullable one) can then be assigned through
  the owner or a weak alias if **all** active registrations are snapshots.
  One live, constructing or invalidated cursor still blocks the write.
  Weak fields, callable handles and composite fields remain protected.
- After specialization discovery, the compiler checks both cursor steps
  and the helper bodies they can reach. Each body is checked once per
  receiver context. Recursion can revisit a body, but the compiler
  accepts the group only after checking every dependency. This proves
  independence from source value writes, not termination.
- Scalar and string values can pass through locals and parameters.
  The [helper example](../../tests/language/collections/runtime/iterator_snapshot_helpers.meo)
  changes the original text and count while the cursor keeps both copies.
  A live weak link still requires the guard.
- A cursor can test its weak field against null. A call through such a
  field must have at least one known implementation, and every concrete
  implementation must work without inspecting or changing the receiver.
  The compiler resolves calls on `this` against the exact cursor class,
  including inherited methods and overrides. Weak targets can still expire.
- A scalar or string static read qualifies only with default or plain
  literal initialization and no possible store found across modules.
  Computed initializers can run user code. They keep the guard, as do
  mutable static data, native calls, unresolved targets and unsupported
  expressions. The [dependency example](../../tests/language/collections/runtime/iterator_dependencies.meo)
  combines mutual recursion, weak presence, a stable static limit,
  an override and an interface call.
- [Nested snapshots](../../tests/language/collections/runtime/iterator_snapshot_write.meo)
  keep their original values. A later loop sees the updated source.
  [Concurrent loops](../../tests/language/collections/runtime/iterator_simultaneous.meo)
  retain independent registrations across suspension. A [mixed traversal](../../tests/language/collections/runtime/iterator_mutate_mixed.meo)
  checks every active guard, including older live cursors.
- Replacing embedded children or structurally editing a list, map or set
  under that source also fails. The check follows ownership links.
  Existing nonstructural collection value updates retain built-in semantics.
- Automatic removal of a dead weak entry must succeed. Built-in loops
  adjust their positions. A custom cursor has no known position to adjust,
  so affected loops stop at their next source check. If removal occurs in
  `current()`, cleanup discards the staged item before the body runs.
  A new loop can start immediately on the remaining contents.
- The guard covers Meo field assignments and structural changes in the
  linked ownership tree. It does not freeze unrelated objects reached
  through weak references, static data or external native state. Snapshot
  any such inputs needed for stable traversal.
- A weak reference to a cursor can be observed during its lifetime and
  expires on loop exit. The loop owns the cursor. The protocol cannot take
  a borrowed resource as its source or yield a resource as its item.

See [nested invalidation](../../tests/language/collections/runtime/iterator_invalidation.meo),
[staged item cleanup](../../tests/language/collections/runtime/iterator_selection.meo),
[cursor expiry](../../tests/language/ownership/runtime/iterator_scope.meo),
[simultaneous tasks](../../tests/language/collections/runtime/iterator_simultaneous.meo) and the
[native release probe](../../tests/interop/providers/runtime/native_iterator_lifetime.meo).

### Control flow and effects

The [shared flow walker](../../compiler/src/sema/sema_paths.c) evaluates
a collection source once on entry. Acquiring the weak observation can
fail before the first step. Enum traversal needs neither an object nor a
weak observation. Exhaustion bypasses item staging, including on an empty
source. Each successful step creates fresh bindings. Copying a managed
item or acquiring a weak reference can fail before the body runs. Both
components of a paired map loop contribute to that check.

Fallthrough and `continue` return to advancement after cleanup. A handler
for an item-copy failure sees the facts from every reachable step. For
example, [this loop](../../tests/memory/allocations/invalid/reject_iterator_copy_oom.meo)
clears a nullable local before continuing. The next weak acquisition
can fail, so the handler must check that local again. Element smart casts
apply to the current binding only. A weak reference still needs a live
target after suspension.

A custom traversal expands to ordinary scoped statements. Construction
runs once and `moveNext()` runs at the loop header. Only a successful
advance with a live source permits `current()`. The source is checked
after each requested accessor before the body. During specialization discovery the compiler
resolves the protected body before planning its handlers. It restores
the facts from entry to the `try` and uses the resulting loop plans and
expanded cursor calls. It does not run the source or infer a second
specialization to guess the element type.

In the [computed source example](../../tests/language/collections/runtime/iteration_computed.meo),
a generic call can throw before a list loop clears a nullable local.
The handler keeps the original non-null proof because advancing over
integers cannot throw that exception. A [managed map value](../../tests/language/collections/invalid/reject_iteration_computed_copy.meo)
can still fail to copy after a back edge. A [custom step](../../tests/language/collections/invalid/reject_iteration_computed_cursor.meo)
or [body throw](../../tests/language/collections/invalid/reject_iteration_computed_body.meo)
can also reach the handler after the local changes. When an outer loop merges paths before the inner plan exists,
it follows declared locals, fields and built-in indexes to the collection
shape. Only the bound items contribute copy failures. Declared weak
results of functions, methods and callable locals can identify that shape.
A generic signature can supply a fixed class, an explicit type argument
or an unambiguous class from matching positional and named arguments.
The ordinary argument binder and inference slots let a known argument
supply context for another, as in `pick(empty(), w_second = w_holder)`.
The probe does not evaluate calls or specialize them. An isolated
[`empty()`](../../tests/language/collections/invalid/reject_iteration_flow_ambiguous.meo)
still needs an explicit type.

Cursor construction can throw once at entry. For repeated steps, the
compiler checks both cursor methods and their reachable helpers. Direct
dispatch on the constructed cursor uses its exact class. Calls on weak
fields must pass for every concrete implementation or override. The
generated step stores its exact receiver class. Final flow analysis
rechecks the proof after specialization discovery closes the target set.

The shared flow walker follows while loops, switch arms, protected
blocks, handlers and cleanup. A directly constructed, payload-free
exception handled locally need not escape. Recursive helper groups must
pass as a whole. Uncaught throws, rethrows, unknown targets, lazy static
reads and nested iteration protocols retain the general exception path.
A successful proof still allows allocation failure. Snapshot independence
remains a separate, stricter check. Neither proof changes source lifetime
or cleanup.

[Suspension analysis](../../compiler/src/effects/sema_effects.c)
checks implicit calls transitively in atomic blocks and finalizers.
In ordinary loops, source evaluation, `moveNext()` and `current()` can
suspend. The cursor [constructor](../memory/lifetime.md#construction-cd) cannot.
The compiler evaluates the effects of a built-in source only at entry.
Reassigning a callable in the body cannot change the
[already evaluated source](../../tests/language/collections/runtime/iterator_once.meo).
An ordinary `while` condition still runs on every back edge.

[Control transfers](../../tests/language/collections/runtime/iterator_control.meo) run crossed
finalizers. A thrown exception propagates to its handler. Neither
[cancellation](../../tests/concurrency/tasks/runtime/iterator_cancel.meo) nor a
[fatal failure](../../tests/language/collections/runtime/iterator_fatal.meo) enters a user catch.
Cancellation is cooperative. A suspended task releases its cursor and
source registration when the scheduler unwinds the task. See also
[source replacement during suspension](../../tests/language/collections/runtime/iterator_resume.meo).

## Ownership and exit guarantees

Strong roots remain confined to permitted function-local and static
storage. A loop-local owner ends with its loop. The collection does not
own the cursor. Do not expose hidden cursor storage to captures, returns,
fields, native callers or other isolates. Ordinary copies of visible
bindings follow existing capture rules.

| Exit or failure | Cleanup obligation |
|---|---|
| Fallthrough or targeted continue | Release this step's slots and temporaries. Preserve the cursor for advancement. |
| Exhaustion or targeted break | Release remaining item state, iterator registration, cursor and source observation. |
| Return, throw, cancellation or supported fatal unwind | Unwind crossed scopes in reverse construction order, respecting finalizers and failure priority. |
| Construction, advancement or copy fails | Release every initialized part once, including the first component if the second fails. Never expose a partial item. |
| Inner switch break or nested loop exit | Clean only the scopes actually exited. Keep enclosing iterations valid. |

Register cleanup as each obligation is acquired, before another operation
can fail. Keep partial state safe to destroy. Mandatory cleanup must be
allocation-free and non-suspending. Never depend on an optional user
callback to unregister a cursor. Preserve native release contracts and
existing runtime limits on recovery. No public C ABI changes.

## User-defined indexing

A class or interface opts in with `indexed` after its inheritance clauses
and optional `iterates Cursor`. Each capability works independently.
For example, all keys in this example refer to the same slot.

```meo
class Slot indexed {
    string v_text;
    string get(int64 v_key) { return this?.v_text ?? ""; }
    void set(int64 v_key, string v_input) { this?.v_text = v_input; }
}
```

`source[key]` calls a public instance `get(key)`. Adding a matching
`void set(key, value)` permits `source[key] = value`. Parameters are
positional. The key types must agree and the value parameter must match
the result, including nullability and weak target type. Accessors may
use enclosing type parameters. They cannot introduce their own.
Keys and values follow ordinary Meo value copying or weak reference rules.
There is no transfer of an owner, native handle or raw pointer.
The accessors define bounds, missing keys and mutation policy.

The closest explicit class contract wins, followed by a unique indexed
interface. A read-only view stays read-only even if its implementation
has a setter. Use `w_source?.[key]` for weak access. An absent receiver
yields null on reads and skips writes. Evaluate receiver, key and input
once in that order. Check the original weak handle before each remaining
expression and before dispatch. Expiration skips the remaining work.
A failed argument prevents dispatch. Cleanup releases staged temporaries
on every supported exit. Effects already performed by user code survive
an exception, including changes inside a setter.

The compiler resolves access to ordinary methods before lowering, so
generic inference, virtual dispatch, suspension restrictions and exception
handling apply. Conditional indexed assignment (`??=`) is unsupported.
See [generic dispatch](../../tests/language/generics/runtime/indexed_generic.meo) and
[receiver expiry](../../tests/language/collections/runtime/indexed_expiry.meo).

---

[Language reference](README.md) · [Documentation index](../README.md)
