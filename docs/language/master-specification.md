# Programming Language Design — V1 (corrected master specification)

> **Status:** current · **Authority:** normative language design · **Owner:** language design

Code fragments that call `print` assume `import std.console { print };` at the top of the file.

**Design baseline** — 2026-12-08, consolidated in 7.9.1.
Section 0 records the foundational decisions. The [V1 guide](specification.md)
maps each topic to approved rules, implemented spelling, evidence and remaining
reviews. This document describes intent. Implementation status and safety
evidence are tracked separately.

## 0. The foundational decisions — read these first

These are non-negotiable V1 requirements. They take precedence over any conflicting historical proposal or generated implementation suggestion.

| Decision | Required design |
|---|---|
| Compiler backend | **Clang/LLVM**. Translate the source language into C, then compile/link with the target toolchain. |
| Generated code | Portable C99 where practical; use the runtime for checked operations and platform-specific functionality. |
| Development and release | Use Clang/LLVM for development and production; target SDK and linker requirements remain platform-specific. |
| Strong pointers | Function-local declarations and **class static strong properties only** may hold strong pointers. Each root has one permanent owner, tied respectively to its lexical scope or isolate lifetime. |
| Instance object properties | **Weak or embedded only.** Instance objects cannot hold strong class-object references. Primitive and other allowed value properties are ordinary values, not pointers. |
| Class static object properties | A static strong property is an isolate-owned root, initialized from a fresh constructor and destroyed at isolate shutdown. Static roots cannot be reassigned, transferred, or declared as top-level globals. |
| Embedded objects | Owned directly by a parent, created in place under that parent, exposed only through weak references; never transferred. |
| Weak pointers | Do not own, extend lifetime, or upgrade to strong. Automatically behave as null when the target dies; access via `?.`. |
| Memory management | Deterministic single-owner lifetime and embedded ownership trees. No tracing GC, ARC object ownership, manual managed deallocation, or managed-object ownership transfer. Explicit `new Class.copy(source)` may create a fresh independently owned copy of an eligible plain-data class without transferring the source owner. |
| Concurrency | Isolates from day one, no shared mutable managed heap; stackful coroutines inside isolates. |
| Language design policy | Solve problems with existing mechanisms first. Do not overengineer; ask the designer before adding a mechanism or syntax. |

### 0.1 Original design history and precedence

- March/September discussions established exactly one owning strong pointer, non-owning weak pointers, automatic destruction at scope exit, and liveness metadata surviving only as necessary for weak pointers.
- December 2–3 discussions originally selected translating to C and compiling/running with Tiny C Compiler. The later explicit approval to replace TCC supersedes that backend choice; Clang/LLVM is the current compiler backend. Earlier exploration included arenas, ARC, ORC and tracing GC; these are not the final object ownership model.
- December 5 discussions established function-owned roots, weak class object properties, and parent-owned embedded properties. The designer explicitly stated “only function can create strong pointers, class properties can only by weak pointers” and subsequently clarified that embedded properties may be weakly referenced but cannot be transferred. Dynamic embedding unified parent-owned object collections with the ownership tree.
- Later discussions refined automatic cleanup, control blocks, closures, isolates, tasks, type system, native interoperability, and runtime verification. Those refinements must preserve the original model.
- December 8 correction reiterated TCC, function-owned roots, and weak + embedded instance properties. Later directions superseded the backend choice and added one narrow exception: class static strong properties may be isolate-owned roots, but top-level strong globals remain prohibited. This approval supersedes the earlier prohibition on static strong roots without changing instance-property or ownership-transfer rules.

If any other historical rule conflicts with this section, this section wins; do not silently invent a new mechanism to resolve a conflict.

## 1. Philosophy and engineering guidelines

- Simple, safe, native-compiled, statically typed language with deterministic memory management and Dart-like syntax.
- Prevent lost ownership, ownership cycles, dangling managed references and cleanup omissions by construction. No tracing GC or reference-counted object ownership. Weak metadata may use reference counts.
- Use existing mechanisms first, then runtime implementation or standard library. Do not overengineer V1. Defer nonessential optimizations and benchmark before optimizing.
- Obtain explicit designer approval before introducing any new language mechanism, keyword, syntax or ownership rule. Internal engineering decisions may be made independently.
- Safety and deterministic cleanup outrank performance; performance remains a primary goal. Release builds retain essential safety checks; proven redundant checks may be removed.
- Do not prohibit a useful capability solely because it needs careful design when it can preserve ownership and cleanup guarantees. Object-identity map keys and set elements are planned for investigation rather than permanently prohibited.
- No claim of absolute leak freedom: legitimate retained objects, weak metadata, runtime defects and arbitrary native code remain possible sources of memory consumption or leaks.

## 2. Initial language design and syntax

