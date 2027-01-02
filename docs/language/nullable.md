# Guarded access and explicit absence

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Phase 48 contract

This section describes the [approved migration](../../plans/phase-48.md).

A value always holds data. A weak handle can be absent. An operation can
report an outcome. Choose the representation that describes what happened.

| Need | Phase 48 spelling |
| --- | --- |
| Use a guarded scalar | `int64 age = friend?.age ?? 0;` |
| Stop on absence | `string name = friend?.name ?? throw MissingName("friend");` |
| Decide an absent Boolean | `if (friend?.active ?? false) { notify(); }` |
| Compare a guarded number | `if ((friend?.age ?? 0) >= 18) { enroll(); }` |
| Observe a child directly | `weak Student s = &person.student;` |
| Observe a child through a weak parent | `weak Student s = personView?.student;` |
| Call only when present | `friend?.notify();` |
| Store missing data | A domain record with a status and an ordinary payload |

No value type has a `?` suffix. This includes primitives, strings, enums,
flags, records, generic arguments and callable signatures. The rule applies
at every nested position, including storage in collections and messages.
There is no built-in Option, generic record or output parameter.

A value read through a guard, a possibly skipped invocation, a value map
lookup or a weak non-void await can be absent **during evaluation**. Finish
the expression with `??` and a present fallback or `?? throw`. Fallbacks
chain right to left. Evaluate reached operands once in source order. Zero,
false and empty text bypass the fallback. Errors and cancellation propagate.
A live list index outside the bounds is an error even with a fallback.

Resolve absence before arithmetic, comparisons (including equality), Boolean
operators, interpolation, switch selection, argument passing, insertion,
assignment, capture or return. Parenthesize before tighter operators. A
conditional write or ignored call result needs no manufactured value.
Guarded operations skip dependent arguments on absence and recheck after
effects. User code cannot declare, store or infer a transient optional value.

Weak observations remain storable and may compare with `null`. Keep `as?`,
`?.`, `?.[i]`, `?.(args)` and weak `??=`. A weak test never extends lifetime.
Use `this?.` in ordinary instance methods. Weak access does not create a root.
Native pointer annotations belong to the separate C contract.


## Nullability

An initialized child can be replaced. Observing the old object does not
keep it alive. Access through a guarded child refers to the selected
object even if an argument replaces it. In that case dispatch is skipped.

```meo
// stdout: 42\n0
import std.console { print };

class Report { int64 grade = 42; }
class Student { embed Report report = new Report(); }

void main() {
    own Student student = new Student();
    weak Report first = &student.report;
    print(student.report?.grade ?? 0);
    student.report = new Report();
    print(first?.grade ?? 0);
}
```

### Throwing on absence

Use `?? throw` when the operation requires a live object. A failed
lookup and a value equal to zero are different outcomes. The exception
expression is evaluated only when the left side has no result.

### Conditional assignment

A weak binding may use `??=` to select another observation when the first
has expired. Assigning a new observer cannot revive the expired object.
An embedded child must instead be constructed explicitly and cannot be
cleared. For a variable number of children use an initialized collection.

---

[Language reference](README.md) · [Documentation index](../README.md)
