# Types and values

> **Status:** current · **Authority:** normative language design · **Owner:** types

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
- [Implemented and planned status](../history/legacy-roadmap.md#16-implementation-roadmap).

## Implementation and evidence

- [Semantic type analysis](../../compiler/src/types/sema_types.c) and
  [type lowering](../../compiler/src/codegen/c/emit_c_types.c).
- [Numeric conversion probe](../../tests/fixtures/numeric_conversion_probe.c),
  [integer-width matrix](../../tests/fixtures/integer_width_matrix.vo4),
  [uint64 boundaries](../../tests/fixtures/uint64_boundaries.vo4),
  [`char4` primitive coverage](../../tests/fixtures/char4_primitives.vo4),
  [flags tests](../../tests/fixtures/flags_tests.py), and
  [runtime cases](../../tests/harness/runtime_cases.json).

## 5. Values and type system

- The designed primitive set is `bool` (1 byte), `int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`, `uint32`, `uint64`, `float32`, `float64`, and `char4` (a 4-byte Unicode scalar). All are implemented as ordinary Vo4 values, with nullable and generic uses where allowed; collection key and element eligibility follows the rules in the [syntax guide](syntax.md). See [primitive type names](syntax.md#primitive-type-names) for operation and native ABI limits.
- **Design:** Checked integer arithmetic/conversions by default, including overflow, underflow, and division by zero. Explicit wrapping/saturating operations; no undefined behavior or global disable; same debug/release semantics. **Implemented subset:** arithmetic for the integer widths is checked, including unsigned overflow/underflow; wrapping and saturating operation forms are not implemented.
- **Design:** Lossless implicit conversions only; lossy conversions explicit. Mixed numeric operands require compatible explicit types; no automatic promotion. Bool is not numeric. Literals contextual; default integer `int64`, floating literal `float64`.
- **Design:** IEEE floating-point semantics including NaN, infinity, signed zero and subnormals. Explicit checked operations; float-to-int truncation with range/NaN/infinity checks; lossy int-to-float explicit; exact conversion and rounding facilities. Implemented conversion and parsing details are limited to the methods documented in [syntax](syntax.md#numeric-conversions).
- Implemented explicit conversions among all signed and unsigned integer widths, `float32`, `float64`, and `char4`, with checked `to...()` and nullable `tryTo...()` forms where conversion can fail. Parsing supports strict and nullable decimal integer, float, boolean, and `char4` methods; `toString()` supports numeric primitives, `bool`, and `char4`. Exact method names, parsing rules, range behavior, and error/cleanup contracts are centralized in [numeric conversions](syntax.md#numeric-conversions) and [string values](syntax.md#string-values).
- `char4` stores one Unicode scalar, accepts valid single-scalar literals and UTF-8 parsing, and rejects surrogates and values above U+10FFFF when converted. It supports equality/inequality, not ordering or arithmetic. `bool` supports equality/inequality, is not numeric, and has no numeric casts.
- Nullable primitives, strings, structs, enums, flags and distinct values; inline representation for unmanaged values with possible niche optimization. Weak inherently nullable, redundant weak `?` rejected; strong nonnullable; embedded slot may be empty.
- Implemented enum syntax is `enum Status : uint8 { Ready = 5, Busy, Done }`. The backing type defaults to `int32`; signed and unsigned 8/16/32/64-bit backing types, explicit and automatic members, range/duplicate checks, first-member defaults, nullable enums, value methods and static methods are supported. `Status.count`, `Status.count()`, `Status.fromInt64(i)`, `Status.tryFromInt64(i)`, `value.name()`, and `value.toInt64()` provide count, checked conversions, optional conversion, name lookup and integer conversion. Invalid checked conversion raises `EnumConversionError`. `for (Status v_status in Status)` visits members in declaration order without allocating.
- [Nullable access](syntax.md#nullability) supports `??`, `??=`, [`?? throw`](syntax.md#throwing-on-absence) and null-aware chains. A proof of presence promotes a stable nullable local. Weak targets can still expire. Conditional assignment rechecks the slot after evaluating its fallback. Prefix `!` negates a Boolean. Postfix force unwrap is unsupported.
- Structs are fixed-size inline values. Unmanaged structs contain only unmanaged fields (including eligible nested structs). Strings, weak handles, embedded collections and other managed values require compiler-generated copying and cleanup, making the enclosing struct managed. See [struct copying](syntax.md#string-fields-and-copying). No strong reference fields, native handles, arbitrary owned class instances, recursive inline layout or inheritance. Natural alignment, declaration order, padding, target sizeof/alignof; packed layout deferred. Value copy, return and capture do not imply eligibility for native interchange or cross-isolate copying.
- Struct methods/constructors supported; mutating methods inferred automatically (supersedes earlier explicit proposal). Direct mutable storage cannot suspend, switch, escape, relocate or be destroyed during access. Nonmutating snapshot methods may suspend. Default initialization and generated fieldwise constructor when no custom constructor; custom constructor cannot suspend/escape.
- Struct equality fieldwise ignoring padding; IEEE float equality. No custom equality/order by default. Eligible map keys recursively exclude floating-point fields, including nullable floats.
- Enums default int32, explicit integer backing, auto increment, checked range, no duplicates or empty enum, first member default. Explicit checked/nullable conversions, immutable methods, name/iteration/count, exhaustive switch.
- Implemented flags: distinct unsigned values with `uint32` default, unique powers of two, none/all, no unknown bits, masked NOT, bitwise operations, no arithmetic, checked conversion and default none; `.has()` checks all requested bits. See the [flags syntax](syntax.md#flags).
- Type aliases preserve identity, including generic aliases. Distinct types unmanaged only, same layout but separate identity, explicit conversions, no inherited arithmetic/order/bitwise, equality same type, eligible keys and cross-isolate copy.
