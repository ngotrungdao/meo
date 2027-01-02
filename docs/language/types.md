# Primitive types, literals and conversions

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — All scalar widths, strings, enums and flags have ordinary values only. Choose explicit conversion outcomes instead of using an invalid number as a sentinel.

Enum members follow the [comma rule](lexical.md#keywords-and-separators).

## Primitive type names

The following ordinary scalar types are implemented along with the built-in `string` type:

- Boolean: `bool` (1 byte)
- Signed integers: `int8`, `int16`, `int32`, `int64`
- Unsigned integers: `uint8`, `uint16`, `uint32`, `uint64`
- Floating point: `float32`, `float64`
- Character: `char4` (a 4-byte Unicode scalar)

Integer and floating-point suffixes give the width in bits; the suffix in
`char4` gives its 4-byte representation. The fixed-width integer types are
ordinary value types as well as supported enum backing types; unsigned fixed
widths can also back flags, subject to [enums and switch](#enums-and-switch)
and [flags](#flags). `char4` is an ordinary value type representing one Unicode
scalar, not a string or a C `char`.
In the current implementation, `char4` and `bool` support equality and
inequality but not ordering or arithmetic; `char4` can also be printed,
interpolated, formatted, parsed, and explicitly converted as described below.

These are Meo language types, not promises about native C ABI signatures.
External declarations and C library exports continue to accept only the
specific native types listed in [C interop declarations](../interop/README.md)
and [C library exports](../interop/c-export.md#c-library-exports); adding a Meo primitive does not
add its C ABI mapping.

## Literals

| Kind | Syntax |
| --- | --- |
| Boolean | Lowercase `true` and `false` |
| Null | Lowercase `null` where the type permits null |
| Character | Single quotes around exactly one valid Unicode scalar after escape processing, as in `'a'`, `'ế'`, and `'\n'`. The type is `char4`. |
| Integer | Decimal `00023`, hexadecimal `0xFF`, binary `0b1010` or octal `0o755` (also `0O755`, digits 0–7 with the usual separators). Leading decimal zeros never imply octal. |
| Floating point | Decimal fractions and scientific notation, as in `3.14`, `1.0`, and `1e-3`. A decimal point requires digits on both sides. |

The supported character escapes are `\n`, `\r`, `\t`, `\\`, and `\'`. A
character literal must contain exactly one Unicode scalar: malformed UTF-8,
surrogates, multiple scalars, and line breaks are rejected. A leading minus is
a unary operator, as in `-23`.

Numeric literals take their type from context when an expected numeric type is available. A literal outside that type's range is a compile-time error. Integer literals may have leading ASCII zero digits. In particular, the `int64` minimum can be written with a leading-minus unary operator and a magnitude with leading zeros, such as `-0009223372036854775808`. Without an expected type, integer literals default to `int64` and floating-point literals default to `float64`.

In the current implementation, finite floating-point literals that round to a
representable nonzero value, including subnormals, are accepted even when the
host conversion routine reports a range error for a subnormal result. Overflow
and nonzero literals that underflow to zero are compile-time errors; exact zero
literals are accepted.

Integer magnitudes may use `0x` or `0X` for hexadecimal, `0b` or
`0B` for binary and `0o` or `0O` for octal. Require at least one digit in that base. Hexadecimal
letters are case insensitive. Prefixed magnitudes must fit uint64 before
contextual conversion. A minus sign remains a separate unary operator.
For example, `int8 min = -0x80;` is valid and `int8 badValue = 0x80;`
exceeds the positive range.

A single ASCII underscore may separate adjacent digits of the same digit
sequence, including fractional and exponent digits. Examples include
`0xFF_00`, `0b1010_0101`, `1_000` and `1_2.5_0e+0_1`. Separators
cannot touch a radix prefix, point, sign or exponent marker. Consecutive
or trailing separators are errors. Only decimal literals support fractions
and exponents. Numeric suffixes remain deferred. Source formatting keeps
the original spelling. These rules apply to source tokens and do not
change string parsing APIs.

### Numeric conversions

Explicit conversion methods provide the source/target combinations described
here for non-null integer, floating-point, and `char4` values. Integer targets
are `Int8`, `Int16`, `Int32`, `Int64`, `UInt8`, `UInt16`, `UInt32`, `UInt64`,
and `Char4`; use either
`toTarget()` or `tryToTarget()`, for example `valueData.toUInt64()` and
`valueData.tryToChar4()`. `toTarget()` returns the value or throws the catchable
`ConversionError` when it cannot represent the result; `tryToTarget()` returns
a transient result. Resolve failure with `??` or `?? throw`. The target suffixes are written
exactly as listed above, so the methods include `toInt8()`, `toUInt64()`,
`toChar4()` and the corresponding `tryToInt8()`, `tryToUInt64()`,
`tryToChar4()` forms. `bool` is not numeric and has no numeric conversion
methods.

Integer-to-integer conversions check the destination range, including the full
`uint64` range `0` through `18446744073709551615`. Floating-point-to-integer
and floating-point-to-`char4` conversions truncate toward zero before checking
the target range. NaN, infinity, and out-of-range results fail. `char4`
converts numerically to its Unicode scalar value. Conversion to `char4` also
rejects values above U+10FFFF and the surrogate range U+D800–U+DFFF. Thus
`tryToChar4()` can fail even when the value fits in the underlying 32-bit
representation.

| Type | Implemented integer range |
| --- | --- |
| `int8` | -128 to 127 |
| `int16` | -32768 to 32767 |
| `int32` | -2147483648 to 2147483647 |
| `int64` | -9223372036854775808 to 9223372036854775807 |
| `uint8` | 0 to 255 |
| `uint16` | 0 to 65535 |
| `uint32` | 0 to 4294967295 |
| `uint64` | 0 to 18446744073709551615 |

Integer and `char4` values support `toFloat32()` and `toFloat64()`. These
conversions preserve the `uint64` value's full input range but can lose
precision. `float32.toFloat64()` widens exactly for finite values.
`float64.toFloat32()` and `float64.tryToFloat32()` narrow to the nearest
binary32 value, ties to even.
Finite values that narrow to infinity throw `ConversionError` or return
`null`; infinities and NaNs remain infinity and NaN. NaN payloads are not
preserved. `int64` values above `2^53`, for example, cannot all be represented
exactly as `float64`.

The `toString()` method is implemented for all numeric primitives, `bool`, and
`char4`. Boolean output is lowercase `true` or `false`; a `char4` is encoded
as its UTF-8 scalar. Integer formatting, including `uint64`, is decimal.
Finite float formatting, interpolation, and `print` use locale-independent
decimal formatting with up to 9 significant digits for `float32` or 17 for
`float64`, rounded to nearest with ties to even. The output round-trips through
the corresponding float parser, including signed zero and subnormals,
independently of the current rounding mode. `-0` remains `-0`. Scientific
notation is used when the decimal exponent is below -4 or at least the
applicable precision; exponent signs are explicit and have at least two
digits. This is not a shortest-representation guarantee and can differ from
previous host formatting. NaN and infinity retain host formatting and are
rejected by strict float parsers.

String formatting can allocate. Successful numeric conversions and parsing
do not allocate; strict failures raise `ConversionError` and follow normal
exception cleanup. Conversion receivers are evaluated once.

Integer arithmetic on the fixed-width types is checked. Overflow, underflow,
and division by zero cause the uncatchable integer-arithmetic runtime fault,
which performs runtime cleanup before process exit; these are not
`ConversionError` conversion failures. Explicit wrapping and saturating
operations remain part of the design, but are not implemented.

Parenthesize an integer literal before calling a method, for example `(42).toFloat64()`, because a decimal point immediately following its digits begins a floating-point literal. See [81_numeric_conversion](../../examples/81_numeric_conversion/main.meo) and [82_conversion_matrix](../../examples/82_conversion_matrix/main.meo).

## Enums and switch

Enums use fixed-width backing storage. The backing type is optional and defaults to `int32`; members may have explicit integer values, and automatic values continue from the preceding member.

```meo
// stdout: true\n3\nReady\nReady\nBusy\nDone
import std.console { print };
enum Status : uint8 {
    Ready = 5,
    Busy,
    Done
}

void main() {
    Status statusValue;
    print(statusValue == Status.Ready);
    print(Status.count);
    print(Status.Ready.name());
    for (Status memberValue in Status) {
        print(memberValue.name());
    }
}
```

The first declared member is the default value. `Status.fromInt64(value)` validates and returns an enum or raises `EnumConversionError`; `Status.tryFromInt64(value)` requires a fallback on failure. `value.toInt64()` and `value.name()` provide conversions and name lookup. Enum members are stored in immutable static metadata; iteration follows declaration order and does not allocate.

### Flags

Flags are distinct value types representing combinations of declared bits:

```meo
flags Permission : uint32 {
    Read,
    Write,
    Execute = 8
}

Permission access = Permission.Read | Permission.Write;
print(access.has(Permission.Read));
```

The optional unsigned backing type defaults to `uint32`; `uint8`, `uint16`, `uint32`, and `uint64` are supported. Each member is a unique, nonzero power of two. Automatic values start at one and double the preceding member's value, including after an explicit value; overflow is an error. `Permission.none` is zero and `Permission.all` contains all declared bits. Both names are reserved, and default initialization yields `none`.

Same-type `|`, `&`, and `^` combine values; `~` flips only declared bits. Bitwise precedence follows C: `&` binds more tightly than `^`, then `|`; comparisons bind more tightly than these operators. Use parentheses around combinations in comparisons. `value.has(requested)` tests whether every requested bit is present, so `value.has(Permission.none)` is true. Equality and inequality require the same flags type. Arithmetic and implicit integer conversions are not allowed.

All enums and flags support both signed and unsigned 64-bit conversions.
`fromInt64` and `fromUInt64` require an input in the underlying type's range
and a declared enum value or a combination of declared flag bits (including
zero). Invalid input raises `EnumConversionError`. `tryFromInt64` and
`tryFromUInt64` return null on the same failures. No conversion truncates
or reinterprets the sign bit.

`toInt64()` and `toUInt64()` raise catchable `ConversionError` for values
outside the destination range. This includes an unsigned flag with bit 63
set converted to `int64` (previously fatal) and a negative enum converted
to `uint64`. `tryToInt64()` and `tryToUInt64()` return null instead.
Rename user methods that conflict with these built-in names.

Flags, value copying, record and class fields, lists, maps and sets follow existing enum value rules. Declared members can be iterated in declaration order; `count` counts only those members. `name()` is not supported on flags combinations. A flags switch requires a `default`, because combinations are not limited to individual members.

A type pattern uses the same compatibility rule as `is`. Two concrete
classes must be related by inheritance. When either side is an interface,
the dynamic object must satisfy the target at runtime. This includes
inherited implementations. An expired reference can match `null` and
cannot match a type pattern. A successful binding is weak. Duplicate
constant labels are compared at subject precision, so `0` and `-0` overlap.

Switch statements and expressions use these forms:

```meo
switch (statusValue) {
    case Status.Ready: print("ready");
    case Status.Busy: print("busy");
    case Status.Done: print("done");
}

string labelValue = switch (statusValue) {
    case Status.Ready => "ready",
    case Status.Busy => "busy",
    case Status.Done => "done"
};
```

Switch patterns match constant values, including enum members, null and runtime class types.

```meo
switch (animal) {
    case is weak Dog dogView: print(dogView?.nameValue ?? "expired");
    case null: print("expired");
    default: print("other");
}
```

In a `case is Dog dogView` arm, a direct weak subject also has the Dog
view. Both references can expire. Assigning the subject removes its
proof. Repeated field reads and function calls receive no such refinement.
Value patterns accept literals (including negative numbers), enum
members and `null`. Calls, variable reads and strings with substitutions
cannot serve as case labels. Numeric labels that represent the same
value at the subject's precision are duplicates. For example, `-1` and
`-2` are distinct, while `0` and `-0` match the same value.
See the [indexed iterator and switch example](../../tests/language/collections/runtime/indexed_iteration_switch.meo).

Resolve a guarded Boolean with `??` before switching on its value. A statement may leave a path unmatched.
These rules apply at every nesting depth.

Object pattern bindings use `weak` and remain weak. Read fields explicitly through a live object.

---

[Language reference](README.md) · [Documentation index](../README.md)
