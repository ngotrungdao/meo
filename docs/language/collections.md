# Lists, maps and sets

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Use present values for elements, keys and stored values. Resolve a missing value lookup before use. Weak expiry still compacts lists. Keep `&items[i]` and `view?.[i]` distinct.

| Choose | For | Key operation |
| --- | --- | --- |
| `List<T>` | Ordered entries and repeated values | Positional access |
| `Map<K, V>` | One value per key | Key lookup |
| `Set<T>` | Unique members in insertion order | Membership |

Collections are managed objects. Use [ownership roles](../memory/ownership.md)
for the container. Choose a value, weak or embedded storage for its elements.
A weak storage position requires a live target.

```meo
// error: cannot store null in a weak list element
module sample;
class Item {}
void main() {
    own List<weak Item> items = new List<weak Item>();
    items.add(null);
}
```

Use a live weak view for insertion. Use `removeAt` to delete a list entry.
See [iteration](iteration.md) for mutation rules during traversal.

## Built-in method index

These are compiler methods. The result column assumes a present receiver.
Use `.` on strong owners and `?.` on weak or embedded receivers. Initial
absence skips the arguments. Recheck liveness after evaluating arguments
in order. A skipped query yields null. See [call rules](functions.md)
and [mutation during iteration](iteration.md).