The language is a statically typed, Dart-like, native-compiled language that translates to C and uses Clang/LLVM. It combines function-scoped single ownership, dynamic embedding, weak object references, [values and classes](types.md#5-values-and-type-system), isolates and stackful coroutines. Ordinary functions can suspend without async coloring. Explicit async blocks launch tasks. No user destructors or managed-object ownership transfer.

A [native resource transfer](syntax.md#explicit-resource-transfers) requires
an explicit `unsafe` block and changes the slot responsible for releasing
a handle. It cannot move an ordinary
managed object, promote a weak reference or reparent an embedded child.
Standard packages [construct native handles in their intended owner](syntax.md#direct-resource-field-construction).
An independent field may supply its handle to a [scoped native worker](async-runtime.md#package-operations-789).
The field retains ownership through the wait.

```meo
import std.console { print };
class Person {
    int64 v_age;
    Person w_friend;
}

void update(Person w_person) {
    w_person?.v_age = 34;
}

void main() {
    Person s_person = new Person();
    Person w_ref = s_person;
    update(w_ref);
    print(w_ref?.v_age ?? 0);
}
```

```meo
class Node {
    List<embed Node> e_children;
    Node w_parent;
}

class Point {
    float32 v_x;
    float32 v_y;
}

void runTask() {
    Task<int64> s_task = async {
        return 30;
    };
    int64 v_result = await s_task;
}
```

These examples illustrate [current binding syntax](syntax.md#ownership-and-visibility-prefixes).
The `embed` modifier inside a collection type describes its elements.
It does not replace the field prefix. See the
[scope fixture](../../tests/fixtures/strong_scope_cleanup.meo) for executable coverage.

## 3. Ownership and lifetime

See [3. Ownership and lifetime](ownership.md#3-ownership-and-lifetime).

### 3.1 Ownership examples and illegal cases

See [3.1 Ownership examples and illegal cases](ownership.md#31-ownership-examples-and-illegal-cases).

### 3.2 Weak access and revalidation

See [3.2 Weak access and revalidation](ownership.md#32-weak-access-and-revalidation).

## 4. Construction, destruction and weak metadata

See [4. Construction, destruction and weak metadata](ownership.md#4-construction-destruction-and-weak-metadata).

### Construction (CD)

See [Construction (CD)](ownership.md#construction-cd).

### Destruction (OD)

See [Destruction (OD)](ownership.md#destruction-od).

### Weak control blocks (CB)

See [Weak control blocks (CB)](ownership.md#weak-control-blocks-cb).

## 5. Values and type system

See [5. Values and type system](types.md#5-values-and-type-system).

## 6. Strings and collections

See [6. Strings and collections](collections.md#6-strings-and-collections).

### Strings

See [Strings](collections.md#strings).

### Collections

See [Collections](collections.md#collections).

## 7. Functions, closures and control flow

See [7. Functions, closures and control flow](functions-and-closures.md#7-functions-closures-and-control-flow).

## 8. OOP, modules and generics

See [8. OOP, modules and generics](classes-and-modules.md#8-oop-modules-and-generics).

## 9. Exceptions and cleanup

See [9. Exceptions and cleanup](functions-and-closures.md#9-exceptions-and-cleanup).

### Implemented exception subset

See [Implemented exception subset](functions-and-closures.md#implemented-exception-subset).

## 10. Coroutines, tasks and atomic blocks

See [10. Coroutines, tasks and atomic blocks](concurrency.md#10-coroutines-tasks-and-atomic-blocks).

## 11. Isolates and communication

See [11. Isolates and communication](concurrency.md#11-isolates-and-communication).

## 12. Static state, events, timers and I/O

See [12. Static state, events, timers and I/O](io-and-native.md#12-static-state-events-timers-and-io).

## 13. Native interoperability (FFI)

See [13. Native interoperability (FFI)](io-and-native.md#13-native-interoperability-ffi).

## 14. Runtime memory and verification

See [14. Runtime memory and verification](../architecture/runtime.md#14-runtime-memory-and-verification).

## 15. Compiler, runtime and tooling decisions

See [15. Compiler, runtime and tooling decisions](../architecture/compiler.md#15-compiler-runtime-and-tooling-decisions).

### 15.1 Current compiler backend: Clang/LLVM

See [15.1 Current compiler backend: Clang/LLVM](../architecture/compiler.md#151-current-compiler-backend-clangllvm).

### 15.2 Runtime and developer tools

See [15.2 Runtime and developer tools](../architecture/compiler.md#152-runtime-and-developer-tools).

## 16. Implementation roadmap

See [16. Implementation roadmap](../history/legacy-roadmap.md#16-implementation-roadmap).

## 17. Open issues and approval gates

See [17. Open issues and approval gates](../history/legacy-roadmap.md#17-open-issues-and-approval-gates).

## 18. Historical decision register and supersession notes

This register maps the available numbered design-rule families to the substantive sections above. It is a coverage index, not an assertion that every individual historical identifier was recovered verbatim. The latest explicit user requirements take precedence.

| Family | Coverage in this specification |
|---|---|
| CD-01–57, OD-01–15 | Construction, partial initialization, automatic destruction, iterative allocation-free teardown, inheritance cleanup (§4) |
| CB-01–19 | Weak handles, temporary counts, lazy metadata and reclaim (§4) |
| CL-01–10, FC-01–17 | Closures, captures, callable values (§7) |
| TK-01–10, TC-01–15, TR-01–08 | Task ownership, cancellation, return restrictions (§3, §10) |
| AT-01–35 | Atomic blocks, cancellation priority, isolate-local scope (§10) |
| IC-01–14, CH-01–83 | Inter-isolate snapshots, bounded channels, endpoints, send/receive commit, FIFO (§11) |
| IS-01–99 | Isolate ownership, lifecycle, captures, failures, shutdown and resource limits (§11) |
| ST-01–61 | Lazy static values and weak references, init failure, cleanup (§12); static strong rules superseded |
| PT-01–70, NS-01–20 | Primitive and nullable value types, checked arithmetic and weak access (§5) |
| SR-01–64 | UTF-8 strings and StringBuilder (§6) |
| CO-01–203 | Arrays, lists, maps, sets, binary buffers, iteration and embedded elements (§6) |
| IO-01–27, RS-01–15 | Async I/O and native resource lifetime (§12–13) |
| EX-01–116 | Exceptions, finally, task errors, OOM and catch restrictions (§9) |
| SV-01–95, EI-01–24 | Historical struct proposals and effect contracts (§5, §8) |
| EN-01–37, FL-01–21, TY-01–16 | Enums, flags, aliases and distinct types (§5) |
| OOP-01–28, AC-01–13, MD-01–24, PR-01–17 | Classes, interfaces, visibility, modules and properties (§8) |
| GN-01–44, RT-01–30 | Generics, type tests and casts (§8) |
| FN-01–34, OP-01–19, CT-01–21 | Functions, overloads, operators and compile-time computation (§7–8) |
| PM-01–18, VD-01–18, SC-01–17, CF-01–18 | Patterns, declarations, lexical scopes and control flow (§7) |
| EV-01–31, TM-01–20 | Events and timers (§12) |
| CS-01–18, SCH-01–32 | Stackful coroutines, stacks, scheduling and migration (§10) |
| MA-01–29, OH-01–13 | Isolate allocators, stack optimization and object header goals (§14) |
| MV-01–16 | Memory statistics, debug validation, leak testing and release safety (§14) |
| FFI-01–17 | C ABI, unsafe boundary and native resources (§13) |

### Rejected or superseded alternatives

| Earlier idea | Active V1 decision |
|---|---|
| Earlier TCC backend decision | Clang/LLVM with C generation for development and release |
| Mandatory C++/LLVM runtime toolchain | Small native runtime behind C-compatible interfaces; initial compiler direction C |
| ARC, ORC, tracing GC or BDWGC object management | Single logical ownership and deterministic cleanup; weak metadata counts only |
| Unrestricted global roots | Function-local roots and approved isolate-local class static roots only |
| Strong managed-object parameters/returns, moves, adoption or reparenting | Weak object parameters and returns, permanent ownership. See the [native handle and adapter exceptions](ownership.md#ownership-compliance-audit) |
| User-visible arena ownership or general-purpose borrowing | Function roots and dynamic embedding; internal allocator optimizations allowed, new mechanisms require approval |
| Strong instance properties | Weak or embedded object properties, plus ordinary values |
| Ordinary struct declarations and inferred receiver mutation | [Classes, explicit copies and caller-owned results](../guides/class-migration.md) for application data. Records require a channel, C export or ordered reply text row. Header-backed C types remain separate. |
| Always allocate a weak control block or retain until object dies | Lazy block and reclaim when no weak handles/runtime need remain |
| Recursive mandatory destruction | Allocation-free iterative destruction |
| User-defined destructors | Generated runtime cleanup only; restricted trusted native cleanup contracts |
| Shared mutable heap, detached tasks/isolates | Isolate-private heap, owned tasks and child isolates |
| Add syntax to simplify compiler implementation | Reuse existing mechanisms; consult the designer first |

## 19. Implementation-agent acceptance checklist

Before adding any feature or submitting a change, confirm:

- [ ] The source-to-C-to-Clang/LLVM pipeline is preserved in development and release.
- [ ] Strong declarations are function-local except for approved class static roots; no top-level strong globals, strong instance fields or ordinary strong managed parameters or returns. Check [native adapters](ownership.md#ownership-compliance-audit) separately. Static roots are fresh, permanent, isolate-local, and cleaned up at shutdown.
- [ ] Instance object properties are weak or embedded. Embedded managed objects are never transferred or exposed as owning pointers.
- [ ] Every allocation has a known owner/cleanup path, including allocation failure, exception, cancellation and isolate shutdown.
- [ ] Weak references never prolong the lifetime of objects and are revalidated after potentially invalidating operations.
- [ ] Mandatory cleanup cannot allocate or be interrupted, and native deferred reclamation is tracked.
- [ ] No new language mechanism, keyword, syntax or ownership rule has been introduced without explicit designer approval.
- [ ] Use the simplest working internal solution; defer unnecessary features and optimizations.
- [ ] Release safety checks are preserved unless proven redundant.
- [ ] Tests cover cleanup, lifetime, failure paths and memory accounting; no unsupported claim of leak freedom.

The central design principle remains: **functions own root objects; embedded properties own children; weak pointers connect objects; Clang/LLVM compiles the generated C.**
