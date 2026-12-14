# Programming Language Design — V1 Decision Register

> Historical decision record: later corrections, including the class static
> strong root exception, are recorded in the
> [corrected specification](../design/master-specification.md). For current
> navigation and implementation-status guidance, start with the
> [documentation index](../README.md).

This register consolidates the initial design, engineering guidelines, implementation roadmap, and detailed rules recorded through message 414 of [Programming Memory Model](Programming%20Memory%20Model.md). The narrative incorporates the [corrected V1 specification](../design/master-specification.md), including its historical context and provisions for issues still open.

Read §0 first. The designer's latest explicit corrections govern the whole document, especially [message 411](Programming%20Memory%20Model.md#411-user) on TCC and ownership and [message 403](Programming%20Memory%20Model.md#403-user) on new mechanisms. The numbered appendix preserves the transcript's finer-grained rules in message order. Rule IDs can recur, so use the message number as part of a citation. A rule's presence records its source. The narrative and the notes above each affected table govern its V1 interpretation.

This is a design record. Implementation, platform validation, and memory-safety verification are pending.

## 0. The foundational decisions — read these first

These are non-negotiable V1 requirements. They take precedence over any conflicting historical proposal or generated implementation suggestion.

| Decision                | Required design                                                                                                                                            |
| ----------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Compiler backend        | **Tiny C Compiler (TCC)**. Translate the source language into C, then compile/link with TCC.                                                               |
| Generated code          | Portable C99 where practical; use the runtime for checked operations and platform-specific functionality.                                                  |
| Development and release | Bundle TCC and use it for both development and production. No mandatory LLVM toolchain.                                                                    |
| Strong pointers         | **Only function-local declarations may hold strong pointers.** One strong owner per root object, tied to its lexical scope.                                |
| Class object properties | **Weak or embedded only.** No strong class property. Primitive and other allowed value properties are ordinary values, not pointers.                       |
| Embedded objects        | Owned directly by a parent, created in place under that parent, exposed only through weak references; never transferred.                                   |
| Weak pointers           | Do not own, extend lifetime, or upgrade to strong. Automatically behave as null when the target dies; access via `?.`.                                     |
| Memory management       | Deterministic single-owner lifetime and embedded ownership trees. No tracing GC, ARC object ownership, manual managed deallocation, or ownership transfer. |
| Concurrency             | Isolates from day one, no shared mutable managed heap; stackful coroutines inside isolates.                                                                |
| Language design policy  | Solve problems with existing mechanisms first. Do not overengineer; ask the designer before adding a mechanism or syntax.                                  |

### 0.1 Original design history and precedence

* March/September discussions established exactly one owning strong pointer, non-owning weak pointers, automatic destruction at scope exit, and liveness metadata surviving only as necessary for weak pointers.

* December 2–3 discussions explicitly selected translating to C and compiling/running with Tiny C Compiler, including release distribution. Earlier exploration included arenas, ARC, ORC and tracing GC; these are not the final object ownership model.

* December 5 discussions established function-owned roots, weak class object properties, and parent-owned embedded properties. The designer explicitly stated “only function can create strong pointers, class properties can only by weak pointers” and subsequently clarified that embedded properties may be weakly referenced but cannot be transferred. Dynamic embedding unified parent-owned object collections with the ownership tree.

* Later discussions refined automatic cleanup, control blocks, closures, isolates, tasks, type system, native interoperability, and runtime verification. Those refinements must preserve the original model.

* December 8 correction reiterates TCC, strong pointers in functions only, and weak + embedded class properties. The previous document incorrectly used LLVM and permitted static/global strong roots. Both are superseded. The earlier allowance for static strong was real historical discussion, but is not active in this revision. Static/global values and weak references remain isolate-local; no static/global owning object declaration is approved under the function-only rule.

If any other historical rule conflicts with this section, this section wins; do not silently invent a new mechanism to resolve a conflict.

### 0.2 Decision trail

