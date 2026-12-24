# Memory Management — Strong, Weak, and Embedded

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../guides/installation.md); current language rules start at the [language specification](../language/specification.md). Paths or commands below are historical.

This overview predates the approved class static strong root exception. Use the [ownership guide](../language/ownership.md) for current design; the text below is retained for context.

## 1. Fundamental ownership model

The language uses single ownership and deterministic memory management. Every managed class object has exactly one owner. There is no tracing garbage collector, ARC-based object ownership, ownership transfer, or need for ownership-cycle detection.

- **Strong creates roots:** function-local ownership only.
- **Weak creates relationships:** non-owning references that never extend object lifetime.
- **Embedded creates branches:** exclusive ownership of newly constructed children, without ownership transfer.

These rules apply universally, including classes, generic types and collections. The compiler backend remains Tiny C Compiler (TCC); these are language-level rules, independent of the backend.

## 2. Strong — Function-local ownership

```dart
void main() {
    strong Person person = new Person();
    person.name = "David";
}
```

The declaring scope exclusively owns the newly constructed object. When that scope exits, the object is automatically destroyed, including on exceptions and cancellation. Suspension preserves the scope and its owned objects.

```text
Function scope
  └── strong Person
        └── Person object
```

### Rules

- Strong pointers can only be declared as function-local variables.
- A strong pointer directly constructs a new object.
- Strong pointers cannot be copied, reassigned, moved or transferred.
- Strong pointers cannot be class properties, collection elements, parameters, return values, static variables or global variables.
- The compiler generates deterministic cleanup on every scope exit.

### Invalid examples

```dart
class Company {
    strong Person employee; // INVALID
}

void main() {
    strong Person a = new Person();
    strong Person b = a; // INVALID: second owner
}

Person createPerson() {
    strong Person person = new Person();
    return person; // INVALID: object reference return
}

Map<int, strong Person> people; // INVALID
```

Function scopes have predictable lifetimes. Restricting strong ownership to them prevents arbitrary owning relationships between existing objects. A strong pointer establishes the root of an ownership tree.

## 3. Weak — Non-owning object references

```dart
void main() {
    strong Person person = new Person();
    weak Person reference = person;
    reference?.name = "David";
}
```

A weak pointer references an existing object without owning it or preventing its destruction.

### Automatic invalidation

```dart
void main() {
    weak Person reference;
    {
        strong Person person = new Person();
        reference = person;
        reference?.name = "David";
    }
    // Person has been destroyed.
    reference?.name = "John"; // Safely skipped
}
```

After the inner scope exits, the weak reference behaves as null. It cannot access destroyed object memory.

### Rules

- Weak pointers never own objects or extend their lifetime.
- They can be copied and reassigned; multiple weak references may target the same object.
- They may be function-local variables, class properties, parameters and supported collection elements.
- They automatically expire when their target is destroyed.
- Weak access requires `?.`, even after a null check.
- Weak pointers cannot be promoted into strong pointers.
- Object references cannot be returned under the current design.
- Weak access must be revalidated after operations that may invalidate its target.

### Circular weak references

```dart
class Person {
    weak Person friend;
}

void main() {
    strong Person a = new Person();
    strong Person b = new Person();
    a.friend = b;
    b.friend = a;
}
```

```text
Function scope
  ├── owns A ──weak──► B
  └── owns B ──weak──► A
```

A and B reference each other, but neither owns the other. Both are destroyed when the function exits. Circular weak references do not cause circular ownership leaks.

### Internal implementation

Weak references use a runtime control block that records whether the target is alive. The runtime invalidates it before reclaiming object storage. The block is reclaimed when no weak references or runtime operations need it. Internal weak-reference counting manages metadata only; it never determines the lifetime of the object itself. A weak pointer establishes a relationship, not ownership.

## 4. Embedded — Parent-owned objects

```dart
class Address {
    string street;
    string city;
}

class Person {
    string name;
    embed Address address;
}
```

An embedded object is newly constructed directly inside its intended owner's embedded slot. Its lifetime is bounded by its parent's lifetime, and it may be destroyed earlier by removal or replacement.

```text
Function scope
  └── strong Person
        └── embed Address
```

### Dynamic embedding

Embedding is not necessarily inline storage like a C struct. Embedded class objects can be dynamically allocated, created, replaced or removed during the parent's lifetime.

```dart
class Company {
    embed List<embed Employee> employees;
}
```

```text
Company
  └── Employees List
        ├── Employee A
        ├── Employee B
        └── Employee C
```

Removing Employee B destroys B. Destroying the Company destroys the List and all remaining employees.

### Rules

- Every embedded object has exactly one parent owner.
- It must be newly constructed directly inside that owner.
- Existing objects cannot be adopted as embedded objects.
- Embedded objects cannot be transferred or have multiple owners.
- Removal destroys the embedded object.
- Replacement destroys the previous object after successful construction of its replacement, subject to the owner's continued validity.
- Parent destruction automatically destroys all embedded descendants.
- External objects can reference embedded objects through weak pointers.

### The most important restriction: never embed an existing object

```dart
class Person {
    embed Person child;
}

void main() {
    strong Person a = new Person();
    strong Person b = new Person();
    a.child = b; // INVALID
}
```

B already has an owner. Giving A ownership of B would violate single ownership. Even transferring ownership from the function to A is prohibited. A new child must instead be constructed directly inside A's embedded slot.

### Why embedding cannot create ownership cycles

```dart
class Node {
    weak Node parent;
    embed List<embed Node> children;
}
```

```text
Root
  ├── embed Child A
  │     ├── embed Child C
  │     └── embed Child D
  └── embed Child B
```

