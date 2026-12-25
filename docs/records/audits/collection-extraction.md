# Collection API boundary (8.7 and 9.7)

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Keep the existing collection methods available without imports. No new
package, syntax, C ABI or standard library revision is needed. Use ordinary
Meo functions for new algorithms that only need public access. A function
taking a weak receiver cannot silently replace method syntax, especially
when an absent receiver must skip argument evaluation.

## Operation decisions (8.7.1–8)

The [semantic table](../../../compiler/src/sema/sema_expressions.c) has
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
| List `join` | [Revision 42](../phase-9/phase-9-text-migration.md#96c-string-list-joining) binds the [package algorithm](../../../stdlib/text/native/join.h) through a private declaration. After evaluating the separator and revalidating a weak receiver, core lends a scoped read-only view of non-null strings and tracks the result. |
| List and Map `removeExpired` | Compatibility calls on weak elements or weak values. Automatic expiration already removes dead entries and adjusts iterator positions. Keep the calls until a compatibility review. |
| Map `containsKey`, indexed reads and writes | Preserve hashed lookup and presence separately. A missing key and a stored null both read as null. Recheck the key after evaluating the value. |
| Map `insert`, `replace` | Preserve duplicate rejection and embedded-only replacement with constructor cleanup and commit checks. |
| Set `add`, `contains` | Keep hashed membership, identity comparison and Boolean insertion result. |
| Set `union`, `intersection`, `difference` | Keep the shared staged implementation. A destination may alias an input. Embedded inputs require a matching weak destination. A clear-and-fill loop can destroy its own input or expose a partial result. |

The essential runtime work is storage and bounds, equality and hashing,
ordered traversal, tracked weak references, checked mutation, staged commit
and unwind. See [list storage](../../../runtime/collections/embedded_runtime.h),
[map and set storage](../../../runtime/collections/map_runtime.h) and
[set lowering](../../../compiler/src/lowering/emit_c_map_operations.c).
A retained method need not become a separate runtime primitive.

**Arrays and bytes.** The fixed `Array<T>` and endian operations in the
[design notes](../../language/collections.md) have no corresponding general-purpose
collection surface in this implementation. The C array annotations in
[declaration parsing](../../../compiler/src/frontend/parser_declarations.c)
describe interop, not an independently owned fixed collection. Preserve
those layouts, scoped access and NativeBuffer bounds. Future endian helpers
can use ordinary checked byte operations if they validate the entire range
before the first write, handle unaligned offsets and never retain a pointer.
No existing endian method needs migration.

**Extensibility.** Use [iteration and indexing](../../../compiler/src/sema/sema_iteration.c)
for read-only scans, reductions and projections over supported types.
`indexed_iteration_switch` exercises both protocols on one user class.
No protocol grants permission to reparent an embedded child, hold a weak
target alive or bypass a mutation guard.

## Measurements and verification (8.7.9–11)

The shared collection dispatcher, stored-list and map operation files
contain 244, 176 and 257 lines respectively at review time. These are
source counts for three files, not the whole compiler. Adding an ordinary
helper would leave the existing method bindings in place for compatibility.

The original [search comparison](../../../tests/harness/collection_cost.py) built two
programs with Clang `-O2`. Each performs 102,500 lookups in a live
1,024-element integer list, including misses. Both must print the same
independently computed checksum. Times include process startup and are
medians of five runs after warmup.

| Host | `indexOf` | Meo loop | Additional emitted C for loop |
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

## 9.7 collection decisions

Revision 44 keeps the [method table](../../../compiler/src/sema/sema_expressions.c)
and the V1 ABI. The 24 rows describe 23 names. List `add` returns void,
Set `add` returns bool, and List and Set share a single `contains` row.
The rows break down into four common methods, eleven List-only methods,
three Map-only methods, four Set-only methods, List/Set `contains` and
List/Map `removeExpired`. The operation decisions above still
apply. Construction, iteration and indexing remain separate.

### 9.7.1 and 9.7.2 — Receiver and storage rules

Receiver liveness and element ownership are independent. A live strong
collection or a live embedded field has its own storage. A weak access
must skip arguments if absent, evaluate them once if present and check
again before reading storage. An expired receiver yields an absent result
even when a live empty collection would yield true, false or -1.

| Operation | Value storage | Weak or embedded storage | Decision |
| --- | --- | --- | --- |
| List, Map and Set `isEmpty` | Read the live count in constant time | Read the same metadata after automatic expiry or child removal | Keep the direct query. A live count comparison suffices locally. Coalescing an absent count loses the third result. |
| List `contains` | Use typed value equality including string contents | Compare live targets by identity. Null and expired needles miss. | Keep the early exit. Set membership uses hashed lookup separately. |
| List `indexOf` | Return the first equal slot or -1 | Observe positions after compaction and keep identity stable across reserve | Keep the forward scan. |
| List `lastIndexOf` | Scan backwards and stop at the last equal slot | Check the same live identities in reverse | Keep reverse traversal. A full forward reduction changes best-case cost. |
| List `join` | Only non-null strings provide the counted spans used by the sink | A weak receiver is checked again after the separator. Weak and embedded elements are ineligible. | Keep the algorithm in [std.text](../../../stdlib/text/native/join.h). |

The 9.6C handle grants synchronous count and checked read-only string spans.
It cannot supply numeric slots, nullable tags, object identities, weak
registration, map keys, hash buckets or writable storage. Even a string
search needs typed equality and a Boolean or index result outside the
string sink contract. The borrow starts after argument evaluation and ends
before leaving the call. No callback, suspension or retained pointer can
extend a span's lifetime.

### 9.7.3 — Join control

With `check_join_binding.py --reference` against revision 42, revisions
42 and 44 produced identical output and allocation counts for
`phase96_join` (40) and `list_join` (173) on each host. The latter
exercises skipped separators, replacement and expiry during evaluation,
temporaries and multi-step output growth. Single and persistent failures
at all 173 positions passed. View bounds, mutation, generation overflow,
stale handles, provider replacement and dead-call omission also passed.

### 9.7.4 and 9.7.5 — Ordinary implementations

Run `python tests/harness/collection_cost.py --compiler MEOC --cc CLANG`.
Clang C99 -O2 times below are median milliseconds including startup for
five runs after warmup. The harness checks each executable against an independent
checksum. Searches use 102,600 queries over two copies of
0 through 511 with a miss each cycle. The ordinary helpers use forward
iteration or reverse checked indexing. Emptiness uses 5,130,000 queries
across two live lists, one empty. Identity controls separately time
10,000 misses in 1,024 weak or embedded slots.

| Comparison in milliseconds | Windows | Linux WSL | macOS |
| --- | --- | --- | --- |
| contains method / helper | 32.29 / 306.71 | 18.76 / 269.44 | 12.32 / 123.33 |
| indexOf method / helper | 28.93 / 274.33 | 12.88 / 250.02 | 11.64 / 122.67 |
| lastIndexOf method / helper | 26.95 / 560.07 | 15.12 / 499.06 | 10.52 / 232.15 |
| isEmpty method / inline count / helper | 100.99 / 95.67 / 506.65 | 69.26 / 70.28 / 302.79 | 35.27 / 35.27 / 929.81 |
| identity miss, weak / embedded | 26.37 / 20.97 | 12.05 / 7.21 | 8.79 / 6.57 |

Windows and WSL shared a machine during testing. Treat timings as
workload samples. Separate runtime validation probes include setup and
printing. Every host reported the same allocation attempts.

| Probe | Calls | Method | Ordinary helper | Inline count |
| --- | ---: | ---: | ---: | ---: |
| Each of the three integer searches | 513 | 19 | 532 | |
| List isEmpty | 513 | 20 | 533 | 20 |
| Weak / embedded identity miss | 100 | 1046 / 1045 | | |

Each tested ordinary helper adds one allocation attempt per query, hence
an additional possible failure. The inline expression is efficient for a
live receiver but supplies no package method or weak-access handling.
Keep all four methods. Revisit if an ordinary call can borrow typed
storage without allocating, preserve nullable dispatch and pass the
same fault and equality tests. No additional collection algorithm met
the extraction criteria in revision 44.

### 9.7.6 and 9.7.7 — Lifetime and helper checks

[Stored-list lowering](../../../compiler/src/lowering/emit_c_list_stored.c)
shares typed equality with remove and stable removeAll compaction.
[Identity lookup](../../../compiler/src/lowering/emit_c_collections.c)
also serves remove. The string list view is still selected only by live
join lowering. No helper selection became obsolete.

Run `tests/harness/run_runtime_cases.py --compiler MEOC --cc CLANG --scratch DIR --test-case`
with the following 28 cases on Windows, Linux WSL and macOS. All passed
with the configured output, status, ownership and fault checks.

```
collection_capabilities collection_queries embedded_identity_collections
embedded_set_algebra embedded_set_algebra_iteration_fault dual_weak_maps
weak_expiration_nested_iteration iterator_mutate_list iterator_mutate_map
iterator_mutate_weak iterator_invalidation list_identity_search
list_replace_commit_fault list_join list_remove_all set_stress_union_aliases
value_maps map_pair_embedded_fault iterator_guard_cycle iterator_guard_dispatch
iterator_guard_initializer iterator_guard_static iterator_guard_virtual
cursor_pair_cancel cursor_pair_mutate cursor_pair_resume cursor_pair_weak cursor_pairs
```

[Collection queries](../../../tests/fixtures/collection_queries.meo) checks
absent, empty and populated List, Map and Set receivers, equal strings in
different positions during traversal and a search argument that destroys
its receiver. It passed 86 single and 86 persistent failure positions per
host. The paired cursor tests cover partial initialization, cancellation,
resumption, expiry and mutation. The set and replacement cases exercise
aliasing, guarded commit and stable embedded identities.

On WSL, repeat with a Clang wrapper adding
`-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined`,
`ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1`. The generated programs and their
configured fault checks passed for collection_queries, iterator_guard_cycle,
cursor_pairs, list_join, list_replace_commit_fault, list_identity_search,
embedded_set_algebra_iteration_fault and weak_expiration_nested_iteration.
No leaks or sanitizer errors were reported in these runs.
