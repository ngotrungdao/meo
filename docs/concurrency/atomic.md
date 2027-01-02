# Atomic blocks and effect restrictions

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — A fallback remains subject to suspension and unsafe checks even if it is rarely reached. The earlier examples below describe the Phase 47 baseline.

## Virtual dispatch

A non-yielding base implementation can have an override that yields.
An ordinary call outside restricted contexts may reach that override.
Inside `atomic`, even `baseView?.work()` fails analysis if a possible target
suspends or its effects are unknown. The base body alone cannot establish
safety. Compare the [paired dispatch tests](../../tests/language/semantic_rules.json)
and [class rules](../language/classes.md).

## Using atomic blocks

An `atomic` block prevents the current isolate from switching tasks, even
inside a helper or a loop. Other isolates can still run. For example, a
task in the same isolate cannot run between these two updates.

```meo
atomic {
    account.balance = account.balance - amount;
    account.countValue = account.countValue + 1;
}
```

Blocks nest. Return, break, continue, exceptions and cancellation restore
the previous depth. Changes already made remain visible after an exception.
Cancellation and termination checkpoints stay active. A new `async` task
waits for a scheduling opportunity after the outermost block. If its owner
leaves scope first, it can be cancelled before it starts. The
[nested exit example](../../tests/memory/ownership/runtime/phase31_atomic.meo) checks both
lifetimes and counts native releases after each exit.

The compiler checks direct and indirect calls using the same target analysis
as cleanup. Both forbid suspension. An atomic block also forbids isolate
creation and calls to native functions without `atomic_safe`. Use `trySend` and
`tryReceive` for nonblocking channel operations. Other isolates can observe
each operation separately. Runtime checks guard suspension paths. In task
builds with runtime validation, an outermost block that exceeds one second
of C `clock()` time produces a warning. There is no time limit.

Native functions require an explicit unsafe promise on each declaration.

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" atomic_safe int64 atomic_increment(int64 valueData);
void main() {
    atomic {
        unsafe { print(atomic_increment(41)); }
    }
}
```

The author promises that the native implementation can execute without
suspending or switching tasks, including through callbacks. The compiler
cannot verify the C implementation. The promise also applies to native
release functions that can run as part of cleanup in the block.

The compiler checks explicit close, replacement, removal, clearing and
scope exit. It follows inherited and embedded owners, including elements
owned by lists and maps. An embedded slot can hold a subclass, so the
check includes possible subclass releases even when the slot could be
empty. A directly constructed local uses its actual construction type. Reading `isOpen()` directly or through a
borrow and removing a weak reference do not invoke a release. Native
callback registration and retirement each need their own promise inside
an atomic block. A closure, task or isolate body needs its own `unsafe`
block for external calls, even when created inside one.

An `atomic_safe` promise does not extend [weak lifetimes](../memory/ownership.md#ownership-and-lifetime) or remove the [unsafe boundary](../memory/unsafe.md). Keep calls short. Blocking C code can stall the worker, and an atomic block offers
no protection against synchronous reentry.

---

[Concurrency](README.md) · [Documentation index](../README.md)