* The designer returned to function-owned roots after testing whether a per-class owner list and counted references could prevent cycles. Composition was then settled through one dynamic embedding model for individual properties and collections. [Messages 7–26](Programming%20Memory%20Model.md#7-user)

* The designer required null-aware member access for every weak operation, accepted revalidation after an intervening call, and removed strong-pointer transfer. [Messages 47–62](Programming%20Memory%20Model.md#47-user)

* Closures use compiler-generated callable objects. Ordinary calls run on the current coroutine and can suspend. An explicit async block starts a separate task, and awaiting that task suspends the caller until completion. Task ownership can be function-local or embedded. Merely referencing a task has no waiting effect. [Messages 81–108](Programming%20Memory%20Model.md#81-user)

* The designer made atomic blocks a day-one feature and accepted message snapshots, bounded channels, cancellation before send commit, and FIFO ordering. [Messages 127–158](Programming%20Memory%20Model.md#127-user)

* The designer selected unmanaged structs for V1 and requested automatic inference of struct receiver mutation. [Messages 293–304](Programming%20Memory%20Model.md#293-user)

* The designer directed the implementation to reuse existing mechanisms and ask before adding one, then reaffirmed TCC and the function-only strong-pointer rule. [Messages 401–411](Programming%20Memory%20Model.md#401-user)

## 1. Philosophy and engineering guidelines

* Simple, safe, native-compiled, statically typed language with deterministic memory management and Dart-like syntax.

* Prevent lost ownership, ownership cycles, dangling managed references and cleanup omissions by construction. No tracing GC or reference-counted object ownership. Weak metadata may use reference counts.

* Use existing mechanisms first, then compiler/runtime implementation or standard library. Do not overengineer V1. Defer nonessential optimizations and benchmark before optimizing.

* Obtain explicit designer approval before introducing any new language mechanism, keyword, syntax or ownership rule. Internal engineering decisions may be made independently.

* Safety and deterministic cleanup outrank performance; performance remains a primary goal. Release builds retain essential safety checks; proven redundant checks may be removed.

* Do not prohibit a useful capability solely because it requires careful design when it can preserve the ownership and cleanup guarantees. In particular, object-identity keys and set elements are a planned design investigation, not a permanent memory-safety prohibition.

* No claim of absolute leak freedom: legitimate retained objects, weak metadata, compiler/runtime defects and arbitrary native code remain possible sources of memory consumption or leaks.

## 2. Initial language design and syntax

The language is a statically typed, Dart-like, native-compiled language that translates to C and uses TCC. It combines function-scoped single ownership, dynamic embedding, weak object references, inline value structs, isolates and stackful coroutines. Ordinary functions can suspend without async coloring. Explicit async blocks launch tasks. No user destructors or ownership transfer.

```dart
class Person {
    public string name;
    public int64 age;
    public weak Person friend;
}

class Application {
    embed Person currentPerson;
    weak Person selectedPerson;
}

void update(weak Person person) {
    person?.age = 34;
}

void main() {
    strong Person person = new Person();
    weak Person ref = person;
    update(ref);
    int64 age = ref?.age ?? 0;
}
```

```dart
class Node {
    embed List<embed Node> children;
    weak Node parent;
}

struct Point {
    float32 x;
    float32 y;
}

void runTask() {
    strong Task<int64> task = async {
        return 30;
    };
    int64 result = await task;
}
```

The implemented constructor syntax is documented in §4. Collection, module, FFI and effect annotation grammar remains provisional. These examples are illustrative.

## 3. Ownership and lifetime

* Every managed object has exactly one logical owner. A root has exactly one strong pointer, declared in a function-local lexical scope. An embedded child is owned by its parent, without a separate user-visible strong pointer. No strong parameters, returns, class properties, static properties, or global variables. The runtime-owned main isolate is an internal implementation detail, not an exception permitting user-declared global strong pointers.

* Strong binding is permanent; no copy, move, reassignment, transfer, adoption or reparenting. Fresh construction occurs directly in the intended owner. All class object-reference properties are weak or explicitly embedded; strong fields are prohibited. Value properties (e.g. int, string, struct) remain allowed. An embedded property is an ownership slot, not a transferable strong pointer.

* Dynamic embedding uses separately allocated stable identities, not inline class storage. Explicit creation prevents eager recursive allocation. Removal destroys the embedded object; parent destruction destroys its descendants. Ownership is a tree and cannot form cycles.

* Weak references never extend lifetime. Weak access always uses `?.`, even after a null check. Expired reads produce null; writes/calls are skipped. Strong access uses `.`. No force unwrap. Ordinary method `this` is weak; constructors have restricted special `this`.

* Compiler may optimize validated regions but must not retain raw addresses across calls, suspension, callbacks or potentially invalidating operations. Retain temporary weak handles and revalidate immediately before final access. No suspension/reentrancy between final validation and primitive access. Cleanup temporaries on all exits.

* Self-destruction through an owning parent is permitted. Active execution storage is retained only as necessary for safe unwinding, not to extend public object lifetime.

* Ordinary functions may return value types, callable values, weak object references, or void. Returned weak references and bound-method receivers do not extend their targets' lifetimes. Strong and embedded object ownership and capturing closure owners cannot be returned. Tasks remain unimplemented.

### 3.1 Ownership examples and illegal cases

```dart
void main() {
    strong Person owner = new Person();
    weak Person observer = owner;
    {
        strong Person temporary = new Person();
        observer = temporary;
    } // temporary destroyed; observer now behaves as null.
    observer?.age = 10; // skipped.
}
```

```dart
class Window {
    embed List<embed Button> buttons;
    weak Button selected;
    string title;
    int64 width;
    // strong Button bad; // ERROR: strong class property.
}
```

The ownership tree starts at a function-local root. Every embedded object has exactly one parent; weak edges can point arbitrarily within the same isolate and can form cycles without creating ownership cycles.

```text
function scope: strong Window
    |
    +-- embedded List
    |       +-- embedded Button A
    |       +-- embedded Button B
    +-- embedded other child

Window.selected --weak--> Button A
Button A --weak--> Window (allowed; not an ownership cycle)
```

Creating a new object directly in an embedded slot or embedded collection is supported. Exact create/access/destroy API spelling is provisional. The following operations are **not** supported: adopting an already-owned object into a parent, returning strong or embedded ownership, extracting an embedded child as an owner, moving a strong reference, promoting weak to strong, or assigning a new object to an already-bound strong variable. A weak observation can be returned.

```dart
void fill(weak Person destination) {
    destination?.age = 30;
}

void main() {
    strong Person result = new Person();
    fill(result); // caller keeps ownership; parameter is weak.
}
```

No need for a new `out`, `ref`, move, region, or borrow language feature to implement this pattern.

### 3.2 Weak access and revalidation

A null check never turns a weak pointer into a strong one or a permanently valid raw address. For an expression such as `button?.text = window.reset()`, retain a temporary weak handle, validate the target, evaluate the right side only if appropriate, revalidate before the final assignment, perform a non-reentrant commit if still live, and release the temporary on all paths. If the reset destroyed the button, skip the assignment and clean up the temporary value. Compiler-proven non-invalidating regions can eliminate redundant validations without extending object lifetime.

## 4. Construction, destruction and weak metadata

### Construction (CD)

* A class may declare one `constructor(...)` with no return type. Arguments follow regular parameter rules. Values use `v_` and pass by value. Managed objects use `w_` and pass as weak references.
* Use `new ClassName(...)` to construct directly in an `s_` local or an `e_` field. Use `list.add(new ClassName(...))` to construct an element directly under the ownership of an embedded list. Existing strong and weak references cannot be added to embedded lists. Classes without a constructor accept zero arguments and use their field type defaults.
* Inside the constructor, `this.` accesses fields through a restricted initialization reference. The compiler prohibits copying or storing that reference, converting it to a weak reference, passing it as an argument, or calling ordinary instance methods on it. In ordinary methods, the receiver is weak and uses `this?.`.
* An embedded replacement becomes visible only after its constructor succeeds. If construction fails, the previous child remains installed and the runtime reclaims the unfinished object and its owned resources. If a weak destination expires during construction, the runtime discards the staged object.

```vo4
class ConChó {
    string _v_tên;

    constructor(string v_tên) {
        this._v_tên = v_tên;
    }
}

void main() {
    ConChó s_chó = new ConChó("Mực");
}
```

* Fields have valid initial values before access; track partial initialization and embedded ownership immediately. Failed construction cleans up all initialized resources.

* Constructors cannot suspend, switch coroutines, create isolates or publish partial objects. Restricted `this` permits field initialization and embedded creation, but not copying, storing, passing, capturing, weak conversion or ordinary instance calls. Non-suspending static calls allowed.

* Base constructor precedes derived constructor; explicit super or implicit parameterless base construction. No virtual calls during construction. Publish only after full chain succeeds.

* Parent destruction during construction invalidates affected subtree immediately, cancels affected constructors, unwinds partial state, and defers storage reclamation if active execution requires it. No resurrection.

### Destruction (OD)

* Automatic exactly-once destruction; no user-defined destructors. Two phases: invalidate all affected weak references, then physically reclaim child before parent by default.

* Iterative traversal, no unbounded recursion, no new allocation during mandatory cleanup, no coroutine switching or user callbacks. Exceptions/cancellation cannot interrupt mandatory cleanup.

* Synchronous logical destruction; deferred physical reclamation only for active execution/native access safety, tracked until complete. Cleanup includes strings, weak handles, collections, subscriptions, timers and resources. Derived-to-base generated cleanup.

* O(N) traversal target excluding resource-specific costs. Allocation-free traversal metadata takes priority over compact headers; exact layout remains unresolved.

### Weak control blocks (CB)

The proposed C layout follows the [original memory-model discussion](Programming%20Memory%20Model.md#4-separate-ownership-metadata-from-weak-reference-metadata).

```c
#include <stdint.h>

typedef struct ObjectHeader ObjectHeader;

typedef struct WeakControlBlock {
    ObjectHeader *object;
    uint32_t weak_count;
} WeakControlBlock;
```

Each weak handle points to the shared block. The `object` field becomes `NULL` on logical destruction. The count includes copies and temporary weak handles held by the compiler or runtime. Each object header holds a pointer to its current block, which starts empty and is set on first weak-reference creation. The proposed 64-bit base object header targets 16 bytes for its type pointer and weak-block pointer. Ownership-tree links and cleanup records live in separate metadata.

Weak handles stay within their owning isolate. Across a potentially invalidating call or suspension, keep a counted weak handle and revalidate the target immediately before access. Release the handle on every exit path, including exceptions and cancellation. Task state, deferred physical reclamation, and cross-isolate endpoint tracking use their own runtime metadata.

* Lazy control block allocated only when needed; one current block per object. Ownership metadata separate. Count weak copies and compiler temporaries; decrement on every exit. Prevent overflow/underflow.

* Invalidate object pointer before destruction. Reclaim block when weak count is zero and runtime no longer needs it, even while object is alive (clear object's block pointer first). This supersedes the earlier destroyed-object-only rule.

* Isolate-local counters are non-atomic. Failed weak allocation preserves existing state. No allocation during mandatory cleanup. Compiler may eliminate provably unnecessary weak handles.

## 5. Values and type system

* Primitive types are `bool` (1 byte), `int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`, `uint32`, `uint64`, `float32`, `float64`, and `char4` (a 4-byte Unicode scalar). Use explicit-width names for numeric and character types.

* Checked integer arithmetic/conversions by default, including overflow, underflow and division by zero. Explicit wrapping/saturating operations. No undefined behavior or global disable. Same debug/release semantics.

* Lossless implicit conversions only; lossy explicit. Mixed numeric operands require compatible explicit types; no automatic promotion. Bool is not numeric. Literals contextual; default integer int64, floating literal float64.

* IEEE floating-point semantics including NaN, infinity, signed zero and subnormals. Explicit checked operations; float-to-int truncation with range/NaN/infinity checks; lossy int-to-float explicit; exact conversion and rounding facilities.

* Nullable primitives, strings, structs, enums, flags and distinct values; inline representation for unmanaged values with possible niche optimization. Weak inherently nullable, redundant weak `?` rejected; strong nonnullable; embedded slot may be empty.

* `??`, `??=`, null-aware chains and throw expressions; no postfix force unwrap. Stable nullable local promotion, not weak access promotion. `??=` revalidates after RHS and skips if another coroutine supplied a value.

* Structs are fixed-size inline values. Fields can be primitives, strings, their supported nullable forms, enums, flags, and nested structs. Object references, native handles, and recursive inline layouts remain prohibited. Structs use natural target alignment and declaration-order layout. Inheritance and packed layout remain outside the current syntax.

* A struct with a string field, including one in a nested struct, uses compiler-generated copying and cleanup. Copying prepares the complete replacement before releasing any part of the destination. Failure drops the partial copy and preserves both operands before unwinding. Ordinary function parameters and returns preserve value semantics. The existing cross-isolate rules continue to require eligible unmanaged structs.

* Struct methods/constructors supported; mutating methods inferred automatically (supersedes earlier explicit proposal). Direct mutable storage cannot suspend, switch, escape, relocate or be destroyed during access. Nonmutating snapshot methods may suspend. Default initialization and generated fieldwise constructor when no custom constructor; custom constructor cannot suspend/escape.

* Struct equality fieldwise ignoring padding; IEEE float equality. No custom equality/order by default. Eligible map keys recursively exclude floating-point fields, including nullable floats.

* Enums default int32, explicit integer backing, auto increment, checked range, no duplicates or empty enum, first member default. Explicit checked/nullable conversions, immutable methods, name/iteration/count, exhaustive switch.

* **Implemented flags:** distinct unsigned values with `uint32` default, unique powers of two, none/all, no unknown bits, masked NOT, bitwise operations, no arithmetic, checked conversion and default none; `.has()` checks all requested bits. See the [flags syntax](../design/syntax.md#flags).

* Type aliases preserve identity, including generic aliases. Distinct types unmanaged only, same layout but separate identity, explicit conversions, no inherited arithmetic/order/bitwise, equality same type, eligible keys and cross-isolate copy.

## 6. Strings and collections

### Strings

* Immutable valid UTF-8 dynamic value, independently owned buffer, deterministic cleanup, no ARC/control block. Copy semantics with compiler copy elision; immutable literals may share. Nullable, returnable, cross-isolate copy.

* Construct replacement before releasing old; allocation failure preserves old value (not RHS side effects). Revalidate weak destination after RHS. Final commit non-suspending. Self-assignment safe.

* Explicit byte length/scalar count/index; no ambiguous length or indexing. Scalar iteration; grapheme operations in library. Exact equality, no implicit normalization. Substrings independently owned, explicit byte/scalar slicing, valid boundaries, no views V1.

* StringBuilder ordinary owned library object, geometric growth, append/reserve/clear/toString copy, checked capacity, failure preserves state, no raw pointer or cross-isolate reference.

### Collections

* Fixed Array and dynamic List; value elements inline, weak elements nonowning, embedded elements owned. `List<Person>` ambiguous and prohibited; use `List<weak Person>` or `List<embed Person>`. Embedded elements created directly in collection; no insert existing object/extract/transfer.

The compiler supports `List<T>` for implemented primitives, nullable primitives, strings and structs. Values occupy a contiguous buffer. Strings follow the same value copy and cleanup rules as string variables. `List<weak T>` stores counted weak handles to live objects. Logical destruction removes registered list entries and releases their handles without allocating; later indices shift and active iterators adjust safely. The weak control block is reclaimed when the last handle is released. An ordinary `w_` copy still keeps its control block until that copy is released.

Each live weak-list entry registers its list and index with the target's control block. This registration survives backing-buffer growth. Removal updates the indices of moved entries. Replacement, removal, and list destruction unregister live entries and release their handles. Null or expired insertion fails; assigning one to an existing index removes the entry. `removeExpired()` remains for compatibility and returns zero after automatic cleanup.

`List<string>.join(separator)` copies list entries and separators into an independently owned string. The compiler tracks the result buffer before construction and revalidates weak receivers after evaluating the separator. Empty lists return an empty string.

Value-list search uses the same equality code as `==`, including exact string equality, nullable presence checks, and fieldwise struct equality. The compiler evaluates the search value once and revalidates weak receivers before scanning. Scanning borrows each entry without allocating or copying its string buffer. The cleanup stack releases any temporary search value.

Weak and embedded lists search by live target identity. A null or expired search value finds no match. The scan borrows object addresses for immediate comparison, without allocating or retaining a weak handle per entry. Weak receivers are revalidated after argument evaluation, and temporary handles created while evaluating a receiver or argument follow ordinary cleanup.

`lastIndexOf(value)` uses the same value equality, object identity, and nullable receiver rules as `indexOf(value)`. It scans from the final slot and stops at the first match encountered. Direction does not change temporary-value or weak-handle cleanup.

`remove(value)` finds the first matching slot with the existing search rules and delegates to indexed removal. The runtime releases the matching slot's resources and shifts the remaining entries. The iteration guard runs before any mutation when a match is found. If no entry matches, the list and its structural version stay unchanged. Temporary arguments remain tracked until removal or failure completes.

`removeAll(value)` uses the same search rules and returns the number removed. Value and weak lists compact in place, releasing each matched entry once and updating the registration indices of surviving weak entries. The first match checks the iteration guard and version limit before any mutation. Compaction allocates no storage and updates the structural version once if entries are removed. An embedded list removes at most one element by identity and destroys it through indexed removal.

All list kinds expose `count()`, `isEmpty()`, and `clear()`. Counts report occupied slots, including null entries. The queries do not allocate or change list state. `clear()` checks for active iterators before making changes, releases elements according to their ownership mode, and frees the backing storage. For embedded lists it invalidates all child subtrees before reclaiming any of them. The list object and its observers remain valid after a successful clear.

`capacity()` reports the backing buffer's slot count. `reserve(minCapacity)` allocates and copies only occupied slots before installing the new buffer and freeing the old one. It changes neither the structural version nor the ownership of any entry. Allocation failure leaves the original buffer, count, capacity and version intact. Weak slot registrations use list identity and index, which stay valid across buffer growth. For a weak or embedded receiver the compiler revalidates the list after evaluating the capacity argument.

Value and weak-reference lists support `insertAt(index, value)`, with `count()` as the last valid insertion position. The staged value or weak handle stays tracked until the insertion commits. Failed storage growth leaves the existing contents, count, and structural version intact. Moving a weak entry updates its registration index so target destruction still clears the correct slot.

Embedded lists use `insertAt(index, new T(...))` with the same bounds. The compiler stages the new subtree and transfers it to the list when insertion commits. It revalidates weak receivers and the insertion position after constructor arguments are evaluated and again before publishing the element. If the list expires or insertion fails, the staged subtree is reclaimed. Shifting existing elements preserves their identities and live weak references.

`replaceAt` requires an existing index. Value and weak lists share the indexed-assignment cleanup path. Embedded lists stage `new T(...)` under the cleanup stack until commit, then take ownership and destroy the previous subtree. Abandoned or failed replacements reclaim the staged subtree. Changes to the list caused by constructor side effects still apply. Embedded replacement is prohibited during active iteration.

* O(1) indexing, bounds checks, initialized defaults, weak null/embedded empty, inaccessible spare capacity. Explicit embedded creation/destruction; resize value/weak defaults. Invalid index throws even with null-aware access if collection is live.

* Evaluate collection/index once, revalidate after RHS; position semantics, expired skips, invalid bounds throws. Compound RHS before current value read, checked arithmetic, final access non-suspending.

* Explicit structural changes are rejected during iteration; reserve and replacement of a value or live weak entry are not structural. Expiration automatically removes weak entries and adjusts active iterators. Iterator compiler-managed, retains weak collection, no raw pointer/escape, expired collection ends, cleanup all exits, prevent version wrap.

* Embedded replacement constructs new before destroying old; failure preserves old, no suspension or reentrant structural mutation of same collection.

* Maps use insertion order and support value, weak, or embedded values. Keys include supported immutable copied values (including nullable hashable values), weak object identity, and owned embedded object identity. Null is a distinct value key. Float keys and custom hash/equality are not supported. Missing indexed reads yield null; duplicate insert fails; replace requires an existing key; value/weak indexed assignment may upsert; remove returns bool. Explicit structural mutation is forbidden during iteration; expired weak keys or values cause automatic entry removal. Keys are evaluated once and revalidated; missing compound updates fail. Open addressing, separate ordered entries, randomized hashing, geometric growth, and failure-preserving mutation are implemented.

The compiler's first map milestone implements value maps with `int64`, `bool`, `string`, and eligible struct keys. The runtime uses open addressing and separate insertion-ordered entry pointers. It hashes strings with an operating-system seed and checks key equality after a hash match. A rehash installs the new buffers only after allocation succeeds. A failed insertion leaves existing keys, values, and order intact, and staged buffers are reclaimed. Structural edits are rejected during active iteration, while updating an existing value is allowed.

Weak-reference maps use `Map<K, weak T>`. Each live stored handle registers its entry with the target's weak control block. Map entries have stable addresses across rehashing. Target destruction removes affected entries and releases their handles and keys; active iterators adjust safely. Inserting a null or expired reference fails; assigning one removes an existing key. Replacement, removal, and map destruction unregister live handles. `removeExpired()` remains for compatibility and returns zero after automatic cleanup.

Embedded maps use `Map<K, embed T>` with explicit `insert(key, new T(...))` and `replace(key, new T(...))`. The cleanup stack owns the staged subtree until the key and map are revalidated and installation succeeds. Duplicate insertion and replacement of a missing key fail before construction. A failing or abandoned construction releases the staged subtree and temporary key. Successful replacement keeps the key's position and destroys the previous subtree. Structural edits to the same map during construction are prohibited. Clearing invalidates all owned subtrees before reclaiming any of them.

Map `for ... in` supports a key binding alone or a key and value binding together. Value maps copy both fields into iteration-scoped values. Weak and embedded maps copy the key and create a scoped weak observation of the value. The cleanup stack releases both bindings on every exit. The iterator holds only a weak handle to the map and revalidates it before each iteration. No key/value pair object is allocated.

* Sets support value keys, weak object identity, and owned embedded object identity in insertion order. `add` returns bool and iteration is fail-fast. Set algebra builds a temporary result before commit. For embedded sets, both inputs are owning sets of the same element type and the destination is a weak set of that type.

The compiler represents `Set<T>` as a key-only table on the map runtime. It uses the same key copying, equality, hashing, probing, and insertion order. Union, intersection, and difference build a temporary set registered for automatic cleanup. On success, the runtime transfers its storage into the existing destination object. A failed allocation releases the temporary set and preserves both inputs and the destination, including when the destination aliases an input.

### Embedded object-identity collections

The designer approved the following rules and collection syntax for embedded object-identity map keys and set elements. Core insertion, lookup, removal, update, iteration, clear, and cleanup operations are implemented. Set algebra on embedded sets produces weak observations. The approval does not change ownership rules or expand the current `hashable` constraint.

* `Set<embed T>` owns objects created with `add(new T(...))`; `Map<embed T, V>` owns keys created with `insert(new T(...), value)`. The qualifier describes the entries, not the collection's own lifetime. A weak reference may observe the collection itself and use the existing null-aware receiver rules; it does not own the collection or its entries.
* Equality is object identity, not field equality. Different objects remain distinct even if their fields match; multiple weak references to the same live object match. Hash collisions must be resolved by identity comparison, and address reuse must not make an expired reference match a new object.
* For a live collection, null or expired key/element arguments are not found by `contains`, `remove`, or map lookup. An absent weak collection receiver retains existing null-aware behavior.
* Embedded keys and elements are owned by their collection and constructed fresh there. Existing objects cannot be adopted or transferred. Removing or replacing an embedded object where supported, clearing its collection, or destroying its collection destroys it and expires outside weak references. Removing a map entry also cleans up its value according to its ownership kind.
* An existing weak reference to an embedded key can be used to look up or remove its entry, or update its value. Indexed updates for missing embedded keys fail instead of adopting the reference. Replacing an embedded value uses the existing `replace(key, new Value(...))` pattern; changing a key requires removing the entry and inserting a freshly constructed key.
* Object keys and elements are observed during iteration through weak bindings such as `T w_item`.
* Failed construction or insertion cleans up staged objects and leaves the collection unchanged. The runtime guards construction, revalidates weak observations before commit, and tracks separate owned key and value roots so removal, clear, weak-value expiration, and collection destruction clean them independently.

#### Embedded identity collections: runtime design

Each inserted key or set element is freshly constructed under a temporary
owner. Hashing and equality use the live object's address as identity; the
collection owns that object for the whole time its address is used as a key.
Removal detaches the entry before destroying its owned key or element, so a
later allocation reusing that address cannot match a stale entry. Lookups,
updates, and removals observe objects through weak references and do not
transfer ownership.

Receiver and arguments are evaluated once, in source order. Weak receivers and
arguments are revalidated after evaluation. Construction guards reject
structural mutation through aliases while a constructor is active. Ownership
is committed only after validation and fallible allocation succeed; staged
objects remain cleanup-stack-owned on failure. Entries can independently own
both an embedded key and an embedded value. Removal detaches both owned roots
before invalidating either one, because expiration can destroy the containing
map through another weak collection. Replacement commits and disarms the new
value's temporary owner before destroying the old value for the same reason.

Registered fixtures cover core embedded set and map operations, constructor
exceptions, reentrant mutation, receiver expiration, managed values, and
seeded nested weak/embedded collection lifetimes. Runtime validation and
allocation-failure sweeps check cleanup and rollback. In particular, an
embedded key is revalidated after evaluating an update or replacement
argument, so an expired key cannot match a new object at a reused address.

The embedded-identity runtime stress probe cycles nested owning and weak
collections 4,096 times, alternating removal, clear, and dependent-first
expiration. It checks exactly-once object release, allocation-free cleanup,
and stable live blocks and bytes after each warmed-up cycle. A separate mixed
weak-key/embedded-key cascade checks 6,000 links twice; a smaller cascade runs
with runtime invariant validation. Both must release all allocations at exit.

Union, intersection, and difference on two `Set<embed T>` inputs write
non-owning observations to a `Set<weak T>` destination. They compare identity,
preserve the existing set ordering rules, and do not transfer or duplicate
owned objects. Entries disappear when their objects die. The destination cannot
alias an owning input because it has a different type, but the two inputs may
be the same set. Distinct owning sets cannot own the same object, so their
intersection is empty. Failed result construction preserves the destination and
inputs. These operations require weak sets to be enabled.

The designer subsequently chose automatic expiration for weak lists, sets, and maps, including `Set<weak T>` and `Map<weak T, V>`. A weak reference to an owning collection remains distinct from a collection of weak references. Automatic cleanup is implemented for weak lists, weak sets, weak-value maps, and weak-key maps with value, weak, or embedded values:

The compiler independently disables weak sets with `--no-weak-sets` and weak
map keys with `--no-weak-map-keys`; both are enabled by default. These are
compile-time checks, including imported modules and package dependencies, so
existing executables must be rebuilt. A failed package build preserves its
previous executable.

* Remove an entry automatically when its weak target dies, rather than retaining a null entry. A weak-key map releases its associated value; a weak-value map removes the key as well. If a map has both a weak key and a weak value, expiration of either removes the whole entry and releases the other handle.
* Reject insertion of null or already-expired weak references. Assigning null or an expired weak reference to an existing weak list or map value removes the entry; list elements shift and map keys are removed. Assigning null to a missing map key leaves the map unchanged. List index bounds checks still apply.
* Automatic expiration during iteration does not trigger the structural-mutation error. Iteration skips entries that expire before their turn and continues in order without accidentally skipping surviving entries. A current weak binding becomes null if its target dies during the body. Explicit structural edits retain the existing iteration rules.
* Keep existing weak-list and weak-value-map `removeExpired()` methods for compatibility; after automatic cleanup they normally remove nothing and return zero.

Automatic removal avoids accumulation of expired entries, but live entries and retained peak capacity can still consume memory. It does not rule out compiler or runtime bugs. Safe implementation must handle unregistering collections that die first, expiration during iteration, cascading removal and embedded-value destruction, reentrancy, and exactly-once cleanup without leaving stale links.

Weak-set union, intersection, and difference produce weak observations and support destination aliasing. Embedded-set operations also produce weak results, as described above; they cannot produce another owning set containing the same embedded objects. Weak-key cleanup APIs remain unapproved. Existing value-set operations remain unchanged.

Weak-key maps with embedded values revalidate the key and receiver around
construction. The staged value remains on the cleanup stack until installation;
successful installation transfers it before destroying a previous value.
Constructor exceptions reset the map's construction guard. Cascading expiration
uses an allocation-free intrusive worklist, drained before user code resumes.
Map and embedded-list clear detach their contents before invalidation. Tests
cover nested and overlapping destruction, rollback, and bounded churn, but do
not prove absence of all memory errors.

A synthetic runtime experiment attaching an owned child to an existing weak-key
entry exposed a runtime-validation failure when key expiration recursively
destroyed that child: the expiring registration had been unlinked but remained
in the debug registry. Validation now tracks the in-progress invalidation and
continues checking the remaining registrations. Synthetic cascading and
collection-first probes check exactly-once destruction and allocation cleanup.

A separate synthetic runtime probe built a 12,000-entry chain in which each
entry's embedded value was the next entry's weak key. Destroying the first key
previously overflowed the Windows thread stack. Expired owned values now use an
intrusive, allocation-free worklist and the probe checks two 12,000-entry
cascades for exactly-once cleanup and stable empty-map memory use. Map and
embedded-list clearing detach their contents before invalidation so callbacks
cannot invalidate the clearing operation's storage. A language-level 12,000-entry
cascade also checks that all allocations are released.

Weak sets and weak-key maps use shared weak-control-block identity and unregister entries when either the target or collection dies. Embedded identity collections own their fresh keys and elements and use live object addresses for identity hashing. Tests cover ownership, expiration, nested references, cascading cleanup, and allocation-failure accounting; passing tests is not proof of leak freedom.

* Binary Array<byte>/List<byte> contiguous, explicit endian, safe unaligned access, validate entire range before writes, no partial write/raw pointer, snapshot cross-isolate.

## 7. Functions, closures and control flow

* Functions and methods accept value parameters by value (`v_`) and managed object parameters as weak references (`w_`). The existing owner retains ownership, including when an embedded child is passed. Copy elision is allowed. Strong, embedded, ref, out, and inout parameters are prohibited. Parameters are mutable locals by default and may be readonly. Named and required named parameters and compile-time constant defaults are supported. Arguments are evaluated left to right, with cleanup on every exit path.

* Overload by parameter type/count, not return/name alone. Exact beats implicit, non-generic preferred otherwise equal, fewer defaults otherwise equal, ambiguity error; static types, no lossy or ownership bypass. Complex ranking pending.

* Closures are compiler-generated callable objects. Capture primitives/values by copy and weak references; no strong capture or local by-reference capture. Standalone strong local or directly embedded closure; no transfer; captured weak fields follow normal validation. Execution frame independent if closure destroys itself.

* Ordinary noncapturing function references and bound instance method references are copyable callable values and may be passed or returned; a bound receiver remains weak. Dart-like function signature aliases; exact signature/no variance V1, non-suspending function assignable to unrestricted signature. A capturing closure owner cannot be returned.

* Lexical blocks; strong local lifetime declaring scope; cleanup reverse successful initialization on all exits; suspension retains locals; each loop iteration scope; no explicit early strong destruction V1.

* if/else, for/while/do while/for-in, break/continue and labeled enclosing loops, early return, short-circuit &&/|| and ternary, bool conditions, no goto. Switch statements/expressions, exhaustive expression and enum, no fallthrough, constant/type/null patterns, nested struct destructuring copies, object binding weak; collection and extractor patterns deferred.

* Explicit types or `var` static inference; ownership explicit `strong var`/`weak var`; readonly and const. Typed values default initialized; inferred requires initializer; strong direct construction. No local shadowing within same function, field/parameter name overlap via this; no dynamic/uninitialized variables.

* Const compile-time values/functions also callable runtime, deterministic local mutation/loops/recursion bounded, struct/string/generic computation, no classes/weak/embed/mutable global/I/O/native/task/isolate/suspend. Compiler limits and checked arithmetic; immutable constants may share. Macros deferred.

## 8. OOP, modules and generics

* Single class inheritance, multiple interfaces, abstract classes, explicit virtual/override, nonvirtual default. Static/constructors/struct/enum methods nonvirtual; mixins deferred. One owner and weak block across base/interface views; devirtualization allowed.

* Public/private/protected/internal module visibility. Class fields/constructors private default, top-level internal, struct fields/interface methods/enum members public. Protected receiver and override visibility details pending.

* Direct fields and computed get/set/getter-only; no setter-only or automatic backing. Readonly value fields assign during construction only. Computed properties non-suspending, nonvirtual default, getters return values only; direct embedded field weak view allowed. No new ownership. Compound computed assignment and readonly embed semantics pending.

* Directory modules, explicit declarations, multiple files, package manifests TOML, qualified/alias/selective imports, no wildcard injection or circular module imports, mutual classes within module allowed, no transitive expose, explicit dependencies, incremental build. Imports do not initialize statics. File extension/resolution details pending.

* **Next package/build milestone:** local-only packages use a `vo4.toml` manifest and place source modules in immediate subdirectories of `src`. Package names follow Vo4 module-identifier rules, including supported Unicode identifiers; invalid required directory or output names on the host filesystem are errors. The manifest explicitly identifies an application or library. Applications default to `src/<package-name>/main.vo4` and may override the entry path; libraries have no application entry. Package version is optional metadata and is not used for dependency matching or solving in this milestone.

* Local dependencies are explicitly declared by paths relative to the declaring manifest, and each dependency key must match the target package's name. A package can import its own modules and those of directly declared dependencies, not automatically those of transitive dependencies. Module identities are package-scoped: identically named modules in separate dependency scopes may coexist, but duplicate names visible to the same package are errors. Existing module import syntax remains in use; missing packages and dependency cycles are errors. Discover visible module names for collision detection, but compile and validate only the entry module and modules reachable through imports. Resolve dependencies and sources deterministically.

* `vo4c build`, run in the package directory, reads its manifest and writes an application executable under `build/` named after the package (`.exe` on Windows). Existing source-file compiler commands remain available. Applications build their local library dependencies as needed; standalone library output is not implemented in the first milestone and building a library directly reports that limitation. Missing application entries are errors. Incremental compilation remains a goal; remote registries, version solving and package publishing are deferred. See [package/build syntax](../design/syntax.md#packagebuild-milestone) for the illustrative manifest and remaining open details.

* Dependencies must be libraries and are identified by canonical filesystem location, including resolved symbolic links. A shared location is built once per build; distinct locations remain distinct even with the same package name. Application entries must be `.vo4` files directly inside their own `src/<module>/` directories. Manifest validation is strict, including invalid TOML, missing required or unknown fields, invalid kinds, dependency-name mismatches and library entries.

* Planned, not implemented: Git dependencies use HTTPS or SSH, select a tag or full commit hash, and may specify a package subdirectory. Multiple commits may coexist with distinct module and named-type identities; matching exact URL, commit and resolved subdirectory share an instance. A versioned application-root `vo4.lock` records the graph and resolved commits. Updates are explicit and atomic, with whole-graph and targeted forms; builds support locked and offline modes. Local-only builds remain usable without a lockfile. Branches, version-range solving, Git submodules and LFS are deferred. See [planned Git dependencies](../design/syntax.md#planned-git-dependencies).

* Manifests support TOML 1.0 before strict schema validation. `[package]` requires string `name` and `kind`; `version` and application `entry` are optional strings. `[dependencies]` is optional, with a required `path` string per dependency. A path is nonempty and names a package directory containing `vo4.toml`, relative to the declaring manifest; missing directories or manifests are errors. Version-format rules remain deferred.

* After resolving symbolic links, application entries and module source files must remain within their package's canonical `src` directory. Dependency paths may refer to other packages.

* Every package requires a `src` directory; an empty library `src` is allowed, but an application must have its selected entry. Application entry overrides and dependency paths must be relative to the declaring manifest; dependency paths may use `..`, and absolute paths are rejected. Duplicate module names visible to a package are errors even when unused: two direct dependencies exposing the same module name therefore conflict.

* Missing imports identify the importer and module; missing or mismatched declarations in reachable modules identify the file; visible-name collisions identify both package locations. Non-`.vo4` files and nested directories are ignored for module discovery.

* An immediate `src` subdirectory is a module only when it directly contains at least one `.vo4` file. Process source files in lexicographic UTF-8 filename byte order, independent of locale; processing order does not determine initialization order. Package and module names are case-sensitive, and module declarations match directory names exactly. Report errors when host filesystem limitations prevent required names from being represented or distinguished.

* A successful build creates `build/` as needed, prints the executable path and does not run it. Generated C and other intermediate files are temporary, not promised outputs. A failed build returns a nonzero status, reports the error and cleans up temporary files; it preserves and identifies any earlier executable. Build to a temporary output before replacing the executable after success. Reject a second concurrent build of the same package with a clear error; different packages may build independently.

* Generic class/struct/function/interface/method, multiple parameters, monomorphization, no mandatory boxing/runtime specialization. Specialized ownership validation/cleanup, equivalent code sharing, reject unbounded specialization recursion.

* The current compiler supports top-level generic value functions such as `T identity<T : value>(T v_input)`. Calls can supply a full type tuple explicitly with `identity<string>("Bình")` or infer it with `identity("Bình")`. Inference uses argument types and expected result types under the current overload rules and rejects missing or conflicting type information. Both forms use the same concrete specialization and cleanup rules, including allocation-failure unwinding for strings. See the generic-functions section of [syntax_design_decision.md](../design/syntax.md) for the implemented syntax and scope.

* Generic functions also support `T : object` in weak parameters such as `T w_item`. Explicit calls supply a class, and inferred calls use the argument's static class even after its weak target expires. Specializations use the ordinary weak-call cleanup rules.
* Generic functions and methods support `unmanaged`, `numeric`, and `integer`: unmanaged values exclude strings and managed structs; numeric currently accepts `int64`, `float32`, and `float64`, while integer accepts `int64`. Numeric and integer type arguments must be non-nullable.
* The `hashable` generic constraint uses the existing `Map` key and `Set` element eligibility rules, including eligible structs with managed string fields. Generic structs still require `unmanaged` alongside it.
* Generic parameters can combine constraints with `&`, including named class and interface bounds. The concrete argument must satisfy every constraint; generic bounds are invariant and can reference other parameters. Object and value constraints cannot be combined. Ownership remains determined by the ordinary weak and embedded rules.
* Generic methods on classes and structs, including generic types, use generic-function constraints, inference and specialization with normal receiver ownership and cleanup. Method type parameters cannot shadow owner type parameters. Class methods may be static but cannot be declared virtual, abstract, or override.

* Generic interfaces support explicit, invariant specializations with `value`, `hashable`, `object`, and named class/interface constraints. Ordinary and generic interfaces can declare generic methods, and ordinary and generic classes can implement them; interface views remain weak. Implementations may use broader constraints, provided they accept every type argument tuple permitted by the interface method; for example, `numeric` can satisfy `integer`. Parameter and result types must match, including ownership. The compiler rejects relationships it cannot prove.

* Generic classes support explicit class type arguments with `object` or named class/interface constraints, embedded fields such as `T e_item`, and weak fields such as `T w_item`. The compiler specializes `new T(...)` against the concrete child constructor. Embedded ownership, weak expiration and handle release, and rollback on constructor or allocation failure follow the ordinary class rules.

* Ordinary and generic classes can extend specialized generic classes, including abstract bases and bases using forwarded type arguments. Constructors, virtual dispatch, weak views, and cleanup follow the existing inheritance rules. Directly extending a type parameter is not yet supported.

* Generic structs support `T : unmanaged` with explicit type arguments. Strings and structs containing string fields cannot satisfy that constraint. An explicitly declared string field makes its containing specialization managed while its type arguments still satisfy `unmanaged`. The ordinary ban on object-reference fields applies to every specialization.

* Built-in constraints value/unmanaged/object/hashable/message/numeric/integer plus interface/base/multiple constraints; explicit ownership, no bypass of struct rules; user structural constraints deferred. Inference from args/expected result, ambiguity error; invariant all generics, variance deferred, individual weak upcast allowed, no automatic collection conversion. ABI and exact ownership-qualified syntax pending.

* Runtime type checks: implicit upcast, `is` false expired/null, `as?` null failure, `as` throws InvalidCastException including expired. Object casts weak same control block, no unchecked cast/lifetime extension. Distinct generic identities, immutable metadata shared. Smart casts stable locals/parameters survive suspension if unchanged; no mutable field/property/collection promotion; weak always `?.`.

* Custom operators unmanaged structs only, arithmetic/comparison/bitwise/shift, no mutation/external state/managed allocation/suspend/switch, unmanaged result. No custom assignment/equality/indexing/symbol/precedence; logical/null/type operators not overloadable; ++/-- deferred.

* Compiler effect inference fixed-point call graph, conservative unknowns, module metadata, trusted native declarations. Virtual/interface contracts conservative by default, overrides may only reduce effects. Compile-time restrictions plus runtime fallback; enables safe check elimination.

## 9. Exceptions and cleanup

* Immutable exception values, not objects; typed catch; custom immutable primitive/string/enum fields, no refs/native/closures/inheritance/methods V1. Cannot escape catch via fields/collections/return/args/capture; copy fields instead. Throw caught value allowed; lexical rethrow preserves trace, new throw new trace.

* Finally on all exits, no suspend/switch or return/break/continue escaping finally. Original exception priority, cancellation higher priority, secondary diagnostics. Mandatory runtime cleanup continues even if user cleanup fails. Bounded cancellation/termination finally budget shared across nested calls; exhaustion skips user cleanup but not mandatory destruction.

* OOM catchable via bounded allocation-free emergency record; mandatory cleanup no allocation; fatal if emergency exhausted.

* Unhandled task exception affects task only, retained result/error for repeat awaits, unobserved diagnostics. Weak await nullable if expired before start; cancellation of awaited task catchable distinct from self-cancellation. Multiple waiters; commit irreversible; before commit destruction cancels, after commit result independent. Exact finally ordering still to specify.

## 10. Coroutines, tasks and atomic blocks

* Stackful coroutines, Go-like suspension through ordinary call stack, no async function coloring. Explicit `async { ... }` launches task; await explicit, no implicit await. One executing coroutine per isolate at a time. Strong locals survive suspension.

* Task single owner strong local or embedded parent; no transfer/detach, weak no lifetime extension. Owner destruction cancels unfinished task. Scheduler execution is not ownership. Await suspends current task, not isolate. Completed task releases stack/locals, retains value result/error until owner destruction.

* Cooperative two-phase cancellation: immediate public invalidation, mark cancelling, retain active stack until safe unwind, reclaim off-stack. Checkpoints function entry/return, loop backedges, before/after suspension/I/O and potentially destroying operations. No normal resume or catch swallowing cancellation. Cleanup all scopes, no suspension, exactly once, pending reclaim tracked, safe completion IDs.

* Atomic blocks isolate-local: no coroutine switch, no direct/indirect suspension, nested depth restored all exits, no rollback, other isolates continue. Cancellation/termination priority remains. New tasks cannot execute until exit/yield; locally owned task may cancel before running. Synchronous callbacks allowed but no reentrancy protection. Native explicitly atomic-safe only; no isolate creation/await; nonblocking channel operations allowed, not collectively atomic across isolates. No global lock/mutex exposed V1. Debug long-block warning, no mandatory time limit.

* Scheduler per-isolate FIFO round robin, waiting no CPU, automatic and explicit yield, hybrid time/counter budgets, compiler checkpoints, no arbitrary preemption. Intrusive queues, no allocation per switch, cancellation priority. Bounded worker pool default logical processors configurable; one worker per isolate at a time, synchronized migration, global runnable queue/bounded turns. Work stealing/affinity optimization deferred; native affinity respected.

* Stable independent coroutine stacks; reserve virtual memory where supported, demand-backed, guard pages, compiler capacity checks, configurable max and total budget. Overflow detection/emergency cleanup; fixed fallback. No relocation/segmented stack V1. Suggested 8–16 KiB initial and 1 MiB reserve unbenchmarked. ABI/TLS/migration and overflow recovery pending.

## 11. Isolates and communication

* Independent heaps/schedulers, no shared mutable managed heap, parallel execution. Single owner strong/embed; main runtime-owned. No detached isolates, no transfer. Any isolate may own child isolates, tree recursive termination, unrelated isolates unaffected.

* Owner destruction requests termination without suspension, immediately invalidates public handle. Cooperative checkpoints, termination priority over atomic, cancel tasks/I/O/channels, destroy objects/children, track terminating until safe reclamation, exactly once. Not catchable. Await suspends the caller task. Repeat awaits are allowed and isolates cannot restart. Unhandled worker exception isolated; bounded copied error record, local IsolateException, unobserved diagnostics, cancellation distinct.

* Isolates may return void or one copied result from the plain-value subset of existing channel message types: primitives, enums, flags, eligible distinct and nullable values, strings, and eligible unmanaged structs. Apply the existing recursive message-eligibility checks. Callable references, native handles and object references cannot cross via isolate completion. Use channels for structured messages containing embedded data.

* Lower function results using existing C value lowering and string cleanup. For a task or isolate, the runtime prepares one owner-bound completion result before publishing it. Each await receives its own value copy. Isolates use the existing message snapshot copy rules for the completion payload. A failed or cancelled preparation frees partial storage. A failed or cancelled await frees its temporary copy. A copy failure affects only that waiter. After commitment the delivered value belongs to the awaiting scope. Owner destruction releases the retained result after any active runtime access ends. Charge result storage and copies to the existing runtime budgets.

* Capture primitive/value/string copies, dedicated message snapshots and endpoint tokens; no ordinary class/weak/strong/embed refs, tasks/closures/isolate refs. Prepare before start; failure cleanup. No mutable state inheritance.

* Configurable isolate count, per-isolate and process memory, parallelism limits. Initializing/terminating count until reclaimed, thread-safe reservation, creation fails rather than waits, runtime allocations count.

* Main return shuts down: no new tasks/isolates/channels, terminate remaining, unwind tasks, reclaim safely, join workers. Configurable timeout, diagnostic then emergency process termination if needed; no forced thread kill.

* Dedicated message types: primitives/string/eligible structs copied, nested embedded message data/collections recursively validated; no ordinary classes, weak refs, tasks, closures, native handles or endpoint messages. Sender snapshot before suspension; receiver writes into existing destination, independent lifetimes, reclaim buffer. No callbacks during snapshot.

* Channels single logical owner, bounded message count and bytes, zero-capacity rendezvous, no unbounded buffers. Endpoint tokens ID/generation/permissions, copyable, nonowning, send/receive-only, explicitly distributed at isolate creation, no global named channels, no endpoint transfer in messages. Thread-safe registry and internal operation protection; expired tokens do not retain storage.

* Full send/empty receive suspend current task; trySend/tryReceive nonblocking. Graceful close stops sends and drains queue, wakes waiters, closed-empty status, idempotent/no reopen. Destruction invalidates endpoints, discards queue, wakes waiters, reclaims after active ops; registry removal exactly once.

* Send snapshot before suspend, source mutation/destruction independent. Commit synchronized with cancellation; before commit cancel removes pending and reclaims, after commit message unaffected, exactly once/no duplicates. Pending snapshots count toward limits.

* Receive retains temporary weak destination, revalidate before commit; expired destination does not consume; cancel before commit leaves message; final delivery no suspend/callback, destination isolate alone modifies it. Cleanup temps all exits.

* FIFO accepted messages and eligible waiting senders/receivers; no bypass, remove cancelled/expired; simultaneous cross-isolate ordering unspecified, no priorities. Large binary copied, no zero-copy/shared binary, chunking and limits. Detailed rendezvous reservation/status API pending.

## 12. Static state, events, timers and I/O

* Mutable static/global value storage and weak references are isolate-local, lazily initialized, with independent state. Weak references can be reassigned and never keep objects alive. **Static/global strong pointers are prohibited by the latest function-only clarification.** Static/global embedded object roots are not approved either. For application-lifetime objects, keep a strong local alive in the main function (or another long-lived function) and expose a weak reference where needed. Embedded managers, if needed, are children of a function-owned root. Immutable compile-time constants may share. No direct cross-isolate access; channels synchronize.

* Static init internally atomic, no suspension/switch/isolate creation; acyclic recursive init allowed. Initialization may use temporary strong locals inside functions, but cannot publish an owning object into static storage. States uninitialized/initializing/initialized/failed. Compile-time cycle rejection when proven, runtime cycle exception otherwise; no partial access. One attempt, failure permanent, bounded error, no retry/reset; partial cleanup, no rollback of prior initialized statics. Cleanup stack LIFO after tasks unwind; no new init during cleanup, no user destructor/suspend, weak invalidation and metadata reclaim.

* Events runtime-supported library, event owns subscription records, callbacks weak, auto unlink on either destruction, manual unsubscribe, registration order, synchronous default, explicit task for async, isolate-local. Dual linked lists proposed. During emission removal skips, new excluded, destruction stops, recursion independent bounded cursors; callbacks may suspend, revalidate, exception stops/propagates, cleanup all exits, no full copy. Registration high-water mark and safe cursor updates; cursor cost/exhaustion pending.

* Timers single-owner function-local strong or embedded, one-shot/repeating, monotonic clock, fixed delay default, fixed rate skips missed ticks, no overlap/unbounded queue, callbacks owning isolate may suspend. Nonowning registration, auto stop callback destruction, idempotent stop/restart, generation guards stale events, prompt removal, no dedicated thread, indexed min heap proposed. Running callback safe completion; exact cancellation/exception API pending.

* Async I/O suspends current coroutine, OS epoll/IOCP/kqueue etc and bounded blocking worker pool. Limits/backpressure for pending ops/buffers/network. Outgoing snapshot, incoming native buffer, no native pointer into managed heap across async. Revalidate destination/bounds, discard expired, no suspension final commit, cancel prevents later mutation, native buffers reclaimed only when access ends. No zero-copy V1 or suspending I/O in atomic.

* **Implemented initial filesystem milestone:** Windows x64 supports bounded `readAt` and existing-file `writeAt`, exclusive `createFile`, existing-file `truncateFile`, metadata, directory creation and bounded listing, file and empty-directory removal, and rename without replacement. Its module-qualified `FileError` reports the primary operation and Windows code, plus any close failure. See the [filesystem syntax and cleanup contract](../design/syntax.md#built-in-filesystem). Non-Windows backends, async I/O, flushing and persistent handles remain future work.

* External resources single owner, automatic runtime cleanup, idempotent explicit close, immediate logical invalidation and tracked deferred physical release, no cross-isolate/native handles exposed in safe code, no guaranteed flush on destruction.

## 13. Native interoperability (FFI)

* **Initial milestone, partially implemented:** Windows bundled-TCC source-file and package builds use module-private `extern "C"` declarations and explicit `unsafe` blocks for fixed-arity, direct, positional native calls. ABI values include `int64`/`int64_t`, checked `c_int`/C `int` and `c_size_t`/C `size_t` (both represented as Vo4 `int64`), `float32`/`float`, `float64`/`double`, opaque nullable non-owning `NativePtr`/`void *`, call-scoped `cstring`/`const char *`, `nativebuffer`/`void *` and `const nativebuffer`/`const void *` parameters, and `void` returns. Zero-initialized `NativeBuffer` strong locals support checked byte access, resizing and synchronous native calls. Calls are synchronous; unsafe blocks preserve normal Vo4 checks and cleanup. Broader native resource ownership, direct C string returns, `bool`, callbacks, variadics and other platform-specific C types are later work.
* **Local native resource milestone:** `NativeResource` strong locals own a handle acquired by a direct external factory and released by a specified `void (NativePtr)` external function. Explicit idempotent close and scope/error cleanup release once; `nativeresource` parameters borrow open handles synchronously. Unsafe native code must honor the unique-ownership and non-retention contracts. Broader ownership, release errors and asynchronous access remain later work.
* **Owned native strings:** `NativeResource.copyUtf8Z` performs an unsafe bounded UTF-8 copy to an independent Vo4 string; conversion errors are catchable as `builtin.native.NativeStringError`. The caller must guarantee the readable bound. Borrowed returned strings and direct `char *` returns remain deferred; see the [native string contract](../design/syntax.md#owned-native-strings).

* The source-file CLI uses repeatable `--c-header` and `--native-lib` inputs for precompiled DLLs and compatible static libraries, not user-provided C source. Packages may declare ordered `native.headers` and `native.libraries` paths. Explicit Vo4 declarations must match a supplied header and be provided by exactly one explicitly supplied library; macros and static inline implementations cannot serve as the external functions. `--emit-c` validates headers without linking or requiring libraries. Users deploy DLLs separately. See [initial C interoperability syntax](../design/syntax.md#initial-c-interoperability-milestone).

* Compiling C sources included in packages is deferred; consider explicit opt-in support later, after defining toolchain, reproducibility and trust rules.

* C ABI V1, static/dynamic linking, C-compatible structs and platform-specific C types (c\_int, c\_long, c\_size\_t, c\_char etc). C++ ABI and automatic header generator deferred.

* Explicit unsafe boundary for unverified native operations, safe library wrappers preferred. No direct managed class/weak/embed exposure or native pointer conversion to managed references. Strings converted, collections via buffers, structs/primitive ABI values.

* Nonblocking calls direct, blocking calls bounded worker pool, thread-affine calls appropriate thread, async completion notifications. Native workers never access managed heap directly. Async callback adapters validate registration/lifetime and enqueue to owning isolate; synchronous callbacks deferred.

* NativeBuffer and NativeResource use existing single ownership and automatic matching release; NativePtr is a nonowning unsafe address. NativeBuffer supports bounded byte access and resizing with preserved prefix and zero-initialized growth. Allocation failure preserves the old buffer until fatal cleanup. Native calls are synchronous; asynchronous access, busy exceptions and custom alignment remain future work.

* Scoped native access cannot escape/return/store/capture/suspend/cross isolates/free borrowed pointer. The earlier illustrative `borrow` syntax is NOT a requirement: use existing safe binding/runtime mechanisms first; seek approval before adding syntax or a new language mechanism.

* Async native access tracked internally, public invalidation immediate, physical reclaim only after native access ends. No second strong owner. Matching release contract includes dependencies, failure and affinity. Restricted native finalizer is not a user destructor.

* General native ownership transfer prohibited; narrowly trusted bindings may implement explicit native API transfer contract (success/failure, invalidation, final cleanup). No ordinary detach. Manual malloc/free unsafe only. Native diagnostics track registered allocations/handles/borrows/pending releases; arbitrary C internals may be untracked.

* Native code can violate contracts, corrupt memory, leak or block indefinitely. No safe forced thread kill. This remains an explicit safety boundary and unresolved reclamation limitation.

## 14. Runtime memory and verification

* Independent logical heap/allocator state per isolate, stable addresses, no relocating compaction. Start system allocator; size-class pools, dedicated weak-block pool, large allocation bypass and bounded page caches later. Internal arenas permitted; no new user-visible arena mechanism approved in final design. Reclaim empty pages, enforce budgets, no allocation in mandatory cleanup.

* Heap class allocation first. Compiler may stack-allocate when proven safe, no new syntax; stable across suspension, weak metadata separate, invalidate before reuse, capacity checks, heap fallback for large/uncertain/deferred cases.

* Compact header target 16 bytes on 64-bit (type info pointer and weak block pointer), not finalized ABI. Compiler-generated ownership metadata via embedded fields/collection records; no universal parent/sibling pointers unless required. Partial init tracking and allocation-free destruction outrank header size.

* Built-in per-isolate memory stats, debug allocation tracking/stack traces, ownership and weak-count validation, memory poisoning, snapshots and leak assertions, allocation failure injection, randomized tests, sanitizer testing where supported, debug shutdown leak reporting. Release essential safety remains; optional expensive diagnostics.

* Distinguish live allocations, expired weak metadata, pending reclamation, native buffers/handles, coroutine stacks, channel snapshots, allocator cached/reserved pages. Quiescent leak tests account for intended survivors and pending native operations. Validate ownership tree, counts, exactly-once cleanup, no cross-isolate refs.

* Test failed allocations, partial construction, exceptions, cancellation, deep trees, self-destruction, weak expiry/reuse, channel commit races, shutdown. ASan/LSan/UBSan/TSan where supported; custom allocator hooks as needed. Tests do not constitute a proof of leak freedom.

## 15. Compiler, runtime and tooling decisions

### 15.1 Required compiler backend: TCC, not LLVM

The designer selected **Tiny C Compiler (TCC)** in the original design. The language compiler generates C source (C99 as the baseline) and invokes TCC or its `libtcc` library to compile/link native code. Bundle TCC for both development and release; neither release builds nor normal execution require LLVM. The compiler must support compiling and running programs. Native executable output and shared-library/DLL output through the C ABI are intended capabilities, subject to platform and linking verification.

```text
Language source files
    -> lexer
    -> recursive-descent parser / AST
    -> name resolution and type checking
    -> ownership, lifetime and effect validation
    -> typed intermediate representation / cleanup lowering
    -> generated C99 + calls to runtime APIs
    -> Tiny C Compiler (TCC / libtcc)
    -> native executable or shared library (target permitting)
```

* TCC is the primary compilation backend in development and release. A separate LLVM backend is not selected. An alternative optimizing backend is not needed for V1 and would require a separate decision before adoption.

* Use a small native runtime and C-compatible interfaces. The earlier design discussed implementing the language compiler in C; C is the initial implementation direction, rather than introducing a required C++/LLVM dependency. Keep platform-specific runtime components behind a C interface.

* Handwritten recursive-descent parser, typed IR with explicit cleanup operations, generic monomorphization, native debug information where supported. These are internal engineering defaults, not extra syntax.

* Emit explicit checked arithmetic and safe conversions. Do not rely on undefined C signed overflow, unspecified argument evaluation order, uninitialized memory, or implementation-defined layout without target validation. Lower evaluation order, cleanup, exception paths and weak validation explicitly.

* Runtime APIs implement control blocks, embedded cleanup, allocation, channels, scheduling and platform operations. Precompile/bundle runtime pieces where necessary rather than expecting TCC to implement unsupported platform primitives or advanced optimizer features. TCC-specific architecture and OS support, native linking and debug capabilities must be tested; do not promise unverified target parity.

* Fast compile/run and small distribution are design goals. Generated native performance must be measured. Safety checks cannot be dropped merely because TCC has a simpler optimization pipeline.

### 15.2 Runtime and developer tools

* Start with the system allocator and heap class allocation. Keep isolate-local ownership bookkeeping non-atomic. Defer advanced allocator optimization, compact headers, stack allocation optimization, work stealing and aggressive optimizations until correctness and benchmarks justify them.

* Compiler-generated deterministic cleanup, stackful coroutines, isolates, C ABI, automatic scope unwinding and built-in memory verification.

* Incremental compilation/dependency tracking and TOML package manifests/versioned dependencies, Linux/Windows/macOS intended initially (subject to TCC/runtime feasibility); reduced embedded runtime profile later. The first package/build milestone is local-only; registry access and remote dependency solving are deferred.

* All engineering defaults are subordinate to the original design. They do not authorize new syntax or a new ownership/concurrency mechanism.

## 16. Implementation roadmap

1. Lexer, parser, AST, minimal C generator and TCC compile/run smoke test.
2. Primitive types, variables, functions, control flow, checked C lowering and native output through TCC.
3. Structs, enums, strings.
4. Classes, single ownership, weak references, embedding.
5. Automatic destruction, exceptions, memory verification — first major milestone. Basic cleanup must already be present in earlier phases that allocate memory.
6. Collections, generics, interfaces, inheritance.
7. Stackful coroutines and atomic blocks.
8. Isolates and channels.
9. Async I/O and C interoperability; validate native library linking and shared-library/DLL support on intended targets.
10. **Next:** local-only package/build support using `vo4.toml`, `vo4c build` and explicit local dependencies, followed by the standard library and broader developer tooling. Complete module discovery, manifest details and diagnostics before implementation. Incremental builds remain a goal; remote registries, version solving and package publishing are later decisions.

Each phase must pass relevant tests before advancing. This list is the intended feature order, not a status report; see the [corrected V1 design](../design/master-specification.md) for current implementation status.

## 17. Open issues and approval gates

* Validate TCC/libtcc integration, C99 lowering, target ABI, native executable/shared-library generation, runtime atomics and platform support. No LLVM substitution without designer approval.

* Allocation-free iterative destruction metadata/layout; compact header feasibility.

* Exact grammar, detailed module resolution and discovery diagnostics, file extension, remaining package manifest and host-filesystem validation details, build diagnostics and dependency version semantics, generic ABI and ownership-qualified syntax, overload ranking, protected receiver/override visibility, compound computed properties and readonly embedding.

* Exact finally ordering, cancellation checkpoints/budgets, bare async behavior, task/isolate result API spelling, stack overflow recovery and platform ABI/TLS migration.

* Channel rendezvous reservation/status/limits, event cursor complexity, timer active cancellation/exception API.

* Native indefinite calls, callback and release contracts, safe buffer access without new syntax, platform-specific ABI details.

* Benchmarking and implementation verification remain outstanding. Any new language mechanism or syntax must be approved before adoption. Earlier speculative syntax is not automatic approval.

## 18. Historical decision register and supersession notes

This register maps the available numbered design-rule families to the substantive sections above. It is a coverage index, not an assertion that every individual historical identifier was recovered verbatim. The latest explicit user requirements take precedence.

| Family                                  | Coverage in this specification                                                                                            |
| --------------------------------------- | ------------------------------------------------------------------------------------------------------------------------- |
| CD-01–57, OD-01–15                      | Construction, partial initialization, automatic destruction, iterative allocation-free teardown, inheritance cleanup (§4) |
| CB-01–19                                | Weak handles, temporary counts, lazy metadata and reclaim (§4)                                                            |
| CL-01–10, FC-01–17                      | Closures, captures, callable values (§7)                                                                                  |
| TK-01–10, TC-01–15, TR-01–08            | Task ownership, cancellation, return restrictions (§3, §10)                                                               |
| AT-01–35                                | Atomic blocks, cancellation priority, isolate-local scope (§10)                                                           |
| IC-01–14, CH-01–83                      | Inter-isolate snapshots, bounded channels, endpoints, send/receive commit, FIFO (§11)                                     |
| IS-01–99                                | Isolate ownership, lifecycle, captures, failures, shutdown and resource limits (§11)                                      |
| ST-01–61                                | Lazy static values and weak references, init failure, cleanup (§12); static strong rules superseded                       |
| PT-01–70, NS-01–20                      | Primitive and nullable value types, checked arithmetic and weak access (§5)                                               |
| SR-01–64                                | UTF-8 strings and StringBuilder (§6)                                                                                      |
| CO-01–203                               | Arrays, lists, maps, sets, binary buffers, iteration and embedded elements (§6)                                           |
| IO-01–27, RS-01–15                      | Async I/O and native resource lifetime (§12–13)                                                                           |
| EX-01–116                               | Exceptions, finally, task errors, OOM and catch restrictions (§9)                                                         |
| SV-01–95, EI-01–24                      | Structs, mutation inference and effect contracts (§5, §8)                                                                 |
| EN-01–37, FL-01–21, TY-01–16            | Enums, flags, aliases and distinct types (§5)                                                                             |
| OOP-01–28, AC-01–13, MD-01–24, PR-01–17 | Classes, interfaces, visibility, modules and properties (§8)                                                              |
| GN-01–44, RT-01–30                      | Generics, type tests and casts (§8)                                                                                       |
| FN-01–34, OP-01–19, CT-01–21            | Functions, overloads, operators and compile-time computation (§7–8)                                                       |
| PM-01–18, VD-01–18, SC-01–17, CF-01–18  | Patterns, declarations, lexical scopes and control flow (§7)                                                              |
| EV-01–31, TM-01–20                      | Events and timers (§12)                                                                                                   |
| CS-01–18, SCH-01–32                     | Stackful coroutines, stacks, scheduling and migration (§10)                                                               |
| MA-01–29, OH-01–13                      | Isolate allocators, stack optimization and object header goals (§14)                                                      |
| MV-01–16                                | Memory statistics, debug validation, leak testing and release safety (§14)                                                |
| FFI-01–17                               | C ABI, unsafe boundary and native resources (§13)                                                                         |

### Rejected or superseded alternatives

| Earlier idea                                                     | Active V1 decision                                                                                              |
| ---------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------- |
| LLVM backend from previous draft                                 | TCC with C generation for development and release                                                               |
| Mandatory C++/LLVM runtime toolchain                             | Small native runtime behind C-compatible interfaces; initial compiler direction C                               |
| ARC, ORC, tracing GC or BDWGC object management                  | Single logical ownership and deterministic cleanup; weak metadata counts only                                   |
| Strong static/global roots                                       | Strong declarations only inside functions                                                                       |
| Strong parameters/returns, moves, adoption or reparenting        | Weak object parameters and returns, permanent ownership                                                        |
| User-visible arena ownership or general-purpose borrowing        | Function roots and dynamic embedding; internal allocator optimizations allowed, new mechanisms require approval |
| Strong class properties                                          | Weak or embedded object properties, plus ordinary values                                                        |
| Explicit mutating-method syntax                                  | Compiler inference of mutation/effects                                                                          |
| Always allocate a weak control block or retain until object dies | Lazy block and reclaim when no weak handles/runtime need remain                                                 |
| Recursive mandatory destruction                                  | Allocation-free iterative destruction                                                                           |
| User-defined destructors                                         | Generated runtime cleanup only; restricted trusted native cleanup contracts                                     |
| Shared mutable heap, detached tasks/isolates                     | Isolate-private heap, owned tasks and child isolates                                                            |
| Add syntax to simplify compiler implementation                   | Reuse existing mechanisms; consult the designer first                                                           |

## 19. Implementation-agent acceptance checklist

Before adding any feature or submitting a change, confirm:

* [ ] The source-to-C-to-TCC pipeline is preserved; TCC is used in debug/development and release.

* [ ] Strong declarations are function-local only; no global/static strong, strong class fields, strong parameters or strong returns.

* [ ] Object properties are weak or embedded; embedded objects are never transferred or exposed as owning pointers.

* [ ] Every allocation has a known owner/cleanup path, including allocation failure, exception, cancellation and isolate shutdown.

* [ ] Weak references never prolong the lifetime of objects and are revalidated after potentially invalidating operations.

* [ ] Mandatory cleanup cannot allocate or be interrupted, and native deferred reclamation is tracked.

* [ ] No new language mechanism, keyword, syntax or ownership rule has been introduced without explicit designer approval.

* [ ] Use the simplest working internal solution; defer unnecessary features and optimizations.

* [ ] Release safety checks are preserved unless proven redundant.

* [ ] Tests cover cleanup, lifetime, failure paths and memory accounting; no unsupported claim of leak freedom.

The central design principle remains: **functions own root objects; embedded properties own children; weak pointers connect objects; TCC compiles the generated C.**

## Appendix A. Numbered rules from the design conversation

Each table links to its source message, which contains the original discussion, examples, and qualifications. Treat sample API spellings, target-specific layouts, proposed numeric defaults, and optimization targets as provisional where the narrative identifies them as open. No example or historical table entry authorizes an additional mechanism or syntax.

| Source                    | Reconciliation                                                                                                                                                                                                      |
| ------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Messages 72 and 84        | The closure tables independently reuse CL-01 through CL-07. Cite by message. Message 84 records the compiler-generated callable object design expressly selected in message 83.                                     |
| Message 86                | Early async frame design. Apply the subsequently chosen stackful coroutine model, task ownership, and completion rules. A runtime execution frame does not confer any user-visible ownership.                       |
| Messages 114 and 116      | Message 116 superseded message 114's original return rule. Weak object-reference returns are now implemented; strong and embedded ownership returns remain prohibited. The current return rules are in §3. The isolate result subset and completion storage rules are in §11. |
| Messages 188–198 and 334  | The function-only owner rule supersedes static or global owning roots. The compatible lazy initialization, failure and cleanup rules remain applicable to permitted static values and weak handles.                 |
| Messages 70 and 390       | CB-13–14 supersede CB-06. An unused block can be reclaimed while the object lives.                                                                                                                                  |
| Messages 388, 392 and 406 | Pools and stack allocation follow the staged implementation in §§14–15.                                                                                                                                             |
| Messages 300 and 304      | SV-26 and SV-27 are superseded by mutation inference in SV-38–48.                                                                                                                                                   |
| Messages 402, 406 and 411 | The backend suggestions in 402 and 406 are superseded by the explicit TCC correction in 411. See §15 for the resulting compiler design.                                                                             |

### Message 66 — Constructor and destructor safety — Finalized

[Transcript message 66](Programming%20Memory%20Model.md#66-assistant)

| Rule  | Recorded decision                                                                         | V1 note |
| ----- | ----------------------------------------------------------------------------------------- | ------- |
| CD-01 | All fields must have valid initial values before being accessed.                          | —       |
| CD-02 | Failed construction automatically triggers cleanup.                                       | —       |
| CD-03 | Embedded ownership is registered immediately, with partial initialization tracked safely. | —       |
| CD-04 | Weak references are invalidated before object destruction.                                | —       |
| CD-05 | Each object is destroyed exactly once.                                                    | —       |
| CD-06 | Destruction is synchronous and cannot suspend.                                            | —       |
| CD-07 | Exceptions cannot interrupt automatic cleanup.                                            | —       |
| CD-08 | Destroyed objects cannot be resurrected.                                                  | —       |
| CD-09 | User-defined destructors are prohibited.                                                  | —       |

### Message 70 — Control block reclamation rules

[Transcript message 70](Programming%20Memory%20Model.md#70-assistant)

| Rule  | Recorded decision                                                                                                  | V1 note                        |
| ----- | ------------------------------------------------------------------------------------------------------------------ | ------------------------------ |
| CB-01 | Creating or copying a weak pointer increments `weak_count`.                                                        | —                              |
| CB-02 | Releasing a weak pointer decrements `weak_count`.                                                                  | —                              |
| CB-03 | Compiler-generated temporary weak pointers follow the same counting rules.                                         | —                              |
| CB-04 | Temporary weak pointers must be released on all execution paths, including exceptions and cancellation.            | —                              |
| CB-05 | Destroying an object invalidates its control block's `value` pointer.                                              | —                              |
| CB-06 | A control block is freed only when its object is destroyed, `weak_count == 0`, and the runtime no longer needs it. | Superseded by CB-13–14 and §4. |
| CB-07 | Weak counters must never overflow or underflow.                                                                    | —                              |
| CB-08 | Reference counting is non-atomic within an isolated heap.                                                          | —                              |

### Message 72 — Proposed closure rules

[Transcript message 72](Programming%20Memory%20Model.md#72-assistant)

| Rule  | Recorded decision                                                              | V1 note                            |
| ----- | ------------------------------------------------------------------------------ | ---------------------------------- |
| CL-01 | Closures cannot capture strong pointers.                                       | Early formulation. See message 84. |
| CL-02 | Closures can capture weak pointers.                                            | Early formulation. See message 84. |
| CL-03 | Captured weak pointers increment `weak_count`.                                 | Early formulation. See message 84. |
| CL-04 | Primitive and value types are captured by value.                               | Early formulation. See message 84. |
| CL-05 | Capturing local variables by reference is prohibited.                          | Early formulation. See message 84. |
| CL-06 | Captured weak pointers always require `?.`.                                    | Early formulation. See message 84. |
| CL-07 | Destroying a closure releases all its captured weak pointers and owned values. | Early formulation. See message 84. |

### Message 84 — Closure ownership rules

[Transcript message 84](Programming%20Memory%20Model.md#84-assistant)

| Rule  | Recorded decision                                                         | V1 note |
| ----- | ------------------------------------------------------------------------- | ------- |
| CL-01 | Closures are compiler-generated callable objects.                         | —       |
| CL-02 | Primitive and value types are captured by value.                          | —       |
| CL-03 | Weak pointers can be captured.                                            | —       |
| CL-04 | Capturing strong pointers is prohibited.                                  | —       |
| CL-05 | Capturing local variables by reference is prohibited.                     | —       |
| CL-06 | Standalone closures follow function-scoped strong ownership.              | —       |
| CL-07 | Embedded closures follow dynamic embedded ownership.                      | —       |
| CL-08 | Closure ownership cannot be transferred.                                  | —       |
| CL-09 | Captured weak pointers follow existing reference-counting and `?.` rules. | —       |
| CL-10 | Closure destruction follows ordinary object destruction rules.            | —       |

### Message 86 — My proposed async safety rules

[Transcript message 86](Programming%20Memory%20Model.md#86-assistant)

| Rule  | Recorded decision                                                       | V1 note                     |
| ----- | ----------------------------------------------------------------------- | --------------------------- |
| AS-01 | Async execution frames are runtime-managed objects.                     | Early formulation. See §10. |
| AS-02 | Strong pointers survive asynchronous suspension.                        | Early formulation. See §10. |
| AS-03 | Suspension does not end an owning scope.                                | Early formulation. See §10. |
| AS-04 | Normal completion automatically releases owned objects.                 | Early formulation. See §10. |
| AS-05 | Exceptions automatically trigger cleanup.                               | Early formulation. See §10. |
| AS-06 | Cancellation triggers cleanup after execution safely stops.             | Early formulation. See §10. |
| AS-07 | Pending asynchronous completions hold weak handles to execution frames. | Early formulation. See §10. |
| AS-08 | Completed or cancelled tasks cannot resume.                             | Early formulation. See §10. |
| AS-09 | Raw object pointers cannot survive across `await`.                      | Early formulation. See §10. |
| AS-10 | Each isolate executes only one task at a time.                          | Early formulation. See §10. |

### Message 108 — Explicit task ownership

[Transcript message 108](Programming%20Memory%20Model.md#108-assistant)

| Rule  | Recorded decision                                                      | V1 note |
| ----- | ---------------------------------------------------------------------- | ------- |
| TK-01 | Every task has exactly one logical owner.                              | —       |
| TK-02 | Strong tasks are owned by their declaring function scope.              | —       |
| TK-03 | Embedded tasks are owned by their parent object.                       | —       |
| TK-04 | Task ownership cannot be transferred.                                  | —       |
| TK-05 | Weak task references do not extend task lifetime.                      | —       |
| TK-06 | Owner destruction automatically initiates task cancellation.           | —       |
| TK-07 | `await task` waits for task completion without blocking the isolate.   | —       |
| TK-08 | The scheduler manages execution, not logical ownership.                | —       |
| TK-09 | Completed tasks release their execution stacks and task-local objects. | —       |
| TK-10 | Task cancellation must safely unwind all active function scopes.       | —       |

### Message 110 — Proposed cancellation rules

[Transcript message 110](Programming%20Memory%20Model.md#110-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| TC-01 | Cancellation is cooperative.                                             | —       |
| TC-02 | Owner destruction immediately invalidates public task references.        | —       |
| TC-03 | A running coroutine stack must never be freed.                           | —       |
| TC-04 | Compiler-generated safepoints detect cancellation.                       | —       |
| TC-05 | Cancellation unwinds all active function scopes.                         | —       |
| TC-06 | All remaining strong objects are automatically destroyed.                | —       |
| TC-07 | Cancelled tasks cannot resume normal execution.                          | —       |
| TC-08 | Cancellation cannot be swallowed by ordinary exception handlers.         | —       |
| TC-09 | The scheduler reclaims execution storage after termination.              | —       |
| TC-10 | Pending external completions must safely handle cancelled tasks.         | —       |
| TC-11 | Cancellation cleanup cannot suspend or execute user-defined destructors. | —       |

### Message 112 — Cancellation cleanup and deferred reclamation

[Transcript message 112](Programming%20Memory%20Model.md#112-assistant)

| Rule  | Recorded decision                                         | V1 note |
| ----- | --------------------------------------------------------- | ------- |
| TC-12 | Every cancelled task must have a guaranteed cleanup path. | —       |
| TC-13 | The scheduler must track all tasks awaiting reclamation.  | —       |
| TC-14 | Pending I/O must not prevent task cleanup indefinitely.   | —       |
| TC-15 | Every coroutine stack must be reclaimed exactly once.     | —       |

### Message 114 — Proposed rules

[Transcript message 114](Programming%20Memory%20Model.md#114-assistant)

| Rule  | Recorded decision                                             | V1 note                    |
| ----- | ------------------------------------------------------------- | -------------------------- |
| TR-01 | Tasks follow ordinary function return-value rules.            | Superseded by message 116. |
| TR-02 | Primitive and value types can be returned by value.           | Superseded by message 116. |
| TR-03 | Object references can only be returned as weak references.    | Initially superseded by message 116; weak returns are now implemented (see §3). |
| TR-04 | Strong ownership transfer is prohibited.                      | Superseded by message 116. |
| TR-05 | Result objects are created in their intended ownership scope. | Superseded by message 116. |
| TR-06 | Tasks populate existing objects through weak references.      | Superseded by message 116. |
| TR-07 | Returning a weak reference does not extend object lifetime.   | Superseded by message 116. |

### Message 116 — Finalized return-value rules

[Transcript message 116](Programming%20Memory%20Model.md#116-assistant)

| Rule  | Recorded decision                                                              | V1 note                                                       |
| ----- | ------------------------------------------------------------------------------ | ------------------------------------------------------------- |
| TR-01 | Functions and tasks follow identical return-value rules.                       | —                                                             |
| TR-02 | Only primitive values can be returned.                                         | Superseded by the function and task value-return rules in §3. |
| TR-03 | Returning strong references is prohibited.                                     | —                                                             |
| TR-04 | Returning weak references is prohibited.                                       | —                                                             |
| TR-05 | Returning embedded object references is prohibited.                            | —                                                             |
| TR-06 | Result objects must be created in their intended ownership scope.              | —                                                             |
| TR-07 | Functions produce object results by modifying objects through weak references. | —                                                             |
| TR-08 | Ownership never changes during function calls or returns.                      | —                                                             |

### Message 128 — Finalized atomic rules

[Transcript message 128](Programming%20Memory%20Model.md#128-assistant)

| Rule  | Recorded decision                                                                   | V1 note |
| ----- | ----------------------------------------------------------------------------------- | ------- |
| AT-01 | Atomic blocks prevent task switching within the current isolate.                    | —       |
| AT-02 | Other isolates continue executing normally.                                         | —       |
| AT-03 | Nested atomic blocks are supported.                                                 | —       |
| AT-04 | Direct and indirect suspension is prohibited.                                       | —       |
| AT-05 | The compiler rejects statically detectable suspension violations.                   | —       |
| AT-06 | The runtime detects remaining suspension violations.                                | —       |
| AT-07 | Atomic depth is restored on every exit path, including exceptions and cancellation. | —       |
| AT-08 | Memory ownership and weak-reference rules remain unchanged.                         | —       |
| AT-09 | Atomic blocks do not provide transactional rollback.                                | —       |
| AT-10 | Cancellation checkpoints remain active.                                             | —       |
| AT-11 | Newly launched tasks cannot execute until the current task yields or exits.         | —       |

### Message 132 — Finalized additional atomic rules

[Transcript message 132](Programming%20Memory%20Model.md#132-assistant)

| Rule  | Recorded decision                                                                                    | V1 note |
| ----- | ---------------------------------------------------------------------------------------------------- | ------- |
| AT-12 | No mandatory execution time limit for atomic blocks.                                                 | —       |
| AT-13 | Debug mode should warn about excessively long atomic blocks when detectable.                         | —       |
| AT-14 | Task cancellation takes priority over atomic execution.                                              | —       |
| AT-15 | Cancelled tasks stop at the next cancellation checkpoint, even inside atomic blocks.                 | —       |
| AT-16 | Normal exception propagation applies inside atomic blocks.                                           | —       |
| AT-17 | The compiler restores atomic depth during exception and cancellation unwinding.                      | —       |
| AT-18 | Compile-time suspension detection is used wherever possible, with runtime enforcement as a fallback. | —       |
| AT-19 | Synchronous callbacks are permitted.                                                                 | —       |
| AT-20 | Atomic blocks do not protect against synchronous reentrancy.                                         | —       |
| AT-21 | Tasks created inside atomic blocks follow normal ownership and lifetime rules.                       | —       |
| AT-22 | Native functions must be explicitly declared atomic-safe before being called inside atomic blocks.   | —       |
| AT-23 | Non-blocking inter-isolate communication is permitted.                                               | —       |
| AT-24 | Inter-isolate communication requiring suspension is prohibited.                                      | —       |

### Message 138 — Finalized message rules

[Transcript message 138](Programming%20Memory%20Model.md#138-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| IC-01 | Each isolate has an independent heap.                                    | —       |
| IC-02 | Object references cannot cross isolate boundaries.                       | —       |
| IC-03 | Strong ownership cannot transfer between isolates.                       | —       |
| IC-04 | Communication uses copied message data.                                  | —       |
| IC-05 | Primitive values can be transmitted directly.                            | —       |
| IC-06 | Complex data must use dedicated message types.                           | —       |
| IC-07 | Message types cannot contain weak references.                            | —       |
| IC-08 | Message types cannot contain ordinary class objects.                     | —       |
| IC-09 | Message types can contain embedded message objects.                      | —       |
| IC-10 | Message types cannot contain tasks, closures or native resource handles. | —       |
| IC-11 | The compiler validates message type restrictions recursively.            | —       |
| IC-12 | Receiving complex data requires an existing destination object.          | —       |
| IC-13 | Sender and receiver objects have independent lifetimes.                  | —       |
| IC-14 | Runtime message buffers must be automatically reclaimed.                 | —       |

### Message 142 — Proposed memory safety rules

[Transcript message 142](Programming%20Memory%20Model.md#142-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| CH-01 | Every channel has exactly one logical owner.                             | —       |
| CH-02 | Endpoints never extend channel lifetime.                                 | —       |
| CH-03 | Endpoints contain identifiers, not raw channel pointers.                 | —       |
| CH-04 | Channel destruction immediately invalidates communication access.        | —       |
| CH-05 | Queued messages are automatically reclaimed.                             | —       |
| CH-06 | Pending operations have guaranteed cleanup paths.                        | —       |
| CH-07 | Physical reclamation occurs after active runtime operations finish.      | —       |
| CH-08 | Channels have bounded message and memory capacity.                       | —       |
| CH-09 | Channel endpoints cannot be embedded in message data.                    | —       |
| CH-10 | Isolate termination automatically cleans up its communication resources. | —       |
| CH-11 | Destroyed channels are removed from the runtime registry.                | —       |
| CH-12 | Channel storage is reclaimed exactly once.                               | —       |

### Message 146 — Finalized channel capacity rules

[Transcript message 146](Programming%20Memory%20Model.md#146-assistant)

| Rule  | Recorded decision                                                                            | V1 note |
| ----- | -------------------------------------------------------------------------------------------- | ------- |
| CH-13 | Channels have a fixed message capacity.                                                      | —       |
| CH-14 | Capacity of zero creates an unbuffered channel.                                              | —       |
| CH-15 | Unbounded channels are not supported in version 1.0.                                         | —       |
| CH-16 | Sending to a full channel suspends the sending task, not the isolate.                        | —       |
| CH-17 | Receiving from an empty channel suspends the receiving task, not the isolate.                | —       |
| CH-18 | Non-blocking `trySend()` and `tryReceive()` are supported.                                   | —       |
| CH-19 | Channels enforce a queued-byte limit in addition to message capacity.                        | —       |
| CH-20 | Pending operations and temporary message buffers must be accounted for in memory management. | —       |
| CH-21 | Channel operations that may suspend are prohibited inside atomic blocks.                     | —       |

### Message 148 — Additional channel rules

[Transcript message 148](Programming%20Memory%20Model.md#148-assistant)

| Rule  | Recorded decision                                                   | V1 note |
| ----- | ------------------------------------------------------------------- | ------- |
| CH-22 | `close()` gracefully closes a channel for sending.                  | —       |
| CH-23 | Existing queued messages remain available after graceful closing.   | —       |
| CH-24 | Receiving from a closed and empty channel returns a closed status.  | —       |
| CH-25 | Pending senders are awakened when a channel closes.                 | —       |
| CH-26 | Pending receivers are awakened when no more messages are available. | —       |
| CH-27 | Owner destruction immediately invalidates all endpoints.            | —       |
| CH-28 | Owner destruction discards all remaining queued messages.           | —       |
| CH-29 | Closing a channel multiple times is harmless.                       | —       |
| CH-30 | A closed channel cannot be reopened.                                | —       |
| CH-31 | Graceful closing does not change channel ownership.                 | —       |

### Message 150 — Finalized cancellation rules

[Transcript message 150](Programming%20Memory%20Model.md#150-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| CH-32 | Every send operation has a well-defined commitment point.               | —       |
| CH-33 | Cancellation before commitment removes the pending send.                | —       |
| CH-34 | Uncommitted message buffers are automatically reclaimed.                | —       |
| CH-35 | Committed messages are unaffected by sender cancellation.               | —       |
| CH-36 | Cancellation cannot cause duplicate message delivery.                   | —       |
| CH-37 | Message buffers must be reclaimed exactly once.                         | —       |
| CH-38 | Cancellation and commitment must be synchronized by the runtime.        | —       |
| CH-39 | Pending send operations cannot keep cancelled tasks alive indefinitely. | —       |

### Message 152 — Finalized receiving rules

[Transcript message 152](Programming%20Memory%20Model.md#152-assistant)

| Rule  | Recorded decision                                                                    | V1 note |
| ----- | ------------------------------------------------------------------------------------ | ------- |
| CH-40 | Pending receives retain temporary weak references to their destinations.             | —       |
| CH-41 | Pending receives never extend destination object lifetimes.                          | —       |
| CH-42 | Destination destruction invalidates the pending receive.                             | —       |
| CH-43 | Destination references must be revalidated before delivery.                          | —       |
| CH-44 | An expired destination must not consume a message.                                   | —       |
| CH-45 | Cancellation before receive commitment leaves the message available.                 | —       |
| CH-46 | Successful receive commitment consumes the message exactly once.                     | —       |
| CH-47 | All temporary references and buffers are automatically reclaimed.                    | —       |
| CH-48 | Destination objects are modified only within their own isolate.                      | —       |
| CH-49 | Final destination validation and delivery must not suspend or invoke user callbacks. | —       |

### Message 154 — Finalized snapshot rules

[Transcript message 154](Programming%20Memory%20Model.md#154-assistant)

| Rule  | Recorded decision                                                           | V1 note |
| ----- | --------------------------------------------------------------------------- | ------- |
| CH-50 | Message data is copied before the sending task suspends.                    | —       |
| CH-51 | Snapshot creation cannot suspend or switch tasks.                           | —       |
| CH-52 | Subsequent source modifications do not affect the snapshot.                 | —       |
| CH-53 | Source destruction does not invalidate an existing snapshot.                | —       |
| CH-54 | Embedded message data is recursively copied.                                | —       |
| CH-55 | Snapshot creation cannot invoke user-defined callbacks.                     | —       |
| CH-56 | Failed snapshot creation automatically releases partially allocated memory. | —       |
| CH-57 | Pending snapshots count toward runtime memory limits.                       | —       |
| CH-58 | Cancellation before commitment automatically destroys the snapshot.         | —       |

### Message 156 — Finalized ordering rules

[Transcript message 156](Programming%20Memory%20Model.md#156-assistant)

| Rule  | Recorded decision                                                                | V1 note |
| ----- | -------------------------------------------------------------------------------- | ------- |
| CH-59 | Messages are delivered in their channel acceptance order.                        | —       |
| CH-60 | Waiting senders are served in FIFO order.                                        | —       |
| CH-61 | Waiting receivers are served in FIFO order.                                      | —       |
| CH-62 | New operations cannot bypass eligible waiting operations.                        | —       |
| CH-63 | Cancelled operations are removed from waiting queues.                            | —       |
| CH-64 | Expired receive destinations are skipped without consuming messages.             | —       |
| CH-65 | Simultaneous sends from different isolates have no predetermined relative order. | —       |
| CH-66 | Priority messages are not supported in version 1.0.                              | —       |

### Message 158 — Finalized endpoint rules

[Transcript message 158](Programming%20Memory%20Model.md#158-assistant)

| Rule  | Recorded decision                                                     | V1 note |
| ----- | --------------------------------------------------------------------- | ------- |
| CH-67 | Endpoints are explicitly distributed during isolate creation.         | —       |
| CH-68 | Endpoints are special copyable runtime tokens, not object references. | —       |
| CH-69 | Endpoints do not extend channel lifetimes.                            | —       |
| CH-70 | Send-only endpoints are supported.                                    | —       |
| CH-71 | Receive-only endpoints are supported.                                 | —       |
| CH-72 | Multiple endpoints may reference the same channel.                    | —       |
| CH-73 | Named global channels are prohibited.                                 | —       |
| CH-74 | Endpoints cannot be transmitted through channel messages.             | —       |
| CH-75 | Channel ownership cannot be transferred.                              | —       |
| CH-76 | The runtime validates endpoint identity, generation and permissions.  | —       |
| CH-77 | Expired endpoints do not prevent channel memory reclamation.          | —       |

### Message 160 — Finalized binary transfer rules

[Transcript message 160](Programming%20Memory%20Model.md#160-assistant)

| Rule  | Recorded decision                                         | V1 note |
| ----- | --------------------------------------------------------- | ------- |
| CH-78 | Binary data follows normal message snapshot rules.        | —       |
| CH-79 | Zero-copy ownership transfer is not supported.            | —       |
| CH-80 | Shared binary buffers across isolates are not supported.  | —       |
| CH-81 | Binary messages follow channel memory limits.             | —       |
| CH-82 | Large data can be transmitted in smaller chunks.          | —       |
| CH-83 | Binary buffers follow normal automatic reclamation rules. | —       |

### Message 162 — Finalized isolate ownership rules

[Transcript message 162](Programming%20Memory%20Model.md#162-assistant)

| Rule  | Recorded decision                                                                                      | V1 note |
| ----- | ------------------------------------------------------------------------------------------------------ | ------- |
| IS-01 | Every user-created isolate has exactly one logical owner.                                              | —       |
| IS-02 | Strong isolates are owned by their declaring function scope.                                           | —       |
| IS-03 | Embedded isolates are owned by their parent object.                                                    | —       |
| IS-04 | Isolate ownership cannot be transferred.                                                               | —       |
| IS-05 | Weak references do not extend isolate lifetimes.                                                       | —       |
| IS-06 | Owner destruction initiates isolate termination.                                                       | —       |
| IS-07 | Each isolate has an independent heap and scheduler.                                                    | —       |
| IS-08 | Isolates cannot directly access another isolate's objects.                                             | —       |
| IS-09 | Detached, independently owned isolates are prohibited.                                                 | —       |
| IS-10 | Runtime execution resources remain allocated only as long as necessary for execution and safe cleanup. | —       |

### Message 166 — Additional isolate ownership rules

[Transcript message 166](Programming%20Memory%20Model.md#166-assistant)

| Rule  | Recorded decision                                                             | V1 note |
| ----- | ----------------------------------------------------------------------------- | ------- |
| IS-11 | Functions can create strong isolates.                                         | —       |
| IS-12 | Objects can create embedded isolates.                                         | —       |
| IS-13 | Function scope exit initiates termination of its owned isolates.              | —       |
| IS-14 | Parent object destruction initiates termination of its embedded isolates.     | —       |
| IS-15 | `await` can wait for isolate completion without blocking the calling isolate. | —       |
| IS-16 | Multiple isolates can execute in parallel.                                    | —       |
| IS-17 | The compiler may warn about isolates destroyed immediately after creation.    | —       |
| IS-18 | The runtime must enforce isolate resource limits.                             | —       |
| IS-19 | Isolate termination is cooperative.                                           | —       |
| IS-20 | Public isolate references are invalidated immediately upon owner destruction. | —       |
| IS-21 | Automatic isolate destruction cannot suspend the owner task.                  | —       |
| IS-22 | Cross-thread termination requests must be thread-safe.                        | —       |
| IS-23 | Compiler-generated checkpoints detect termination requests.                   | —       |
| IS-24 | Termination takes priority over atomic blocks.                                | —       |
| IS-25 | All active and suspended tasks are cancelled.                                 | —       |
| IS-26 | All owned objects are automatically destroyed.                                | —       |
| IS-27 | Pending communication and I/O operations are cancelled safely.                | —       |
| IS-28 | Child isolates receive recursive termination requests.                        | —       |
| IS-29 | Execution resources cannot be freed while still in use.                       | —       |
| IS-30 | The runtime tracks terminating isolates until reclamation completes.          | —       |
| IS-31 | Every execution resource is reclaimed exactly once.                           | —       |
| IS-32 | Termination cannot be swallowed by user exception handlers.                   | —       |
| IS-33 | Process shutdown must coordinate termination of remaining isolates.           | —       |

### Message 172 — Finalized atomic–isolate rules

[Transcript message 172](Programming%20Memory%20Model.md#172-assistant)

| Rule  | Recorded decision                                                                               | V1 note |
| ----- | ----------------------------------------------------------------------------------------------- | ------- |
| AT-25 | Atomic blocks affect only the current isolate.                                                  | —       |
| AT-26 | Other isolates continue executing independently.                                                | —       |
| AT-27 | Isolate creation inside atomic blocks is prohibited.                                            | —       |
| AT-28 | Awaiting isolate completion inside atomic blocks is prohibited.                                 | —       |
| AT-29 | Isolate destruction inside atomic blocks is permitted.                                          | —       |
| AT-30 | Isolate termination requests cannot suspend the owner task.                                     | —       |
| AT-31 | Non-blocking channel operations are permitted.                                                  | —       |
| AT-32 | Potentially suspending channel operations are prohibited.                                       | —       |
| AT-33 | Multiple channel operations inside an atomic block are not collectively atomic across isolates. | —       |
| AT-34 | Isolate termination takes priority over atomic execution.                                       | —       |
| AT-35 | No global atomic lock is required.                                                              | —       |

### Message 174 — Finalized isolate capture rules

[Transcript message 174](Programming%20Memory%20Model.md#174-assistant)

| Rule  | Recorded decision                                                                   | V1 note |
| ----- | ----------------------------------------------------------------------------------- | ------- |
| IS-34 | The compiler automatically identifies captured variables.                           | —       |
| IS-35 | Primitive values are captured by value.                                             | —       |
| IS-36 | Strings are copied by content.                                                      | —       |
| IS-37 | Dedicated message objects are captured through independent snapshots.               | —       |
| IS-38 | Channel endpoints are copied as runtime tokens.                                     | —       |
| IS-39 | Ordinary object references cannot cross isolate boundaries.                         | —       |
| IS-40 | Strong, weak and embedded references cannot be captured directly.                   | —       |
| IS-41 | Closures, tasks and isolate references cannot be captured.                          | —       |
| IS-42 | Captured data must be prepared before worker execution begins.                      | —       |
| IS-43 | Failed isolate initialization automatically reclaims partially allocated resources. | —       |
| IS-44 | Captured data follows normal ownership rules within the receiving isolate.          | —       |

### Message 176 — Finalized isolate completion rules

[Transcript message 176](Programming%20Memory%20Model.md#176-assistant)

| Rule  | Recorded decision                                                           | V1 note                                                                |
| ----- | --------------------------------------------------------------------------- | ---------------------------------------------------------------------- |
| IS-45 | Isolates can return primitive values or void.                               | Superseded by the copied result subset in §11.                         |
| IS-46 | Returning object references is prohibited.                                  | —                                                                      |
| IS-47 | Complex results must be communicated through channels.                      | See §11 for the plain-value completion subset and structured messages. |
| IS-48 | Awaiting an isolate suspends only the calling task.                         | —                                                                      |
| IS-49 | Completed isolates can be awaited repeatedly.                               | —                                                                      |
| IS-50 | Completed isolates cannot be restarted.                                     | —                                                                      |
| IS-51 | Execution resources are reclaimed after completion and safe cleanup.        | —                                                                      |
| IS-52 | Primitive results remain available until owner destruction.                 | Applies to every permitted completion result in §11.                   |
| IS-53 | Remaining owned tasks are cancelled upon isolate entry-function completion. | —                                                                      |
| IS-54 | Remaining child isolates undergo safe termination.                          | —                                                                      |
| IS-55 | Completion does not transfer ownership.                                     | —                                                                      |

### Message 178 — Finalized isolate exception rules

[Transcript message 178](Programming%20Memory%20Model.md#178-assistant)

| Rule  | Recorded decision                                                     | V1 note |
| ----- | --------------------------------------------------------------------- | ------- |
| IS-56 | Unhandled exceptions terminate only the failed worker isolate.        | —       |
| IS-57 | Failed isolates undergo automatic cleanup.                            | —       |
| IS-58 | Exception objects cannot cross isolate boundaries.                    | —       |
| IS-59 | The runtime copies exception information into a bounded error record. | —       |
| IS-60 | Awaiting a failed isolate raises a new local exception.               | —       |
| IS-61 | Repeated awaits reproduce the failure.                                | —       |
| IS-62 | Error records are reclaimed upon owner destruction.                   | —       |
| IS-63 | Unobserved isolate failures are reported by the runtime.              | —       |
| IS-64 | Cancellation remains distinct from ordinary exceptions.               | —       |
| IS-65 | Failure does not automatically terminate unrelated isolates.          | —       |
| IS-66 | Error-record creation must not invoke user-defined callbacks.         | —       |
| IS-67 | Failure to allocate an error record must not prevent cleanup.         | —       |

### Message 180 — Finalized nested isolate rules

[Transcript message 180](Programming%20Memory%20Model.md#180-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| IS-68 | Any isolate can create child isolates.                                  | —       |
| IS-69 | Child isolates follow normal strong and embedded ownership rules.       | —       |
| IS-70 | Isolate ownership forms an acyclic tree.                                | —       |
| IS-71 | Isolate ownership cannot be transferred or reassigned.                  | —       |
| IS-72 | Parent termination initiates termination of all descendants.            | —       |
| IS-73 | Unrelated isolates remain unaffected by termination.                    | —       |
| IS-74 | The runtime tracks terminating descendants until reclamation completes. | —       |
| IS-75 | Isolate creation is subject to process-wide resource limits.            | —       |
| IS-76 | Terminating isolates count toward resource limits until reclaimed.      | —       |

### Message 182 — Finalized isolate resource rules

[Transcript message 182](Programming%20Memory%20Model.md#182-assistant)

| Rule  | Recorded decision                                                                                    | V1 note |
| ----- | ---------------------------------------------------------------------------------------------------- | ------- |
| IS-77 | The runtime provides configurable resource limits.                                                   | —       |
| IS-78 | A process-wide isolate count limit is enforced.                                                      | —       |
| IS-79 | Per-isolate managed-memory limits are supported.                                                     | —       |
| IS-80 | Process-wide managed-memory limits are supported.                                                    | —       |
| IS-81 | Parallel execution limits are configurable.                                                          | —       |
| IS-82 | Initializing and terminating isolates count toward resource limits.                                  | —       |
| IS-83 | Resource reservations must be thread-safe.                                                           | —       |
| IS-84 | Exceeding resource limits raises a resource-limit exception.                                         | —       |
| IS-85 | Isolate creation does not suspend while waiting for resources.                                       | —       |
| IS-86 | Failed creation automatically releases all partial allocations and reservations.                     | —       |
| IS-87 | Only one thread may execute managed code within an isolate at any given time.                        | —       |
| IS-88 | Runtime-owned allocations, including pending message buffers, count toward applicable memory limits. | —       |

### Message 184 — Finalized application shutdown rules

[Transcript message 184](Programming%20Memory%20Model.md#184-assistant)

| Rule  | Recorded decision                                                                               | V1 note |
| ----- | ----------------------------------------------------------------------------------------------- | ------- |
| IS-89 | Returning from `main()` initiates application shutdown.                                         | —       |
| IS-90 | New isolates, tasks and channels cannot be created during shutdown.                             | —       |
| IS-91 | All remaining isolates receive termination requests.                                            | —       |
| IS-92 | All remaining tasks are cancelled.                                                              | —       |
| IS-93 | Normal automatic cleanup rules remain active.                                                   | —       |
| IS-94 | The runtime waits for outstanding execution resources to be safely reclaimed.                   | —       |
| IS-95 | Runtime execution threads are stopped and joined before normal process exit.                    | —       |
| IS-96 | Shutdown timeout is configurable.                                                               | —       |
| IS-97 | Forced individual thread termination is prohibited.                                             | —       |
| IS-98 | Exceeding the shutdown timeout triggers diagnostic reporting and emergency process termination. | —       |
| IS-99 | Automatic object destruction remains non-suspending.                                            | —       |

### Message 188 — Finalized static storage rules

[Transcript message 188](Programming%20Memory%20Model.md#188-assistant)

| Rule  | Recorded decision                                                  | V1 note                               |
| ----- | ------------------------------------------------------------------ | ------------------------------------- |
| ST-01 | Mutable static variables are isolate-local.                        | —                                     |
| ST-02 | Global variables are isolate-local.                                | —                                     |
| ST-03 | Static primitive variables are supported.                          | —                                     |
| ST-04 | Static strong objects are supported.                               | Historical static-root rule. See §12. |
| ST-05 | Static weak references are supported.                              | —                                     |
| ST-06 | Global strong objects are supported.                               | Historical static-root rule. See §12. |
| ST-07 | Compile-time immutable constants may be shared.                    | —                                     |
| ST-08 | Each isolate initializes its own static variables.                 | —                                     |
| ST-09 | New isolates do not inherit mutable static state.                  | —                                     |
| ST-10 | Static strong objects are owned by isolate static storage.         | Historical static-root rule. See §12. |
| ST-11 | Static objects are automatically destroyed during isolate cleanup. | Historical static-root rule. See §12. |
| ST-12 | Direct access to another isolate's static storage is prohibited.   | —                                     |
| ST-13 | Isolates can synchronize static state through channels.            | —                                     |
| ST-14 | Static variables are lazily initialized.                           | —                                     |

### Message 190 — Finalized static ownership rules

[Transcript message 190](Programming%20Memory%20Model.md#190-assistant)

| Rule  | Recorded decision                                              | V1 note                                                  |
| ----- | -------------------------------------------------------------- | -------------------------------------------------------- |
| ST-15 | Static strong bindings cannot be reassigned.                   | Historical static-root rule. See §12.                    |
| ST-16 | Properties of static strong objects can be modified.           | Historical static-root rule. See §12.                    |
| ST-17 | Static strong objects remain alive until isolate cleanup.      | Historical static-root rule. See §12.                    |
| ST-18 | Static strong ownership cannot be transferred.                 | Historical static-root rule. See §12.                    |
| ST-19 | Static weak references can be reassigned.                      | —                                                        |
| ST-20 | Replaceable objects can be managed through embedded ownership. | Embedding remains available under a function-owned root. |

### Message 192 — Finalized static initialization rules

[Transcript message 192](Programming%20Memory%20Model.md#192-assistant)

| Rule  | Recorded decision                                                                              | V1 note                                                                |
| ----- | ---------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------- |
| ST-21 | Static initialization executes within an internal atomic region.                               | —                                                                      |
| ST-22 | Coroutine switching is prohibited during initialization.                                       | —                                                                      |
| ST-23 | Direct and indirect suspension is prohibited.                                                  | —                                                                      |
| ST-24 | Object allocation and embedded object creation are permitted.                                  | Allocation must obey function-local root and embedded ownership rules. |
| ST-25 | Non-suspending function calls are permitted.                                                   | —                                                                      |
| ST-26 | Other static variables may be initialized recursively, provided no circular dependency exists. | —                                                                      |
| ST-27 | Isolate creation during static initialization is prohibited.                                   | —                                                                      |
| ST-28 | Cancellation checkpoints remain active.                                                        | —                                                                      |
| ST-29 | The compiler detects prohibited operations where possible.                                     | —                                                                      |
| ST-30 | Runtime checks enforce restrictions that cannot be determined at compile time.                 | —                                                                      |

### Message 194 — Finalized circular initialization rules

[Transcript message 194](Programming%20Memory%20Model.md#194-assistant)

| Rule  | Recorded decision                                                                        | V1 note |
| ----- | ---------------------------------------------------------------------------------------- | ------- |
| ST-31 | Every lazily initialized static variable has an initialization state.                    | —       |
| ST-32 | Four states are supported: `UNINITIALIZED`, `INITIALIZING`, `INITIALIZED`, and `FAILED`. | —       |
| ST-33 | Statically provable circular initialization is a compiler error.                         | —       |
| ST-34 | Accessing an `INITIALIZING` variable raises a circular initialization exception.         | —       |
| ST-35 | Partially initialized static values cannot be accessed.                                  | —       |
| ST-36 | Failed initialization automatically cleans up partially constructed objects.             | —       |
| ST-37 | Initialization states are isolate-local.                                                 | —       |
| ST-38 | Initialization does not require a mutex.                                                 | —       |

### Message 196 — Finalized initialization failure rules

[Transcript message 196](Programming%20Memory%20Model.md#196-assistant)

| Rule  | Recorded decision                                                                | V1 note |
| ----- | -------------------------------------------------------------------------------- | ------- |
| ST-39 | Each static variable has at most one initialization attempt per isolate.         | —       |
| ST-40 | Failed initialization permanently transitions to `FAILED`.                       | —       |
| ST-41 | Subsequent accesses raise an initialization exception.                           | —       |
| ST-42 | Partially constructed objects are automatically destroyed.                       | —       |
| ST-43 | Only a bounded error description is retained.                                    | —       |
| ST-44 | The original exception object is not retained.                                   | —       |
| ST-45 | Cancellation during initialization triggers cleanup and transitions to `FAILED`. | —       |
| ST-46 | Previously initialized static variables remain valid.                            | —       |
| ST-47 | Initialization failure does not roll back unrelated side effects.                | —       |
| ST-48 | Manual retry or reset of static initialization is prohibited.                    | —       |

### Message 198 — Finalized static destruction rules

[Transcript message 198](Programming%20Memory%20Model.md#198-assistant)

| Rule  | Recorded decision                                                                     | V1 note                               |
| ----- | ------------------------------------------------------------------------------------- | ------------------------------------- |
| ST-49 | Each isolate maintains a static cleanup stack.                                        | —                                     |
| ST-50 | Successfully initialized static values requiring cleanup are registered on the stack. | —                                     |
| ST-51 | Static cleanup follows reverse successful initialization order.                       | —                                     |
| ST-52 | Active tasks must unwind before static cleanup begins.                                | —                                     |
| ST-53 | Uninitialized static variables require no object cleanup.                             | —                                     |
| ST-54 | Failed static variables release retained error metadata.                              | —                                     |
| ST-55 | Static weak references release their control-block references.                        | —                                     |
| ST-56 | Embedded children are recursively destroyed.                                          | Historical static-root rule. See §12. |
| ST-57 | New static initialization during cleanup is prohibited.                               | —                                     |
| ST-58 | User-defined static destructors are prohibited.                                       | —                                     |
| ST-59 | Static cleanup cannot suspend.                                                        | —                                     |
| ST-60 | Weak references are invalidated before object destruction.                            | Historical static-root rule. See §12. |
| ST-61 | Static cleanup storage is automatically reclaimed.                                    | —                                     |

### Message 200 — Finalized primitive rules

[Transcript message 200](Programming%20Memory%20Model.md#200-assistant)

| Rule  | Recorded decision                                           | V1 note |
| ----- | ----------------------------------------------------------- | ------- |
| PT-01 | Numeric primitives have fixed widths across platforms.      | —       |
| PT-02 | Signed and unsigned integers are supported.                 | —       |
| PT-03 | Both 32-bit and 64-bit floating-point types are supported.  | —       |
| PT-04 | Primitive aliases are equivalent to their underlying types. | —       |
| PT-05 | Primitive values are copied by value.                       | —       |
| PT-06 | Primitives do not require control blocks.                   | —       |
| PT-07 | Strong and weak pointers do not apply to primitives.        | —       |
| PT-08 | Functions may return primitive values.                      | —       |
| PT-09 | Closures capture primitives by value.                       | —       |
| PT-10 | Primitives can be copied across isolates.                   | —       |
| PT-11 | Primitives require no special destruction.                  | —       |
| PT-12 | `char` represents a Unicode scalar value.                   | —       |

### Message 202 — Finalized integer arithmetic rules

[Transcript message 202](Programming%20Memory%20Model.md#202-assistant)

| Rule  | Recorded decision                                                      | V1 note |
| ----- | ---------------------------------------------------------------------- | ------- |
| PT-13 | Integer arithmetic is checked by default.                              | —       |
| PT-14 | Integer overflow raises an exception.                                  | —       |
| PT-15 | Integer underflow raises an exception.                                 | —       |
| PT-16 | Integer division by zero raises an exception.                          | —       |
| PT-17 | Out-of-range integer conversions raise an exception.                   | —       |
| PT-18 | Explicit wrapping arithmetic is supported.                             | —       |
| PT-19 | Explicit saturating arithmetic is supported.                           | —       |
| PT-20 | Undefined integer arithmetic behavior is prohibited.                   | —       |
| PT-21 | Debug and release builds have identical arithmetic semantics.          | —       |
| PT-22 | No global compiler option can disable overflow protection.             | —       |
| PT-23 | The compiler may eliminate checks when it proves they are unnecessary. | —       |

### Message 204 — Finalized conversion rules

[Transcript message 204](Programming%20Memory%20Model.md#204-assistant)

| Rule  | Recorded decision                                          | V1 note |
| ----- | ---------------------------------------------------------- | ------- |
| PT-24 | Lossless implicit numeric conversions are supported.       | —       |
| PT-25 | Potentially lossy conversions require explicit syntax.     | —       |
| PT-26 | Out-of-range integer conversions raise exceptions.         | —       |
| PT-27 | Representable numeric literals are accepted.               | —       |
| PT-28 | Out-of-range integer literals are compiler errors.         | —       |
| PT-29 | Boolean values cannot implicitly convert to numeric types. | —       |

### Message 206 — Finalized numeric conversion rules

[Transcript message 206](Programming%20Memory%20Model.md#206-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| PT-30 | Lossless implicit conversions are allowed during assignments.            | —       |
| PT-31 | Lossless implicit conversions are allowed for function arguments.        | —       |
| PT-32 | Lossless implicit conversions are allowed for return values.             | —       |
| PT-33 | Binary arithmetic operands must have identical numeric types.            | —       |
| PT-34 | Mixed-type arithmetic requires explicit conversion.                      | —       |
| PT-35 | Arithmetic results retain the operand type.                              | —       |
| PT-36 | Numeric literals may adopt the required operand type when representable. | —       |
| PT-37 | Automatic arithmetic type promotion is prohibited.                       | —       |

### Message 208 — Finalized floating-point rules

[Transcript message 208](Programming%20Memory%20Model.md#208-assistant)

| Rule  | Recorded decision                                                                 | V1 note |
| ----- | --------------------------------------------------------------------------------- | ------- |
| PT-38 | `float32` and `float64` follow IEEE 754 semantics.                                | —       |
| PT-39 | Floating-point infinity and NaN are supported.                                    | —       |
| PT-40 | Floating-point overflow produces signed infinity under default rounding.          | —       |
| PT-41 | Floating-point underflow produces subnormal values or signed zero as appropriate. | —       |
| PT-42 | Floating-point division by zero follows IEEE 754.                                 | —       |
| PT-43 | Normal floating-point precision loss is permitted.                                | —       |
| PT-44 | Explicit checked floating-point operations are supported.                         | —       |
| PT-45 | NaN and infinity detection is supported.                                          | —       |
| PT-46 | Positive and negative zero are supported.                                         | —       |
| PT-47 | Debug and release builds have identical floating-point semantics.                 | —       |

### Message 210 — Finalized numeric rounding and conversion rules

[Transcript message 210](Programming%20Memory%20Model.md#210-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| PT-48 | Floating-point-to-integer conversions require explicit syntax.          | —       |
| PT-49 | Ordinary floating-point-to-integer conversions truncate toward zero.    | —       |
| PT-50 | Out-of-range truncated results raise exceptions.                        | —       |
| PT-51 | Converting NaN to an integer raises an exception.                       | —       |
| PT-52 | Converting infinity to an integer raises an exception.                  | —       |
| PT-53 | Potentially lossy integer-to-float conversions require explicit syntax. | —       |
| PT-54 | `float64` to `float32` conversions require explicit syntax.             | —       |
| PT-55 | Exact conversions that reject value loss are supported.                 | —       |
| PT-56 | Default floating-point rounding uses nearest, ties to even.             | —       |
| PT-57 | Explicit `round()` uses nearest, ties away from zero.                   | —       |
| PT-58 | Explicit floor, ceiling and truncation operations are supported.        | —       |

### Message 212 — Finalized nullable primitive rules

[Transcript message 212](Programming%20Memory%20Model.md#212-assistant)

| Rule  | Recorded decision                                               | V1 note |
| ----- | --------------------------------------------------------------- | ------- |
| PT-59 | Nullable primitive types are supported.                         | —       |
| PT-60 | Nullable primitives have value semantics.                       | —       |
| PT-61 | Nullable primitives require no separate heap allocation.        | —       |
| PT-62 | Nullable primitives require no control blocks.                  | —       |
| PT-63 | Nullable primitives may be returned from functions.             | —       |
| PT-64 | Nullable primitives may cross isolate boundaries by copying.    | —       |
| PT-65 | Weak primitive reads produce nullable values.                   | —       |
| PT-66 | Null-coalescing `??` is supported.                              | —       |
| PT-67 | Nullable local primitive promotion is allowed when proven safe. | —       |
| PT-68 | Weak-reference promotion remains prohibited.                    | —       |
| PT-69 | Unchecked null extraction is prohibited.                        | —       |
| PT-70 | Direct arithmetic on nullable values is prohibited.             | —       |

### Message 216 — Finalized string rules

[Transcript message 216](Programming%20Memory%20Model.md#216-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| SR-01 | Strings support dynamic lengths.                                         | —       |
| SR-02 | Strings use UTF-8 encoding.                                              | —       |
| SR-03 | String content is immutable.                                             | —       |
| SR-04 | String variables can be reassigned.                                      | —       |
| SR-05 | Strings have value semantics.                                            | —       |
| SR-06 | Each dynamically allocated string buffer has one owner.                  | —       |
| SR-07 | String assignment copies content by default.                             | —       |
| SR-08 | Strings do not require control blocks.                                   | —       |
| SR-09 | Strong and weak pointers do not apply to strings.                        | —       |
| SR-10 | String reference counting is not required.                               | —       |
| SR-11 | Functions may return strings.                                            | —       |
| SR-12 | Nullable strings are supported.                                          | —       |
| SR-13 | Cross-isolate communication copies string content.                       | —       |
| SR-14 | String buffers are automatically reclaimed.                              | —       |
| SR-15 | Cleanup applies to exceptions, cancellation and early returns.           | —       |
| SR-16 | The compiler may eliminate unnecessary copies when proven safe.          | —       |
| SR-17 | Compile-time immutable string literals may use shared read-only storage. | —       |

### Message 218 — Finalized string replacement rules

[Transcript message 218](Programming%20Memory%20Model.md#218-assistant)

| Rule  | Recorded decision                                                          | V1 note |
| ----- | -------------------------------------------------------------------------- | ------- |
| SR-18 | Replacement values are constructed before releasing existing buffers.      | —       |
| SR-19 | Failed replacement preserves the existing value.                           | —       |
| SR-20 | Self-assignment is safe.                                                   | —       |
| SR-21 | String concatenation produces a new string value.                          | —       |
| SR-22 | Weak destinations are revalidated before assignment.                       | —       |
| SR-23 | Expired destinations cause temporary buffers to be reclaimed.              | —       |
| SR-24 | Cancellation and exceptions automatically reclaim temporary buffers.       | —       |
| SR-25 | Final buffer replacement cannot suspend or be interrupted by cancellation. | —       |
| SR-26 | Internal buffer ownership is managed by the compiler.                      | —       |
| SR-27 | User-visible object ownership transfer remains prohibited.                 | —       |

### Message 220 — Finalized Unicode rules

[Transcript message 220](Programming%20Memory%20Model.md#220-assistant)

| Rule  | Recorded decision                                           | V1 note |
| ----- | ----------------------------------------------------------- | ------- |
| SR-28 | All strings contain valid UTF-8.                            | —       |
| SR-29 | Invalid UTF-8 construction is rejected.                     | —       |
| SR-30 | Explicit byte-length operations are supported.              | —       |
| SR-31 | Explicit Unicode scalar-count operations are supported.     | —       |
| SR-32 | Explicit byte indexing is supported.                        | —       |
| SR-33 | Explicit Unicode scalar indexing is supported.              | —       |
| SR-34 | Direct string indexing using `[]` is prohibited.            | —       |
| SR-35 | Ambiguous `.length` is prohibited.                          | —       |
| SR-36 | Out-of-bounds access raises an exception.                   | —       |
| SR-37 | Sequential Unicode scalar iteration is supported.           | —       |
| SR-38 | Grapheme-cluster operations belong to the standard library. | —       |
| SR-39 | Automatic Unicode normalization is prohibited.              | —       |
| SR-40 | String equality compares exact content.                     | —       |

The compiler supports string concatenation with `+` and the `contains`, `startsWith`, `endsWith`, `trim`, `replaceAll`, `byteLength`, and `codePointCount` methods. The runtime builds string results in a buffer registered with the current cleanup scope before the first allocation. Queries can borrow plain local string values. Receivers and arguments that can expire or be changed during evaluation use the ordinary value-copy rules.

String search also supports `containsAny`, `containsRune`, `indexOf`, `lastIndexOf`, and `count`. Positions are Unicode scalar offsets. Matches compare exact UTF-8 content. `compare` uses lexicographic UTF-8 byte order. Prefix and suffix trimming, scalar-set trimming, bounded replacement, and repetition return independently owned string values using the same cleanup rules.

Case operations use pinned Unicode 16.0 data. Uppercase and lowercase use default full mappings, including the contextual lowercase mapping for Greek final sigma. `toTitle()` applies the full titlecase mapping per scalar. `equalFold()` streams full case-folded scalars from both operands using bounded stack storage. Case operations apply no Unicode normalization or locale-specific tailoring. Converted strings use the normal tracked result buffer.

### Message 222 — Finalized substring rules

The compiler implements `string.slice(start, end)` with Unicode scalar offsets, inclusive start, and exclusive end. It validates both boundaries before copying the corresponding UTF-8 bytes into a tracked result buffer. Empty ranges return the empty string. Invalid bounds follow the runtime's automatic cleanup path.

[Transcript message 222](Programming%20Memory%20Model.md#222-assistant)

| Rule  | Recorded decision                                        | V1 note |
| ----- | -------------------------------------------------------- | ------- |
| SR-41 | Substrings own independent buffers by default.           | —       |
| SR-42 | User-visible string views are prohibited in V1.          | —       |
| SR-43 | Explicit byte slicing is supported.                      | —       |
| SR-44 | Explicit Unicode scalar slicing is supported.            | —       |
| SR-45 | Starting indices are inclusive.                          | —       |
| SR-46 | Ending indices are exclusive.                            | —       |
| SR-47 | Byte slicing must preserve valid UTF-8 boundaries.       | —       |
| SR-48 | Invalid boundaries raise exceptions.                     | —       |
| SR-49 | Out-of-bounds and negative indices raise exceptions.     | —       |
| SR-50 | Empty substrings are supported.                          | —       |
| SR-51 | Allocation failure preserves the original string.        | —       |
| SR-52 | Compiler copy elimination is permitted when proven safe. | —       |

### Message 224 — Finalized StringBuilder rules

[Transcript message 224](Programming%20Memory%20Model.md#224-assistant)

| Rule  | Recorded decision                                                | V1 note |
| ----- | ---------------------------------------------------------------- | ------- |
| SR-53 | `StringBuilder` is a standard library object.                    | —       |
| SR-54 | Existing strong, weak and embedded ownership rules apply.        | —       |
| SR-55 | Internal buffer capacity grows geometrically.                    | —       |
| SR-56 | Appending strings and characters is supported.                   | —       |
| SR-57 | Reserving capacity is supported.                                 | —       |
| SR-58 | Clearing content is supported.                                   | —       |
| SR-59 | Conversion to an immutable string produces an independent value. | —       |
| SR-60 | Raw buffer pointers cannot be exposed to managed code.           | —       |
| SR-61 | Allocation failure preserves existing content.                   | —       |
| SR-62 | Buffer capacity arithmetic is checked.                           | —       |
| SR-63 | Internal buffers are automatically reclaimed.                    | —       |
| SR-64 | StringBuilder object references cannot cross isolate boundaries. | —       |

### Message 226 — Finalized collection ownership rules

[Transcript message 226](Programming%20Memory%20Model.md#226-assistant)

| Rule  | Recorded decision                                                                  | V1 note |
| ----- | ---------------------------------------------------------------------------------- | ------- |
| CO-01 | Collections follow ordinary object ownership rules.                                | —       |
| CO-02 | Value collections store elements directly in their internal buffers.               | —       |
| CO-03 | Weak collections store non-owning object references.                               | —       |
| CO-04 | Embedded collections own their element objects.                                    | —       |
| CO-05 | Embedded objects must be created directly inside their owning collection.          | —       |
| CO-06 | Existing objects cannot transfer ownership into collections.                       | —       |
| CO-07 | Removing an embedded element destroys its object.                                  | —       |
| CO-08 | Removing a weak element releases only its weak reference.                          | —       |
| CO-09 | Destroying a collection automatically cleans up its elements and internal buffers. | —       |
| CO-10 | Weak collection elements may expire.                                               | —       |
| CO-11 | Embedded elements have stable object identities, even when the collection resizes. | —       |
| CO-12 | Object collection ownership must be explicitly declared.                           | —       |

### Message 228 — Finalized array and list rules

[Transcript message 228](Programming%20Memory%20Model.md#228-assistant)

| Rule  | Recorded decision                                                      | V1 note |
| ----- | ---------------------------------------------------------------------- | ------- |
| CO-13 | `Array<T>` has a fixed length determined at creation.                  | —       |
| CO-14 | `List<T>` has a dynamically adjustable length.                         | —       |
| CO-15 | Both support value, weak-reference and embedded elements.              | —       |
| CO-16 | Both provide O(1) indexed element access.                              | —       |
| CO-17 | Lists support appending, insertion and removal.                        | —       |
| CO-18 | Array slots cannot be added or removed.                                | —       |
| CO-19 | Embedded array slots support explicit object creation and destruction. | —       |
| CO-20 | All indexed access requires bounds checking.                           | —       |
| CO-21 | Internal buffers are automatically reclaimed.                          | —       |
| CO-22 | Raw buffer pointers cannot be exposed to managed code.                 | —       |
| CO-23 | Array length may be determined at runtime.                             | —       |

### Message 230 — Finalized collection initialization rules

[Transcript message 230](Programming%20Memory%20Model.md#230-assistant)

| Rule  | Recorded decision                                                | V1 note |
| ----- | ---------------------------------------------------------------- | ------- |
| CO-24 | Accessing uninitialized collection memory is prohibited.         | —       |
| CO-25 | Primitive elements receive their default values.                 | —       |
| CO-26 | Nullable elements initialize to `null`.                          | —       |
| CO-27 | String elements initialize to empty strings.                     | —       |
| CO-28 | Weak-reference elements initialize to null references.           | —       |
| CO-29 | Embedded array slots initialize as empty.                        | —       |
| CO-30 | Embedded objects require explicit construction.                  | —       |
| CO-31 | Dynamic lists initially contain zero elements.                   | —       |
| CO-32 | Reserved capacity is not accessible as elements.                 | —       |
| CO-33 | Value-list expansion initializes new elements.                   | —       |
| CO-34 | Weak-list expansion initializes new references to null.          | —       |
| CO-35 | Embedded lists grow through explicit object creation.            | —       |
| CO-36 | Accessing an empty embedded slot produces a null weak reference. | —       |
| CO-37 | Invalid indices raise bounds exceptions.                         | —       |
| CO-38 | Failed construction automatically cleans up partial allocations. | —       |

### Message 232 — Finalized collection access rules

[Transcript message 232](Programming%20Memory%20Model.md#232-assistant)

| Rule  | Recorded decision                                                                             | V1 note |
| ----- | --------------------------------------------------------------------------------------------- | ------- |
| CO-39 | Collection and index expressions are evaluated exactly once.                                  | —       |
| CO-40 | Initial collection and index validity must be checked.                                        | —       |
| CO-41 | Collection and index validity must be rechecked after potentially invalidating operations.    | —       |
| CO-42 | Raw element addresses cannot be retained across suspension or potentially invalidating calls. | —       |
| CO-43 | Element addresses are recalculated before final access.                                       | —       |
| CO-44 | Indexed assignments target the current element at the specified position.                     | —       |
| CO-45 | Expired weak collections cause assignments to be skipped.                                     | —       |
| CO-46 | Invalid indices raise bounds exceptions.                                                      | —       |
| CO-47 | Final memory access cannot suspend.                                                           | —       |
| CO-48 | Temporary values and weak handles are automatically reclaimed.                                | —       |

### Message 234 — Finalized compound assignment rules

[Transcript message 234](Programming%20Memory%20Model.md#234-assistant)

| Rule  | Recorded decision                                                                       | V1 note |
| ----- | --------------------------------------------------------------------------------------- | ------- |
| CO-49 | Destination expressions are evaluated exactly once.                                     | —       |
| CO-50 | Destination validity is checked before RHS evaluation.                                  | —       |
| CO-51 | The right-hand expression is evaluated before reading the destination value.            | —       |
| CO-52 | Destination validity is rechecked after RHS evaluation.                                 | —       |
| CO-53 | Compound assignments use the current destination value.                                 | —       |
| CO-54 | Final read-modify-write cannot suspend or switch coroutines.                            | —       |
| CO-55 | Arithmetic follows existing checked arithmetic rules.                                   | —       |
| CO-56 | Arithmetic failure leaves the destination unchanged by the compound assignment.         | —       |
| CO-57 | Expired weak destinations cause the operation to be skipped.                            | —       |
| CO-58 | Invalid collection indices raise exceptions.                                            | —       |
| CO-59 | These semantics apply to built-in numeric compound assignments throughout the language. | —       |

### Message 236 — Finalized iteration rules

[Transcript message 236](Programming%20Memory%20Model.md#236-assistant)

| Rule  | Recorded decision                                                                | V1 note |
| ----- | -------------------------------------------------------------------------------- | ------- |
| CO-60 | Collections maintain an internal modification version.                           | —       |
| CO-61 | Iterators record the collection version at creation.                             | —       |
| CO-62 | Structural modifications invalidate existing iterators.                          | —       |
| CO-63 | Invalidated iterators raise `ConcurrentModificationException`.                   | —       |
| CO-64 | Replacing primitive values does not invalidate iterators.                        | —       |
| CO-65 | Replacing weak references does not invalidate iterators.                         | —       |
| CO-66 | Modifying object properties does not invalidate iterators.                       | —       |
| CO-67 | Reserving capacity does not invalidate iterators.                                | —       |
| CO-68 | Creating or destroying embedded array elements invalidates iterators.            | —       |
| CO-69 | External weak-reference expiration does not invalidate iterators.                | —       |
| CO-70 | Iterators store indices rather than raw element addresses.                       | —       |
| CO-71 | Iterators cannot extend collection object lifetimes.                             | —       |
| CO-72 | Collection lifetime and modification version must be validated before advancing. | —       |

### Message 238 — Finalized iterator lifetime rules

[Transcript message 238](Programming%20Memory%20Model.md#238-assistant)

| Rule  | Recorded decision                                                   | V1 note |
| ----- | ------------------------------------------------------------------- | ------- |
| CO-73 | Built-in iterators are compiler-managed internal values.            | —       |
| CO-74 | Iterator storage resides in the execution stack.                    | —       |
| CO-75 | Iterators require no separate heap allocation.                      | —       |
| CO-76 | Iterators retain weak control-block references.                     | —       |
| CO-77 | Expired collections terminate iteration normally.                   | —       |
| CO-78 | Structural modifications raise `ConcurrentModificationException`.   | —       |
| CO-79 | Modification version counters cannot wrap around.                   | —       |
| CO-80 | Version exhaustion prevents further structural modifications.       | —       |
| CO-81 | Iterator cleanup occurs on every exit path, including cancellation. | —       |
| CO-82 | Iterators cannot escape their execution scope in V1.                | —       |
| CO-83 | User-defined iterators are deferred.                                | —       |

The current compiler implements `for (T w_item in source)` for `List<embed T>` and `List<weak T>`, and `for (T v_item in source)` for `List<T>`. A stack-scoped iterator holds a weak handle to the original list. Each iteration copies the value or acquires a weak handle. An absent or expired list terminates iteration normally. The cleanup stack releases the iterator and the current iteration binding on scope exit or runtime failure.

An attempted structural edit to a live list with active iterators raises a runtime error before changing the list. The guard applies through aliases and method calls. Updating element fields and replacing existing value or weak entries are permitted. Destroying or replacing the owning list field expires the iterator's list reference and destroys embedded elements. The single-context runtime reports the mutation error through its existing fatal-error cleanup path.

### Message 240 — Finalized embedded collection rules

[Transcript message 240](Programming%20Memory%20Model.md#240-assistant)

| Rule  | Recorded decision                                                                             | V1 note |
| ----- | --------------------------------------------------------------------------------------------- | ------- |
| CO-84 | Embedded element creation supports constructor arguments.                                     | —       |
| CO-85 | New objects are registered under their intended owner immediately.                            | —       |
| CO-86 | Failed construction automatically cleans up partial objects.                                  | —       |
| CO-87 | Replacement constructs the new object before destroying the old object.                       | —       |
| CO-88 | Failed replacement preserves the original element.                                            | —       |
| CO-89 | Successful replacement invalidates weak references to the old object.                         | —       |
| CO-90 | Successful replacement invalidates existing iterators.                                        | —       |
| CO-91 | Embedded collection construction and replacement cannot suspend.                              | —       |
| CO-92 | Reentrant structural modification of the owning collection is prohibited during construction. | —       |
| CO-93 | Existing objects cannot be inserted into embedded collections through ownership transfer.     | —       |
| CO-94 | Embedded objects cannot be extracted as owning references.                                    | —       |
| CO-95 | Constructor side effects are not automatically rolled back.                                   | —       |

### Message 242 — Finalized constructor rules

[Transcript message 242](Programming%20Memory%20Model.md#242-assistant)

| Rule  | Recorded decision                                                            | V1 note |
| ----- | ---------------------------------------------------------------------------- | ------- |
| CD-10 | All constructors execute inside an internal non-suspending region.           | —       |
| CD-11 | Coroutine switching during construction is prohibited.                       | —       |
| CD-12 | Constructors may create embedded objects.                                    | —       |
| CD-13 | Constructors may call non-suspending functions.                              | —       |
| CD-14 | Direct and indirect suspension is prohibited.                                | —       |
| CD-15 | Isolate creation during construction is prohibited.                          | —       |
| CD-16 | Compiler detects suspension violations where possible.                       | —       |
| CD-17 | Runtime detects remaining suspension violations.                             | —       |
| CD-18 | Cancellation remains active during construction.                             | —       |
| CD-19 | Failed or cancelled construction automatically reclaims allocated resources. | —       |
| CD-20 | Partially constructed objects cannot be published.                           | —       |
| CD-21 | Suspending initialization must occur after construction.                     | —       |

### Message 244 — Finalized constructor reference rules

[Transcript message 244](Programming%20Memory%20Model.md#244-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| CD-22 | Constructor `this` is a compiler-managed initialization reference.       | —       |
| CD-23 | Direct field initialization using `this.` is permitted.                  | —       |
| CD-24 | Embedded object creation is permitted.                                   | —       |
| CD-25 | Copying or storing constructor `this` is prohibited.                     | —       |
| CD-26 | Converting constructor `this` into a weak reference is prohibited.       | —       |
| CD-27 | Passing constructor `this` to functions is prohibited.                   | —       |
| CD-28 | Capturing constructor `this` in closures is prohibited.                  | —       |
| CD-29 | Ordinary instance-method calls on constructor `this` are prohibited.     | —       |
| CD-30 | Non-suspending static and ordinary functions may be called.              | —       |
| CD-31 | Objects become externally accessible only after successful construction. | —       |

### Message 246 — Finalized construction cancellation rules

[Transcript message 246](Programming%20Memory%20Model.md#246-assistant)

| Rule  | Recorded decision                                                               | V1 note |
| ----- | ------------------------------------------------------------------------------- | ------- |
| CD-32 | Parent destruction is permitted during construction.                            | —       |
| CD-33 | Public references to the affected ownership tree are immediately invalidated.   | —       |
| CD-34 | Affected active constructors are marked as cancelled.                           | —       |
| CD-35 | Storage required by active constructors is temporarily retained by the runtime. | —       |
| CD-36 | Compiler-generated checkpoints detect construction cancellation.                | —       |
| CD-37 | Construction cancellation cannot be swallowed inside an affected constructor.   | —       |
| CD-38 | Nested constructors unwind safely.                                              | —       |
| CD-39 | Partially constructed objects are automatically destroyed.                      | —       |
| CD-40 | Cancelled objects cannot be published.                                          | —       |
| CD-41 | Deferred storage is reclaimed exactly once.                                     | —       |
| CD-42 | Runtime retention does not extend logical object ownership.                     | —       |

### Message 248 — Finalized map rules

[Transcript message 248](Programming%20Memory%20Model.md#248-assistant)

The object-key prohibition in CO-100 and CO-102 and the nullable-key prohibition in CO-102 are historical. Weak and embedded object-identity keys, and nullable hashable value keys, are implemented as described in §6.

| Rule   | Recorded decision                                                        | V1 note |
| ------ | ------------------------------------------------------------------------ | ------- |
| CO-96  | `Map<K, V>` uses a hash-table implementation.                            | —       |
| CO-97  | Value maps are supported.                                                | —       |
| CO-98  | Weak-reference maps are supported.                                       | —       |
| CO-99  | Embedded-object maps are supported.                                      | —       |
| CO-100 | Keys must be supported immutable value types.                            | —       |
| CO-101 | Integer, string, character, boolean and enum keys are supported.         | —       |
| CO-102 | Floating-point, nullable and object-reference keys are prohibited in V1. | —       |
| CO-103 | User-defined hashing and equality are deferred.                          | —       |
| CO-104 | Missing keys return null values or null weak references.                 | —       |
| CO-105 | Each key must be unique.                                                 | —       |
| CO-106 | Explicit key-existence checking is supported.                            | —       |
| CO-107 | Removing embedded entries destroys their objects.                        | —       |
| CO-108 | Embedded replacement constructs before destroying.                       | —       |
| CO-109 | Object ownership transfer is prohibited.                                 | —       |
| CO-110 | Maps follow existing fail-fast iteration rules.                          | —       |
| CO-111 | Internal storage is automatically reclaimed.                             | —       |
| CO-112 | Raw storage exposure is prohibited.                                      | —       |

### Message 250 — Finalized map ordering rules

[Transcript message 250](Programming%20Memory%20Model.md#250-assistant)

| Rule   | Recorded decision                                         | V1 note |
| ------ | --------------------------------------------------------- | ------- |
| CO-113 | Maps preserve key insertion order.                        | —       |
| CO-114 | New keys are appended to the iteration order.             | —       |
| CO-115 | Updating existing values preserves their positions.       | —       |
| CO-116 | Replacing embedded objects preserves their key positions. | —       |
| CO-117 | Removing a key removes its position.                      | —       |
| CO-118 | Reinserting a removed key places it at the end.           | —       |
| CO-119 | Hash-table resizing preserves insertion order.            | —       |
| CO-120 | Clearing a map resets its iteration order.                | —       |
| CO-121 | Maps do not automatically sort keys.                      | —       |
| CO-122 | Structural modifications invalidate existing iterators.   | —       |

### Message 252 — Finalized map mutation rules

[Transcript message 252](Programming%20Memory%20Model.md#252-assistant)

| Rule   | Recorded decision                                                       | V1 note |
| ------ | ----------------------------------------------------------------------- | ------- |
| CO-123 | Indexed assignment inserts or updates value and weak-reference entries. | —       |
| CO-124 | Explicit insertion rejects duplicate keys.                              | —       |
| CO-125 | Embedded creation rejects duplicate keys.                               | —       |
| CO-126 | Embedded replacement requires an existing key.                          | —       |
| CO-127 | Automatic embedded object replacement is prohibited.                    | —       |
| CO-128 | Removing a nonexistent key returns `false`.                             | —       |
| CO-129 | Removing an existing key returns `true`.                                | —       |
| CO-130 | Removal never returns an object reference.                              | —       |
| CO-131 | Failed replacement preserves the original object if its owner survives. | —       |
| CO-132 | Successful replacement destroys the original object.                    | —       |
| CO-133 | Embedded replacement invalidates existing iterators.                    | —       |

### Message 254 — Finalized nullable map rules

[Transcript message 254](Programming%20Memory%20Model.md#254-assistant)

CO-138 through CO-142 describe historical behavior, superseded for weak lists and weak-value maps by automatic expiration above.

| Rule   | Recorded decision                                                 | V1 note |
| ------ | ----------------------------------------------------------------- | ------- |
| CO-134 | Nullable primitive map values are supported.                      | —       |
| CO-135 | Nullable string map values are supported.                         | —       |
| CO-136 | Missing keys and null values both produce null on lookup.         | —       |
| CO-137 | `containsKey()` distinguishes missing keys from existing entries. | —       |
| CO-138 | Expired weak references do not automatically remove entries.      | —       |
| CO-139 | Explicit expired-entry cleanup is supported.                      | —       |
| CO-140 | Cleanup removes null and expired weak entries.                    | —       |
| CO-141 | Cleanup returns the number of removed entries.                    | —       |
| CO-142 | Cleanup invalidates iterators if entries are removed.             | —       |
| CO-143 | Atomic blocks can protect multiple related map operations.        | —       |

### Message 256 — Finalized map assignment rules

[Transcript message 256](Programming%20Memory%20Model.md#256-assistant)

| Rule   | Recorded decision                                                      | V1 note |
| ------ | ---------------------------------------------------------------------- | ------- |
| CO-144 | Key expressions are evaluated exactly once.                            | —       |
| CO-145 | Temporary keys are independently preserved during evaluation.          | —       |
| CO-146 | Map lifetime is revalidated after potentially invalidating operations. | —       |
| CO-147 | Raw hash-table entry addresses cannot survive suspension.              | —       |
| CO-148 | Final assignment performs a fresh key lookup.                          | —       |
| CO-149 | Ordinary assignment reinserts a removed key.                           | —       |
| CO-150 | Compound assignment uses the current value.                            | —       |
| CO-151 | Compound assignment on a missing key raises an exception.              | —       |
| CO-152 | Missing or null numeric values cannot implicitly become zero.          | —       |
| CO-153 | Expired weak maps cause assignments to be skipped.                     | —       |
| CO-154 | Final lookup and mutation cannot suspend.                              | —       |
| CO-155 | Failed allocation preserves existing entries.                          | —       |
| CO-156 | Temporary keys and values are automatically reclaimed.                 | —       |
| CO-157 | Redundant lookups may be eliminated when proven safe.                  | —       |

### Message 258 — Finalized hash-table rules

[Transcript message 258](Programming%20Memory%20Model.md#258-assistant)

| Rule   | Recorded decision                                                 | V1 note |
| ------ | ----------------------------------------------------------------- | ------- |
| CO-158 | Hash collisions are resolved using open addressing.               | —       |
| CO-159 | Hash indices and ordered entry storage are maintained separately. | —       |
| CO-160 | Hash equality requires actual key equality verification.          | —       |
| CO-161 | String hashing uses randomized seeds.                             | —       |
| CO-162 | Hash-table capacity grows geometrically.                          | —       |
| CO-163 | Deleted entry storage may be reused or compacted.                 | —       |
| CO-164 | Capacity arithmetic is checked.                                   | —       |
| CO-165 | Failed resizing preserves existing map contents.                  | —       |
| CO-166 | Resizing preserves embedded object identity.                      | —       |
| CO-167 | Hashing and key comparison cannot suspend.                        | —       |
| CO-168 | User-defined hashing is prohibited in V1.                         | —       |
| CO-169 | Internal hash-table storage is automatically reclaimed.           | —       |

### Message 260 — Finalized set rules

[Transcript message 260](Programming%20Memory%20Model.md#260-assistant)

CO-171 and CO-172 describe the historical decision and current implementation. Approved future object-identity set rules are recorded under §6; the historical prohibition is not permanent.

| Rule   | Recorded decision                                                      | V1 note |
| ------ | ---------------------------------------------------------------------- | ------- |
| CO-170 | `Set<T>` is supported in V1.                                           | —       |
| CO-171 | Set elements follow the same type restrictions as map keys.            | —       |
| CO-172 | Object references and embedded objects are prohibited as set elements. | —       |
| CO-173 | Duplicate insertion returns `false`.                                   | —       |
| CO-174 | Successful insertion returns `true`.                                   | —       |
| CO-175 | Sets preserve insertion order.                                         | —       |
| CO-176 | Sets reuse map hashing and collision resolution.                       | —       |
| CO-177 | Sets follow fail-fast iteration rules.                                 | —       |
| CO-178 | Union, intersection and difference are supported.                      | —       |
| CO-179 | Set operations use caller-provided result objects.                     | —       |
| CO-180 | Set storage is automatically reclaimed.                                | —       |

### Message 262 — Finalized destination aliasing rules

[Transcript message 262](Programming%20Memory%20Model.md#262-assistant)

| Rule   | Recorded decision                                                              | V1 note |
| ------ | ------------------------------------------------------------------------------ | ------- |
| CO-181 | Built-in value collection operations support input-output aliasing.            | —       |
| CO-182 | Appropriate weak-reference collection operations support aliasing.             | —       |
| CO-183 | Results are constructed before modifying destination storage.                  | —       |
| CO-184 | Allocation failure preserves original collection contents.                     | —       |
| CO-185 | Cancellation before commit automatically reclaims temporary storage.           | —       |
| CO-186 | Final commit cannot suspend or be interrupted by cancellation.                 | —       |
| CO-187 | Destination object identity is preserved.                                      | —       |
| CO-188 | Structural changes invalidate existing iterators.                              | —       |
| CO-189 | Internal buffer ownership is managed by the runtime.                           | —       |
| CO-190 | Logical aliasing in user-defined functions is the programmer's responsibility. | —       |
| CO-191 | Embedded object ownership transfer remains prohibited.                         | —       |
| CO-192 | Temporary storage may be eliminated when proven safe.                          | —       |

### Message 264 — Finalized binary buffer rules

[Transcript message 264](Programming%20Memory%20Model.md#264-assistant)

| Rule   | Recorded decision                                                      | V1 note |
| ------ | ---------------------------------------------------------------------- | ------- |
| CO-193 | `Array<byte>` provides fixed-length binary storage.                    | —       |
| CO-194 | `List<byte>` provides dynamically sized binary storage.                | —       |
| CO-195 | Binary storage is contiguous.                                          | —       |
| CO-196 | Multi-byte operations require explicit byte order.                     | —       |
| CO-197 | Binary integer and floating-point operations are supported.            | —       |
| CO-198 | Unaligned binary access is safely supported.                           | —       |
| CO-199 | The entire requested byte range must be validated before access.       | —       |
| CO-200 | Invalid writes cannot partially modify the buffer.                     | —       |
| CO-201 | Raw buffer pointers cannot be exposed to managed code.                 | —       |
| CO-202 | Inter-isolate binary communication uses independent snapshot copies.   | —       |
| CO-203 | Binary buffers follow existing collection ownership and cleanup rules. | —       |

### Message 266 — Finalized asynchronous I/O rules

[Transcript message 266](Programming%20Memory%20Model.md#266-assistant)

| Rule  | Recorded decision                                                     | V1 note |
| ----- | --------------------------------------------------------------------- | ------- |
| IO-01 | Asynchronous I/O cannot retain raw pointers into managed objects.     | —       |
| IO-02 | Outgoing data is copied before suspension.                            | —       |
| IO-03 | Incoming data uses independent native buffers.                        | —       |
| IO-04 | Source destruction does not invalidate outgoing snapshots.            | —       |
| IO-05 | Destination lifetime is revalidated before delivery.                  | —       |
| IO-06 | Destination bounds are revalidated before delivery.                   | —       |
| IO-07 | Received data is discarded if the destination has expired.            | —       |
| IO-08 | Final delivery cannot suspend.                                        | —       |
| IO-09 | Pending I/O memory counts toward runtime resource limits.             | —       |
| IO-10 | Pending I/O cannot extend managed object lifetimes.                   | —       |
| IO-11 | Cancelled operations cannot subsequently modify managed destinations. | —       |
| IO-12 | Native buffers are reclaimed only after native access has ended.      | —       |
| IO-13 | Zero-copy asynchronous I/O is deferred beyond V1.                     | —       |

### Message 268 — Finalized external resource rules

[Transcript message 268](Programming%20Memory%20Model.md#268-assistant)

| Rule  | Recorded decision                                                                   | V1 note |
| ----- | ----------------------------------------------------------------------------------- | ------- |
| RS-01 | External resources have a single logical owner.                                     | —       |
| RS-02 | Runtime-managed resource handles support automatic cleanup.                         | —       |
| RS-03 | User-defined destructors remain prohibited.                                         | —       |
| RS-04 | Resource ownership transfer is prohibited.                                          | —       |
| RS-05 | Explicit resource closing is supported.                                             | —       |
| RS-06 | Repeated closing is safe and idempotent.                                            | —       |
| RS-07 | Automatic destruction cannot suspend.                                               | —       |
| RS-08 | Logical resource invalidation is immediate.                                         | —       |
| RS-09 | Physical native resource reclamation may be deferred.                               | —       |
| RS-10 | Pending native operations must be safely cancelled or completed.                    | —       |
| RS-11 | Cleanup failures cannot interrupt managed destruction.                              | —       |
| RS-12 | Cross-isolate resource sharing is prohibited in V1.                                 | —       |
| RS-13 | Raw native handles are hidden from managed code.                                    | —       |
| RS-14 | Pending native resources count toward resource limits.                              | —       |
| RS-15 | Automatic cleanup does not guarantee successful flushing or graceful disconnection. | —       |

### Message 270 — Finalized exception rules

[Transcript message 270](Programming%20Memory%20Model.md#270-assistant)

| Rule  | Recorded decision                                                         | V1 note |
| ----- | ------------------------------------------------------------------------- | ------- |
| EX-01 | Exceptions are immutable values.                                          | —       |
| EX-02 | Exceptions do not require object control blocks.                          | —       |
| EX-03 | Strong, weak and embedded ownership modifiers do not apply to exceptions. | —       |
| EX-04 | Exception storage is managed deterministically.                           | —       |
| EX-05 | Exceptions automatically unwind the call stack.                           | —       |
| EX-06 | Exited scopes automatically destroy their owned objects.                  | —       |
| EX-07 | Embedded objects follow normal destruction rules.                         | —       |
| EX-08 | External resources follow normal cleanup rules.                           | —       |
| EX-09 | Typed exception handling is supported.                                    | —       |
| EX-10 | Stack traces are supported.                                               | —       |
| EX-11 | Cancellation remains separate from exceptions.                            | —       |
| EX-12 | Ordinary exception handlers cannot intercept cancellation.                | —       |
| EX-13 | Exception propagation does not require object ownership transfer.         | —       |

### Message 272 — Finalized custom exception rules

[Transcript message 272](Programming%20Memory%20Model.md#272-assistant)

| Rule  | Recorded decision                                      | V1 note |
| ----- | ------------------------------------------------------ | ------- |
| EX-14 | User-defined exception types are supported.            | —       |
| EX-15 | Exception fields are immutable.                        | —       |
| EX-16 | Primitive and nullable primitive fields are supported. | —       |
| EX-17 | String and nullable string fields are supported.       | —       |
| EX-18 | Enum fields are supported.                             | —       |
| EX-19 | Object references and embedded objects are prohibited. | —       |
| EX-20 | Native resources and closures are prohibited.          | —       |
| EX-21 | Exception inheritance is prohibited in V1.             | —       |
| EX-22 | Typed catch handlers match exact exception types.      | —       |
| EX-23 | Universal exception handlers are supported.            | —       |
| EX-24 | User-defined exception methods are prohibited in V1.   | —       |
| EX-25 | Exception payloads are automatically reclaimed.        | —       |

### Message 274 — Finalized `finally` rules

[Transcript message 274](Programming%20Memory%20Model.md#274-assistant)

| Rule  | Recorded decision                                                  | V1 note |
| ----- | ------------------------------------------------------------------ | ------- |
| EX-26 | `finally` blocks are supported.                                    | —       |
| EX-27 | Execute on normal and exceptional scope exits.                     | —       |
| EX-28 | Execute during cooperative task cancellation.                      | —       |
| EX-29 | Execute during cooperative isolate termination.                    | —       |
| EX-30 | Direct and indirect suspension are prohibited.                     | —       |
| EX-31 | Coroutine switching is prohibited during execution.                | —       |
| EX-32 | Returning from a `finally` block is prohibited.                    | —       |
| EX-33 | Break and continue cannot exit a `finally` block.                  | —       |
| EX-34 | Existing exceptions take priority over cleanup exceptions.         | —       |
| EX-35 | Cancellation takes priority over cleanup exceptions.               | —       |
| EX-36 | Cleanup failures cannot interrupt automatic destruction.           | —       |
| EX-37 | Nested `finally` blocks are supported.                             | —       |
| EX-38 | Cleanup failures are reported by the runtime.                      | —       |
| EX-39 | Forced process termination does not guarantee `finally` execution. | —       |

### Message 276 — Finalized cleanup budget rules

[Transcript message 276](Programming%20Memory%20Model.md#276-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| EX-40 | Cancellation activates a cleanup execution budget.                      | —       |
| EX-41 | Isolate termination activates a cleanup execution budget.               | —       |
| EX-42 | Budget consumption is measured using compiler/runtime checkpoints.      | —       |
| EX-43 | Nested function calls share the same budget.                            | —       |
| EX-44 | Nested `finally` blocks cannot reset the budget.                        | —       |
| EX-45 | Budget exhaustion aborts remaining user-defined cleanup.                | —       |
| EX-46 | Budget exhaustion cannot be intercepted by ordinary exception handlers. | —       |
| EX-47 | Mandatory runtime destruction always continues.                         | —       |
| EX-48 | Cleanup budgets are runtime configurable.                               | —       |
| EX-49 | Budget exhaustion generates diagnostic information.                     | —       |
| EX-50 | Normal execution is not subject to the cancellation cleanup budget.     | —       |

### Message 278 — Finalized rethrow rules

[Transcript message 278](Programming%20Memory%20Model.md#278-assistant)

| Rule  | Recorded decision                                           | V1 note |
| ----- | ----------------------------------------------------------- | ------- |
| EX-51 | `throw` starts new exception propagation.                   | —       |
| EX-52 | `rethrow` continues existing exception propagation.         | —       |
| EX-53 | `throw` captures a new stack trace.                         | —       |
| EX-54 | `rethrow` preserves the original stack trace.               | —       |
| EX-55 | Exception payloads remain immutable.                        | —       |
| EX-56 | `rethrow` is only permitted inside a lexical catch handler. | —       |
| EX-57 | Nested handlers use the innermost lexical catch.            | —       |
| EX-58 | Rethrowing across function boundaries is prohibited.        | —       |
| EX-59 | Rethrowing does not require payload copying.                | —       |
| EX-60 | Exception records are automatically reclaimed.              | —       |

### Message 280 — Finalized task exception rules

[Transcript message 280](Programming%20Memory%20Model.md#280-assistant)

| Rule  | Recorded decision                                                         | V1 note |
| ----- | ------------------------------------------------------------------------- | ------- |
| EX-61 | Unhandled task exceptions terminate only the affected task.               | —       |
| EX-62 | Failed tasks automatically unwind their execution stacks.                 | —       |
| EX-63 | Local objects are automatically destroyed.                                | —       |
| EX-64 | Failed tasks retain immutable exception records.                          | —       |
| EX-65 | Awaiting failed tasks propagates the original exception type and payload. | —       |
| EX-66 | Multiple awaits are supported.                                            | —       |
| EX-67 | Awaiting does not consume the stored exception.                           | —       |
| EX-68 | Original stack traces are preserved.                                      | —       |
| EX-69 | Await locations are recorded separately for debugging.                    | —       |
| EX-70 | Unobserved failures generate diagnostics upon task destruction.           | —       |
| EX-71 | Exceptions do not automatically propagate to task owners.                 | —       |
| EX-72 | Unrelated tasks continue executing.                                       | —       |
| EX-73 | Exception records are reclaimed when no longer needed.                    | —       |

### Message 282 — Finalized task cancellation notification rules

[Transcript message 282](Programming%20Memory%20Model.md#282-assistant)

| Rule  | Recorded decision                                                        | V1 note |
| ----- | ------------------------------------------------------------------------ | ------- |
| EX-74 | Awaiting a task does not extend its lifetime.                            | —       |
| EX-75 | Cancellation of an awaited task produces `TaskCancelledException`.       | —       |
| EX-76 | Cancellation notifications are catchable.                                | —       |
| EX-77 | A task's own cancellation remains uncatchable.                           | —       |
| EX-78 | Cancellation does not automatically cancel waiting tasks.                | —       |
| EX-79 | Multiple waiting coroutines are supported.                               | —       |
| EX-80 | Awaiting an already expired weak task returns null for non-void results. | —       |
| EX-81 | Weak task awaits produce nullable non-void results.                      | —       |
| EX-82 | Wait registrations are automatically reclaimed.                          | —       |
| EX-83 | Cancelling a waiting task removes its registration.                      | —       |
| EX-84 | Waiters do not wait for physical task reclamation.                       | —       |
| EX-85 | Each await receives exactly one outcome.                                 | —       |

### Message 284 — Finalized task outcome rules

[Transcript message 284](Programming%20Memory%20Model.md#284-assistant)

| Rule  | Recorded decision                                                         | V1 note |
| ----- | ------------------------------------------------------------------------- | ------- |
| EX-86 | Committed await outcomes are irreversible.                                | —       |
| EX-87 | Destruction before outcome commitment produces cancellation notification. | —       |
| EX-88 | Destruction after commitment does not revoke the outcome.                 | —       |
| EX-89 | Committed exception information is preserved.                             | —       |
| EX-90 | Committed results are independent of the original task's lifetime.        | —       |
| EX-91 | Multiple waiters receive independent outcomes.                            | —       |
| EX-92 | Cancellation of a waiter discards its pending result.                     | —       |
| EX-93 | Outcome commitment cannot suspend.                                        | —       |
| EX-94 | Duplicate outcome delivery is prohibited.                                 | —       |
| EX-95 | Pending result storage is automatically reclaimed.                        | —       |

### Message 286 — Finalized out-of-memory rules

[Transcript message 286](Programming%20Memory%20Model.md#286-assistant)

| Rule   | Recorded decision                                                     | V1 note |
| ------ | --------------------------------------------------------------------- | ------- |
| EX-96  | `OutOfMemoryException` is catchable.                                  | —       |
| EX-97  | Out-of-memory exception construction requires no heap allocation.     | —       |
| EX-98  | Emergency exception storage is preallocated and bounded.              | —       |
| EX-99  | Emergency error messages use immutable static storage.                | —       |
| EX-100 | Stack traces may be reduced or omitted under memory pressure.         | —       |
| EX-101 | Failed allocations cannot publish partially constructed objects.      | —       |
| EX-102 | Mandatory runtime destruction cannot depend on successful allocation. | —       |
| EX-103 | Failed task result copying affects only the corresponding waiter.     | —       |
| EX-104 | Repeated allocation failures are supported within emergency limits.   | —       |
| EX-105 | Emergency storage exhaustion triggers controlled fatal termination.   | —       |

### Message 288 — Finalized exception storage rules

[Transcript message 288](Programming%20Memory%20Model.md#288-assistant)

| Rule   | Recorded decision                                         | V1 note |
| ------ | --------------------------------------------------------- | ------- |
| EX-106 | Exception values cannot be stored in class fields.        | —       |
| EX-107 | Exception values cannot be stored in collections.         | —       |
| EX-108 | Functions cannot return exception values.                 | —       |
| EX-109 | Exception values cannot be passed as function arguments.  | —       |
| EX-110 | Closures cannot capture exception values.                 | —       |
| EX-111 | Tasks cannot capture exception values.                    | —       |
| EX-112 | Individual exception fields can be copied.                | —       |
| EX-113 | Caught exceptions can be thrown again.                    | —       |
| EX-114 | Runtime-managed failure storage is permitted internally.  | —       |
| EX-115 | Exception records cannot escape their permitted contexts. | —       |
| EX-116 | Exception storage is automatically reclaimed.             | —       |

### Message 298 — Finalized struct architecture

[Transcript message 298](Programming%20Memory%20Model.md#298-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| SV-01 | Structs are supported from V1.                                          | —       |
| SV-02 | Structs are fixed-size value types.                                     | —       |
| SV-03 | Structs are stored inline.                                              | —       |
| SV-04 | Assignment copies the entire value.                                     | —       |
| SV-05 | Structs have no independent control blocks.                             | —       |
| SV-06 | Structs have no independent heap allocation.                            | —       |
| SV-07 | Structs support primitive fields.                                       | —       |
| SV-08 | Structs support nullable primitive fields.                              | —       |
| SV-09 | Structs support enums.                                                  | —       |
| SV-10 | Structs support nested structs.                                         | —       |
| SV-11 | Strong references are prohibited.                                       | —       |
| SV-12 | Weak references are prohibited.                                         | —       |
| SV-13 | Embedded objects are prohibited.                                        | —       |
| SV-14 | Dynamic strings are prohibited.                                         | —       |
| SV-15 | Native resources are prohibited.                                        | —       |
| SV-16 | Recursive inline struct definitions are prohibited.                     | —       |
| SV-17 | Structs support constructors and methods.                               | —       |
| SV-18 | Structs support function arguments and return values.                   | —       |
| SV-19 | Structs support cross-isolate value copying.                            | —       |
| SV-20 | Structs can be stored inside classes and collections.                   | —       |
| SV-21 | Structs do not support inheritance.                                     | —       |
| SV-22 | References to individual struct instances are prohibited.               | —       |
| SV-23 | Explicit C-compatible layout will be supported when FFI is implemented. | —       |

### Message 300 — Finalized struct mutation rules

[Transcript message 300](Programming%20Memory%20Model.md#300-assistant)

| Rule  | Recorded decision                                                               | V1 note                 |
| ----- | ------------------------------------------------------------------------------- | ----------------------- |
| SV-24 | Structs are mutable by default.                                                 | —                       |
| SV-25 | Immutable struct declarations are supported.                                    | —                       |
| SV-26 | Methods are non-mutating by default.                                            | Superseded by SV-38–48. |
| SV-27 | Mutating methods require an explicit `mutating` modifier.                       | Superseded by SV-38–48. |
| SV-28 | Mutating methods operate directly on the underlying struct storage.             | —                       |
| SV-29 | Mutating methods cannot suspend or switch coroutines.                           | —                       |
| SV-30 | Struct `this` cannot escape the method.                                         | —                       |
| SV-31 | Struct `this` cannot be captured by closures or tasks.                          | —                       |
| SV-32 | Operations that could destroy or relocate receiver storage are prohibited.      | —                       |
| SV-33 | Only compiler-proven safe function calls are permitted inside mutating methods. | —                       |
| SV-34 | Receiver lifetime and collection bounds must be validated before direct access. | —                       |
| SV-35 | Struct mutation requires no control block or reference counting.                | —                       |
| SV-36 | Compiler-generated temporary pointers are permitted internally.                 | —                       |
| SV-37 | Mutation does not provide transactional rollback on exceptions.                 | —                       |

### Message 304 — Finalized struct method rules

[Transcript message 304](Programming%20Memory%20Model.md#304-assistant)

| Rule  | Recorded decision                                                                 | V1 note |
| ----- | --------------------------------------------------------------------------------- | ------- |
| SV-38 | Struct method mutation is automatically inferred.                                 | —       |
| SV-39 | Explicit `mutating` declarations are not required.                                | —       |
| SV-40 | Direct receiver mutation is detected.                                             | —       |
| SV-41 | Indirect receiver mutation is detected.                                           | —       |
| SV-42 | Nested struct mutation is detected.                                               | —       |
| SV-43 | Modifying an independent copy is not receiver mutation.                           | —       |
| SV-44 | Mutating methods use direct receiver access.                                      | —       |
| SV-45 | Non-mutating methods use immutable snapshot semantics.                            | —       |
| SV-46 | Unnecessary receiver copies may be optimized away.                                | —       |
| SV-47 | Mutating methods cannot be called on immutable receivers.                         | —       |
| SV-48 | Mutation safety restrictions are automatically enforced.                          | —       |
| EI-01 | Effect inference is supported from V1.                                            | —       |
| EI-02 | Function effects are automatically analyzed.                                      | —       |
| EI-03 | Effects propagate through the call graph.                                         | —       |
| EI-04 | Recursive function groups are analyzed until effects stabilize.                   | —       |
| EI-05 | Unknown effects are treated conservatively.                                       | —       |
| EI-06 | Compiled library metadata includes inferred effects.                              | —       |
| EI-07 | Native function effects require trusted declarations or conservative assumptions. | —       |
| EI-08 | Effect information may eliminate redundant weak validations.                      | —       |
| EI-09 | Effect information may eliminate unnecessary value copies.                        | —       |
| EI-10 | Optimizations must preserve observable behavior and memory safety.                | —       |
| EI-11 | Unsafe operations in restricted execution contexts are rejected.                  | —       |

### Message 306 — Finalized struct initialization rules

[Transcript message 306](Programming%20Memory%20Model.md#306-assistant)

| Rule  | Recorded decision                                                                      | V1 note |
| ----- | -------------------------------------------------------------------------------------- | ------- |
| SV-49 | Default initialization is supported.                                                   | —       |
| SV-50 | Explicit initialization is supported.                                                  | —       |
| SV-51 | All fields must contain valid values before access.                                    | —       |
| SV-52 | Primitive fields use their standard default values.                                    | —       |
| SV-53 | Nullable primitive fields default to null.                                             | —       |
| SV-54 | Nested structs are initialized recursively.                                            | —       |
| SV-55 | Field-wise constructors are automatically generated when no custom constructor exists. | —       |
| SV-56 | Custom constructors are supported.                                                     | —       |
| SV-57 | Struct constructors cannot suspend.                                                    | —       |
| SV-58 | Partially initialized structs cannot escape constructors.                              | —       |
| SV-59 | Uninitialized memory access is prohibited.                                             | —       |
| SV-60 | The compiler may eliminate unnecessary initialization writes.                          | —       |

### Message 308 — Finalized struct memory layout rules

[Transcript message 308](Programming%20Memory%20Model.md#308-assistant)

| Rule  | Recorded decision                                                 | V1 note |
| ----- | ----------------------------------------------------------------- | ------- |
| SV-61 | Natural alignment is the default.                                 | —       |
| SV-62 | Field declaration order is preserved.                             | —       |
| SV-63 | Alignment padding is automatically inserted.                      | —       |
| SV-64 | Automatic field reordering is prohibited in the declared layout.  | —       |
| SV-65 | Nested structs respect their alignment requirements.              | —       |
| SV-66 | Array elements respect struct size and alignment.                 | —       |
| SV-67 | `sizeof(Type)` is supported from V1.                              | —       |
| SV-68 | `alignof(Type)` is supported from V1.                             | —       |
| SV-69 | Size and alignment are compile-time constants for a given target. | —       |
| SV-70 | Packed layouts are deferred.                                      | —       |
| SV-71 | Explicit C ABI compatibility will be specified with FFI.          | —       |
| SV-72 | Raw memory access is prohibited in safe code.                     | —       |

### Message 310 — Finalized struct equality rules

[Transcript message 310](Programming%20Memory%20Model.md#310-assistant)

| Rule  | Recorded decision                                                 | V1 note |
| ----- | ----------------------------------------------------------------- | ------- |
| SV-73 | Struct equality is automatically generated.                       | —       |
| SV-74 | Equality compares corresponding fields of the same struct type.   | —       |
| SV-75 | Nested structs are compared recursively.                          | —       |
| SV-76 | Padding bytes do not affect equality.                             | —       |
| SV-77 | IEEE 754 floating-point equality is preserved.                    | —       |
| SV-78 | The `!=` operator is automatically supported.                     | —       |
| SV-79 | Ordering operators are not automatically generated.               | —       |
| SV-80 | Custom equality operators are deferred.                           | —       |
| SV-81 | Optimized comparisons are permitted when semantically equivalent. | —       |
| SV-82 | Class equality uses object identity by default.                   | —       |

### Message 312 — Finalized struct hashing rules

[Transcript message 312](Programming%20Memory%20Model.md#312-assistant)

| Rule  | Recorded decision                                                | V1 note |
| ----- | ---------------------------------------------------------------- | ------- |
| SV-83 | Key-compatible structs can be used as Map keys.                  | —       |
| SV-84 | Key-compatible structs can be used as Set elements.              | —       |
| SV-85 | Hashing functions are automatically generated.                   | —       |
| SV-86 | Key compatibility is determined recursively at compile time.     | —       |
| SV-87 | Floating-point fields are prohibited in key-compatible structs.  | —       |
| SV-88 | Nullable fields are prohibited in key-compatible structs.        | —       |
| SV-89 | Keys are stored as independent value copies.                     | —       |
| SV-90 | Original source structs remain mutable.                          | —       |
| SV-91 | Stored keys cannot be directly modified.                         | —       |
| SV-92 | Padding bytes do not participate in hashing.                     | —       |
| SV-93 | Equal keys produce equal hashes within the same hashing context. | —       |
| SV-94 | Hash collisions are resolved using structural equality.          | —       |
| SV-95 | Custom hashing functions are deferred.                           | —       |

### Message 314 — Finalized enum architecture

[Transcript message 314](Programming%20Memory%20Model.md#314-assistant)

| Rule  | Recorded decision                                                   | V1 note |
| ----- | ------------------------------------------------------------------- | ------- |
| EN-01 | Enums are supported from V1.                                        | —       |
| EN-02 | Enums use value semantics.                                          | —       |
| EN-03 | Enums use fixed-width integer representations.                      | —       |
| EN-04 | The default underlying type is `int32`.                             | —       |
| EN-05 | Explicit signed and unsigned integer representations are supported. | —       |
| EN-06 | Automatic member numbering is supported.                            | —       |
| EN-07 | Explicit member values are supported.                               | —       |
| EN-08 | Automatic numbering continues from the previous member's value.     | —       |
| EN-09 | Out-of-range member values produce compiler errors.                 | —       |
| EN-10 | Default initialization uses the first declared member.              | —       |
| EN-11 | Implicit integer-to-enum conversion is prohibited.                  | —       |
| EN-12 | Implicit enum-to-integer conversion is prohibited.                  | —       |
| EN-13 | Checked explicit conversion is supported.                           | —       |
| EN-14 | Invalid checked conversion throws an exception.                     | —       |
| EN-15 | Non-throwing conversion returns a nullable enum.                    | —       |
| EN-16 | Nullable enums are supported.                                       | —       |
| EN-17 | Enums can be stored inside structs and classes.                     | —       |
| EN-18 | Enums can be Map keys and Set elements.                             | —       |
| EN-19 | Enums support cross-isolate value copying.                          | —       |
| EN-20 | Enums require no control block or independent heap allocation.      | —       |
| EN-21 | Enums require no special destruction.                               | —       |
| EN-22 | Safe code cannot construct invalid enum values.                     | —       |

### Message 316 — Finalized enum behavior rules

[Transcript message 316](Programming%20Memory%20Model.md#316-assistant)

| Rule  | Recorded decision                              | V1 note |
| ----- | ---------------------------------------------- | ------- |
| EN-23 | Duplicate member names are prohibited.         | —       |
| EN-24 | Duplicate numeric values are prohibited.       | —       |
| EN-25 | Empty enums are prohibited.                    | —       |
| EN-26 | Enum instance methods are supported.           | —       |
| EN-27 | Additional instance fields are prohibited.     | —       |
| EN-28 | Enum `this` is an immutable value.             | —       |
| EN-29 | Static methods are supported.                  | —       |
| EN-30 | Member name lookup is supported.               | —       |
| EN-31 | Member iteration is supported.                 | —       |
| EN-32 | Member iteration follows declaration order.    | —       |
| EN-33 | Member count is a compile-time constant.       | —       |
| EN-34 | Member metadata uses immutable static storage. | —       |
| EN-35 | Exhaustive enum switch checking is required.   | —       |
| EN-36 | A default branch satisfies exhaustiveness.     | —       |
| EN-37 | Implicit switch fallthrough is prohibited.     | —       |

### Message 318 — Finalized flags architecture

[Transcript message 318](Programming%20Memory%20Model.md#318-assistant)

| Rule  | Recorded decision                                              | V1 note |
| ----- | -------------------------------------------------------------- | ------- |
| FL-01 | Flags are supported from V1.                                   | —       |
| FL-02 | Flags are distinct from ordinary enums.                        | —       |
| FL-03 | Flags use unsigned integer representations.                    | —       |
| FL-04 | The default underlying type is `uint32`.                       | —       |
| FL-05 | Explicit underlying integer widths are supported.              | —       |
| FL-06 | Individual declared flags must be unique powers of two.        | —       |
| FL-07 | Automatic bit assignment is supported.                         | —       |
| FL-08 | `none` is automatically generated with value zero.             | —       |
| FL-09 | `all` is automatically generated from all declared bits.       | —       |
| FL-10 | Unknown bits are prohibited in safe code.                      | —       |
| FL-11 | Bitwise OR, AND, XOR and NOT are supported.                    | —       |
| FL-12 | Bitwise NOT only inverts declared bits.                        | —       |
| FL-13 | Equality and inequality are supported.                         | —       |
| FL-14 | Arithmetic operations are prohibited.                          | —       |
| FL-15 | Integer conversions are explicit and checked.                  | —       |
| FL-16 | Default initialization produces `none`.                        | —       |
| FL-17 | Flags require no control block or independent heap allocation. | —       |
| FL-18 | Flags can be stored inside structs and classes.                | —       |
| FL-19 | Flags can be Map keys and Set elements.                        | —       |
| FL-20 | Flags support cross-isolate value copying.                     | —       |
| FL-21 | Flags use ordinary value-copy semantics.                       | —       |

### Message 320 — Finalized inheritance rules

[Transcript message 320](Programming%20Memory%20Model.md#320-assistant)

| Rule   | Recorded decision                                          | V1 note |
| ------ | ---------------------------------------------------------- | ------- |
| OOP-01 | Single class inheritance is supported.                     | —       |
| OOP-02 | Multiple class inheritance is prohibited.                  | —       |
| OOP-03 | Multiple interfaces are supported.                         | —       |
| OOP-04 | Abstract classes are supported.                            | —       |
| OOP-05 | Abstract methods are supported.                            | —       |
| OOP-06 | Method overriding is supported.                            | —       |
| OOP-07 | Composition through embedded ownership is supported.       | —       |
| OOP-08 | Mixins are deferred.                                       | —       |
| OOP-09 | Each object has exactly one logical owner.                 | —       |
| OOP-10 | Inheritance does not create additional control blocks.     | —       |
| OOP-11 | Base-class references do not extend object lifetime.       | —       |
| OOP-12 | Interface references do not extend object lifetime.        | —       |
| OOP-13 | Inherited fields follow normal ownership restrictions.     | —       |
| OOP-14 | Inherited and derived fields are automatically cleaned up. | —       |
| OOP-15 | Runtime polymorphism is supported.                         | —       |
| OOP-16 | Compiler devirtualization is permitted.                    | —       |

### Message 322 — Finalized method dispatch rules

[Transcript message 322](Programming%20Memory%20Model.md#322-assistant)

| Rule   | Recorded decision                                             | V1 note |
| ------ | ------------------------------------------------------------- | ------- |
| OOP-17 | Ordinary instance methods are non-virtual by default.         | —       |
| OOP-18 | The `virtual` keyword enables overriding.                     | —       |
| OOP-19 | Abstract methods are implicitly virtual.                      | —       |
| OOP-20 | The `override` keyword is required when overriding.           | —       |
| OOP-21 | Non-virtual methods cannot be overridden.                     | —       |
| OOP-22 | Interface methods support dynamic dispatch.                   | —       |
| OOP-23 | Static methods are non-virtual.                               | —       |
| OOP-24 | Constructors are non-virtual.                                 | —       |
| OOP-25 | Struct methods are non-virtual.                               | —       |
| OOP-26 | Enum methods are non-virtual.                                 | —       |
| OOP-27 | Compiler devirtualization is permitted when safe.             | —       |
| OOP-28 | Method dispatch does not change object ownership or lifetime. | —       |

### Message 324 — Finalized effect contract rules

[Transcript message 324](Programming%20Memory%20Model.md#324-assistant)

| Rule  | Recorded decision                                                          | V1 note |
| ----- | -------------------------------------------------------------------------- | ------- |
| EI-12 | Virtual methods have effect contracts.                                     | —       |
| EI-13 | Abstract methods have effect contracts.                                    | —       |
| EI-14 | Interface methods have effect contracts.                                   | —       |
| EI-15 | Unspecified dynamic effects are treated conservatively.                    | —       |
| EI-16 | Override implementations undergo automatic effect inference.               | —       |
| EI-17 | Overrides cannot introduce effects prohibited by their contracts.          | —       |
| EI-18 | Overrides may have fewer effects than their contracts permit.              | —       |
| EI-19 | Incompatible overrides produce compiler errors.                            | —       |
| EI-20 | Dynamic calls are analyzed using their effect contracts.                   | —       |
| EI-21 | Known concrete implementations permit more precise analysis.               | —       |
| EI-22 | Effect contracts are preserved in compiled module metadata.                | —       |
| EI-23 | Effect contracts introduce no additional object ownership.                 | —       |
| EI-24 | Runtime enforcement is required where static verification is insufficient. | —       |

### Message 326 — Finalized inheritance constructor rules

[Transcript message 326](Programming%20Memory%20Model.md#326-assistant)

| Rule  | Recorded decision                                                                  | V1 note |
| ----- | ---------------------------------------------------------------------------------- | ------- |
| CD-43 | Base constructors execute before derived constructors.                             | —       |
| CD-44 | Explicit base constructor invocation is supported.                                 | —       |
| CD-45 | Implicit parameterless base constructor invocation is supported.                   | —       |
| CD-46 | Inherited and derived fields belong to one object.                                 | —       |
| CD-47 | Inheritance requires only one control block.                                       | —       |
| CD-48 | Ordinary instance method calls on the constructing receiver are prohibited.        | —       |
| CD-49 | Virtual dispatch on the constructing receiver is prohibited.                       | —       |
| CD-50 | Constructor suspension remains prohibited.                                         | —       |
| CD-51 | Publication requires successful completion of the entire constructor chain.        | —       |
| CD-52 | Failed construction cleans up initialized resources across all inheritance levels. | —       |
| CD-53 | Destruction proceeds from derived to base.                                         | —       |
| CD-54 | Public weak access is invalidated before destruction.                              | —       |
| CD-55 | Cleanup routines are compiler-generated.                                           | —       |
| CD-56 | Cleanup does not require virtual dispatch.                                         | —       |
| CD-57 | Physical reclamation follows existing runtime safety rules.                        | —       |

### Message 332 — Finalized access modifier rules

[Transcript message 332](Programming%20Memory%20Model.md#332-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| AC-01 | `public` allows external access.                                        | —       |
| AC-02 | `private` restricts access to the declaring class.                      | —       |
| AC-03 | `protected` permits access from the declaring class and its subclasses. | —       |
| AC-04 | `internal` restricts access to the same module.                         | —       |
| AC-05 | Class members are private by default.                                   | —       |
| AC-06 | Constructors are private by default.                                    | —       |
| AC-07 | Top-level declarations are internal by default.                         | —       |
| AC-08 | Struct fields are public by default.                                    | —       |
| AC-09 | Interface methods are public.                                           | —       |
| AC-10 | Enum members are public.                                                | —       |
| AC-11 | Visibility is enforced at compile time.                                 | —       |
| AC-12 | Visibility does not affect ownership or lifetime.                       | —       |
| AC-13 | Combined access modifiers are deferred.                                 | —       |
| MD-01 | Modules are supported from V1.                                          | —       |
| MD-02 | Modules are directory-based.                                            | —       |
| MD-03 | Source files explicitly declare their module.                           | —       |
| MD-04 | A module can contain multiple source files.                             | —       |
| MD-05 | A package can contain multiple modules.                                 | —       |
| MD-06 | Module boundaries determine internal visibility.                        | —       |
| MD-07 | Modules provide namespace isolation.                                    | —       |
| MD-08 | Modules support separate compilation.                                   | —       |
| MD-09 | Compiled modules preserve effect contract metadata.                     | —       |
| MD-10 | Modules introduce no additional object ownership.                       | —       |

### Message 334 — Static initialization simulation

[Transcript message 334](Programming%20Memory%20Model.md#334-assistant)

| Rule  | Recorded decision                                              | V1 note |
| ----- | -------------------------------------------------------------- | ------- |
| ST-33 | Statically provable cycles produce compiler errors.            | —       |
| ST-34 | Accessing an initializing static variable throws an exception. | —       |
| ST-35 | Partially initialized values cannot be accessed.               | —       |
| ST-36 | Partially initialized resources are automatically cleaned up.  | —       |
| ST-40 | Failed initialization is permanent.                            | —       |
| ST-48 | Failed initialization cannot be retried.                       | —       |

### Message 336 — Finalized module dependency rules

[Transcript message 336](Programming%20Memory%20Model.md#336-assistant)

| Rule  | Recorded decision                                                 | V1 note |
| ----- | ----------------------------------------------------------------- | ------- |
| MD-11 | Qualified module imports are supported.                           | —       |
| MD-12 | Import aliases are supported.                                     | —       |
| MD-13 | Selective imports are supported.                                  | —       |
| MD-14 | Wildcard namespace imports are prohibited.                        | —       |
| MD-15 | Circular module dependencies are prohibited.                      | —       |
| MD-16 | Circular dependencies produce compile-time errors.                | —       |
| MD-17 | Mutual class references within a module are permitted.            | —       |
| MD-18 | Transitive imports are not automatically exposed.                 | —       |
| MD-19 | External package dependencies must be explicitly declared.        | —       |
| MD-20 | Package manifests use TOML.                                       | —       |
| MD-21 | Incremental compilation is supported.                             | —       |
| MD-22 | Importing a module does not execute static initializers.          | —       |
| MD-23 | Static initialization remains lazy and isolate-local.             | —       |
| MD-24 | Existing static initialization cycle detection remains mandatory. | —       |

### Message 338 — Finalized property rules

[Transcript message 338](Programming%20Memory%20Model.md#338-assistant)

| Rule  | Recorded decision                                               | V1 note |
| ----- | --------------------------------------------------------------- | ------- |
| PR-01 | Direct fields are supported.                                    | —       |
| PR-02 | Computed getters are supported.                                 | —       |
| PR-03 | Computed setters are supported.                                 | —       |
| PR-04 | Getter-only properties are supported.                           | —       |
| PR-05 | Setter-only properties are prohibited.                          | —       |
| PR-06 | Read-only fields are supported.                                 | —       |
| PR-07 | Read-only value fields cannot be reassigned after construction. | —       |
| PR-08 | Getters and setters cannot suspend.                             | —       |
| PR-09 | Properties are non-virtual by default.                          | —       |
| PR-10 | Explicit virtual properties are supported.                      | —       |
| PR-11 | Virtual properties follow effect contract rules.                | —       |
| PR-12 | Getters and setters undergo automatic effect inference.         | —       |
| PR-13 | Computed getters cannot return object references.               | —       |
| PR-14 | Computed properties require no automatic backing storage.       | —       |
| PR-15 | Compiler inlining is permitted.                                 | —       |
| PR-16 | Properties do not introduce additional ownership.               | —       |
| PR-17 | Existing weak-reference validation rules remain mandatory.      | —       |

### Message 340 — Finalized generic architecture

[Transcript message 340](Programming%20Memory%20Model.md#340-assistant)

| Rule  | Recorded decision                                          | V1 note |
| ----- | ---------------------------------------------------------- | ------- |
| GN-01 | Generics are supported from V1.                            | —       |
| GN-02 | Generic classes are supported.                             | —       |
| GN-03 | Generic structs are supported.                             | —       |
| GN-04 | Generic functions are supported.                           | —       |
| GN-05 | Generic interfaces are supported.                          | —       |
| GN-06 | Generic methods are supported.                             | —       |
| GN-07 | Multiple type parameters are supported.                    | —       |
| GN-08 | Generic specialization uses compile-time monomorphization. | —       |
| GN-09 | Mandatory boxing is prohibited.                            | —       |
| GN-10 | Each specialization follows existing ownership rules.      | —       |
| GN-11 | Ownership compatibility is checked at compile time.        | —       |
| GN-12 | Specialized cleanup routines are compiler-generated.       | —       |
| GN-13 | Runtime-generated specializations are prohibited in V1.    | —       |
| GN-14 | Equivalent generated machine code may be shared.           | —       |
| GN-15 | Unbounded recursive generic specialization is prohibited.  | —       |

### Message 342 — Finalized generic constraint rules

[Transcript message 342](Programming%20Memory%20Model.md#342-assistant)

| Rule  | Recorded decision                                                          | V1 note |
| ----- | -------------------------------------------------------------------------- | ------- |
| GN-16 | Built-in generic constraints are supported.                                | —       |
| GN-17 | The `value` constraint represents supported value types.                   | —       |
| GN-18 | The `unmanaged` constraint represents values requiring no managed cleanup. | —       |
| GN-19 | The `object` constraint represents class types.                            | —       |
| GN-20 | The `hashable` constraint represents valid Map keys and Set elements.      | —       |
| GN-21 | The `message` constraint represents dedicated message types.               | —       |
| GN-22 | The `numeric` constraint represents integer and floating-point types.      | —       |
| GN-23 | The `integer` constraint represents signed and unsigned integers.          | —       |
| GN-24 | Interface constraints are supported.                                       | —       |
| GN-25 | Base-class constraints are supported.                                      | —       |
| GN-26 | Multiple constraints are supported.                                        | —       |
| GN-27 | Constraints are validated at compile time.                                 | —       |
| GN-28 | Object ownership modifiers remain explicit.                                | —       |
| GN-29 | Generic specialization cannot bypass ownership restrictions.               | —       |
| GN-30 | Generic specialization cannot bypass struct field restrictions.            | —       |
| GN-31 | User-defined structural constraints are deferred.                          | —       |
| GN-32 | Constraints require no additional per-object runtime storage.              | —       |

### Message 344 — Finalized generic inference and variance rules

[Transcript message 344](Programming%20Memory%20Model.md#344-assistant)

| Rule  | Recorded decision                                                      | V1 note |
| ----- | ---------------------------------------------------------------------- | ------- |
| GN-33 | Automatic generic type inference is supported.                         | —       |
| GN-34 | Explicit generic arguments are supported.                              | —       |
| GN-35 | Generic arguments can be inferred from function arguments.             | —       |
| GN-36 | Generic arguments can be inferred from expected result types.          | —       |
| GN-37 | Ambiguous inference produces a compiler error.                         | —       |
| GN-38 | Inference respects existing numeric conversion rules.                  | —       |
| GN-39 | Generic parameters are invariant.                                      | —       |
| GN-40 | Generic covariance is deferred.                                        | —       |
| GN-41 | Generic contravariance is deferred.                                    | —       |
| GN-42 | Individual weak-reference upcasting is supported.                      | —       |
| GN-43 | Automatic conversion between collection specializations is prohibited. | —       |
| GN-44 | Generic inference cannot change object ownership.                      | —       |

### Message 346 — Finalized runtime casting rules

[Transcript message 346](Programming%20Memory%20Model.md#346-assistant)

| Rule  | Recorded decision                                               | V1 note |
| ----- | --------------------------------------------------------------- | ------- |
| RT-01 | Implicit safe upcasting is supported.                           | —       |
| RT-02 | Runtime type checking through `is` is supported.                | —       |
| RT-03 | Null and expired references return false for `is`.              | —       |
| RT-04 | Non-throwing casting through `as?` is supported.                | —       |
| RT-05 | Failed non-throwing casts return null.                          | —       |
| RT-06 | Checked casting through `as` is supported.                      | —       |
| RT-07 | Failed checked casts throw `InvalidCastException`.              | —       |
| RT-08 | Object casts produce non-owning weak references.                | —       |
| RT-09 | Casting cannot create strong ownership.                         | —       |
| RT-10 | Casting cannot create embedded ownership.                       | —       |
| RT-11 | Casting does not extend object lifetime.                        | —       |
| RT-12 | Unchecked object reinterpretation is prohibited.                | —       |
| RT-13 | Concrete generic specializations have distinct type identities. | —       |
| RT-14 | Runtime type metadata is immutable and shared.                  | —       |
| RT-15 | Successful casts reuse the existing control block.              | —       |
| RT-16 | Compiler elimination of redundant type checks is permitted.     | —       |

### Message 348 — Finalized smart casting rules

[Transcript message 348](Programming%20Memory%20Model.md#348-assistant)

| Rule  | Recorded decision                                              | V1 note |
| ----- | -------------------------------------------------------------- | ------- |
| RT-17 | Automatic type narrowing is supported.                         | —       |
| RT-18 | Weak references support smart casting.                         | —       |
| RT-19 | Smart casting never creates strong ownership.                  | —       |
| RT-20 | Weak access still requires `?.`.                               | —       |
| RT-21 | Stable local variables support type narrowing.                 | —       |
| RT-22 | Function parameters support type narrowing.                    | —       |
| RT-23 | Mutable fields cannot be directly narrowed.                    | —       |
| RT-24 | Collection elements cannot be directly narrowed.               | —       |
| RT-25 | Computed properties cannot be directly narrowed.               | —       |
| RT-26 | Reassignment invalidates type narrowing.                       | —       |
| RT-27 | Type narrowing survives suspension for stable local variables. | —       |
| RT-28 | An object's concrete runtime type cannot change.               | —       |
| RT-29 | Smart casting does not extend object lifetime.                 | —       |
| RT-30 | Redundant runtime type checks may be eliminated.               | —       |

### Message 350 — Finalized function parameter rules

[Transcript message 350](Programming%20Memory%20Model.md#350-assistant)

| Rule  | Recorded decision                                                              | V1 note |
| ----- | ------------------------------------------------------------------------------ | ------- |
| FN-01 | Primitive parameters are passed by value.                                      | —       |
| FN-02 | Struct parameters are passed by value.                                         | —       |
| FN-03 | String parameters follow independent value semantics.                          | —       |
| FN-04 | Object parameters must be weak references.                                     | —       |
| FN-05 | Strong parameters are prohibited.                                              | —       |
| FN-06 | Embedded parameters are prohibited.                                            | —       |
| FN-07 | `ref`, `out` and `inout` parameters are prohibited.                            | —       |
| FN-08 | Parameters are locally mutable by default.                                     | —       |
| FN-09 | Read-only parameters are supported.                                            | —       |
| FN-10 | Read-only weak parameters prevent reference reassignment, not object mutation. | —       |
| FN-11 | Default arguments must be compile-time constants.                              | —       |
| FN-12 | Named arguments are supported.                                                 | —       |
| FN-13 | Required named arguments are supported.                                        | —       |
| FN-14 | Named arguments are resolved at compile time.                                  | —       |
| FN-15 | Arguments are evaluated left to right at the call site.                        | —       |
| FN-16 | Argument temporaries are cleaned up on all exit paths.                         | —       |
| FN-17 | Compiler copy elimination is permitted.                                        | —       |
| FN-18 | Argument passing never transfers object ownership.                             | —       |

### Message 352 — Finalized function overloading rules

[Transcript message 352](Programming%20Memory%20Model.md#352-assistant)

| Rule  | Recorded decision                                                       | V1 note |
| ----- | ----------------------------------------------------------------------- | ------- |
| FN-19 | Function overloading is supported.                                      | —       |
| FN-20 | Method overloading is supported.                                        | —       |
| FN-21 | Constructor overloading is supported.                                   | —       |
| FN-22 | Generic function overloading is supported.                              | —       |
| FN-23 | Overloading by parameter type is supported.                             | —       |
| FN-24 | Overloading by parameter count is supported.                            | —       |
| FN-25 | Return-type-only overloading is prohibited.                             | —       |
| FN-26 | Named-parameter-name-only overloading is prohibited.                    | —       |
| FN-27 | Exact type matches take priority over implicit conversions.             | —       |
| FN-28 | Non-generic functions are preferred for otherwise equivalent matches.   | —       |
| FN-29 | Fewer default arguments are preferred for otherwise equivalent matches. | —       |
| FN-30 | Ambiguous overload resolution produces a compiler error.                | —       |
| FN-31 | Overload resolution uses compile-time types.                            | —       |
| FN-32 | Runtime overload resolution is prohibited.                              | —       |
| FN-33 | Overloading cannot bypass ownership restrictions.                       | —       |
| FN-34 | Implicit lossy conversions remain prohibited.                           | —       |

### Message 354 — Finalized operator overloading rules

[Transcript message 354](Programming%20Memory%20Model.md#354-assistant)

| Rule  | Recorded decision                                      | V1 note |
| ----- | ------------------------------------------------------ | ------- |
| OP-01 | Operator overloading is supported from V1.             | —       |
| OP-02 | Custom operators are restricted to unmanaged structs.  | —       |
| OP-03 | Arithmetic operators can be overloaded.                | —       |
| OP-04 | Comparison operators can be overloaded.                | —       |
| OP-05 | Bitwise and shift operators can be overloaded.         | —       |
| OP-06 | Custom class operators are prohibited.                 | —       |
| OP-07 | Operators cannot mutate their operands.                | —       |
| OP-08 | Operators cannot modify external state.                | —       |
| OP-09 | Operators cannot allocate managed objects.             | —       |
| OP-10 | Operators cannot suspend or switch coroutines.         | —       |
| OP-11 | Operators return unmanaged values.                     | —       |
| OP-12 | Operator resolution occurs at compile time.            | —       |
| OP-13 | Compound assignment derives from existing operators.   | —       |
| OP-14 | Custom assignment operators are prohibited.            | —       |
| OP-15 | Custom equality is deferred.                           | —       |
| OP-16 | Custom indexing is deferred.                           | —       |
| OP-17 | Custom operator symbols and precedence are prohibited. | —       |
| OP-18 | Compiler inlining is permitted.                        | —       |
| OP-19 | Effect inference enforces operator restrictions.       | —       |

### Message 356 — Finalized compile-time computation rules

[Transcript message 356](Programming%20Memory%20Model.md#356-assistant)

| Rule  | Recorded decision                                                | V1 note |
| ----- | ---------------------------------------------------------------- | ------- |
| CT-01 | Compile-time constants are supported.                            | —       |
| CT-02 | `const` functions are supported.                                 | —       |
| CT-03 | Const functions can also execute at runtime.                     | —       |
| CT-04 | Compile-time evaluation must be deterministic.                   | —       |
| CT-05 | Local variables and local mutation are supported.                | —       |
| CT-06 | Conditional statements and loops are supported.                  | —       |
| CT-07 | Recursion is supported within compiler limits.                   | —       |
| CT-08 | Compile-time struct construction is supported.                   | —       |
| CT-09 | Compile-time string operations are supported.                    | —       |
| CT-10 | Generic compile-time functions are supported.                    | —       |
| CT-11 | Class construction is prohibited during compile-time evaluation. | —       |
| CT-12 | Weak and embedded references are prohibited.                     | —       |
| CT-13 | Mutable global state access is prohibited.                       | —       |
| CT-14 | External I/O and native calls are prohibited.                    | —       |
| CT-15 | Tasks, isolates and suspension are prohibited.                   | —       |
| CT-16 | Compiler execution and memory limits are required.               | —       |
| CT-17 | Existing checked arithmetic rules apply.                         | —       |
| CT-18 | Unhandled compile-time exceptions produce compilation errors.    | —       |
| CT-19 | Temporary compiler memory is automatically reclaimed.            | —       |
| CT-20 | Immutable constants may be shared across isolates.               | —       |
| CT-21 | General metaprogramming and macros are deferred.                 | —       |

### Message 360 — Finalized type alias and distinct type rules

[Transcript message 360](Programming%20Memory%20Model.md#360-assistant)

| Rule  | Recorded decision                                                                  | V1 note |
| ----- | ---------------------------------------------------------------------------------- | ------- |
| TY-01 | Type aliases are supported.                                                        | —       |
| TY-02 | Generic type aliases are supported.                                                | —       |
| TY-03 | Aliases do not create new type identities.                                         | —       |
| TY-04 | Distinct types are supported.                                                      | —       |
| TY-05 | Distinct types create separate compile-time type identities.                       | —       |
| TY-06 | Distinct types are restricted to unmanaged underlying types.                       | —       |
| TY-07 | Distinct types preserve the underlying memory layout and alignment.                | —       |
| TY-08 | Implicit conversions between distinct types are prohibited.                        | —       |
| TY-09 | Explicit underlying-type conversions are supported.                                | —       |
| TY-10 | Built-in equality is supported between identical distinct types.                   | —       |
| TY-11 | Arithmetic operators are not automatically inherited.                              | —       |
| TY-12 | Ordering and bitwise operators are not automatically inherited.                    | —       |
| TY-13 | Distinct types may be Map keys and Set elements if their underlying types qualify. | —       |
| TY-14 | Distinct types support cross-isolate value copying.                                | —       |
| TY-15 | No additional heap allocation or control block is required.                        | —       |
| TY-16 | Existing ownership restrictions apply through aliases.                             | —       |

### Message 362 — Finalized pattern matching rules

[Transcript message 362](Programming%20Memory%20Model.md#362-assistant)

| Rule  | Recorded decision                                              | V1 note |
| ----- | -------------------------------------------------------------- | ------- |
| PM-01 | Switch statements are supported.                               | —       |
| PM-02 | Switch expressions are supported.                              | —       |
| PM-03 | Switch expressions must be exhaustive.                         | —       |
| PM-04 | Enum exhaustiveness checking is supported.                     | —       |
| PM-05 | Constant matching is supported.                                | —       |
| PM-06 | Runtime object type matching is supported.                     | —       |
| PM-07 | Null matching is supported, including expired weak references. | —       |
| PM-08 | Struct destructuring is supported.                             | —       |
| PM-09 | Simple struct patterns are supported.                          | —       |
| PM-10 | Extracted values are independent copies.                       | —       |
| PM-11 | Matched object references remain weak.                         | —       |
| PM-12 | Pattern matching cannot transfer ownership.                    | —       |
| PM-13 | Reference-binding patterns are prohibited.                     | —       |
| PM-14 | Nested recursive patterns are deferred.                        | —       |
| PM-15 | Collection and rest patterns are deferred.                     | —       |
| PM-16 | Custom pattern extractors are deferred.                        | —       |
| PM-17 | Implicit fallthrough is prohibited.                            | —       |
| PM-18 | Compiler copy elimination is permitted.                        | —       |

### Message 364 — Finalized variable declaration rules

[Transcript message 364](Programming%20Memory%20Model.md#364-assistant)

| Rule  | Recorded decision                                          | V1 note |
| ----- | ---------------------------------------------------------- | ------- |
| VD-01 | Explicit type declarations are supported.                  | —       |
| VD-02 | Automatic type inference through `var` is supported.       | —       |
| VD-03 | Inferred variable types remain fixed.                      | —       |
| VD-04 | Object ownership modifiers must be explicit.               | —       |
| VD-05 | `strong var` is supported.                                 | —       |
| VD-06 | `weak var` is supported.                                   | —       |
| VD-07 | `readonly var` is supported.                               | —       |
| VD-08 | Dynamic typing is prohibited.                              | —       |
| VD-09 | Explicitly typed values support default initialization.    | —       |
| VD-10 | Inferred declarations require an initializer.              | —       |
| VD-11 | Strong local variables require direct object construction. | —       |
| VD-12 | Uninitialized memory access is prohibited.                 | —       |
| VD-13 | Integer literals default to `int64`.                       | —       |
| VD-14 | Floating-point literals default to `float64`.              | —       |
| VD-15 | Null literals require type context.                        | —       |
| VD-16 | Local-variable shadowing within a function is prohibited.  | —       |
| VD-17 | Strong variables cannot be reassigned.                     | —       |
| VD-18 | Literal conversions follow existing numeric rules.         | —       |

### Message 366 — Finalized scope and lifetime rules

[Transcript message 366](Programming%20Memory%20Model.md#366-assistant)

| Rule  | Recorded decision                                           | V1 note |
| ----- | ----------------------------------------------------------- | ------- |
| SC-01 | Lexical block scopes are supported.                         | —       |
| SC-02 | Strong local objects belong to their declaring scope.       | —       |
| SC-03 | Standalone lexical blocks are supported.                    | —       |
| SC-04 | Local cleanup follows reverse initialization order.         | —       |
| SC-05 | Normal scope exit triggers automatic cleanup.               | —       |
| SC-06 | Function returns trigger automatic cleanup.                 | —       |
| SC-07 | Exceptions trigger automatic cleanup.                       | —       |
| SC-08 | Break and continue trigger cleanup of exited scopes.        | —       |
| SC-09 | Task cancellation triggers automatic cleanup.               | —       |
| SC-10 | Cooperative isolate termination triggers automatic cleanup. | —       |
| SC-11 | Coroutine suspension preserves local object lifetimes.      | —       |
| SC-12 | Each loop iteration has its own body scope.                 | —       |
| SC-13 | Explicit destruction of strong local objects is prohibited. | —       |
| SC-14 | Embedded object removal remains supported.                  | —       |
| SC-15 | Explicit external resource closing remains supported.       | —       |
| SC-16 | Scope cleanup is compiler-generated.                        | —       |
| SC-17 | Cleanup must not destroy an object twice.                   | —       |

### Message 368 — Finalized control-flow rules

[Transcript message 368](Programming%20Memory%20Model.md#368-assistant)

| Rule  | Recorded decision                                         | V1 note |
| ----- | --------------------------------------------------------- | ------- |
| CF-01 | `if`, `else if` and `else` are supported.                 | —       |
| CF-02 | Conditions must evaluate to Boolean values.               | —       |
| CF-03 | Implicit Boolean conversions are prohibited.              | —       |
| CF-04 | Traditional `for` loops are supported.                    | —       |
| CF-05 | `while` loops are supported.                              | —       |
| CF-06 | `do while` loops are supported.                           | —       |
| CF-07 | `for in` iteration is supported.                          | —       |
| CF-08 | `break` and `continue` are supported.                     | —       |
| CF-09 | Labeled loops are supported.                              | —       |
| CF-10 | Labels can only target enclosing loops.                   | —       |
| CF-11 | Early returns are supported.                              | —       |
| CF-12 | `goto` is prohibited.                                     | —       |
| CF-13 | Logical operators use short-circuit evaluation.           | —       |
| CF-14 | Ternary expressions are supported.                        | —       |
| CF-15 | All exited scopes are automatically cleaned up.           | —       |
| CF-16 | Compiler-generated scheduler checkpoints are required.    | —       |
| CF-17 | Compiler-generated cancellation checkpoints are required. | —       |
| CF-18 | Checkpoints respect non-suspending execution regions.     | —       |

### Message 370 — Finalized null safety rules

[Transcript message 370](Programming%20Memory%20Model.md#370-assistant)

| Rule  | Recorded decision                                                               | V1 note |
| ----- | ------------------------------------------------------------------------------- | ------- |
| NS-01 | Nullable primitives are supported.                                              | —       |
| NS-02 | Nullable strings are supported.                                                 | —       |
| NS-03 | Nullable structs are supported.                                                 | —       |
| NS-04 | Nullable enums and flags are supported.                                         | —       |
| NS-05 | Nullable distinct types are supported.                                          | —       |
| NS-06 | Weak references are inherently nullable.                                        | —       |
| NS-07 | Nullable strong references are prohibited.                                      | —       |
| NS-08 | Embedded ownership slots may be empty.                                          | —       |
| NS-09 | Nullable unmanaged values use inline storage.                                   | —       |
| NS-10 | Optimized nullable representations are permitted.                               | —       |
| NS-11 | Null-coalescing operator `??` is supported.                                     | —       |
| NS-12 | Null-coalescing assignment `??=` is supported.                                  | —       |
| NS-13 | Expired weak references are treated as null.                                    | —       |
| NS-14 | Chained weak access is supported.                                               | —       |
| NS-15 | Postfix null assertion `!` is prohibited.                                       | —       |
| NS-16 | Throw expressions are supported.                                                | —       |
| NS-17 | Stable nullable local values support non-null promotion.                        | —       |
| NS-18 | Weak-reference lifetime promotion is prohibited.                                | —       |
| NS-19 | Destination revalidation is required after potentially invalidating operations. | —       |
| NS-20 | Compiler-generated temporaries are automatically reclaimed.                     | —       |

### Message 372 — Finalized callable rules

[Transcript message 372](Programming%20Memory%20Model.md#372-assistant)

| Rule  | Recorded decision                                             | V1 note |
| ----- | ------------------------------------------------------------- | ------- |
| FC-01 | Function types are supported.                                 | —       |
| FC-02 | Ordinary function references are value types.                 | —       |
| FC-03 | Ordinary function references require no control block.        | —       |
| FC-04 | Capturing closures are compiler-generated objects.            | —       |
| FC-05 | Strong local closures are supported.                          | —       |
| FC-06 | Embedded closures are supported.                              | —       |
| FC-07 | Weak closure references are supported.                        | —       |
| FC-08 | Bound instance methods capture their receiver weakly.         | —       |
| FC-09 | Bound methods do not extend receiver lifetime.                | —       |
| FC-10 | Effect-constrained callbacks are supported.                   | —       |
| FC-11 | Generic callable signatures are supported.                    | —       |
| FC-12 | Function signature variance is deferred.                      | —       |
| FC-13 | Capturing local variables by reference is prohibited.         | —       |
| FC-14 | Strong object captures are prohibited.                        | —       |
| FC-15 | Returning capturing closure objects is prohibited.            | —       |
| FC-16 | Returning ordinary function references is supported.          | —       |
| FC-17 | Callable objects follow existing ownership and cleanup rules. | —       |

### Message 374 — Finalized event subscription rules

[Transcript message 374](Programming%20Memory%20Model.md#374-assistant)

| Rule  | Recorded decision                                                           | V1 note |
| ----- | --------------------------------------------------------------------------- | ------- |
| EV-01 | Events are supported from V1.                                               | —       |
| EV-02 | Events are standard-library objects with runtime support.                   | —       |
| EV-03 | Events own their subscription records.                                      | —       |
| EV-04 | Managed callbacks are referenced weakly.                                    | —       |
| EV-05 | Callback destruction automatically removes associated subscriptions.        | —       |
| EV-06 | Event destruction automatically removes all its subscriptions.              | —       |
| EV-07 | Manual unsubscription is supported.                                         | —       |
| EV-08 | Callbacks execute in registration order.                                    | —       |
| EV-09 | Event emission is synchronous by default.                                   | —       |
| EV-10 | Asynchronous emission requires explicit tasks.                              | —       |
| EV-11 | Cross-isolate subscriptions are prohibited.                                 | —       |
| EV-12 | Subscriptions cannot transfer ownership.                                    | —       |
| EV-13 | Subscriptions cannot extend subscriber lifetime.                            | —       |
| EV-14 | Subscription bookkeeping is isolate-local.                                  | —       |
| EV-15 | Destroyed callbacks cannot leave permanently retained subscription records. | —       |

### Message 376 — Finalized event execution rules

[Transcript message 376](Programming%20Memory%20Model.md#376-assistant)

| Rule  | Recorded decision                                                   | V1 note |
| ----- | ------------------------------------------------------------------- | ------- |
| EV-16 | Callbacks may unsubscribe themselves.                               | —       |
| EV-17 | Callbacks may remove other subscriptions.                           | —       |
| EV-18 | Removed subscriptions are skipped.                                  | —       |
| EV-19 | New subscriptions are excluded from existing emissions.             | —       |
| EV-20 | Event destruction terminates active emissions.                      | —       |
| EV-21 | Recursive emission is supported.                                    | —       |
| EV-22 | Recursive emission has a configurable depth limit.                  | —       |
| EV-23 | Each emission maintains independent execution state.                | —       |
| EV-24 | Callbacks may suspend in permitted execution contexts.              | —       |
| EV-25 | Event and subscription validity must be rechecked after suspension. | —       |
| EV-26 | Unhandled callback exceptions terminate the current emission.       | —       |
| EV-27 | Callback exceptions propagate to the emitter.                       | —       |
| EV-28 | Emission state is reclaimed on every exit path.                     | —       |
| EV-29 | Full subscription-list copying is not required.                     | —       |
| EV-30 | Active emission does not extend event lifetime.                     | —       |
| EV-31 | Physical reclamation may be deferred for execution safety.          | —       |

### Message 378 — Finalized timer rules

[Transcript message 378](Programming%20Memory%20Model.md#378-assistant)

| Rule  | Recorded decision                                                   | V1 note |
| ----- | ------------------------------------------------------------------- | ------- |
| TM-01 | Timers are supported from V1.                                       | —       |
| TM-02 | Timers follow single-owner object semantics.                        | —       |
| TM-03 | One-shot timers are supported.                                      | —       |
| TM-04 | Repeating timers are supported.                                     | —       |
| TM-05 | Timer destruction automatically cancels future executions.          | —       |
| TM-06 | Fixed-delay scheduling is the default.                              | —       |
| TM-07 | Fixed-rate scheduling skips missed ticks.                           | —       |
| TM-08 | Overlapping invocations of the same timer are prohibited.           | —       |
| TM-09 | Unbounded pending callback queues are prohibited.                   | —       |
| TM-10 | Callbacks execute within the owning isolate.                        | —       |
| TM-11 | Callbacks may suspend.                                              | —       |
| TM-12 | Timer registrations do not extend object lifetimes.                 | —       |
| TM-13 | Managed callback destruction automatically stops associated timers. | —       |
| TM-14 | Explicit stop and restart are supported.                            | —       |
| TM-15 | Stopping a timer is idempotent.                                     | —       |
| TM-16 | Monotonic clocks are required for scheduling.                       | —       |
| TM-17 | Registration generations prevent stale executions.                  | —       |
| TM-18 | Cancelled scheduler registrations are promptly removed.             | —       |
| TM-19 | Dedicated OS threads per timer are not required.                    | —       |
| TM-20 | Physical reclamation may be deferred for execution safety.          | —       |

### Message 380 — Finalized asynchronous I/O rules

[Transcript message 380](Programming%20Memory%20Model.md#380-assistant)

| Rule  | Recorded decision                                                      | V1 note |
| ----- | ---------------------------------------------------------------------- | ------- |
| IO-14 | Asynchronous I/O is supported from V1.                                 | —       |
| IO-15 | I/O operations may automatically suspend the current coroutine.        | —       |
| IO-16 | Waiting for I/O must not block the entire isolate.                     | —       |
| IO-17 | Native operating-system I/O backends are supported.                    | —       |
| IO-18 | Blocking native operations use bounded worker pools where appropriate. | —       |
| IO-19 | Pending I/O operations have configurable limits.                       | —       |
| IO-20 | Native I/O buffers have configurable memory budgets.                   | —       |
| IO-21 | Network buffering must be bounded.                                     | —       |
| IO-22 | Backpressure is required.                                              | —       |
| IO-23 | Native cancellation is requested when supported.                       | —       |
| IO-24 | Cancelled operations cannot resume cancelled coroutines.               | —       |
| IO-25 | Pending native resources are tracked until safely reclaimed.           | —       |
| IO-26 | Suspending I/O is prohibited inside atomic blocks.                     | —       |
| IO-27 | Zero-copy managed I/O is deferred.                                     | —       |

### Message 382 — Finalized coroutine stack rules

[Transcript message 382](Programming%20Memory%20Model.md#382-assistant)

| Rule  | Recorded decision                                                             | V1 note |
| ----- | ----------------------------------------------------------------------------- | ------- |
| CS-01 | Stackful coroutines are required.                                             | —       |
| CS-02 | Each coroutine has an independent execution stack.                            | —       |
| CS-03 | Reserved virtual memory stacks are the default on supported 64-bit platforms. | —       |
| CS-04 | Stack memory is populated on demand where supported.                          | —       |
| CS-05 | Stack addresses remain stable.                                                | —       |
| CS-06 | Stack relocation is deferred.                                                 | —       |
| CS-07 | Segmented stacks are deferred.                                                | —       |
| CS-08 | Guard pages are required where supported.                                     | —       |
| CS-09 | Compiler-generated stack capacity checks are required.                        | —       |
| CS-10 | Maximum stack size is configurable.                                           | —       |
| CS-11 | Stack overflow must be detected.                                              | —       |
| CS-12 | Emergency cleanup stack capacity is required.                                 | —       |
| CS-13 | Completed coroutines automatically release their stacks.                      | —       |
| CS-14 | Cancelled coroutines unwind before stack reclamation.                         | —       |
| CS-15 | A coroutine cannot release its currently executing stack.                     | —       |
| CS-16 | Completed tasks retain results, not execution stacks.                         | —       |
| CS-17 | Fixed-size stack fallback is supported.                                       | —       |
| CS-18 | Total stack memory budgets are required.                                      | —       |

### Message 384 — Finalized coroutine scheduling rules

[Transcript message 384](Programming%20Memory%20Model.md#384-assistant)

| Rule   | Recorded decision                                               | V1 note |
| ------ | --------------------------------------------------------------- | ------- |
| SCH-01 | Each isolate has an independent coroutine scheduler.            | —       |
| SCH-02 | Round-robin scheduling is the default.                          | —       |
| SCH-03 | Ready tasks are maintained in a FIFO queue.                     | —       |
| SCH-04 | Waiting tasks do not compete for execution time.                | —       |
| SCH-05 | Automatic yielding is supported.                                | —       |
| SCH-06 | Explicit `yield()` is supported.                                | —       |
| SCH-07 | Compiler-generated scheduling checkpoints are required.         | —       |
| SCH-08 | Hybrid execution budgets are supported.                         | —       |
| SCH-09 | Unnecessary context switches should be avoided.                 | —       |
| SCH-10 | Arbitrary instruction preemption is prohibited.                 | —       |
| SCH-11 | Task priorities are deferred.                                   | —       |
| SCH-12 | Runnable tasks receive fair scheduling under normal conditions. | —       |
| SCH-13 | Intrusive scheduling queues are recommended.                    | —       |
| SCH-14 | Context switching does not require heap allocation.             | —       |
| SCH-15 | Automatic scheduler cleanup is required.                        | —       |
| SCH-16 | Coroutine switching inside atomic blocks is prohibited.         | —       |
| SCH-17 | Cancellation and termination take priority over scheduling.     | —       |

### Message 386 — Finalized isolate scheduling rules

[Transcript message 386](Programming%20Memory%20Model.md#386-assistant)

| Rule   | Recorded decision                                              | V1 note |
| ------ | -------------------------------------------------------------- | ------- |
| SCH-18 | A bounded worker-thread pool is required.                      | —       |
| SCH-19 | Default worker count is based on available logical processors. | —       |
| SCH-20 | Worker count is configurable.                                  | —       |
| SCH-21 | Multiple isolates may share a worker thread.                   | —       |
| SCH-22 | An isolate executes on at most one thread at a time.           | —       |
| SCH-23 | Isolate migration is permitted at safe scheduling boundaries.  | —       |
| SCH-24 | A global runnable isolate queue is required.                   | —       |
| SCH-25 | Isolates receive bounded execution turns.                      | —       |
| SCH-26 | Each isolate maintains its independent coroutine scheduler.    | —       |
| SCH-27 | Worker handoff requires proper memory synchronization.         | —       |
| SCH-28 | Ordinary object reference bookkeeping remains non-atomic.      | —       |
| SCH-29 | Work stealing is deferred.                                     | —       |
| SCH-30 | CPU affinity controls are deferred.                            | —       |
| SCH-31 | Native thread-affinity requirements must be respected.         | —       |
| SCH-32 | Worker and isolate resources are automatically reclaimed.      | —       |

### Message 388 — Finalized memory allocator rules

[Transcript message 388](Programming%20Memory%20Model.md#388-assistant)

| Rule  | Recorded decision                                                 | V1 note                             |
| ----- | ----------------------------------------------------------------- | ----------------------------------- |
| MA-01 | Each isolate has an independent logical heap.                     | —                                   |
| MA-02 | Allocator state belongs to the isolate.                           | —                                   |
| MA-03 | Ordinary local allocations should not require locks.              | —                                   |
| MA-04 | Size-class memory pools are supported.                            | Deferred optimization. See §§14–15. |
| MA-05 | Dedicated control-block pools are required.                       | Deferred optimization. See §§14–15. |
| MA-06 | Objects and control blocks are independently reclaimed.           | —                                   |
| MA-07 | Large allocations may bypass memory pools.                        | —                                   |
| MA-08 | Internal arena allocation is supported.                           | —                                   |
| MA-09 | Programmer-visible arena ownership is deferred.                   | —                                   |
| MA-10 | Managed object addresses remain stable.                           | —                                   |
| MA-11 | Relocating heap compaction is prohibited.                         | —                                   |
| MA-12 | Completely unused allocator pages must be reclaimable.            | —                                   |
| MA-13 | Allocator caching must be bounded.                                | —                                   |
| MA-14 | Per-isolate memory limits are required.                           | —                                   |
| MA-15 | Process-wide memory limits are required.                          | —                                   |
| MA-16 | Allocation failure must trigger safe cleanup.                     | —                                   |
| MA-17 | Mandatory cleanup cannot depend on additional allocations.        | —                                   |
| MA-18 | All isolate allocator storage is released after safe termination. | —                                   |

### Message 390 — Finalized control-block optimization rules

[Transcript message 390](Programming%20Memory%20Model.md#390-assistant)

| Rule  | Recorded decision                                                         | V1 note |
| ----- | ------------------------------------------------------------------------- | ------- |
| CB-09 | Lazy control-block allocation is supported.                               | —       |
| CB-10 | Ownership metadata is separated from weak-reference metadata.             | —       |
| CB-11 | All weak references to an object share its current control block.         | —       |
| CB-12 | Objects without weak handles do not require a control block.              | —       |
| CB-13 | Unused control blocks are reclaimed when no runtime operation needs them. | —       |
| CB-14 | Object control-block pointers are cleared before block reclamation.       | —       |
| CB-15 | Control-block allocation failure must preserve existing object state.     | —       |
| CB-16 | Compiler-generated weak handles follow normal cleanup rules.              | —       |
| CB-17 | Proven-safe weak-handle elimination is permitted.                         | —       |
| CB-18 | Optimizations must preserve observable object lifetime semantics.         | —       |
| CB-19 | Mandatory cleanup cannot allocate additional control blocks.              | —       |

### Message 392 — Finalized stack allocation rules

[Transcript message 392](Programming%20Memory%20Model.md#392-assistant)

| Rule  | Recorded decision                                                                                | V1 note                             |
| ----- | ------------------------------------------------------------------------------------------------ | ----------------------------------- |
| MA-19 | Automatic stack allocation of class objects is supported.                                        | Deferred optimization. See §§14–15. |
| MA-20 | The compiler determines allocation location.                                                     | —                                   |
| MA-21 | No explicit stack or heap allocation keywords are required.                                      | —                                   |
| MA-22 | Weak references to stack objects are supported.                                                  | —                                   |
| MA-23 | Weak references must be invalidated before stack storage is reused.                              | —                                   |
| MA-24 | Stack objects remain alive across coroutine suspension.                                          | —                                   |
| MA-25 | Stack capacity checks are required.                                                              | —                                   |
| MA-26 | Large objects may fall back to heap allocation.                                                  | —                                   |
| MA-27 | Objects requiring deferred storage reclamation use heap allocation unless proven safe otherwise. | —                                   |
| MA-28 | Allocation location cannot change observable ownership semantics.                                | —                                   |
| MA-29 | Heap allocation is the default when safety cannot be proven.                                     | —                                   |

### Message 394 — Finalized object header rules

[Transcript message 394](Programming%20Memory%20Model.md#394-assistant)

| Rule  | Recorded decision                                          | V1 note |
| ----- | ---------------------------------------------------------- | ------- |
| OH-01 | Compact object headers are supported.                      | —       |
| OH-02 | The target base header size is 16 bytes on 64-bit systems. | —       |
| OH-03 | Runtime type information is required.                      | —       |
| OH-04 | Lazy weak control-block pointers are required.             | —       |
| OH-05 | Universal parent pointers are not required.                | —       |
| OH-06 | Universal sibling pointers are not required.               | —       |
| OH-07 | Compiler-generated ownership tracking is required.         | —       |
| OH-08 | Collections manage their embedded ownership records.       | —       |
| OH-09 | Specialized runtime metadata is supported.                 | —       |
| OH-10 | Partially constructed objects must remain tracked.         | —       |
| OH-11 | Mandatory cleanup cannot require additional allocations.   | —       |
| OH-12 | Exactly-once destruction is required.                      | —       |
| OH-13 | Memory safety takes priority over header size.             | —       |

### Message 396 — Finalized object destruction rules

[Transcript message 396](Programming%20Memory%20Model.md#396-assistant)

| Rule  | Recorded decision                                                | V1 note |
| ----- | ---------------------------------------------------------------- | ------- |
| OD-01 | Two-phase destruction is required.                               | —       |
| OD-02 | Logical invalidation precedes physical reclamation.              | —       |
| OD-03 | All affected descendant weak references must be invalidated.     | —       |
| OD-04 | Ownership-tree traversal must be iterative.                      | —       |
| OD-05 | Unbounded recursive destruction is prohibited.                   | —       |
| OD-06 | Mandatory destruction requires no additional heap allocations.   | —       |
| OD-07 | Child-before-parent reclamation is the default.                  | —       |
| OD-08 | Every object is destroyed exactly once.                          | —       |
| OD-09 | User-defined destructors are prohibited.                         | —       |
| OD-10 | Coroutine switching during destruction is prohibited.            | —       |
| OD-11 | Synchronous destruction is the default.                          | —       |
| OD-12 | Deferred reclamation is permitted when required for safety.      | —       |
| OD-13 | Deferred resources must remain tracked until reclaimed.          | —       |
| OD-14 | Incremental destruction is deferred.                             | —       |
| OD-15 | Destruction metadata takes priority over compact object headers. | —       |

### Message 398 — Finalized memory verification rules

[Transcript message 398](Programming%20Memory%20Model.md#398-assistant)

| Rule  | Recorded decision                                             | V1 note |
| ----- | ------------------------------------------------------------- | ------- |
| MV-01 | Built-in memory statistics are required.                      | —       |
| MV-02 | Per-isolate memory statistics are required.                   | —       |
| MV-03 | Debug allocation tracking is required.                        | —       |
| MV-04 | Allocation stack traces are supported.                        | —       |
| MV-05 | Debug ownership-tree validation is required.                  | —       |
| MV-06 | Debug weak-count validation is required.                      | —       |
| MV-07 | Memory poisoning is supported.                                | —       |
| MV-08 | Memory snapshots are supported.                               | —       |
| MV-09 | Automated leak assertions are supported.                      | —       |
| MV-10 | Allocation failure injection is required for runtime testing. | —       |
| MV-11 | Randomized ownership testing is required.                     | —       |
| MV-12 | Native memory sanitizer testing is required where supported.  | —       |
| MV-13 | Debug shutdown leak reporting is required.                    | —       |
| MV-14 | Release-mode memory safety is mandatory.                      | —       |
| MV-15 | Essential safety checks cannot be disabled.                   | —       |
| MV-16 | Compiler-proven redundant checks may be eliminated.           | —       |

### Message 400 — Finalized FFI rules

[Transcript message 400](Programming%20Memory%20Model.md#400-assistant)

| Rule   | Recorded decision                                                      | V1 note |
| ------ | ---------------------------------------------------------------------- | ------- |
| FFI-01 | C ABI interoperability is required.                                    | —       |
| FFI-02 | Static and dynamic native linking are supported.                       | —       |
| FFI-03 | C-compatible structs are supported.                                    | —       |
| FFI-04 | Platform-specific C primitive types are supported.                     | —       |
| FFI-05 | Unverified native operations require explicit unsafe boundaries.       | —       |
| FFI-06 | Native pointers are supported.                                         | —       |
| FFI-07 | Automatic native resource ownership is required.                       | —       |
| FFI-08 | Direct exposure of managed class objects is prohibited.                | —       |
| FFI-09 | Native pointers cannot become managed references.                      | —       |
| FFI-10 | Blocking native operations use bounded worker pools where appropriate. | —       |
| FFI-11 | Native thread affinity must be respected.                              | —       |
| FFI-12 | Native workers cannot directly access managed heaps.                   | —       |
| FFI-13 | Asynchronous callback adapters are supported.                          | —       |
| FFI-14 | Synchronous native callbacks are deferred.                             | —       |
| FFI-15 | Automatic C header binding generation is deferred.                     | —       |
| FFI-16 | Direct C++ ABI interoperability is deferred.                           | —       |
| FFI-17 | Native resource diagnostics are supported.                             | —       |
