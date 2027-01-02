# Principles and rule precedence

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Prefer fewer rules over fewer keystrokes. Distinguish data, non-owning observation and operation outcomes. Never invent a default or an owner. The earlier examples below describe the Phase 47 baseline.

## Which rule governs?

1. Start with the foundational decisions below and later explicit approvals.
   Apply exceptions only within their approved scope.
2. Use the [language index](README.md) to find the topic that defines a rule
   and its syntax. Use [type capabilities](type-capabilities.md) for allowed
   combinations. Examples cannot authorize an additional owner or conversion.
3. Check implementation claims against compiler, runtime and tests. For a
   discrepancy, record the smallest reproducer, expected and observed behavior
   and the relevant approval before changing either side.
4. Consult [status](../status.md) for current limits and the
   [roadmap](../roadmap.md) for proposals. Proposals carry no language authority.

## Foundational decisions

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

---

[Language reference](README.md) · [Documentation index](../README.md)