| Method | Receiver | Result | Contract |
| --- | --- | --- | --- |
| `add(item)` | List | void | [Append](#lists) |
| `add(item)` | Set | bool | [Insert if new](#sets) |
| `capacity()` | List | int64 | [Allocated slots](#lists) |
| `clear()` | List, Map, Set | void | [Release all entries](#entry-lifetime) |
| `contains(item)` | List, Set | bool | [Search](#entry-lifetime) |
| `containsKey(key)` | Map | bool | [Search keys](#maps) |
| `count()` | List, Map, Set | int64 | [Number of entries](#entry-lifetime) |
| `difference(other, destination)` | Set | void | [Left only](#sets) |
| `indexOf(item)` | List | int64 | [First match or -1](#lists) |
| `insert(key, value)` | Map | void | [Insert](#maps) |
| `insertAt(index, item)` | List | void | [Shift right](#lists) |
| `intersection(other, destination)` | Set | void | [Shared members](#sets) |
| `isEmpty()` | List, Map, Set | bool | [Count equals zero](#entry-lifetime) |
| `join(separator)` | List | string | [Strings only](#lists) |
| `lastIndexOf(item)` | List | int64 | [Last match or -1](#lists) |
| `remove(item)` | List, Set | bool | [Remove one match](#entry-lifetime) |
| `remove(key)` | Map | bool | [Remove by key](#maps) |
| `removeAll(item)` | List | int64 | [Number removed](#lists) |
| `removeAt(index)` | List | void | [Shift left](#lists) |
| `removeExpired()` | List, Map | int64 | [Weak elements or map values](#entry-lifetime) |
| `replace(key, value)` | Map | void | [Existing entry](#maps) |
| `replaceAt(index, item)` | List | void | [Existing slot](#lists) |
| `reserve(minCapacity)` | List | void | [Grow capacity](#lists) |
| `swapContents(otherView)` | List | void | [Exchange value lists](#lists) |
| `union(other, destination)` | Set | void | [Combine members](#sets) |

## Observing embedded elements

Use `&items[i]` or `&byId[key]` to pass or store a weak observation of an
embedded element selected directly from an owned list or map. Traversal
such as `items[i]?.score` needs no projection. Guarded reads such as
`box.items?.[i]`, weak elements and weak getter results already provide
observations. A missing map entry yields null. An invalid live list index
still fails. Projecting an element never transfers it.

## Entry lifetime

Read `item`, `key` and `value` as the corresponding type arguments.
Insert a value copy, a live weak reference or a fresh embedded object.
Searches use value equality or reference identity. Null searches are legal
for reference slots. Removing a missing match returns
false. Removing or clearing entries releases copies and observations and
destroys owned children. Count excludes automatically removed entries.
`removeExpired()` normally returns zero because cleanup is automatic.

## What happens when the target expires?

A weak key identifies one particular object. Once its owner goes out of
scope, the map removes the entry. Looking for a null key is still legal.
This example combines the [lookup and expiry cases](../../tests/language/generics/collection_arguments.json)
from the [collection project tests](../../tests/language/generics/collection_arguments.py).

```meo
// stdout: true\n0\nfalse
import std.console { print };
class Item {}

void main() {
    own Map<weak Item, string> namesOwner = new Map<weak Item, string>();
    {
        own Item ownerData = new Item();
        weak Item keyView = &ownerData;
        namesOwner.insert(keyView, "tea");
        print(namesOwner.containsKey(keyView));
    }
    print(namesOwner.count());
    print(namesOwner.containsKey(null));
}
```

## Nested collection ownership

Lists, map keys and values, and set elements can own lists, maps or sets.
Each owning level requires explicit `embed`; `List<List<int32>>` is not
shorthand for `List<embed List<int32>>`. Indexing and iteration preserve
the child type and give non-owning access. Only fresh children can be
inserted into owning slots. A staged child stays on the cleanup stack until
the parent takes ownership. Removing or replacing a child destroys its
subtree and invalidates weak observers.

Collection keys and set elements compare by identity. Mutating a child
does not change its parent's lookup result. List elements, map keys, map
values and set elements can use `weak` to observe existing collections. Expired
observations remove the corresponding entries. Algebra on a
`Set<embed List<int32>>` writes to a `Set<weak List<int32>>`, not a second owner.

Value types keep their normal copy semantics at any depth. In
`Map<int32, embed List<weak Set<string>>>`, the map stores integer keys
and owns each list. The lists observe sets owned elsewhere. Each set stores
string values. Collections themselves are reference types, not inline values.

## Lists

`reserve(2)` allocates room. Only insertion creates a live entry.
There is no `resize` method. `swapContents(otherView)` exchanges the
contents of two matching value lists. Use a strong or weak receiver
variable and a live weak variable as the argument. A missing argument
target or an active iterator on either list raises a runtime error.
Swapping a list with itself otherwise does nothing. Growing the smaller
buffer precedes the exchange, so allocation failure preserves both lists.

```meo
// stdout: 0\n1
import std.console { print };
class Item {}
void main() {
    own List<weak Item> items = new List<weak Item>();
    items.reserve(2);
    print(items.count());
    own Item itemOwner = new Item();
    weak Item itemView = &itemOwner;
    items.add(itemView);
    print(items.count());
}
```

```meo
// error: unknown list method 'resize'
void main() {
    own List<int64> items = new List<int64>();
    items.resize(2);
}
```

Lists start empty. Create them with `new List<...>()` in an `own` local, a static `own` property, or an `embed` field. A `weak` reference can observe an existing list.

Static strong properties also support `List`, `Map`, and `Set`. Construct each with its matching no-argument constructor, and access it through its class, for example `Registry.namesOwner.add("tea")`. The binding cannot be reassigned, but the collection can be mutated or observed through weak references. Its elements follow the usual value, weak, or embedded ownership rules. Static collections initialize on first access and their owned contents are reclaimed at shutdown, including Meo fatal runtime cleanup; allocation-failure tests provide regression evidence, not a proof of leak freedom. See [91_static_collections](../../examples/91_static_collections/main.meo).

Removing or replacing an embedded object in a static collection destroys that object and automatically removes all entries observing it from weak sets and weak-key or weak-value maps, whether those collections are static or local. Removing a weak entry alone does not destroy its target. This is based on object identity; equal fields or corresponding map keys do not link different objects. A weak map entry's removal also destroys any embedded object that entry owns, so cleanup can cascade.

An object-constrained generic type parameter can be used as a weak or embedded collection element, map key, or map value, for example `List<weak T>`, `Set<embed T>`, or `Map<weak T, embed T>`. The same ownership and cleanup rules apply to static properties, embedded fields, and local collections. Each generic class specialization has its own static properties.

Generic functions and methods, including static methods, can accept these collection types as weak parameters. Type arguments can be inferred from compatible collection arguments or supplied explicitly. Collection element types and ownership must match; a null argument alone cannot determine a type argument. Passing a collection weakly does not extend its lifetime.

Explicit type arguments and inferred arguments follow the same checks. A
parameter of type `List<T>` accepts `List<int64>` when `T` is `int64`.
Supplying `uint64` explicitly rejects this list. The same rule applies to
nested collections, map keys and values and weak versus embedded storage.
The compiler checks each used specialization, including operations on
static properties. An unused generic body is checked when first specialized.

For weak collection storage, pass an existing live reference. A literal
`null` (even in parentheses) cannot be stored. To remove a weak entry,
use `removeAt(index)` on a list or `remove(key)` on a map. The following
operations illustrate the distinction between storage and lookup.

```meo
// stdout:
class Item {}

void main() {
    own Item itemOwner = new Item();
    weak Item itemView = &itemOwner;
    own Set<weak Item> setOwner = new Set<weak Item>();
    setOwner.add(itemView);
    setOwner.contains(null);  // Legal search, returns false.
    // setOwner.add(null);    // Compile error.
    setOwner.remove(itemView);
}
```

Keys and scalar elements always have values. Use `containsKey` to distinguish a missing entry from a stored zero. A list of weak references can still contain expired observers.

All lists support `count()`, `isEmpty()`, and `clear()`. The first two return `int64` and `bool`, respectively. `count()` includes null value entries. Use `?.` on weak and embedded lists. An absent receiver yields null for both queries and skips `clear()`.

`clear()` keeps the list alive and releases its backing storage. It releases owned value buffers, drops weak handles, or destroys embedded elements and their subtrees, according to the element type. The empty list can be used again immediately. Clearing a list during iteration raises a runtime error before removing any entries.

All list types support `capacity()` and `reserve(minCapacity)`. Capacity is the number of slots available before the next growth and is returned as `int64`. Lists start with zero capacity. `reserve` takes a nonnegative `int64`, grows the buffer if needed, and never shrinks it. Reserved slots do not affect `count()` and cannot be indexed. Reserving capacity leaves indices, weak handles, and active iterators valid. A failed allocation preserves the original buffer. Through `?.`, an absent list yields null for `capacity()` and skips `reserve()`.

| Element type | Example | Element behavior |
| --- | --- | --- |
| Value | `List<int64>`, `List<string>`, `List<Point>` | Stores a copy of each value. Reads also copy the value. |
| Weak reference | `List<weak Person>` | Stores a weak handle to an existing live object. The target's owner controls its lifetime. |
| Embedded object | `List<embed Person>` | Creates and owns its elements directly. |

For value and weak-reference lists, use `add(value)` to append, `list[i]` to read, `list[i] = value;` to replace, and `removeAt(i)` to remove. Indices are zero-based and invalid indices on a live list raise a runtime error. Weak and embedded list references use `?.` for methods and `?.[i]` for reads and assignments. If the list is absent or expires before access, operations are skipped and reads yield null.

`insertAt(index, value)` shifts later entries one position to the right. For an embedded list, use `insertAt(index, new T(...))` to construct a child under the list's ownership, just as with `add(new T(...))`. Valid positions range from zero through `count()`, inclusive. The runtime checks the index before evaluating the element and rechecks the receiver and index before insertion. Insertion during active iteration raises a runtime error.

`replaceAt(index, value)` replaces the entry at an existing index. Value and weak lists follow indexed assignment rules. A weak replacement must be live. Use `removeAt(index)` outside iteration to delete an entry and shift later indices. Embedded lists use `replaceAt(index, new T(...))`. The old subtree is destroyed at commit, after the replacement has been constructed and the receiver and index have been rechecked. Embedded replacement during active iteration raises a runtime error.

`List<string>.join(separator)` returns a new string with the separator inserted between consecutive entries. An empty list produces an empty string. Empty entries still take part, and an empty separator concatenates the entries directly. Use `?.join(separator)` on a weak or embedded list. The result is null if the receiver is absent or expires while the separator is evaluated.

Value lists support `contains(value)` and `indexOf(value)` using the element type's `==` rules. `contains` returns `bool`; `indexOf` returns the first zero-based matching slot as `int64`, or `-1` if there is no match. A call through `?.` returns null if the list is absent or expires while evaluating the search value.

Weak and embedded lists support the same methods with a compatible object reference or `null`. A live reference matches by object identity. A null or expired search value yields `false` or `-1`.

`lastIndexOf(value)` works on all list types and uses the same rules as `indexOf(value)`, scanning from the end. It returns the last matching zero-based index or `-1`. Through `?.`, an absent or expired list returns null.

All list types support `remove(value)`. It applies the same matching rules as `indexOf`, removes only the first match, and returns `true` on removal or `false` when no entry matches. It uses the same cleanup as `removeAt`: release the value's resources or weak handle, or destroy the embedded subtree. An actual removal during iteration raises a runtime error. A search that finds no match leaves iteration active. Through `?.`, an absent or expired list returns null.

`removeAll(value)` uses the same rules as `remove(value)` and returns the number of entries removed as `int64`. It preserves the relative order of surviving entries and retains the list's capacity. On an embedded list, a live object can match at most one entry. An absent or expired receiver accessed through `?.` returns null.

Weak-list insertion and replacement require live references. The compiler rejects literal null in `add`, `insertAt`, `replaceAt` and indexed assignment. A weak expression that evaluates to null or has expired raises a runtime error before replacement. When a target is destroyed, all entries referring to it are removed and their handles released; later indices shift. Active iteration continues safely and skips removed entries. `removeExpired()` is retained for compatibility and returns zero after automatic cleanup. Replacing or removing a live entry, or destroying the list, releases its stored handle. Capacity can remain allocated after entries are removed. This changes the earlier behavior that retained null slots.

### Embedded elements

`List<embed Nút>` is a list that owns its elements. Construct an empty list with `new List<embed Nút>()` in an `own` local, a static `own` property, or an `embed` field. A `weak` binding can observe the list. Indices are zero-based `int64` values.

| Operation | Example | Ownership behavior |
| --- | --- | --- |
| Declare an embedded list field | `embed List<embed Nút> các_nút;` | The containing object owns the list, and the list owns its elements. |
| Append a child to a live list | `danh_sáchOwner.add(new Nút());` or `danh_sách?.add(new Nút());` | Creates an element directly under the list's ownership. Construct the declared class or a concrete subclass. |
| Observe an element | `weak Nút nút = &danh_sáchOwner[chỉ_số];` or `weak Nút nút = danh_sách?.[chỉ_số];` | Supplies a weak reference to the element. |
| Remove an element | `danh_sách?.removeAt(chỉ_số);` | Destroys the element and its subtree, invalidating their weak references. |

An embedded list field uses `?.` for its methods and index access, like a weak list reference. If the list is absent or expires while an argument is evaluated, indexing yields null and a method call is skipped. An out-of-bounds index on a live list raises a runtime error.

List growth preserves weak handles to existing elements. Removal shifts later elements down by one position and invalidates handles to the removed subtree. Destroying the list reclaims its remaining children.

An embedded element can itself be a list, map or set. Use explicit `embed` at each
owning level; `List<List<int32>>` is rejected. For example:

```meo
own List<embed List<int32>> rowsOwner = new List<embed List<int32>>();
rowsOwner.add(new List<int32>());
rowsOwner[0]?.add(42);
for (weak List<int32> row in rowsOwner) {
    print(row?.[0] ?? 0);
}
```

`add`, `insertAt` and `replaceAt` require a fresh, matching `new List<...>()`,
not an existing list or `null`. An empty row is a live list. Search and removal
use identity, not the contents of a row. Removing a row expires observers of
that row and its descendants.

Map keys, map values and set elements follow the same ownership rule:

```meo
own Map<string, embed Set<int32>> groupsOwner = new Map<string, embed Set<int32>>();
groupsOwner.insert("odd", new Set<int32>());
groupsOwner["odd"]?.add(3);
own Set<embed List<string>> rowsOwner = new Set<embed List<string>>();
rowsOwner.add(new List<string>());
```

Collection keys and set elements use identity, not contents. Use `weak`
instead of `embed` in a list, map or set to observe an existing collection.
For example, `List<weak Map<string, int32>>` observes maps without copying
them or extending their lifetimes. Entries disappear when their maps expire.
The string keys and integer values still follow value semantics.
The parser accepts up to 256 nested collection edges. The C export ABI supports
the borrowed inputs and limited outputs described in [C library exports](../interop/c-export.md#c-library-exports).

## Maps

`Map<K, V>` stores unique keys and value entries. Use `Map<K, weak T>` to store weak references to managed objects, and `Map<K, embed T>` to own objects. Create a map with `new Map<...>()` in an `own` local, a static `own` property, or an `embed` field. A `weak` reference can observe it. Supported value key types are all signed and unsigned fixed-width integers (`int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`, `uint32`, and `uint64`), `char4`, `bool`, `string`, enums and flags. Floating-point types are not supported as value keys.

`Map<weak T, V>` uses non-owning object-identity keys and supports value types, weak references, or embedded objects for `V`. `Map<embed T, V>` constructs and owns fresh key objects with `insert(new T(...), value)`; existing weak references can be used to look up, update, or remove those keys. Missing indexed updates fail rather than adopting the referenced object. Embedded keys are compared by live object identity.

An embedded key is revalidated after evaluating an update value or replacement
constructor arguments. If the original key expired, the update fails even if a
new object has reused its address.

Weak sets and weak-key maps can be disabled independently at compile time with
`--no-weak-sets` and `--no-weak-map-keys`, respectively. Both are enabled by
default; the switches also apply to imported modules and package dependencies.
Existing executables must be rebuilt to apply either switch.

| Operation | Behavior |
| --- | --- |
| `map[key]` | Reads a value copy or weak entry. Use `&map[key]` to observe a directly selected embedded value. A missing key yields null. |
| `map[key] = value;` | Inserts or updates a value or weak entry. The final lookup uses the evaluated key after evaluating the value. |
| `map.insert(key, value)` | Inserts a new key. A duplicate key raises a runtime error. |
| `map.containsKey(key)` | Checks whether the key exists, including when its value is null. |
| `map.remove(key)` | Removes an entry, releases its key and value, and returns whether it was found. |
| `map.count()`, `map.isEmpty()`, `map.clear()` | Read the entry count, test for emptiness, or release all entries and internal buffers. |
| `map.removeExpired()` | For a weak-value map, retained for compatibility; returns zero after automatic cleanup. |
| `for (K keyValue in map)` | Iterates over copies of the keys in insertion order. Use `weak T keyView` for weak or embedded object keys. Updating an existing value preserves its position. |
| `for (K keyValue, V valueData in map)` | Iterates over key and value copies in insertion order. Use `weak T keyView` for weak or embedded object keys and `weak T valueView` for weak or embedded values. |

Use `?.[key]` and `?.method(...)` with weak or embedded map references. The runtime rechecks the map after evaluating arguments. An absent or expired receiver skips the operation and yields null when it would otherwise return a value. Inserting a new key, removing an existing key, or clearing a map during active iteration raises a runtime error.

A weak-value map accepts existing compatible live object references. Insertion and indexed assignment require a live value. Both operations reject literal null at compile time. A weak expression that evaluates to null or expires fails at runtime. Migrate `map[key] = null` to `map.remove(key)`. When a target dies, entries referring to it are removed and their handles and keys released. Active iterators continue safely, skipping removed entries. Explicit removal during iteration still raises a runtime error. Capacity can remain allocated after entries are removed. This changes the earlier behavior that retained keys with null values.

A weak-key map compares object identity. Insertion and indexed assignment reject a literal null weak key at compile time. A null or expired key from a weak expression raises a runtime error on storage. In contrast, lookup and removal with one report a missing key. The key is rechecked after evaluating the value. When a key's target dies, its entry and value are released automatically, including during iteration. Current weak key bindings become null and iterators continue without skipping surviving entries. Destroying the map unregisters its keys without destroying their targets. Retained capacity may reflect the peak live size.

For `Map<weak K, weak V>`, expiration of either target removes the entry and unregisters the other reference, including when both references point to the same object. Insertion and assignment require both targets to be live. Use `remove(key)` for explicit removal.

Embedded maps use `insert(key, new T(...))` for a new key and `replace(key, new T(...))` for an existing key. Indexed access observes the owned object and yields null for a missing key. Replacement destroys the old subtree only after the new one is ready to commit. Removing a key or clearing the map destroys its owned objects. The runtime rejects structural edits through an alias while an element constructor is running.

For `Map<weak K, embed V>`, a key expiring automatically removes its entry and destroys the embedded value; destroying the map does not destroy its weak keys. The key and weak receiver are rechecked after constructor arguments and construction. If construction fails, the staged value is cleaned up and an existing entry remains unchanged unless its key or the map expired.

Key/value iteration binds both values from the current entry before executing the body. Key and value copies are independent of subsequent entry updates. A weak value binding observes the object from that iteration and yields null for an expired target. A weak iterator does not keep the map or its elements alive. Scope exit, `continue`, `break`, `return`, and runtime failure release the loop's copies and temporary weak handles.

## Sets

`Set<T>` stores unique values in insertion order. Supported value element types are the same as map keys; `Set<weak T>` stores non-owning references to objects. Create a set with `new Set<T>()` in an `own` local, a static `own` property or an `embed` field. A `weak` reference can observe an existing set.

`Set<embed T>` constructs and owns a fresh object with `add(new T(...))`. Membership checks and removal use a weak reference to the same live object; equal fields do not make separate objects duplicates. Iteration binds each element weakly. Removing an element or clearing/destroying the set destroys its owned object.

Set algebra takes weak arguments for both the other set and the destination.
For an owned set `a` and a list of embedded sets `sets`, write
`a.union(&sets[0], &a)`. An already weak argument needs no projection.
Calling a method on the slot itself uses guarded access. For example,
`int64 count = sets[0]?.count() ?? 0;` resolves a skipped call. Index bounds remain checked.

Union, intersection, and difference on two `Set<embed T>` inputs write weak
observations into a `Set<weak T>` destination. They preserve insertion order,
do not transfer or copy objects, and require weak sets to be enabled. Result
entries disappear when the owning input removes or destroys their objects.
Inputs may be the same set; distinct owning sets cannot own the same object,
so their intersection is empty. The weak destination cannot alias an owning
input, and failure while building a result preserves the existing destination.

| Operation | Behavior |
| --- | --- |
| `add(value)` | Returns `true` for a new element and `false` for a duplicate. |
| `contains(value)`, `remove(value)` | Test membership or remove an element. Both return `bool`. |
| `count()`, `isEmpty()`, `clear()` | Query or empty the set. |
| `for (T itemValue in set)` | Iterates over value copies in insertion order; use `T itemView` for weak object elements. |
| `union(other, destination)` | Replaces the destination with the left set's values, then the right set's additional values. |
| `intersection(other, destination)`, `difference(other, destination)` | Replace the destination with matching or remaining values in left-set order. |

The other input must match the receiver’s set type. Value and weak sets require the same destination type. For `Set<embed T>`, use a `Set<weak T>` destination so that the input sets retain ownership. Pass set arguments through weak references. Set operations build their result before changing the destination. For value and weak sets, the destination can be either input set. Allocation failure preserves the existing sets. Changes to a set during active iteration raise a runtime error. Duplicate adds and missing removals leave iteration valid. Through `?.`, an absent set skips the operation and yields null for queries that return a value.

Weak-set membership uses object identity. Adding literal null is a compile error. Adding a weak expression that is null or expired raises a runtime error. Checking or removing a null or expired reference returns false. When a target dies, its entries are removed automatically, including during iteration. Active iterators continue in order, and a current weak binding becomes null if its target dies. Weak set operations produce non-owning entries and do not extend target lifetimes. Expired entries and their registrations do not accumulate, although capacity can remain at its peak live size.

---

[Language reference](README.md) · [Documentation index](../README.md)