For Child C to create an ownership cycle, it would need to embed Root. Root already exists, so that operation is prohibited. Child C may hold a weak reference to Root, but that does not establish ownership. An embedded object establishes a branch of an ownership tree.

## 5. Comparison

| Characteristic | Strong | Weak | Embedded |
|---|---|---|---|
| Owns an object | Yes | No | Yes |
| Determines object lifetime | Yes | No | Yes |
| Function-local declaration | Yes | Yes | No |
| Class object property | No | Yes | Yes |
| Collection element | No | Yes | Yes, where supported |
| Function parameter | No | Yes | No |
| Function return value | No | No | No |
| References an existing object | No | Yes | No |
| Constructs a new owned object | Yes | No | Yes |
| Can be copied | No | Yes | No |
| Can be reassigned | No | Yes | Replacement by fresh construction only |
| Ownership transfer | No | Not applicable | No |
| Automatic object destruction | Yes | No | Yes |
| Automatic weak invalidation | On destruction of target | Yes | On destruction of target |
| Circular ownership leaks | Prevented | Prevented | Prevented |

## 6. Collections follow the same rules

Collections do not introduce another ownership mechanism. A collection object may itself be strong only inside a function, or weak or embedded in a class. It may never contain strong object pointers.

```dart
List<int>              // Values
List<weak Person>      // Non-owning references
List<embed Person>     // Owned objects
List<strong Person>    // INVALID

Map<int, int>              // Values
Map<int, weak Person>      // Non-owning references
Map<int, embed Person>     // Owned objects
Map<int, strong Person>    // INVALID

Set<int>              // Values
Set<weak Person>      // Proposed
Set<embed Person>     // Proposed
Set<strong Person>    // INVALID
```

Weak and embedded Set elements remain proposed extensions requiring approval of identity and hashing semantics. Object keys in dictionaries are not part of the V1 design. For all embedded collections, insertion must construct a new object directly inside the collection; adopting an existing object is prohibited.

Expired weak entries can retain collection storage and weak control blocks until removed. Existing `removeExpired()` cleanup can address this where supported. This is memory retention, not an ownership cycle.

## 7. Complete ownership architecture example

```dart
class Employee {
    string name;
    weak Company company;
    embed Address address;
}

class Company {
    string name;
    embed Map<int, embed Employee> employees;
    weak Employee manager;
}

void main() {
    strong Company company = new Company();
}
```

After employees and addresses have been constructed, the ownership tree could look like this:

```text
Function main()
  └── strong Company
        ├── embed Map
        │     ├── embed Employee A
        │     │     ├── embed Address A
        │     │     └── weak Company
        │     └── embed Employee B
        │           ├── embed Address B
        │           └── weak Company
        └── weak Manager ──► Employee A
```

When `main()` exits:

1. The Company and its entire ownership tree are logically invalidated.
2. Weak references to affected objects expire.
3. Embedded addresses and employees are reclaimed.
4. The Map is reclaimed.
5. The Company is reclaimed.
6. Unused weak control blocks are reclaimed.

Physical reclamation may be deferred where required for active native operations or execution safety. Mandatory cleanup is iterative, allocation-free and exactly once. No garbage collector needs to search for unreachable objects.

## 8. Why circular ownership memory leaks are impossible under these rules

| Invariant | Guarantee |
|---|---|
| Single ownership | Every managed object has exactly one owner. |
| Function-local strong ownership | Every user-managed ownership tree originates from a function scope. |
| Construction-only embedding | Ownership relationships can only be established with newly constructed objects. |
| Non-owning weak references | References between existing objects never establish ownership. |

Every embedded ownership edge points from an existing owner to a newly constructed child. No edge can be added to an existing object, and ownership cannot be copied, transferred or redirected. Consequently the ownership graph remains a forest of trees, not an arbitrary graph of owning references. Weak references may form arbitrary graphs, including cycles, without affecting destruction.

This is a structural guarantee, assuming correct compiler and runtime enforcement, rather than a runtime cycle-detection algorithm.

## 9. What this architecture cannot prevent

| Memory problem | Prevented by design? |
|---|---|
| Circular ownership leaks | Yes |
| Forgotten managed object deallocation | Yes |
| Dangling managed weak references | Yes |
| Multiple owners of the same object | Yes |
| Ownership transfer errors | Yes |
| Unnecessary retention of embedded objects | No |
| Accumulation of expired weak collection entries | No |
| Compiler or runtime implementation bugs | No |
| Memory leaks inside external C libraries | No |

Continuously adding embedded objects to a List without removing them increases memory consumption. Those objects are still legitimately owned. Actual memory safety and leak freedom require correct implementation and testing; the architecture alone does not prove implementation correctness.

## 10. Final design principle

> **Strong creates an ownership root.** Only function-local variables can establish strong ownership. The object is automatically destroyed when its declaring scope ends.

> **Weak creates a relationship.** A weak pointer references an existing object without owning it, extending its lifetime or preventing its destruction.

> **Embedded creates an ownership branch.** An embedded object is newly constructed directly inside its parent owner and is automatically destroyed when removed or when its parent is destroyed.

| Keyword | Meaning |
|---|---|
| `strong` | I created this object, and my function scope owns it. |
| `weak` | I know this object, but I do not own it. |
| `embed` | I created this child object, and my object owns it. |

**Strong creates roots. Embedded creates branches. Weak connects objects without owning them.**

These three mechanisms are sufficient for managed object ownership without garbage collection, ARC object ownership, ownership transfer or a general-purpose borrow checker. No new ownership mechanism or syntax is introduced by this document. Code examples illustrate the design and are not tested implementations.
