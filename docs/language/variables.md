# Variable declarations, initialization and final values

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Initialize finals with resolved values. A guarded value cannot be stored for later narrowing. Keep final-write checks and revalidate weak conditional assignment.

## Variable declarations

A value declaration starts with its type.

```meo
int64 đôi_mắt = 23;
```

### Final values

`final` is reserved. It precedes an explicit value type. An initialized value cannot be reassigned,
including via `??=`, a writable C argument or a nested value field.
A mutable copy retains ordinary value semantics.

```meo
module sizes;
public final int64 kib = 1024;
public final int64 mib = kib * kib;

class Packet {
    public static final int64 limitValue = mib;
    final int64 idValue;
    constructor(int64 idValue) { this.idValue = idValue; }
}

int64 size(final int64 blocks) {
    final int64 bytesValue = blocks * kib;
    return bytesValue;
}
```

- Locals require an initializer. Parameters receive their one value at
  call entry.
- Module declarations require compile-time values. The evaluator accepts
  typed literals, other module finals, checked numeric operations, finite
  floating results, numeric conversions, Boolean logic, comparisons,
  [integer masks and shifts](operators.md), enum members, flag operations
  and positional value records whose fields
  are recursively eligible. Runtime calls, cycles, arbitrary constructors
  and owned or weak object graphs are excluded. Ordinary visibility,
  qualified aliases and selective imports apply. A module value cannot be
  called as a function.
- Static class finals require an initializer and retain isolate-local
  lazy initialization. Class instance fields may have a declaration initializer
  or receive one direct `this` assignment on every successful constructor
  path. Declaration initializers execute in field order after explicit
  `super`. Reads before initialization, repeated writes and initialization
  from ordinary methods are errors. The checker conservatively disallows
  first writes in loops, protected bodies with catches and `finally`.
  A switch break carries the assignment state at that point to the switch
  exit. A copy fallback cannot read an uninitialized field. Creating a
  closure or queuing a task can precede assignment if it cannot observe
  the receiver. Constructor `this` cannot be captured.
- `final` does not introduce an owner or freeze a referenced object graph.
  Strong, weak and embedded binding modifiers are excluded. Native
  `const` continues to describe read-only access.

| Operation | Module final | Local final or ordinary expression |
| --- | --- | --- |
| Checked numeric and `char4` conversion | Fold at compile time, diagnose invalid values | Checked at execution |
| Integer shifts | Fold with the left width | Reject invalid constant counts at compile time. Check dynamic counts on execution. |
| Checked attempt such as `tryToChar4()` | Excluded | Requires a fallback on conversion failure |
| Boolean equality and numeric comparisons | Fold compatible operands | Same operand rules |
| Enum `==` and `!=` | Same enum type only | Same enum type only |
| Arbitrary user calls | Excluded | Allowed subject to ordinary effect rules |

Module finals support `==` and `!=` on compatible numeric, Boolean and enum constants. Both operands must be present.

A `char4` result represents a Unicode scalar from 0 through 1114111,
excluding 55296 through 57343. For example, `final char4 aValue = (65).toChar4();`
has the same value at module scope and inside a function.

### Final records and embedded collections

`final` protects the binding and its nested value fields. A method on an
existing embedded list can still mutate that list. A mutable copy of a
[record](records.md) gets its own collection.

```meo
// stdout: 1\n0
import std.console { print };
record Row { int64 idValue; embed List<int64> itemsChild; }
void main() {
    own Channel<Row> rowsOwner = new Channel<Row>(1, 65536);
    final Row rowValue = Row(1, new List<int64>());
    rowValue.itemsChild?.add(7);
    Row copyValue = rowValue;
    copyValue.itemsChild?.clear();
    print(rowValue.itemsChild?.count() ?? 0);
    print(copyValue.itemsChild?.count() ?? 0);
}
```

```meo
// error: cannot modify final 'rowValue'
record Row { int64 idValue; }
void main() {
    own Channel<Row> rowsOwner = new Channel<Row>(1, 65536);
    final Row rowValue = Row(1);
    rowValue.idValue = 2;
}
```

Reassigning `rowValue = Row(2);` also fails. A `final` field declaration protects that field even through a mutable binding.

A writable scalar C argument must be a matching mutable local. Even a
mutable record's scalar field fails the local-storage requirement. A final
scalar local meets the storage requirement but fails the write check.
See [native pointer arguments](../interop/native-types.md#scalar-copyback).

### Assignment and initialization

An omitted initializer gives an ordinary mutable value its type default. For example, an
`int64` starts at zero, a `bool` at false, and a `string` at the empty
string. An uninitialized weak reference starts absent.
Strong owners require fresh construction
and keep their binding for its lifetime.

Resolve the destination before evaluating the right side. A first write
to a static property runs its
initializer first. If initialization throws, the right side does not run.
If the right side throws, the assignment does not commit. Side effects
that already occurred remain visible.

For `??=`, check the destination again before storing. If the right side
populated the same slot, keep that value and release the unused result.
The [assignment regression](../../tests/language/variables/runtime/assignment_initialization.meo)
covers these rules, including self-assignment and weak expiration.

## Property and parameter declarations

A declaration sets the ownership role. A leading underscore marks private
visibility. Other prefixes have no special meaning.

```meo
class ConChó {
    weak ConChó bạn;
    embed List<embed ConChó> chó_con = new List<embed ConChó>();
}
```

- Pass primitive values, strings, enums, flags and noncapturing callable values by value.
- Use `weak` for a managed object parameter. An owner stays responsible for its lifetime when you pass `&owner`.
- Use `embed` for a child whose lifetime belongs to the parent.
- Use `own` for a local or class static root. A capturing closure owner keeps its original environment. Use a callable handle when the target needs to change.

---

[Language reference](README.md) · [Documentation index](../README.md)
