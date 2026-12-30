# Nullable values and presence proofs

> **Status:** current · **Authority:** language rules · **Owner:** language design

Use `T?` for a value that can be absent. A proof of presence affects a
read of a stable binding. The binding still has nullable storage and can
be cleared if it is mutable. Weak references follow the separate
[lifetime rules](../memory/lifetime.md).

```meo
// stdout: 7
module sample;
import std.console { print };
void main() {
    int64? v_number = null;
    v_number ??= 7;
    print(v_number);
}
```

## Nullability

- A weak reference (`w_`) can be `null`. It starts as null without an initializer, can be assigned `null`, and behaves as null after its target is destroyed.
- A strong owner (`s_`) is non-null. It receives a newly constructed object at declaration and owns it until scope exit.
- Plain value types such as `int64`, `string`, enums, and flags are non-null. Add `?` to allow absence, for example `int64?`, `string?`, or `bool?`. These use `v_` bindings and start as `null` without an initializer.

A stable nullable local or parameter can be read as its payload when a
null check proves it present. This applies to primitives, strings, enums,
flags and specialized generic values. A guard can appear on either
side of a comparison. Negation, short-circuit operands and the two branches
of an `if` use the corresponding proof.

```meo
int64 positive(int64? v_n) {
    if (null != v_n && v_n > 0) {
        int64 v_copy = v_n;
        return v_copy;
    }
    return 0;
}
```

Successful initialization or assignment of a proven present value also
establishes presence for a stable local or parameter. Assigning `null` or a
possibly absent result clears that proof. At a join, every continuing path
must establish presence. The original slot still permits `null`, and a
comparison with null or `??` may still inspect its presence bit.

```meo
int64 readCount(int64? v_count) {
    v_count = 4;
    int64 v_copy = v_count;
    v_count = null;
    return v_count ?? v_copy;
}
```

Repeated reads of
fields, static properties and indexed elements require a fresh observation.
Copy the value to a local before testing it. Weak objects still require
`?.`. A presence proof cannot change a C pointer parameter's storage rules.

To require a value, use a guard that exits on absence. For example, with
`exception Missing {}` declared, the remaining path can return the payload.

```meo
string requiredName(string? v_name) {
    if (v_name == null) { throw Missing(); }
    return v_name;
}
```

Prefix `!` negates a non-null Boolean. Postfix `!` is unsupported.
A successful `is` test narrows the weak reference's type
without extending its lifetime. The [cast lifetime test](../../tests/language/nullable/runtime/nullable_cast_lifetime.meo)
shows how a copied string survives suspension while the weak target expires.

### Throwing on absence

Use `?? throw` when an absent value should raise an exception.

```meo
exception MissingName { string v_reason; }

string requireName(string? v_name) {
    return v_name ?? throw MissingName("Name is required");
}
```

The left operand is evaluated once. A present value produces its non-null
payload, including `false`, zero or an empty string. Only the absent path
evaluates the exception and its arguments. The same type checks, suspension
restrictions, cleanup, `catch` and `finally` rules apply as for a throw statement.
The result does not change the declared type of the original variable.

This form uses ordinary right-associative `??` grouping.
`v_first ?? v_second ?? throw MissingName("missing")` throws only when
both values are absent. The `throw` form is limited to a coalescing fallback.

For a weak receiver, extract a nullable value first. For example,
`w_user?.name() ?? throw MissingName("user expired")` returns a string.
A raw weak reference cannot be unwrapped into an owner. See the
[lifetime and cleanup example](../../tests/language/nullable/runtime/coalesce_throw.meo).

### Conditional assignment

Use `??=` on a nullable variable or field to evaluate a fallback only when
the current value is absent. A guaranteed non-null fallback establishes
presence for a nullable local or parameter in the current block.
A switch fallback qualifies when every arm that can supply a result
guarantees presence. One possible null result requires another guard.

```meo
string display(string? v_name) {
    v_name ??= "anonymous";
    return v_name;
}
```

A nullable fallback can leave the slot empty. Weak references can also
use `??=` with a compatible reference but can expire immediately afterward.
The assignment checks the receiver and slot again after evaluating the
fallback. If the receiver expired or another write filled the slot, the
staged value is discarded. Strong owners, embedded owners, resources and
indexed destinations are excluded. See [nullable promotion](../../tests/language/nullable/runtime/nullable_promotion.meo)
and [revalidation after suspension](../../tests/language/nullable/runtime/nullable_revalidate.meo).

Nullable fields, parameters, and return values use value semantics. A present value can be assigned to its nullable counterpart. Assign `null` to clear it. Equality distinguishes absence from `0`, `false`, and `""`. Use `??` to provide a fallback when an expression might yield null.

```meo
// stdout: Chưa có tên
import std.console { print };
string? tìm_tên(bool v_tìm_thấy) {
    if (v_tìm_thấy) {
        return "Mực";
    }
    return null;
}

void main() {
    string? v_tên = tìm_tên(false);
    print(v_tên ?? "Chưa có tên");
}
```

Nullable values store their presence flag and payload inline. A nullable string uses the existing value copy and cleanup rules for its payload. Assignment copies a present value. Clearing or replacing it releases owned storage and weak handles. Use a presence guard on a stable local or parameter, or supply a fallback with `??`, before reading the payload.

A weak access such as `w_chó?.v_tên` can still yield null when the receiver is absent. In that case, no field is read and the field's declared type stays `string`. Use `??` when the result needs a non-null fallback.

---

[Language reference](README.md) · [Documentation index](../README.md)
