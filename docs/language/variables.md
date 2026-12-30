# Variable declarations, initialization and final values

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Variable declarations

The confirmed declaration form is:

```meo
int64 v_đôi_mắt = 23;
```

### Final values

`final` is contextual. It precedes an explicit value type. The name
keeps its usual `v_` prefix. An initialized value cannot be reassigned,
including via `??=`, a writable C argument or a nested value field.
A mutable copy retains ordinary value semantics.

```meo
module sizes;
public final int64 v_kib = 1024;
public final int64 v_mib = v_kib * v_kib;

class Packet {
    public static final int64 v_limit = v_mib;
    final int64 v_id;
    constructor(int64 v_id) { this.v_id = v_id; }
}

int64 size(final int64 v_blocks) {
    final int64 v_bytes = v_blocks * v_kib;
    return v_bytes;
}
```

- Locals require an initializer. Parameters receive their one value at
  call entry. A nullable initializer of `null` counts as initialization.
- Module declarations require compile-time values. The evaluator accepts
  typed literals, other module finals, checked numeric operations, finite
  floating results, numeric conversions, Boolean logic, comparisons,
  enum members, flag operations and positional value records whose fields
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
| Nullable conversion such as `tryToChar4()` | Excluded | Returns null on conversion failure |
| Boolean equality and numeric comparisons | Fold compatible operands | Same operand rules |
| Enum `==` and `!=` | Same enum type only | Same enum type only |
| Arbitrary user calls | Excluded | Allowed subject to ordinary effect rules |

Module finals support `==` and `!=` on compatible nullable numeric,
Boolean and enum constants, including a comparison with `null` in either
order. Two absent values compare equal. Exactly one absent operand makes
equality false, including when the other operand is zero or false.
The operands still need compatible types. Ordering needs present values.

A `char4` result represents a Unicode scalar from 0 through 1114111,
excluding 55296 through 57343. For example, `final char4 v_a = (65).toChar4();`
has the same value at module scope and inside a function.

### Final records and embedded collections

`final` protects the binding and its nested value fields. A method on an
existing embedded list can still mutate that list. A mutable copy of a
[record](records.md) gets its own collection.

```meo
// stdout: 1\n0
import std.console { print };
record Row { int64 v_id; List<int64> e_items; }
void main() {
    Channel<Row> s_rows = new Channel<Row>(1, 65536);
    final Row v_row = Row(1, new List<int64>());
    v_row.e_items?.add(7);
    Row v_copy = v_row;
    v_copy.e_items?.clear();
    print(v_row.e_items?.count() ?? 0);
    print(v_copy.e_items?.count() ?? 0);
}
```

```meo
// error: cannot modify final 'v_row'
record Row { int64 v_id; }
void main() {
    Channel<Row> s_rows = new Channel<Row>(1, 65536);
    final Row v_row = Row(1);
    v_row.v_id = 2;
}
```

Reassigning `v_row = Row(2);` also fails. A `final` field declaration protects that field even through a mutable binding.

A writable scalar C argument must be a matching mutable local. Even a
mutable record's scalar field fails the local-storage requirement. A final
scalar local meets the storage requirement but fails the write check.
See [native pointer arguments](../interop/native-types.md#scalar-copyback).

### Assignment and initialization

An omitted initializer gives an ordinary mutable value its type default. For example, an
`int64` starts at zero, a `bool` at false, and a `string` at the empty
string. Nullable values and weak references start absent.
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

## Property and parameter prefixes

Every property and parameter name must carry a prefix. The declaration and its type determine which prefix is valid.

```text
s_ = strong
w_ = weak
e_ = embed
```

Examples:

```meo
class ConChó {
    ConChó w_bạn;
    ConChó e_chó_con;
}
```

Value variables, properties, and parameters must use `v_`, or `_v_` where private visibility applies.

- Functions and methods pass values by value using `v_`. This prefix covers primitives, strings, enums, flags, and ordinary noncapturing function references.
- Managed object properties use `w_` for weak references or `e_` for embedded children.
- Functions and methods accept managed object parameters as weak references using `w_`. Ownership stays with the existing owner, including the parent of an embedded child.
- Strong managed roots (`s_`) are function-local or class static. Strong closure locals keep their original environment for the whole scope. Assign a callable copy to a `v_` or `w_` local when the target must change.

---

[Language reference](README.md) · [Documentation index](../README.md)
