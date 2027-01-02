# Static state and initialization

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Require present value results at static initialization. Preserve one root per isolate and transactional initialization failure. The earlier examples below describe the Phase 47 baseline.

Access a static member through its class using `.`. A static method has
no instance receiver, cannot use `this` and does not dispatch virtually.
Importing a module does not initialize a class.

## Lifetime and ownership

Initialization happens on first access. Cycles in static initialization are
errors. Each isolate has independent state. Each concrete generic class
specialization has its own static properties within that isolate.

| Declaration | Rule |
| --- | --- |
| `static int64 countValue = 0;` | A mutable value may be reassigned. |
| `static final int64 limitValue = 8;` | A final value needs an initializer and cannot be reassigned. |
| `static Item last;` | A weak observer can expire. It never keeps the target alive. |
| `static List<T> items = new List<T>();` | A fresh constructor creates a permanent root. Mutate the contents or create a weak view. |

An instance field cannot be a strong root. Static embedded roots and
top-level strong globals are prohibited. Cleanup releases owned contents
at isolate shutdown. Ordinary function calls require a compatible weak
argument instead of passing a static owner directly.

```meo
// stdout: 1\n0
module sample;
import std.console { print };
class Cache<T : value> {
    static own List<T> items = new List<T>();
}
void main() {
    Cache<int64>.items.add(7);
    print(Cache<int64>.items.count());
    print(Cache<string>.items.count());
}
```

See [collections](collections.md), [ownership](../memory/ownership.md)
and [isolates](../concurrency/isolates.md).

## Regression coverage

- [Static access tests](../../tests/language/semantic_rules.py)
- [Static collections](../../tests/language/generics/collection_arguments.py)

---

[Language reference](README.md) · [Documentation index](../README.md)
