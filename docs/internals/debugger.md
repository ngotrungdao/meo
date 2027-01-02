# Debugger architecture

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Consume compiler layouts for records, weak handles and embedded children. Never invent default payloads or execute a guarded expression to populate a watch. The earlier examples below describe the Phase 47 baseline.

The driver owns Debug Adapter Protocol requests. The compiler owns
source locations and debug metadata. The host owns process control. For
user setup see [debugging](../tooling/debugging.md).

| Concern | Implementation |
| --- | --- |
| Source locations and debug information | [Compiler debug code](../../compiler/src/debug) and [C generation](../../compiler/src/codegen/c) |
| Adapter requests, frames, locals and stepping | [Debug driver](../../driver/debug) |
| Host process and pipe handling | [Host adapters](../../driver/host) |
| Editor launch and configuration | [VS Code integration](../../editors/vscode) |

Reuse package discovery, locking, compilation and atomic publication for
debug builds. Preserve source-level expressions and the first user
diagnostic. Avoid exposing generated temporary names as application state.
Inspect weak references without extending target lifetime.

Scalar storage and presentation share the private
[debug scalar vocabulary](../../compiler/src/debug/scalar_facts.h).
Compiler metadata uses resolved types; the driver projects those facts within
its bounded read-only capabilities. Both `NativePtr` and `NativeConstPtr` use
the canonical native-pointer predicate and carry the native ownership role.
Ordinary Variables displays them as `<unavailable>`; this grants no pointer
dereference or Watch evaluation capability. Source-map format, corruption
checks, target-derived offsets and stop-epoch invalidation retain their owners.

## Runtime observations

A source debugger may take a read-only sample at entry to an existing
mapped statement. A native debugger stop freezes execution. It does not
park a coroutine, run a scheduler turn, deliver cancellation, release an
atomic region or advance a `finally` block. Continue and detach leave the
next language operation and cleanup order unchanged. Wall time and external
deadlines may still advance while the debugger is stopped.

Each isolate publishes only its own logical task state. A parent may report
a child through its existing proxy. It cannot inspect the child's stack.
Observation must not retain a managed root, promote a weak reference, invoke
user code or introduce a suspension point. The last mapped statement can
precede an internal poll. The mapping describes the last statement entered.
The debugger may read a live local from a parked frame only while it can
establish that the frame, binding and storage are still valid. In particular,
a weak target can expire while its task is parked. Revalidate it in the owning
isolate at each stop. An old address cannot establish identity.
A pause-local reference expires on resume or detach. Completion
and cancellation remove access to suspended locals. This live view is
independent of the await history copied into an exception.

See [task inspection](../tooling/debugging.md)
for the opt-in view and its limits.

## Semantic constraints

The debugger must preserve the language contract:

- Debug and release builds have identical arithmetic and floating-point
  semantics. Debugging may change optimization/debug metadata, not observable
  language behavior.
- Debugger inspection is read-only. It must not promote a weak reference,
  create an owner, release a resource, call a destructor or keep an object
  alive after continuing.
- Expression evaluation that can call user code is out of the first scope
  because it can allocate, throw, mutate or violate ownership rules.
- Runtime/manual memory and native interoperability remain unsafe boundaries.
  Their failures are not made memory-safe by a debugger.
- Compiler state stays invocation-local; debug maps and DAP sessions must not
  become persistent global compiler state.

## Regression coverage

- [Ownership inspection tests](../../tests/tooling/debugger/debug_ownership_tests.py)

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
