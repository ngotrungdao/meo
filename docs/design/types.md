# Types and values

**Scope:** primitive and nullable values, numeric conversion, structs, enums,
flags, aliases, and object casts. The specification includes planned behavior
as well as implemented subsets.

## Design and syntax

- [Values and type system](#5-values-and-type-system)
  and [object casts and generic constraints](classes-and-modules.md#8-oop-modules-and-generics).
- [Primitive names](syntax.md#primitive-type-names),
  [numeric conversions](syntax.md#numeric-conversions),
  [nullability](syntax.md#nullability), and
  [struct values](syntax.md#struct-values).
- [Enums and switch](syntax.md#enums-and-switch),
  [flags](syntax.md#flags), and
  [object casts](syntax.md#object-casts).
- [Implemented and planned status](../roadmap.md#16-implementation-roadmap).

## Implementation and evidence

- [Semantic type analysis](../../compiler/src/sema/sema_types.c) and
  [type lowering](../../compiler/src/codegen/c/emit_c_types.c).
- [Numeric conversion probe](../../tests/fixtures/numeric_conversion_probe.c),
  [flags tests](../../tests/fixtures/flags_tests.py), and
  [runtime cases](../../tests/harness/runtime_cases.json).

## 5. Values and type system

- The designed primitive set is `bool` (1 byte), `int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`, `uint32`, `uint64`, `float32`, `float64`, and `char4` (a 4-byte Unicode scalar). The current implementation subset and integer backing-type support are distinguished in [primitive type names](syntax.md#primitive-type-names).
- Checked integer arithmetic/conversions by default, including overflow, underflow and division by zero. Explicit wrapping/saturating operations. No undefined behavior or global disable. Same debug/release semantics.
- Lossless implicit conversions only; lossy explicit. Mixed numeric operands require compatible explicit types; no automatic promotion. Bool is not numeric. Literals contextual; default integer int64, floating literal float64.
- IEEE floating-point semantics including NaN, infinity, signed zero and subnormals. Explicit checked operations; float-to-int truncation with range/NaN/infinity checks; lossy int-to-float explicit; exact conversion and rounding facilities.
- Implemented conversion subset: explicit conversions among `int64`, `float32`, and `float64`, strict and nullable decimal and boolean parsing, and numeric/boolean `toString()`. See [numeric conversions](syntax.md#numeric-conversions).
- Nullable primitives, strings, structs, enums, flags and distinct values; inline representation for unmanaged values with possible niche optimization. Weak inherently nullable, redundant weak `?` rejected; strong nonnullable; embedded slot may be empty.
- Implemented enum syntax is `enum Status : uint8 { Ready = 5, Busy, Done }`. The backing type defaults to `int32`; signed and unsigned 8/16/32/64-bit backing types, explicit and automatic members, range/duplicate checks, first-member defaults, nullable enums, value methods and static methods are supported. `Status.count`, `Status.count()`, `Status.fromInt64(i)`, `Status.tryFromInt64(i)`, `value.name()`, and `value.toInt64()` provide count, checked conversions, optional conversion, name lookup and integer conversion. Invalid checked conversion raises `EnumConversionError`. `for (Status v_status in Status)` visits members in declaration order without allocating.
- `??`, `??=`, null-aware chains and throw expressions; no postfix force unwrap. Stable nullable local promotion, not weak access promotion. `??=` revalidates after RHS and skips if another coroutine supplied a value.
- Structs are fixed-size unmanaged inline values: primitive/nullable primitive, enum, flags, nested structs; no dynamic strings, object refs, native handles or recursive inline layout. Value copy, return, capture and cross-isolate copy allowed. No inheritance. Natural alignment, declaration order, padding, target sizeof/alignof; packed layout deferred.
- Struct methods/constructors supported; mutating methods inferred automatically (supersedes earlier explicit proposal). Direct mutable storage cannot suspend, switch, escape, relocate or be destroyed during access. Nonmutating snapshot methods may suspend. Default initialization and generated fieldwise constructor when no custom constructor; custom constructor cannot suspend/escape.
- Struct equality fieldwise ignoring padding; IEEE float equality. No custom equality/order by default. Eligible map keys recursively exclude floating-point fields, including nullable floats.
- Enums default int32, explicit integer backing, auto increment, checked range, no duplicates or empty enum, first member default. Explicit checked/nullable conversions, immutable methods, name/iteration/count, exhaustive switch.
- Implemented flags: distinct unsigned values with `uint32` default, unique powers of two, none/all, no unknown bits, masked NOT, bitwise operations, no arithmetic, checked conversion and default none; `.has()` checks all requested bits. See the [flags syntax](syntax.md#flags).
- Type aliases preserve identity, including generic aliases. Distinct types unmanaged only, same layout but separate identity, explicit conversions, no inherited arithmetic/order/bitwise, equality same type, eligible keys and cross-isolate copy.

