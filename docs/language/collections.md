# Strings and collections

> **Status:** current · **Authority:** normative language design · **Owner:** collections

**Scope:** strings, list/map/set semantics, ownership of elements, identity,
iteration, and failure cleanup.

## Design and syntax

- [Strings and collections](#6-strings-and-collections).
- [String values](syntax.md#string-values),
  [lists](syntax.md#lists),
  [maps](syntax.md#maps), and
  [sets](syntax.md#sets).
- [Object-identity collection decisions](../history/decisions.md#embedded-object-identity-collections):
  consult the surrounding supersession notes and current tests, not historical
  statements alone.
- [Open identity and iteration issues](../history/legacy-roadmap.md#17-open-issues-and-approval-gates).

## Implementation and evidence

- Runtime: [strings](../../runtime/memory/string_runtime.h) and
  [maps and sets](../../runtime/collections/map_runtime.h).
- [Weak sets fixture](../../tests/fixtures/weak_sets.meo),
  [weak-key maps fixture](../../tests/fixtures/weak_key_maps.meo),
  [embedded set algebra fixture](../../tests/fixtures/embedded_set_algebra.meo),
  and [cleanup probes](../../tests/harness/run_probes.py).

### Nested collection ownership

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

See [embedded elements](syntax.md#embedded-elements). The separate
[C-ABI recursive collection boundary](io-and-native.md#c-abi-expansion-design-and-validation-plan)
also retains its own open representation and output-commit requirements.

## 6. Strings and collections

### Strings

- Immutable valid UTF-8 dynamic value, independently owned buffer, deterministic cleanup, no ARC/control block. Copy semantics with compiler copy elision; immutable literals may share. Nullable, returnable, cross-isolate copy.
- Construct replacement before releasing old; allocation failure preserves old value (not RHS side effects). Revalidate weak destination after RHS. Final commit non-suspending. Self-assignment safe.
- Explicit byte length/scalar count/index; no ambiguous length or indexing. Scalar iteration; grapheme operations in library. Exact equality, no implicit normalization. Substrings independently owned, explicit byte/scalar slicing, valid boundaries, no views V1.
- StringBuilder ordinary owned library object, geometric growth, append/reserve/clear/toString copy, checked capacity, failure preserves state, no raw pointer or cross-isolate reference.

### Collections

- Fixed Array and dynamic List; value elements inline, weak elements nonowning, embedded elements owned. `List<Person>` ambiguous and prohibited; use `List<weak Person>` or `List<embed Person>`. Embedded elements created directly in collection; no insert existing object/extract/transfer.
- O(1) indexing, bounds checks, initialized defaults, weak null/embedded empty, inaccessible spare capacity. Explicit embedded creation/destruction; resize value/weak defaults. Invalid index throws even with null-aware access if collection is live.
- Evaluate collection/index once, revalidate after RHS; position semantics, expired skips, invalid bounds throws. Compound RHS before current value read, checked arithmetic, final access non-suspending.
- Explicit structural changes are rejected during iteration; reserve and replacement of a value or live weak entry are not structural. Expiration automatically removes weak entries and adjusts active iterators. Iterator compiler-managed, retains weak collection, no raw pointer/escape, expired collection ends, cleanup all exits, prevent version wrap.
- Embedded replacement constructs new before destroying old; failure preserves old, no suspension or reentrant structural mutation of same collection.
- Maps hash table with insertion order; value/weak/embed values and value, weak-identity, or embedded-identity keys. Nullable hashable value keys are supported, with null as a distinct key; float keys and custom hash/equality are not currently supported. Missing null, containsKey, duplicate insert error, replace existing only, value/weak upsert, remove bool. Explicit structural mutation is forbidden during iteration; expired weak keys or values cause automatic entry removal. Key evaluated once, revalidate, missing compound throws. Open addressing and separate ordered entries proposed, randomized string hash, geometric growth, failure preserves state, stable embedded identities.
- Current sets use the same value-key rules and insertion order, or weak or embedded object identity, with add bool and fail-fast explicit mutation. Set operations use caller-provided results and an alias-safe temporary before commit. Embedded-set algebra produces weak observations.
- Weak lists and weak-value maps require live replacements. Replace null assignments with `removeAt(index)` or `remove(key)` outside iteration.
- Weak lists, weak sets, weak-value maps, and weak-key maps automatically remove expired entries, including weak-key maps with embedded values. `hashable` behavior is unchanged. See [the decision register](../history/decisions.md#embedded-object-identity-collections).
- Binary Array<byte>/List<byte> contiguous, explicit endian, safe unaligned access, validate entire range before writes, no partial write/raw pointer, snapshot cross-isolate.
