# Collection API boundary (8.7)

Keep the existing collection methods available without imports. No new
package, syntax, C ABI or standard library revision is needed. Use ordinary
Vo4 functions for new algorithms that only need public access. A function
taking a weak receiver cannot silently replace method syntax, especially
when an absent receiver must skip argument evaluation.

## Operation decisions (8.7.1–8)

The [semantic table](../../compiler/src/sema/sema_expressions.c) has
24 entries for 23 names. List and Set give `add` different result types.
Indexing, construction, destruction and iteration are separate paths.

| Surface | Decision and reason |
| --- | --- |
| Construction, element destruction, indexing, iteration | Keep checked access, scoped iterator registration, value copy/drop, weak entry registration and direct construction of embedded children. Only owners destroy subtrees. |
| `count`, `isEmpty` | Keep constant-time metadata access. Emptiness is derivable from count. Preserve nullable receiver behavior without an iteration or a package dependency. |
| `clear`, `remove` | Keep storage mutation, iterator checks and destruction together. List removes the first match. Map and Set remove by key. |
| List `capacity`, `reserve`, `swapContents` | Keep growth and commit primitives. Reserve preserves indices and live iterators. Swap requires two matching strong local value lists, checks both iterators and exchanges storage and capacity. |
| List `add`, `insertAt`, `replaceAt`, `removeAt`, indexed writes | Keep revalidation after argument evaluation, staged construction, compaction and invalidation of replaced identities. |
| List `contains`, `indexOf`, `lastIndexOf` | Value searches can use ordinary loops. Retain the methods for receiver handling, specialized equality and identity search. See the measurement below. |
| List `removeAll` | Keep stable compaction, capacity retention and weak index repair. Repeated removal can shift the same elements many times. |
| List `join` | Ordinary string formatting belongs in packages. Revision 29 moves direct appends to [std.text](../../stdlib/text/native/utilities.h). Lowering evaluates the separator once for a live receiver and rechecks a weak target before lending the current storage and count. The adapter reads spans synchronously and appends into a tracked output. It cannot retain the input or take ownership. |
| List and Map `removeExpired` | Compatibility calls on weak elements or weak values. Automatic expiration already removes dead entries and adjusts iterator positions. Keep the calls until a compatibility review. |
| Map `containsKey`, indexed reads and writes | Preserve hashed lookup and presence separately. A missing key and a stored null both read as null. Recheck the key after evaluating the value. |
| Map `insert`, `replace` | Preserve duplicate rejection and embedded-only replacement with constructor cleanup and commit checks. |
| Set `add`, `contains` | Keep hashed membership, identity comparison and Boolean insertion result. |
| Set `union`, `intersection`, `difference` | Keep the shared staged implementation. A destination may alias an input. Embedded inputs require a matching weak destination. A clear-and-fill loop can destroy its own input or expose a partial result. |

The essential runtime work is storage and bounds, equality and hashing,
ordered traversal, tracked weak references, checked mutation, staged commit
and unwind. See [list storage](../../compiler/runtime/embedded_runtime.h),
[map and set storage](../../compiler/runtime/map_runtime.h) and
[set lowering](../../compiler/src/codegen/c/emit_c_map_operations.c).
A retained method need not become a separate runtime primitive.

**Arrays and bytes.** The fixed `Array<T>` and endian operations in the
[design notes](collections.md) have no corresponding general-purpose
collection surface in this implementation. The C array annotations in
[declaration parsing](../../compiler/src/frontend/parser_declarations.c)
describe interop, not an independently owned fixed collection. Preserve
those layouts, scoped access and NativeBuffer bounds. Future endian helpers
can use ordinary checked byte operations if they validate the entire range
before the first write, handle unaligned offsets and never retain a pointer.
No existing endian method needs migration.

**Extensibility.** Use [iteration and indexing](../../compiler/src/sema/sema_iteration.c)
for read-only scans, reductions and projections over supported types.
`indexed_iteration_switch` exercises both protocols on one user class.
No protocol grants permission to reparent an embedded child, hold a weak
target alive or bypass a mutation guard.

## Measurements and verification (8.7.9–11)

The shared collection dispatcher, stored-list and map operation files
contain 244, 176 and 257 lines respectively at review time. These are
source counts for three files, not the whole compiler. Adding an ordinary
helper would leave the existing method bindings in place for compatibility.

[Search comparison](../../tests/harness/collection_cost.py) builds two
programs with Clang `-O2`. Each performs 102,500 lookups in a live
1,024-element integer list, including misses. Both must print the same
independently computed checksum. Times include process startup and are
medians of five runs after warmup.

| Host | `indexOf` | Vo4 loop | Additional emitted C for loop |
| --- | ---: | ---: | ---: |
| Windows | 33.76 ms | 72.23 ms | 4,193 bytes |
| Linux WSL | 27.18 ms | 55.72 ms | 4,077 bytes |

This measures one integer workload. It does not predict the cost of
other element types or justify adding intrinsics for new algorithms.

Windows and Linux WSL used `tests/harness/run_runtime_cases.py` with
`--test-case` and the following cases, including allocation injection
where configured.

```
collection_capabilities embedded_identity_collections embedded_set_algebra
embedded_set_algebra_iteration_fault dual_weak_maps weak_expiration_nested_iteration
iterator_mutate_map iterator_invalidation indexed_iteration_switch
list_identity_search list_replace_commit_fault list_join
list_remove_all set_stress_union_aliases value_maps
map_pair_embedded_fault
```

macOS checked exact output under ASan, UBSan and runtime validation for
`collection_capabilities`, `embedded_identity_collections`,
`embedded_set_algebra`, `dual_weak_maps`, `weak_expiration_nested_iteration`
and `iterator_invalidation` using generated C.
