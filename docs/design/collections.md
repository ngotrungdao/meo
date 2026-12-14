# Strings and collections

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
- [Open identity and iteration issues](../roadmap.md#17-open-issues-and-approval-gates).

## Implementation and evidence

- Runtime: [strings](../../compiler/runtime/string_runtime.h) and
  [maps and sets](../../compiler/runtime/map_runtime.h).
- [Weak sets fixture](../../tests/fixtures/weak_sets.vo4),
  [weak-key maps fixture](../../tests/fixtures/weak_key_maps.vo4),
  [embedded set algebra fixture](../../tests/fixtures/embedded_set_algebra.vo4),
  and [cleanup probes](../../tests/harness/run_probes.py).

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
- Weak lists, weak sets, weak-value maps, and weak-key maps automatically remove expired entries, including weak-key maps with embedded values. `hashable` behavior is unchanged. See [the decision register](../history/decisions.md#embedded-object-identity-collections).
- Binary Array<byte>/List<byte> contiguous, explicit endian, safe unaligned access, validate entire range before writes, no partial write/raw pointer, snapshot cross-isolate.

