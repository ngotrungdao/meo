# Syntax Design Decisions

> **Status:** current · **Authority:** normative language design · **Owner:** syntax

Code fragments that call `print` assume `import std.console { print };` at the top of the file.

This document records the syntax decisions confirmed so far for the language.

## Identifier rules

- Identifiers are case-sensitive.
- Unicode letters are allowed.
- Identifiers, module names and package names cannot begin with a Unicode decimal digit (Unicode 17.0.0 category Nd). See the [11.7 migration](../records/phase-11/phase-11-frontend.md#1171--identifier-decision-and-migration).
- Digits are allowed after the first character. V1 preserves other non-ASCII spellings, including symbols and combining marks, without normalization.
- `_` is allowed inside identifiers to join words.
- A space separates identifiers. It does not join words into one identifier.
- These examples are legal identifiers:

```meo
v_đôi_mắt
_private
số2
```

## Ownership and visibility prefixes

Ownership and visibility are encoded in the identifier prefix.

```text
s_ = strong
w_ = weak
e_ = embed
v_ = value
_  = private
```

Examples:

```text
s_con_chó   strong public
_s_con_chó  strong private

w_con_chó   weak public
_w_con_chó  weak private

e_con_chó   embed public
_e_con_chó  embed private
```

A strong local or static owner cannot be an argument to a Meo function,
constructor, method or callable. This includes collection methods and class
copy. Create a compatible weak observation first. Arguments already weak
can be forwarded. An owner may still receive a method call, initialize a
weak reference or participate in an explicit unsafe C adapter contract.
There is no implicit conversion from a strong owner at a Meo call site.

The prefix remains part of the identifier. The compiler uses it to determine ownership and visibility.

Meo declarations reserve the standalone prefixes `s_`, `w_`, and `e_`. External C symbols retain their native spelling.

Use classes to group application fields. See [migrating struct behavior](#migrating-struct-behavior).
Use [records](#boundary-records) for typed messages and supported C boundaries.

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
The [assignment regression](../../tests/fixtures/assignment_initialization.meo)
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

## Function declarations

The confirmed function form is:

```meo
int64 trả_tiền_thối() {
}
```

## Operators

The arithmetic operators are:

```text
+  -  *  /  %
```

`*` means multiplication.

`/` means division.

`%` means modulo.

Operators are listed from tightest to loosest binding. Parentheses override
the default grouping. Each row has one precedence level.

| Operators | Grouping |
|---|---|
| Member access `.`, weak access `?.`, calls `()`, indexing `[]` | Left to right |
| Prefix `-`, `!`, `~`, `await`, `transfer` | Right to left |
| `*`, `/`, `%` | Left to right |
| `+`, `-` | Left to right |
| `<`, `<=`, `>`, `>=`, `is`, `as`, `as?` | Left to right |
| `==`, `!=` | Left to right |
| `&` | Left to right |
| `^` | Left to right |
| `\|` | Left to right |
| `&&` | Left to right |
| `\|\|` | Left to right |
| `??` | Right to left |

For example, `24 / 3 * 2` groups as `(24 / 3) * 2`, while
`v_a ?? v_b ?? v_c` groups as `v_a ?? (v_b ?? v_c)`. The left side
of `??` is still evaluated first. In a named argument such as
`v_number = 30 / 5`, the label is `v_number` and the expression divides 30 by 5.
Assignment and initialization are statements and do not participate in this table.

### Evaluation order

Grouping determines which operands belong to an operator. Evaluation proceeds
left to right, once per reached expression. For example, in `a() + b() * c()`
the calls run in the order `a`, `b`, `c`. The multiplication uses the last two
results before the addition. Interpolation evaluates substitutions in source order.

- Evaluate the receiver before the arguments, and an indexed assignment's
  receiver and index before its right side. A weak receiver that is already
  absent skips the dependent work. If evaluation can invalidate the receiver,
  check it again before use without repeating the receiver expression.
- Evaluate arguments in written order, including named arguments. If an
  argument throws, skip later arguments and the call, and clean up earlier
  temporaries during unwinding.
- Evaluate the right operand of `&&` only after true, `||` only after false,
  and `??` only after an absent value. A present target skips the right side
  of `??=`.
- Evaluate a switch subject or iteration source once. Only the selected
  switch arm runs.

## String interpolation

Strings use JavaScript-style backtick templates with `${...}` interpolation:

```meo
`こんにちは ${variable}`
```

The interpolation expression is enclosed by `${` and `}`.

## Comments

The samples currently use these comment forms:

```meo
// single-line comment

/*
   multi-line comment
*/

/// documentation comment
```

The exact documentation-comment behavior remains to be specified.

## Sample program

```meo
int64 v_đôi_mắt = 23;

int64 trả_tiền_thối() {
    return v_đôi_mắt;
}

`Có ${v_đôi_mắt} đôi mắt.`
```

## Statement terminators

Simple statements end with a required semicolon (`;`). This includes variable declarations, assignments, return statements, and standalone function calls. The closing brace of a function declaration ends the declaration.

## Primitive type names

The following ordinary scalar types are implemented, including nullable forms
where applicable, along with the built-in `string` type:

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
specific native types listed in [C interop declarations](io-and-native.md)
and [C library exports](#c-library-exports); adding a Meo primitive does not
add its C ABI mapping.

## Literals

| Kind | Syntax |
| --- | --- |
| Boolean | Lowercase `true` and `false` |
| Null | Lowercase `null` where the type permits null |
| Character | Single quotes around exactly one valid Unicode scalar after escape processing, as in `'a'`, `'ế'`, and `'\n'`. The type is `char4`. |
| Integer | Decimal `00023`, hexadecimal `0xFF` or binary `0b1010`. Leading decimal zeros never imply octal. |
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

Integer magnitudes may use `0x` or `0X` for hexadecimal and `0b` or
`0B` for binary. Require at least one digit in that base. Hexadecimal
letters are case insensitive. Prefixed magnitudes must fit uint64 before
contextual conversion. A minus sign remains a separate unary operator.
For example, `int8 v_min = -0x80;` is valid and `int8 v_bad = 0x80;`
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
`toTarget()` or `tryToTarget()`, for example `v_value.toUInt64()` and
`v_value.tryToChar4()`. `toTarget()` returns the value or throws the catchable
`ConversionError` when it cannot represent the result; `tryToTarget()` returns
a nullable result, using `null` on failure. The target suffixes are written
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

## Control flow

`if` and `while` require a parenthesized `bool` condition and a braced body. An `if` can be followed by any number of `else if` clauses and an optional `else` block. A `while` checks its condition before each iteration.

`break;` exits the nearest enclosing loop or switch. `continue;` advances the nearest enclosing loop. Locals declared in a body are visible within that body and its nested blocks. Local names are unique within a function.

An identifier followed by `:` may label a `while` or `for-in` loop.
`break outer;` exits the enclosing loop labeled `outer`. `continue outer;`
advances that loop, even inside another loop or a switch. Labels occupy a
separate namespace and cannot repeat while active. Sibling loops may reuse
the same label. A jump cannot leave a function, closure, task body or
`finally` body. A loop declared inside a `finally` can still be targeted
within that body. No other statement may be labeled.

Each jump runs the usual scope cleanup and intervening `finally` bodies.
Continuing a collection loop releases the current item and preserves the
iteration state. Breaking also ends that iteration. If cleanup throws,
the pending jump does not resume.


The supported comparisons are `==`, `!=`, `<`, `<=`, `>`, and `>=`. Numeric comparisons use matching operand types, with numeric literals typed by context. Boolean and `char4` operands support equality and inequality only, not ordering. The prefix operator `!` inverts a non-null `bool` and binds at unary precedence. Write `!(w_pet is Dog)` to negate a type test. It evaluates the operand once. Postfix `!` is invalid. The operators `&&` and `||` require boolean operands and evaluate their right operand only when needed. See the [operator table](#operators) for grouping.

```meo
import std.console { print };
void main() {
    int64 v_số_bánh_kẹo = 50;
    int64 v_lượng_người = 33;

    if (v_lượng_người <= 0) {
        print("Cần ít nhất một người.");
    } else if (v_số_bánh_kẹo < v_lượng_người) {
        print("Mỗi người nhận tối đa một chiếc.");
    } else {
        int64 v_mỗi_người = v_số_bánh_kẹo / v_lượng_người;
        int64 v_còn_lại = v_số_bánh_kẹo % v_lượng_người;
        print(`Mỗi người nhận ${v_mỗi_người} chiếc, còn lại ${v_còn_lại} chiếc.`);
    }

    int64 v_i = 0;
    while (v_i < 5) {
        v_i = v_i + 1;
        if (v_i == 2) {
            continue;
        }
        if (v_i == 4) {
            break;
        }
        print(v_i);
    }
}
```

## Exceptions

Declare custom exception values with primitive or string fields. Field names use the `v_` or `_v_` prefix.

```meo
exception Failure {
    int64 v_code;
    string v_message;
}
```

Throw a constructed exception with its fields in declaration order, or rethrow the currently caught exception:

```meo
throw Failure(7, "problem");
rethrow;
```

Handle exceptions with typed catches, an optional final universal catch, and an optional `finally` block:

```meo
try {
    risky_operation();
} catch (Failure v_error) {
    print(v_error.v_message);
} catch {
    print("other exception");
} finally {
    print("cleanup");
}
```

`rethrow;` is valid only inside a catch and preserves the [original stack trace](functions-and-closures.md#exception-diagnostics-and-stack-traces). Throwing a caught value with `throw` captures a new trace. Exception fields and catch bindings are immutable, and exception values cannot be stored in ordinary variables or passed to or returned from functions. Custom exceptions unwind managed scopes before propagation. Managed allocation failures raise [`OutOfMemoryException`](functions-and-closures.md#emergency-allocation-failures). Exhausting the emergency reserve is fatal.

## Embedded class fields

An `s_` binding owns the root of an ownership tree and is declared inside a function or as a class static strong property. Its binding is permanent; a local's scope controls its lifetime, while a static root is lazily initialized and reclaimed at shutdown. An `e_` class field owns a child beneath that root. Fresh construction in the field gives the child one parent for its lifetime. Class fields that refer to existing objects use `w_`, which leaves ownership with the existing owner. A weak back-reference to a parent is valid and creates no ownership cycle.

An `e_` field holds one child object owned by its containing object. Use `_e_` for a private embedded field. The field starts empty. Assign `new ClassName()` to construct a child directly in the field or replace its current child. Assign `null` to clear the field. Replacement and clearing destroy the old subtree and invalidate its weak handles.

Use `?.` to access a child or copy the field into a `w_` variable to observe it. The containing object retains ownership. A failed replacement allocation leaves the previous child in the slot until the normal error cleanup runs.

```meo
import std.console { print };
class Nút {
    int64 v_giá_trị;
    Nút e_con;
}

void main() {
    Nút s_gốc = new Nút();
    s_gốc.e_con = new Nút();
    s_gốc.e_con?.v_giá_trị = 7;
    Nút w_con = s_gốc.e_con;
    print(w_con?.v_giá_trị);
    s_gốc.e_con = null;
    print(w_con == null);
}
```

## Lists

Lists start empty. Create them with `new List<...>()` in an `s_` local, a static `s_` property, or an `e_` field. A `w_` reference can observe an existing list.

Static strong properties also support `List`, `Map`, and `Set`. Construct each with its matching no-argument constructor, and access it through its class, for example `Registry.s_names.add("tea")`. The binding cannot be reassigned, but the collection can be mutated or observed through weak references. Its elements follow the usual value, weak, or embedded ownership rules. Static collections initialize on first access and their owned contents are reclaimed at shutdown, including Meo fatal runtime cleanup; allocation-failure tests provide regression evidence, not a proof of leak freedom. See [91_static_collections](../../examples/91_static_collections/main.meo).

Removing or replacing an embedded object in a static collection destroys that object and automatically removes all entries observing it from weak sets and weak-key or weak-value maps, whether those collections are static or local. Removing a weak entry alone does not destroy its target. This is based on object identity; equal fields or corresponding map keys do not link different objects. A weak map entry's removal also destroys any embedded object that entry owns, so cleanup can cascade.

An object-constrained generic type parameter can be used as a weak or embedded collection element, map key, or map value, for example `List<weak T>`, `Set<embed T>`, or `Map<weak T, embed T>`. The same ownership and cleanup rules apply to static properties, embedded fields, and local collections. Each generic class specialization has its own static properties.

Generic functions and methods, including static methods, can accept these collection types as weak parameters. Type arguments can be inferred from compatible collection arguments or supplied explicitly. Collection element types and ownership must match; a null argument alone cannot determine a type argument. Passing a collection weakly does not extend its lifetime.

Explicit type arguments and inferred arguments follow the same checks. A
parameter of type `List<T>` accepts `List<int64?>` when `T` is `int64?`.
Supplying `int64` explicitly rejects this list. The same rule applies to
nested collections, map keys and values and weak versus embedded storage.
The compiler checks each used specialization, including operations on
static properties. An unused generic body is checked when first specialized.

For weak collection storage, pass an existing live reference. A literal
`null` (even in parentheses) cannot be stored. To remove a weak entry,
use `removeAt(index)` on a list or `remove(key)` on a map. The following
operations illustrate the distinction between storage and lookup.

```meo
class Item {}

void main() {
    Item s_item = new Item();
    Item w_item = s_item;
    Set<weak Item> s_set = new Set<weak Item>();
    s_set.add(w_item);
    s_set.contains(null);  // Legal search, returns false.
    // s_set.add(null);    // Compile error.
    s_set.remove(w_item);
}
```

Lists and map values support nullable value types. Maps and sets also support nullable hashable values as keys or elements, such as `Map<string?, int64>` and `Set<int64?>`, in static, local, and embedded collections. Null is one distinct key or element: it equals null and is distinct from every present value. Use `containsKey(null)` to distinguish a present null key from a missing key, and `containsKey(key)` to distinguish a null map value from a missing key. Weak object keys and elements retain their existing non-null insertion and expiration rules. See [92_nullable_collections](../../examples/92_nullable_collections/main.meo).

All lists support `count()`, `isEmpty()`, and `clear()`. The first two return `int64` and `bool`, respectively. `count()` includes null value entries. Use `?.` on weak and embedded lists. An absent receiver yields null for both queries and skips `clear()`.

`clear()` keeps the list alive and releases its backing storage. It releases owned value buffers, drops weak handles, or destroys embedded elements and their subtrees, according to the element type. The empty list can be used again immediately. Clearing a list during iteration raises a runtime error before removing any entries.

All list types support `capacity()` and `reserve(minCapacity)`. Capacity is the number of slots available before the next growth and is returned as `int64`. Lists start with zero capacity. `reserve` takes a nonnegative `int64`, grows the buffer if needed, and never shrinks it. Reserved slots do not affect `count()` and cannot be indexed. Reserving capacity leaves indices, weak handles, and active iterators valid. A failed allocation preserves the original buffer. Through `?.`, an absent list yields null for `capacity()` and skips `reserve()`.

| Element type | Example | Element behavior |
| --- | --- | --- |
| Value | `List<int64>`, `List<string?>`, `List<Point>` | Stores a copy of each value. Reads also copy the value. |
| Weak reference | `List<weak Person>` | Stores a weak handle to an existing live object. The target's owner controls its lifetime. |
| Embedded object | `List<embed Person>` | Creates and owns its elements directly. |

For value and weak-reference lists, use `add(value)` to append, `list[i]` to read, `list[i] = value;` to replace, and `removeAt(i)` to remove. Indices are zero-based and invalid indices on a live list raise a runtime error. Weak and embedded list references use `?.` for methods and `?.[i]` for reads and assignments. If the list is absent or expires before access, operations are skipped and reads yield null.

`insertAt(index, value)` shifts later entries one position to the right. For an embedded list, use `insertAt(index, new T(...))` to construct a child under the list's ownership, just as with `add(new T(...))`. Valid positions range from zero through `count()`, inclusive. The runtime checks the index before evaluating the element and rechecks the receiver and index before insertion. Insertion during active iteration raises a runtime error.

`replaceAt(index, value)` replaces the entry at an existing index. Value and weak lists follow indexed assignment rules. A weak replacement must be live. Use `removeAt(index)` outside iteration to delete an entry and shift later indices. Embedded lists use `replaceAt(index, new T(...))`. The old subtree is destroyed at commit, after the replacement has been constructed and the receiver and index have been rechecked. Embedded replacement during active iteration raises a runtime error.

`List<string>.join(separator)` returns a new string with the separator inserted between consecutive entries. An empty list produces an empty string. Empty entries still take part, and an empty separator concatenates the entries directly. Use `?.join(separator)` on a weak or embedded list. The result is null if the receiver is absent or expires while the separator is evaluated.

Value lists support `contains(value)` and `indexOf(value)` using the element type's `==` rules. `contains` returns `bool`; `indexOf` returns the first zero-based matching slot as `int64`, or `-1` if there is no match. Nullable elements compare equal to null only when absent. A call through `?.` returns null if the list is absent or expires while evaluating the search value.

Weak and embedded lists support the same methods with a compatible object reference or `null`. A live reference matches by object identity. A null or expired search value yields `false` or `-1`.

`lastIndexOf(value)` works on all list types and uses the same rules as `indexOf(value)`, scanning from the end. It returns the last matching zero-based index or `-1`. Through `?.`, an absent or expired list returns null.

All list types support `remove(value)`. It applies the same matching rules as `indexOf`, removes only the first match, and returns `true` on removal or `false` when no entry matches. It uses the same cleanup as `removeAt`: release the value's resources or weak handle, or destroy the embedded subtree. An actual removal during iteration raises a runtime error. A search that finds no match leaves iteration active. Through `?.`, an absent or expired list returns null.

`removeAll(value)` uses the same rules as `remove(value)` and returns the number of entries removed as `int64`. It preserves the relative order of surviving entries and retains the list's capacity. On an embedded list, a live object can match at most one entry. An absent or expired receiver accessed through `?.` returns null.

Weak-list insertion and replacement require live references. The compiler rejects literal null in `add`, `insertAt`, `replaceAt` and indexed assignment. A weak expression that evaluates to null or has expired raises a runtime error before replacement. When a target is destroyed, all entries referring to it are removed and their handles released; later indices shift. Active iteration continues safely and skips removed entries. `removeExpired()` is retained for compatibility and returns zero after automatic cleanup. Replacing or removing a live entry, or destroying the list, releases its stored handle. Capacity can remain allocated after entries are removed. This changes the earlier behavior that retained null slots.

### Embedded elements

`List<embed Nút>` is a list that owns its elements. Construct an empty list with `new List<embed Nút>()` in an `s_` local, a static `s_` property, or an `e_` field. A `w_` binding can observe the list. Indices are zero-based `int64` values.

| Operation | Example | Ownership behavior |
| --- | --- | --- |
| Declare an embedded list field | `List<embed Nút> e_các_nút;` | The containing object owns the list, and the list owns its elements. |
| Append a child to a live list | `s_danh_sách.add(new Nút());` or `w_danh_sách?.add(new Nút());` | Creates an element directly under the list's ownership. Construct the declared class or a concrete subclass. |
| Observe an element | `Nút w_nút = s_danh_sách[v_chỉ_số];` or `Nút w_nút = w_danh_sách?.[v_chỉ_số];` | Supplies a weak reference to the element. |
| Remove an element | `w_danh_sách?.removeAt(v_chỉ_số);` | Destroys the element and its subtree, invalidating their weak references. |

An embedded list field uses `?.` for its methods and index access, like a weak list reference. If the list is absent or expires while an argument is evaluated, indexing yields null and a method call is skipped. An out-of-bounds index on a live list raises a runtime error.

List growth preserves weak handles to existing elements. Removal shifts later elements down by one position and invalidates handles to the removed subtree. Destroying the list reclaims its remaining children.

An embedded element can itself be a list, map or set. Use explicit `embed` at each
owning level; `List<List<int32>>` is rejected. For example:

```meo
List<embed List<int32>> s_rows = new List<embed List<int32>>();
s_rows.add(new List<int32>());
s_rows[0]?.add(42);
for (List<int32> w_row in s_rows) {
    print(w_row?.[0] ?? 0);
}
```

`add`, `insertAt` and `replaceAt` require a fresh, matching `new List<...>()`,
not an existing list or `null`. An empty row is a live list. Search and removal
use identity, not the contents of a row. Removing a row expires observers of
that row and its descendants.

Map keys, map values and set elements follow the same ownership rule:

```meo
Map<string, embed Set<int32>> s_groups = new Map<string, embed Set<int32>>();
s_groups.insert("odd", new Set<int32>());
s_groups["odd"]?.add(3);
Set<embed List<string>> s_rows = new Set<embed List<string>>();
s_rows.add(new List<string>());
```

Collection keys and set elements use identity, not contents. Use `weak`
instead of `embed` in a list, map or set to observe an existing collection.
For example, `List<weak Map<string, int32>>` observes maps without copying
them or extending their lifetimes. Entries disappear when their maps expire.
The string keys and integer values still follow value semantics.
The parser accepts up to 256 nested collection edges. The C export ABI supports
the borrowed inputs and limited outputs described in [C library exports](#c-library-exports).

### Iterating lists

```meo
for (Nút w_nút in s_các_nút) {
    print(w_nút?.v_giá_trị ?? 0);
}
```

`for (T w_item in source)` works with `List<embed T>` and `List<weak T>`. Use `for (T v_item in source)` with `List<T>` to copy each value. The type must match the element type and the body must use braces. The source is evaluated once. Iteration follows index order. An empty or absent list runs no iterations. If the original list is destroyed or replaced during the body, iteration ends before the next element.

Each reference iteration creates a scoped weak binding. If its target dies during the body, that binding becomes null. A copy stored in another weak binding can outlive the loop and expires when its target is destroyed. Fallthrough, `continue`, `break`, and `return` clean up the iteration binding automatically.

Explicitly appending or removing elements in an actively iterated list raises a runtime error, including when a method or another weak reference attempts the change. Updating an object's fields and replacing a value or a live weak entry at an existing index are allowed. Nested loops may read the same list. Structural changes can resume once every loop over that list has exited.

## User-defined iteration

Declare `class Range iterates RangeCursor` to enable a single typed
binding in `for (int64 v_number in s_numbers)`. Each loop constructs
a fresh `RangeCursor` with `constructor(Range w_range)`. Its
`bool moveNext()` selects the next item and `int64 current()` reads it.
Adding an optional `string currentValue()` allows
`for (int64 v_number, string v_label in s_numbers)`. The one-binding form
never calls the second method. Both accessors must read the position
established by `moveNext()`. An interface can also declare `iterates`. See the
[complete range](../../examples/98_iterator_range/main.meo) and
[iterator protocol](iteration.md#user-defined-iterator-protocol). The [collection examples](iteration.md#collection-examples) combine traversal with indexed access and generic copying.

Keep the position in the cursor. During traversal, assigning a source
field or structurally modifying its owned collections raises a runtime
error, even through an alias. If automatic weak removal changes the
underlying collection, a custom loop stops before publishing another
item. See [active sources](iteration.md#active-sources-in-776).

### Generic traversal

Generic functions and methods infer item types from weak iterable sources.
Use `S : iterable<T>` for one item or `S : iterable<K, V>` for map entries or paired custom cursors.
A source can also have a named bound, as in `S : Named & iterable<T>`.

```meo
void show<T : value, S : iterable<T>>(S w_source) {
    for (T v_item in w_source) { print(v_item); }
}
```

For a list of strings, both `show(s_words)` and
`show<string, List<string>>(s_words)` use the same list traversal.
See [generic iteration](iteration.md#generic-iteration) for map keys,
weak object items and user-defined collections.

## User-defined indexing

Declare `indexed` on a class or interface to support `s_source[key]`
through `get(key)`. A matching `void set(key, value)` enables assignment.
Use `w_source?.[key]` for weak receivers. See the [indexing contract](iteration.md#user-defined-indexing)
for examples, evaluation order and ownership rules.

## Maps

`Map<K, V>` stores unique keys and value entries. Use `Map<K, weak T>` to store weak references to managed objects, and `Map<K, embed T>` to own objects. Create a map with `new Map<...>()` in an `s_` local, a static `s_` property, or an `e_` field. A `w_` reference can observe it. Supported value key types are all signed and unsigned fixed-width integers (`int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`, `uint32`, and `uint64`), `char4`, `bool`, `string`, enums, flags, and their nullable forms. Floating-point types are not supported as value keys. Value maps support nullable values.

`Map<weak T, V>` uses non-owning object-identity keys and supports value types, weak references, or embedded objects for `V`. `Map<embed T, V>` constructs and owns fresh key objects with `insert(new T(...), value)`; existing weak references can be used to look up, update, or remove those keys. Missing indexed updates fail rather than adopting the referenced object. Embedded keys are compared by live object identity.

An embedded key is revalidated after evaluating an update value or replacement
constructor arguments. If the original key expired, the update fails even if a
new object has reused its address.

Weak sets and weak-key maps can be disabled independently at compile time with
`--no-weak-sets` and `--no-weak-map-keys`, respectively. Both are enabled by
default; the switches also apply to imported modules and package dependencies.
Existing executables must be rebuilt to apply either switch.

| Operation | Behavior |
| --- | --- |
| `map[key]` | Reads a value copy or a weak reference and yields null for a missing key. |
| `map[key] = value;` | Inserts or updates a value or weak entry. The final lookup uses the evaluated key after evaluating the value. |
| `map.insert(key, value)` | Inserts a new key. A duplicate key raises a runtime error. |
| `map.containsKey(key)` | Checks whether the key exists, including when its value is null. |
| `map.remove(key)` | Removes an entry, releases its key and value, and returns whether it was found. |
| `map.count()`, `map.isEmpty()`, `map.clear()` | Read the entry count, test for emptiness, or release all entries and internal buffers. |
| `map.removeExpired()` | For a weak-value map, retained for compatibility; returns zero after automatic cleanup. |
| `for (K v_key in map)` | Iterates over copies of the keys in insertion order; use `T w_key` for weak or embedded object keys. Updating an existing value preserves its position. |
| `for (K v_key, V v_value in map)` | Iterates over key and value copies in insertion order. Use `T w_key` for weak or embedded object keys and `T w_value` for weak or embedded values. |

Use `?.[key]` and `?.method(...)` with weak or embedded map references. The runtime rechecks the map after evaluating arguments. An absent or expired receiver skips the operation and yields null when it would otherwise return a value. Inserting a new key, removing an existing key, or clearing a map during active iteration raises a runtime error.

A weak-value map accepts existing compatible live object references. Insertion and indexed assignment require a live value. Both operations reject literal null at compile time. A weak expression that evaluates to null or expires fails at runtime. Migrate `s_map[key] = null` to `s_map.remove(key)`. Nullable value maps still store null as a value. When a target dies, entries referring to it are removed and their handles and keys released. Active iterators continue safely, skipping removed entries. Explicit removal during iteration still raises a runtime error. Capacity can remain allocated after entries are removed. This changes the earlier behavior that retained keys with null values.

A weak-key map compares object identity. Insertion and indexed assignment reject a literal null weak key at compile time. A null or expired key from a weak expression raises a runtime error on storage. In contrast, lookup and removal with one report a missing key. The key is rechecked after evaluating the value. When a key's target dies, its entry and value are released automatically, including during iteration. Current weak key bindings become null and iterators continue without skipping surviving entries. Destroying the map unregisters its keys without destroying their targets. Retained capacity may reflect the peak live size.

For `Map<weak K, weak V>`, expiration of either target removes the entry and unregisters the other reference, including when both references point to the same object. Insertion and assignment require both targets to be live. Use `remove(key)` for explicit removal.

Embedded maps use `insert(key, new T(...))` for a new key and `replace(key, new T(...))` for an existing key. Indexed access observes the owned object and yields null for a missing key. Replacement destroys the old subtree only after the new one is ready to commit. Removing a key or clearing the map destroys its owned objects. The runtime rejects structural edits through an alias while an element constructor is running.

For `Map<weak K, embed V>`, a key expiring automatically removes its entry and destroys the embedded value; destroying the map does not destroy its weak keys. The key and weak receiver are rechecked after constructor arguments and construction. If construction fails, the staged value is cleaned up and an existing entry remains unchanged unless its key or the map expired.

Key/value iteration binds both values from the current entry before executing the body. Key and value copies are independent of subsequent entry updates. A weak value binding observes the object from that iteration and yields null for an expired target. A weak iterator does not keep the map or its elements alive. Scope exit, `continue`, `break`, `return`, and runtime failure release the loop's copies and temporary weak handles.

## Sets

`Set<T>` stores unique values in insertion order. Supported value element types are the same as map keys; `Set<weak T>` stores non-owning references to objects. Create a set with `new Set<T>()` in an `s_` local, a static `s_` property or an `e_` field. A `w_` reference can observe an existing set.

`Set<embed T>` constructs and owns a fresh object with `add(new T(...))`. Membership checks and removal use a weak reference to the same live object; equal fields do not make separate objects duplicates. Iteration binds each element weakly. Removing an element or clearing/destroying the set destroys its owned object.

Union, intersection, and difference on two `Set<embed T>` inputs write weak
observations into a `Set<weak T>` destination. They preserve insertion order,
do not transfer or copy objects, and require weak sets to be enabled. Result
entries disappear when the owning input removes or destroys their objects.
Inputs may be the same set; distinct owning sets cannot own the same object,
so their intersection is empty. The weak destination cannot alias an owning
input, and failure while building a result preserves the existing destination.

| Operation | Behavior |
| --- | --- |
| `add(value)` | Returns `true` for a new element and `false` for a duplicate. |
| `contains(value)`, `remove(value)` | Test membership or remove an element. Both return `bool`. |
| `count()`, `isEmpty()`, `clear()` | Query or empty the set. |
| `for (T v_item in set)` | Iterates over value copies in insertion order; use `T w_item` for weak object elements. |
| `union(other, destination)` | Replaces the destination with the left set's values, then the right set's additional values. |
| `intersection(other, destination)`, `difference(other, destination)` | Replace the destination with matching or remaining values in left-set order. |

The other input must match the receiver’s set type. Value and weak sets require the same destination type. For `Set<embed T>`, use a `Set<weak T>` destination so that the input sets retain ownership. Pass set arguments through weak references. Set operations build their result before changing the destination. For value and weak sets, the destination can be either input set. Allocation failure preserves the existing sets. Changes to a set during active iteration raise a runtime error. Duplicate adds and missing removals leave iteration valid. Through `?.`, an absent set skips the operation and yields null for queries that return a value.

Weak-set membership uses object identity. Adding literal null is a compile error. Adding a weak expression that is null or expired raises a runtime error. Checking or removing a null or expired reference returns false. When a target dies, its entries are removed automatically, including during iteration. Active iterators continue in order, and a current weak binding becomes null if its target dies. Weak set operations produce non-owning entries and do not extend target lifetimes. Expired entries and their registrations do not accumulate, although capacity can remain at its peak live size.

## String values

`string` is an immutable UTF-8 value. Use `v_` for string bindings. A typed string variable or field starts as an empty string when it has no initializer. Double-quoted literals and backtick templates can initialize strings, pass into functions, and return from functions. Equality uses exact UTF-8 contents.

Call built-in string methods with `.` on a non-null receiver. Arguments are
positional. The receiver and arguments are evaluated once in written order.
No import or explicit type arguments are needed. For example,
`" 42 ".trim().parseInt64()` returns `42`. A failed strict parse throws
`ConversionError` at the call site. A failed `tryParse` returns `null`.

Assignment evaluates and prepares the new string before releasing the previous buffer. String parameters have independent value semantics, and temporary buffers are released when evaluation finishes.

| Operation | Behavior |
| --- | --- |
| `a + b` | Concatenates two strings into a new value. |
| `s.contains(part)`, `s.startsWith(prefix)`, `s.endsWith(suffix)` | Test exact UTF-8 content and return `bool`. |
| `s.trim()` | Returns a string with leading and trailing Unicode whitespace removed. |
| `s.replaceAll(old, replacement)` | Replaces non-overlapping matches from left to right. An empty search inserts the replacement at each code-point boundary, including both ends. |
| `s.byteLength()` | Returns the byte count as `int64`. |
| `s.codePointCount()` | Returns the Unicode scalar count as `int64`. Combining marks count separately. |
| `s.tryParseInt8()`, `s.tryParseInt16()`, `s.tryParseInt32()`, `s.tryParseInt64()`, `s.tryParseUInt8()`, `s.tryParseUInt16()`, `s.tryParseUInt32()`, `s.tryParseUInt64()` | Parse strict decimal integer text into the named nullable type, or return `null` for invalid text or a value outside that type's range. |
| `s.parseInt8()`, `s.parseInt16()`, `s.parseInt32()`, `s.parseInt64()`, `s.parseUInt8()`, `s.parseUInt16()`, `s.parseUInt32()`, `s.parseUInt64()` | Return the named non-nullable integer type or throw `ConversionError` for invalid text or overflow. |
| `s.tryParseFloat32()`, `s.tryParseFloat64()` / `s.parseFloat32()`, `s.parseFloat64()` | Parse strict decimal floating-point text; `try` forms return nullable values, and strict forms throw `ConversionError` on failure. |
| `s.tryParseBool()` / `s.parseBool()` | Parse exactly `true` or `false`; the `try` form returns `bool?`, and the strict form throws `ConversionError` on failure. |
| `s.tryParseChar4()` / `s.parseChar4()` | Parse exactly one valid UTF-8 Unicode scalar into `char4?` or `char4`; strict parsing throws `ConversionError` on failure. |
| `s.containsAny(chars)`, `s.containsRune(codePoint)` | Test for any Unicode scalar in `chars` or a single scalar supplied as `int64`. Invalid scalar numbers return false. |
| `s.indexOf(part)`, `s.lastIndexOf(part)` | Return a zero-based Unicode scalar offset or `-1` if absent. For an empty search, they return zero and the scalar count, respectively. |
| `s.slice(start, end)` | Copies a range using zero-based Unicode scalar offsets, with an inclusive start and exclusive end. Both bounds are `int64`. |
| `s.count(part)` | Counts non-overlapping matches. An empty search counts every code-point boundary, including both ends. |
| `s.trimPrefix(prefix)`, `s.trimSuffix(suffix)` | Remove one exact match at the specified edge, when present. |
| `s.trimSpace()`, `s.trimChars(chars)`, `s.trimLeft(chars)`, `s.trimRight(chars)` | `trimSpace()` is equivalent to `trim()`. The other methods remove scalars in `chars` from both ends, the start, or the end, respectively. |
| `s.replace(old, replacement, limit)` | Replaces up to `limit` non-overlapping matches. A negative limit replaces all matches. Zero preserves the original content. |
| `s.repeat(count)` | Repeats the string `count` times. Zero produces an empty string. A negative count raises a runtime error. |
| `s.compare(other)` | Returns `-1`, `0`, or `1` in lexicographic UTF-8 byte order. |
| `s.toLower()`, `s.toUpper()` | Return new strings using Unicode 17.0 default case mappings. Mappings may expand to several scalars. |
| `s.toTitle()` | Applies the Unicode titlecase mapping to each scalar. For example, `"ǳ a".toTitle()` returns `"ǲ A"`. |
| `s.toLowerLocale(tag)`, `s.toUpperLocale(tag)` | Apply Turkish (`tr`), Azerbaijani (`az`) or Lithuanian (`lt`) special casing. The primary language subtag is ASCII case-insensitive. Other languages use default casing. |
| `s.toTitleWords()`, `s.toTitleWordsLocale(tag)` | Titlecase the first cased scalar in each Unicode word segment and lowercase the rest. For example, `"HELLO don't".toTitleWords()` returns `"Hello Don't"`. |
| `s.normalizeNFC()`, `s.normalizeNFD()` | Return canonically composed or decomposed text. |
| `s.normalizeNFKC()`, `s.normalizeNFKD()` | Apply compatibility decomposition, with recomposition for NFKC. This can erase distinctions such as circled digits. |
| `s.equalFold(other)` | Tests equality using full Unicode case folding. For example, `"Straße".equalFold("STRASSE")` is true. |

String methods use `.` on a non-null string. Use `??` to supply a value before calling a method on a nullable string.

Integer parsers accept one or more ASCII decimal digits, optionally preceded
by a single `+` or `-`, and accept leading zeros. Signed parsers accept the
entire range of their result type. Unsigned parsers accept the full unsigned
range; `-0` is accepted as zero, but other negative values are rejected. They
reject whitespace, separators, prefixes, non-ASCII digits, embedded NUL,
trailing characters, and out-of-range values. Use `s.trim()` first to accept
surrounding Unicode whitespace. Parsing does not allocate or depend on the
host locale.

Float parsing accepts an optional sign, ASCII decimal digits with an optional decimal point, and an optional signed `e` or `E` exponent. At least one digit is required in the significand and, when present, in the exponent. It rejects whitespace, separators, non-ASCII digits, embedded NUL, NaN, and infinity. Results round to nearest with ties to even, independently of locale and the floating-point rounding mode; representable subnormal results are accepted, finite overflow fails, and underflow can round to signed zero. Parsing does not allocate.

Boolean parsing accepts only the lowercase strings `true` and `false`. The nullable and strict forms use the same accepted input; strict parsing throws the catchable built-in `ConversionError` on failure.

`parseChar4()` accepts exactly one valid UTF-8 encoded Unicode scalar,
including U+0000. Empty strings, multiple scalars, malformed UTF-8, surrogate
values, and values above U+10FFFF fail; the nullable form returns `null`, and
the strict form throws the catchable built-in `ConversionError`.

Only methods with a language tag tailor casing. Case operations do not normalize text. For canonical equality compare `a.normalizeNFC() == b.normalizeNFC()`. Use `==` for exact equality and `compare()` for case-sensitive order.

A slice requires `0 <= start <= end <= s.codePointCount()`. Equal bounds return an empty string, including at the end of the source. Invalid bounds raise a runtime error. Unicode scalar offsets can separate a combining mark from its base character.

```meo
import std.console { print };
string lời_chào(string v_tên) {
    return `Xin chào, ${v_tên}!`;
}

void main() {
    string v_lời_chào = lời_chào("Bình");
    print(v_lời_chào);
}
```

## Class methods

Declare a method inside its class using the ordinary function declaration form. A method name starting with `_` is private to the class. Methods may access private fields and methods of their own class.

Call a method on a strong owner with `.`, or on a weak reference or embedded child with `?.`. Inside an ordinary instance method, the implicit receiver is always weak. Use `this?.` for field access and calls, including when the caller used a strong owner. Method parameters follow the function rules for `v_` and `w_`.

A call through `?.` skips argument evaluation if the receiver is absent. The receiver is checked again after argument evaluation. If the call is skipped, a value-returning method yields null. Use `??` to supply a non-null fallback.

```meo
import std.console { print };
class ConChó {
    int64 _v_tuổi;

    void đặt_tuổi(int64 v_tuổi_mới) {
        this?._v_tuổi = v_tuổi_mới;
    }

    int64 tuổi() {
        return this?._v_tuổi ?? 0;
    }
}

void main() {
    ConChó s_chó = new ConChó();
    s_chó.đặt_tuổi(3);
    ConChó w_chó = s_chó;
    print(w_chó?.tuổi() ?? 0);
}
```

Direct reads of non-null value fields through `this?.` can be used as non-null values while the compiler can prove the receiver is alive. A string getter can use `return this?.v_tên;`. Calls, embedded ownership changes, and loops can make the compiler lose that proof. Use `??` when a potentially absent read needs to produce a non-null value.

## Constructors

A class can declare one `constructor(...)` per argument count. Its parameters follow the usual `v_` and `w_` rules. Call it with `new ClassName(...)` for a strong local or an embedded field. Use `list.add(new ClassName(...))` to construct an embedded list element. A class with no constructor supports default initialization with no arguments.

Fields start with their type defaults. Mutable and `final` instance value
fields may have declaration initializers. Each constructor runs these in
declaration order after base construction and before its remaining body.
A class with initializers and no written constructor has an implicit
zero-argument constructor. Every overload must initialize all final fields. Inside a constructor, `this.` accesses the object being initialized. The compiler prohibits passing, storing, or converting constructor `this` to a weak reference, and prohibits calling ordinary methods on it. Ordinary instance methods use weak `this?.`.

An embedded replacement is published after its constructor succeeds. A failed constructor cleans up the partial object and its children. The previous child stays installed until replacement succeeds.

```meo
class ConChó {
    string _v_tên;

    constructor(string v_tên) {
        this._v_tên = v_tên;
    }
}

void main() {
    ConChó s_chó = new ConChó("Mực");
}
```

## Class copies

An eligible class can be copied into a fresh strong local with
`new Class.copy(source)`:

```meo
class Engine {
    int64 v_power;
}

class Car {
    Engine e_engine;
}

void main() {
    Car s_original = new Car();
    s_original.e_engine = new Engine();
    s_original.e_engine?.v_power = 100;

    Car w_observed = s_original;
    Car s_copy = new Car.copy(w_observed) ?? new Car();
    s_copy.e_engine?.v_power = 250;
}
```

The source must be an explicit weak local or parameter of exactly the
destination class. A same-class fallback is required.

The destination must be a fresh strong local. The fallback is evaluated only
when the weak target is null or expired. Use a fresh constructor of the same
class, with any arguments that match its signature. Evaluate those arguments
only on the fallback path. A live weak source produces an independent copy, not a strong
owner for the original object. The form is not available for weak destinations,
embedded fields, static properties, returns, or ordinary function arguments;
assignment still never copies a class.

Copying creates a new independently owned object. Scalars, enums, flags,
nullable values and strings are copied with their
normal value semantics. Present owned collections are copied recursively;
an absent collection stays absent. An embedded child is duplicated with a
fresh identity and a new owner. Weak fields in the copy still observe the
original targets, even when those targets are also copied as children.
Static properties are not copied, and no user constructor runs. The copy
includes the complete base-class field layout. Generic classes and concrete
classes derived from generic bases are eligible; virtual dispatch and
interface implementations remain those of the concrete destination class.
The live source and each copied embedded object must match the destination
class exactly at runtime. A mismatch throws `InvalidCastException` at the
copy site. Neither mismatches nor allocation failures select the fallback.

Use `noncopyable class` to prohibit structural copying, including the
weak-source form with a fallback. This contextual modifier follows
`public` when present and can appear on either side of `abstract`.
The restriction applies to every generic specialization, every subclass
and any class that embeds such an object directly or transitively.
Weak references to the object remain eligible for copying. See
[identity and copying](class-copy-and-field-prefixes.md#identity-and-copying).

Abstract classes, interface declarations, generated capture/task/channel/isolate
types, and classes with an ineligible field are not copyable. Every instance
field, including inherited fields, must be recursively copyable. Callable
fields, native resources, buffers, pointers, tasks, isolates, and owned
collections of class instances are rejected. Recursive embedded class layouts
and copies exceeding 64 embedded/base levels are rejected. These checks apply
to embedded children and base classes too.

## Single class inheritance

Declare one base class with `extends`. Public and protected fields and methods are inherited. An underscore-prefixed member stays private to the class that declared it. Different classes can use the same private name independently.
An inherited method at the same argument count requires a valid override.
Another argument count adds an overload.

Instance fields and static properties share the same name checks. Neither can
hide a public or protected field, static property or method in the base chain.

A strong local, embedded field or embedded class element of a list, map or
set may construct a concrete subclass directly. For example,
`Animal s_pet = new Dog();` is valid when `Dog extends Animal`, even if
`Animal` is abstract. The binding exposes the declared type. Construction,
virtual dispatch and destruction use the concrete type. A base view shares
the original weak control block. Existing owners cannot move into these
slots. Collection types themselves remain invariant.

A derived constructor may place `super(...);` first. Its arguments can use constructor parameters. The base constructor completes before the derived constructor body runs. If the base accepts zero arguments, the compiler supplies an omitted `super();`. A derived class can also use default construction when its base can be constructed without arguments.

Every instance starts with its [field defaults](../../tests/fixtures/construction_defaults.meo),
including inherited defaults, even when no constructor is declared. For
example, an enum field starts at its first member in a local object, an
embedded child and an embedded list element alike.

During [embedded replacement](../../tests/fixtures/construction_partial.meo),
the new child has a temporary owner until construction succeeds. If a base
or derived constructor throws, cleanup releases the unfinished object and
its attached children. A failed replacement leaves the previous child in
place unless user code changed it or destroyed its owner. A successful
replacement expires weak references to the previous child and its descendants.

```meo
class ĐộngVật {
    string v_tên;

    constructor(string v_tên) {
        this.v_tên = v_tên;
    }
}

class ConChó extends ĐộngVật {
    int64 v_tuổi;

    constructor(string v_tên, int64 v_tuổi) {
        super(v_tên);
        this.v_tuổi = v_tuổi;
    }
}
```

A base-typed weak variable, field, or parameter can observe a derived object. All views share the same owner and weak control block. Cleanup invalidates weak views before reclaiming the object and releases fields from derived to base.

Concrete and generic classes can extend a specialized generic class. A generic derived class can forward its own type arguments:

```meo
class Item {}
class Box<T : object> {}
class ItemBox extends Box<Item> {}
class TaggedBox<T : object> extends Box<T> {}
```

Base constructors, protected members, virtual dispatch, inherited interfaces, and weak references use the ordinary inheritance rules for each specialization. Type arguments remain invariant. Cycles are rejected, and expanding specialization is limited by the compiler's generic class specialization limit. Extending a type parameter directly, such as `extends T`, is not yet supported.

## Protected and virtual members

Use `protected` before a field or method declaration to allow access from the declaring class and its subclasses. The member keeps its usual ownership or value prefix. A protected member uses a name without the private underscore.
Outside the declaring class, protected instance access requires a receiver
typed as the accessing subclass or one of its descendants.

Methods use static dispatch by default. Declare a base method with `virtual` and its replacement with `override`. An override matches the base return type, parameter types and named labels. It may widen protected access to public. For a protected virtual method, write `protected virtual` and `protected override`. Private methods cannot be virtual.

Use `super?.method(...)` in a derived instance method to call the base
implementation directly. The method selected in the base chain must have a
body. The current receiver stays weak. An expired receiver skips argument
evaluation and the receiver is checked again before the call.

```meo
class ĐộngVật {
    protected string v_tên;

    virtual string mô_tả() {
        return this?.v_tên;
    }
}

class ConChó extends ĐộngVật {
    override string mô_tả() {
        return `Chó: ${this?.v_tên}`;
    }
}
```

A virtual call selects the most-derived override on the live receiver, including when the caller holds a base-typed weak reference. The receiver stays weak throughout dispatch and the call.

## Abstract classes and interfaces

Use `abstract class` for a class that supplies shared state or behavior without allowing direct construction. An abstract class can have fields, constructors, ordinary methods, and bodyless `abstract` methods. Abstract methods are implicitly virtual. Concrete descendants must implement them with `override` before they can be constructed.

Generic classes may also be abstract, for example `abstract class Box<T : object>`. Each specialization follows the same construction, override, weak-reference, and cleanup rules. Abstract methods may declare their own type parameters under the [generic method rules](#generic-methods).

An `interface` lists public method signatures without bodies. A class declares interfaces with `implements` after its optional `extends` clause. Separate multiple interfaces with commas. A concrete class must supply a matching public implementation, which may be inherited. An ordinary method can implement an interface signature. Use `override` when replacing a virtual or abstract class method.

An abstract class may leave an interface method for a descendant to implement.
If several interfaces require the same method name and arity, one method must satisfy
them all. Incompatible signatures, including different named parameter labels,
are rejected when the abstract class combines the interfaces. Generic bounds
may differ if the implementation accepts every type each interface permits.
See [shared interface dispatch and weak lifetime](../../tests/fixtures/inheritance_contracts.meo).

```meo
import std.console { print };
interface CóÂmThanh {
    string âm_thanh();
}

abstract class ĐộngVật implements CóÂmThanh {
    abstract string âm_thanh();
}

class ConChó extends ĐộngVật {
    override string âm_thanh() {
        return "Gâu!";
    }
}

void main() {
    ConChó s_chó = new ConChó();
    CóÂmThanh w_âm_thanh = s_chó;
    print(w_âm_thanh?.âm_thanh());
}
```

An interface view is a `w_` reference to an object whose class declares that interface directly or inherits the declaration. Calls dispatch to the concrete implementation through `?.`. The interface view shares the object's owner and weak control block with its class views.

## Weak object returns

Functions and methods can return a weak class or interface reference with an explicit `weak` result type. Callable aliases use the same spelling:

```meo
weak T observe<T : object>(T w_value) { return w_value; }
alias Finder<T : object> = weak T Function(weak T);
```

The result is a non-owning weak handle. It can be null or expire when the
target's owner is destroyed or replaces a child. Meo rejects a return
when it can prove that the target belongs to the returning function.
This includes direct returns, local aliases, embedded children and
forwarding calls whose possible targets all return observations of local
owners. A fresh weak collection can also carry a proven local observation.
The compiler tracks the target independently of the collection's owner.
Returning a weak parameter is legal because the caller may still own
the target. See [callable ownership](functions-and-closures.md#callable-ownership)
for examples and the corresponding rule for bound methods.

Generic arguments can be inferred from parameters or an expected weak result type, or supplied explicitly. Function, method, and callable signatures must agree on the result's class or interface. Cleanup also applies on exceptions and runtime failures. See [52_callbacks](../../examples/52_callbacks/main.meo).

## Object casts

`value is Type` returns `true` when the live object has the given class or implements the given interface. It returns `false` for a mismatch, null, or an expired weak reference. It evaluates its source once and does not keep the object alive. A constructor may test `this` without letting it escape.

`value as? Type` checks the live object's runtime class or implemented interface and returns a weak `Type` reference, or `null` for a mismatch, null, or an expired reference. `value as Type` performs the same check but throws the catchable `InvalidCastException` on failure.

Sources may be strong owners, embedded children, weak references, or `null`; targets are classes or interfaces, including qualified and specialized generic types. Generic specializations have distinct identities. The source is evaluated once. A successful cast shares the weak control block and never owns or extends the object's lifetime, so access still uses `?.`:

```meo
Dog w_dog = w_animal as? Dog;
Named w_named = w_animal as Named;
print((w_animal as? Dog)?.name() ?? "not a dog");
```

### Smart-cast examples

A smart cast lets code use a weak local or parameter as the tested type inside a direct `if` true branch, without a separate cast:

```meo
import std.console { print };
class Animal {}
class Dog extends Animal {
    string name() { return "Rex"; }
}

string describe(Animal w_animal) {
    if (w_animal is Dog) {
        return w_animal?.name() ?? "expired";
    }
    return "not a dog";
}

void main() {
    Dog s_dog = new Dog();
    print(describe(s_dog)); // Rex
}
```

Nested direct tests on the same weak binding keep compatible types together.
For example, inside `if (w_base is Score<int64>)` followed by
`if (w_base is Label)`, the inner branch can call both `w_base?.score()`
and `w_base?.label()` and still read fields declared by `Base`. A function
taking `Score<T>` can infer `int64` there. Multiple matching specializations
require enough evidence to distinguish them or explicit type arguments.
See the [working example](../../tests/fixtures/smart_views.meo).

The declared type still controls assignment. Assigning a new `Base` to
`w_base` clears all the old proofs. The inner proof survives a join only when every
continuing path establishes it.

An explicit cast remains available when preferred:

```meo
string describeExplicit(Animal w_animal) {
    Dog w_dog = w_animal as? Dog;
    return w_dog?.name() ?? "not a live dog";
}
```

The smart-cast reference remains weak: the owner can destroy the object even within the branch, so `?.` and an expiration fallback are still needed. For example, given a live kennel containing a dog:

```meo
class Kennel { Dog e_dog; }

void showExpiration(Kennel w_kennel) {
    Animal w_pet = w_kennel?.e_dog;
    if (w_pet is Dog) {
        w_kennel?.e_dog = null;
        print(w_pet?.name() ?? "expired"); // expired
    }
}
```

An unchanged local keeps its tested type across `yield()` and `await`.
For example, after `w_pet is Dog`, you can still call
`w_pet?.name() ?? "expired"` when execution resumes. The owner may have
removed the dog while you waited. A closure or task that captures
`w_pet` starts with its declared type and must repeat the test.
See [suspension, captures and mutation](control-flow.md#suspension-captures-and-mutation).

Assigning the local invalidates its smart cast; test it again before using the new type:

```meo
class Cat extends Animal {}

void showReassignment(Animal w_animal, Cat w_cat) {
    if (w_animal is Dog) {
        print(w_animal?.name() ?? "expired");
        w_animal = w_cat;
        if (w_animal is Cat) {
            print("Now a cat");
        }
    }
}
```

After an `if`, the compiler keeps facts that hold on every path reaching
the next statement. A missing `else` contributes the false outcome. A path
that returns, throws, rethrows, breaks or continues does not participate
in that join. A write on a continuing path clears the old proof, including
when the write occurs inside another `if`.

```meo
string describeGuarded(Animal w_pet, string? v_prefix) {
    if (!(w_pet is Dog)) { return "other"; }
    if (v_prefix == null) { return "unnamed"; }
    return v_prefix + (w_pet?.name() ?? "expired");
}
```

Both guards leave a single continuing path. The string is present and the
weak reference can still expire. Separate branches can also establish
compatible views, such as two subclasses sharing a base or interface.
See [guard clauses](../../tests/fixtures/branch_guards.meo) and
[control transfers](../../tests/fixtures/branch_exits.meo).

A `while` test narrows the body on every iteration. After the loop, a
proof must hold both when the test fails and on every reachable `break`.

```meo
int64 countOrDefault(int64? v_n) {
    while (v_n == null) { v_n = 3; }
    return v_n;
}
```

A `continue` sends the current facts back to the next iteration. A `for`
source may be empty, so the body alone cannot guarantee a value after
the loop. Each switch arm starts with the facts available after evaluating
the subject. A call in one arm cannot invalidate the receiver in another.
After a switch expression, the receiver must still be live on every arm
to keep that guarantee. A switch statement joins local facts from reachable
arm exits and any unmatched path.

A catch can use a proof that holds on every failure path that can reach that handler.
For example, if `fetch()` throws before replacing a present local, the
catch can still read its old value. A later failure after a successful
replacement sees the new value.

```meo
exception Missing {}
exception Ready {}
int64 checked(int64? v_number) {
    try {
        if (v_number == null) { throw Missing(); }
        throw Ready();
    } catch (Missing v_missing) { return 0; }
    catch (Ready v_ready) { return v_number; }
}
```

Only the second throw can reach the `Ready` handler, so `v_number` is
present there. An earlier call with unknown exceptions could also reach
that handler and would require a fresh guard.

A `finally` block runs before a pending return, break, continue or exception
leaves the region. Its writes affect the resumed path. The finalizer itself
can also run during cancellation or fatal unwinding, so a value established
partway through the protected body may need another guard inside `finally`.
See [exception and cleanup control flow](control-flow.md#exception-and-cleanup-control-flow).

A short-circuit expression uses the facts that let execution reach its right operand.
Both of these expressions can call `ok()` on a `Dog` when `w_pet` is declared as `Animal`.

```meo
bool v_matches = w_pet is Dog && (w_pet?.ok() ?? false);
bool v_allowed = !(w_pet is Dog) || (w_pet?.ok() ?? false);
```

Negation swaps the true and false branches. Comparing a Boolean condition
with `true` or `false` has the corresponding effect, in either operand order.
For example, the `else` branch of `if (!(w_pet is Dog))` can use the Dog
view. A failed type test alone cannot establish a live target or a different
class. When multiple paths reach a branch, only shared type proofs survive.
The [Boolean examples](../../tests/fixtures/smart_boolean.meo) also show
why repeated type tests must still check for weak expiration.

Smart casts do not propagate into closure captures or apply to fields or collection elements. Constructor `this` cannot escape through a cast. See [83_object_casts](../../examples/83_object_casts/main.meo).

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
without extending its lifetime. The [cast lifetime test](../../tests/fixtures/nullable_cast_lifetime.meo)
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
[lifetime and cleanup example](../../tests/fixtures/coalesce_throw.meo).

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
indexed destinations are excluded. See [nullable promotion](../../tests/fixtures/nullable_promotion.meo)
and [revalidation after suspension](../../tests/fixtures/nullable_revalidate.meo).

Nullable fields, parameters, and return values use value semantics. A present value can be assigned to its nullable counterpart. Assign `null` to clear it. Equality distinguishes absence from `0`, `false`, and `""`. Use `??` to provide a fallback when an expression might yield null.

```meo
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

## Struct values

An ordinary `struct` declaration is a source error, including `public`
or generic declarations. The compiler reports the keyword even when no
code uses the declaration. Native records follow the
[scoped C pointer rules](#scoped-pointers-to-c-structs).

### Boundary records

Use `record` for a channel message, a [C export](#declaring-an-exported-c-layout)
or an [ordered reply text row](#ordered-synchronous-replies). A declaration
must participate in at least one of these uses. A nested record qualifies
through a field, collection member or supported C array. A typed
`Channel<T>`, `Sender<T>` or `Receiver<T>` supplies a channel use.
Add `public` before `record` for cross-module use.

```meo
record Item { final int64 v_id; string v_text; }
record Envelope { Item v_item; List<Item> e_items; }

Envelope payload(int64 v_id) {
    Item v_item = Item(v_id, "original");
    Envelope v_row = Envelope(v_item, new List<Item>());
    v_row.e_items?.add(v_item);
    return v_row;
}
```

The [complete example](../../tests/harness/struct_data_tests.py) sends
`Envelope` through a channel and then clears the sender's list. The receiver
still reads the original entry. See [channel snapshots](concurrency.md#using-channels)
for the byte budget, cancellation and receive rules.

* A public `v_` field holds a scalar, string, enum, flags, another record or
  a supported nullable value. An `e_` field owns a list, map or set.
  Check every element, key and value recursively. Nested collections use
  `embed`. Ordinary key and element restrictions still apply.
* No weak references, class instances, interface references, native
  pointers, callable handles or channel endpoints can occur anywhere in
  the data. In particular, both `List<weak Employee>` and
  `List<embed Employee>` are invalid. Use an employee ID or a nested
  record of the data to be copied.
* A default value uses the type defaults, including empty embedded slots.
  Positional construction supplies fields in declaration order. A `final`
  value field follows the same initialization rule and rejects later writes.
  Private fields, initializers, methods, custom constructors, static fields
  and generic record declarations are errors.
* Keep classes and records separate in both directions. Class fields,
  including private, static and weak collection fields, cannot contain a
  record at any depth. This includes nullable records, map keys and set
  elements. A concrete record field is invalid even in an unused generic
  class. A typed channel endpoint holds a handle and stores no message.
  A receive result includes its payload. Receive a record in a top-level
  function even when checking only status or using a temporary result.
* Use a top-level function to read a record into an object or construct a
  message from an object. Methods and constructors cannot take, return or
  use records or collections of records. This also covers temporary values
  and field initializers. See the [conversion example](../guides/class-migration.md#identify-the-boundary-before-choosing-a-record).
* Copying a record copies its owned collections. Records cannot be ordinary
  generic type arguments, closure captures or task or isolate results.
  A closure cannot retain a weak view of a collection of records either.
  Give a worker a typed endpoint and send the record through the channel.
* Each C boundary checks its own narrower representation and release rules.

### Migrating struct behavior

For a group of application fields use a class. Decide who owns it.
For a single number or text result, return that value directly.

```meo
import std.console { print };

class Bag {
    List<int64> e_items;
    constructor() { this.e_items = new List<int64>(); }
}

class Holder {
    Bag e_bag;
    constructor() { this.e_bag = new Bag(); }
    void add() { this?.e_bag?.e_items?.add(1); }
}

void main() {
    Holder s_h = new Holder();
    s_h.add();
    print(s_h.e_bag?.e_items?.count() ?? 0);
    s_h.e_bag?.e_items?.add(2);
    print(s_h.e_bag?.e_items?.count() ?? 0);
}
```

Both accesses reach the stored list and print 1 then 2. Replacing the
bag expires weak observations of the old child. Use
[explicit class copies](#class-copies) where independent state is needed.
A caller can create a destination and pass a weak observation for an
operation that updates several fields. See the
[migration guide](../guides/class-migration.md) for failure behavior,
collection keys and lifetimes.

## Multiple source files

Pass all files for one compilation unit to `meo`. Declarations are visible across those files, and file order does not control name resolution. An executable build requires one `void main()`. The generated C and executable use the first input file's basename. With `--emit-c`, an optional final `.c` argument selects the output path.

```powershell
meo main.meo calculations.meo
meo --emit-c main.meo calculations.meo combined.c
```

Functions and methods can call themselves or one another, including across the listed files. Recursive invocations have separate local bindings and follow ordinary cleanup rules.

## Function overloads and named parameters

Top-level functions, class methods and class constructors support overloading by parameter count. Calls select the overload by the total number of arguments. Two ordinary declarations in one scope cannot share a name and parameter count. A top-level generic declaration can have the same name and arity as an ordinary function. A call without type arguments selects the ordinary function first. Explicit type arguments select the generic declaration.

Use `Type.method()` for a static call, including an inherited or generic method.
The type name has no receiver that can expire. Use `??` only when the method
returns a nullable value. A weak instance still uses `?.`.
Class method selection precedes virtual dispatch. A method reference without
a call must identify a single arity.

Put named parameters in braces after any positional parameters. All named parameters are required. The `required` keyword is optional. After the positional arguments, supply each named argument once in the form `name = expression`. The named arguments may appear in any order.

```meo
import std.console { print };
int64 ghép(int64 v_gốc, {required int64 v_trái, int64 v_phải}) {
    return 100 * v_gốc + 10 * v_trái + v_phải;
}

void main() {
    print(ghép(1, v_phải = 3, v_trái = 2));
}
```

Arguments are evaluated from left to right as written at the call site,
then passed to the matching parameter slots. A label does not read or
assign a local with the same name. In `pick(v_n / 3, v_keep = v_n == 12, v_n = v_n / 2)`,
an input of 12 supplies the positional value 4, Boolean true and named
value 6. The local remains 12. See the [runnable example](../../tests/fixtures/named_equals.meo).

**Migration from earlier versions.** Replace `x` with `*` and arithmetical
uses of `:` with `/`. Colons remain part of enum and flags declarations,
generic constraints and switch labels. Named arguments use `=`. Callable
signatures and external C functions accept positional arguments only.

An absent receiver skips the arguments of a direct weak method call such
as `w_calc?.apply(argument())`. If the receiver expires during argument
evaluation, dispatch is skipped. A stored method reference is a callable
value. Calling `v_bound(argument())` evaluates the argument before checking
whether the bound receiver is still live. An explicit optional invocation
`v_bound?.(argument())` checks availability first and skips the argument
if absent. Otherwise arguments run in written order and the saved target
is checked again before dispatch. Neither form keeps the object alive. See the [invocation example](../../tests/fixtures/invocation_consistency.meo).

## Directory modules and imports

A named module begins with `module name;`. Its source directory must have the same name. The compiler uses the parent of the entry module directory as the project root. Given an entry file, it loads the `.meo` files in that directory and in the folders of modules they import. Each file in a named module declares the same module name. Files without a module declaration can still be listed together as one unnamed compilation unit.

Place imports after the module declaration. Unnamed files can begin with explicit `std.*` imports. Other imports require a named module. Imports are file-local. Files in the same module can use each other's top-level declarations without an import. Circular imports are compile-time errors.

| Syntax | Available in the importing file |
| --- | --- |
| `import geometry;` | Public declarations qualified by `geometry`, such as `geometry.Point`. |
| `import geometry as geo;` | Public declarations qualified by `geo`, such as `geo.Point`. The original qualifier requires its own import. |
| `import geometry { Point, rectangle_area };` | The selected public declarations under their original names, such as `Point` and `rectangle_area(...)`. |
| `import std.filesystem as fs;` | The built-in filesystem declarations qualified by `fs`. |
| `import std.console as console;` | The built-in console declarations qualified by `console`. |

Command-line builds accept `std.*` and the [legacy `builtin.*` spellings](core-packages.md#legacy-imports-in-828) for the same installed standard modules.

A file can combine qualified and selective imports of the same module. Each import binding must have a unique name in the file. A selected name also cannot conflict with a top-level declaration in the importing module. A selective import requires at least one name and allows a trailing comma. Each selected name must identify a public declaration, even if it is unused. For an overloaded function, only its public overloads are callable from another module. Wildcard imports are unsupported.

Top-level functions, classes and interfaces are module-internal unless declared `public`. A top-level name beginning with `_` stays private to its module and cannot be declared public. An underscore-prefixed class member stays private to its declaring class.

### Built-in console input

`std.console` and its compatibility spelling `builtin.console` provide synchronous, potentially blocking line input.

```meo
module app;
import std.console { print };
import std.console;

void main() {
    console.write("Enter a line: ");
    string? v_line = console.readLine();
    if (v_line == null) {
        print("End of input");
    } else {
        print(`You entered: ${v_line}`);
    }
}
```

`readLine()` removes the line ending (`\n` or `\r\n`). A blank line returns an empty string, while `null` means EOF occurred before any bytes of the next line. If EOF follows an unterminated final line, that partial line is returned; the next call returns `null`. Input is UTF-8. Invalid UTF-8 and I/O failures throw the catchable `console.ConsoleError`, which has `string v_operation`, `int64 v_code`, and `int64 v_offset` fields. Encoding errors have operation `encoding`, code `0`, and the byte offset of the invalid sequence; I/O errors have operation `read` and offset `-1`. Out-of-memory remains a fatal runtime failure with cleanup.

On a Windows console, an unmatched high surrogate immediately before CRLF raises an encoding error and consumes both line-ending characters. Ctrl+Z followed by Enter signals EOF and subsequent reads also return `null`. If text precedes Ctrl+Z on that line, the text is returned first. In redirected input, byte `0x1A` is ordinary input.

`write(string)` writes to standard output without appending a newline and submits it directly to the host before returning, so a prompt is visible before a subsequent `readLine()`. It throws `console.ConsoleError` with operation `write` for output or flush errors; encoding errors use the same contract as input. I/O error codes come from the host C runtime or, for Windows console calls, the Windows API. Output may already be partially written when an error is reported. Windows redirected output expands LF to CRLF. POSIX output preserves the supplied bytes.

`writeError(string)` has the same UTF-8 validation, newline, flushing, partial-write, and error behavior, but writes to standard error. Output and flush failures use operation `writeError`; encoding errors use operation `encoding`. It does not write to standard output.

On output failure, [`v_offset`](../records/audits/console-process-audit.md#l23-write-progress)
reports the confirmed source UTF-8 byte count accepted by the host for
synchronous and asynchronous calls. Zero means no bytes were accepted.
A byte stream can stop inside a scalar. Windows counts a complete surrogate
pair or expanded CRLF against the original UTF-8 input. A failure halfway
through either pair has no corresponding source offset and reports `-1`.
Repeating a message after partial or unknown progress can duplicate output.

The [asynchronous console functions](../records/audits/console-process-audit.md#asynchronous-console-operations-r7)
suspend the calling task and return the same result types as their synchronous
counterparts. Call them directly outside atomic blocks and cleanup.

```meo
module app;
import std.console as io;

void main() {
    io.writeAsync("Name: ");
    string? v_name = io.readLineAsync();
    if (v_name == null) {
        io.writeErrorAsync("End of input\n");
        return;
    }
    io.printAsync(v_name);
}
```

An overlapping read or concurrent async write to the same stream can
raise `ConsoleError("busy", 0, -1)`. Cancelling a pending async read
preserves input already collected by the adapter. The next synchronous
or asynchronous read resumes that line. For example, if the adapter
collected `hel` before cancellation and the user then enters `lo` followed
by Enter, the next read returns `hello`. Write failures report offset
-1 because delivery is uncertain. Retrying may duplicate output.
See [cancellation and host limits](../records/audits/console-process-audit.md#cancellation-and-input-recovery-r71).

For a complete interactive example including integer parsing, invalid-input retry, and EOF handling, see [78_console_input](../../examples/78_console_input/app/main.meo).

### Built-in process arguments

On Windows, Linux and macOS, import `std.process` or use the compatible `builtin.process` spelling.

| Function | Result |
| --- | --- |
| `process.argumentCount()` | Number of arguments, excluding the executable name, as `int64`. |
| `process.argumentAt(index)` | Argument at the zero-based `int64` index as `string?`, or `null` if the index is negative or out of range. |
| `process.setExitCode(code)` | Set the exit status to return when `main` finishes. |

Empty arguments are empty strings, not `null`. Windows uses `CommandLineToArgvW` rules; Linux and macOS borrow the host argument vector for the lifetime of the executable. Quoting and shell expansion happen before the program reads arguments. Each retrieved argument is copied to an independent UTF-8 string. A malformed UTF-16 argument on Windows or invalid UTF-8 argument on Linux or macOS throws `process.ProcessError` with operation `encoding` and the OS error code (`EILSEQ` on Linux and macOS). Other Windows failures use operation `arguments` and the Windows error code. The count does not decode argument contents. Out-of-memory remains a fatal runtime failure with cleanup. Other backends report `ProcessError` with operation `unsupported` and code `0`.

The exit code defaults to zero. `setExitCode` accepts an `int64` in the Windows unsigned 32-bit range `0`–`4294967295`; invalid values throw `ProcessError` with operation `exitCode` and code `0`, without changing the prior status. It does not terminate execution: normal returns, scope cleanup, and `finally` blocks still run, and the last valid value set before `main` returns wins. Uncaught exceptions and fatal runtime failures retain their failure status instead. Windows exposes all 32 bits; other operating systems may expose only the low 8 bits, so use `0`–`255` for portable scripts.

See [79_process_arguments](../../examples/79_process_arguments/app/main.meo) for a runnable example.

#### Streaming child processes

Revision 66 adds `std.io.Buffer.readPipeAsync(child, error, max, ms)` and
`writePipeAsync(child, ms)`. They wait for the corresponding pipe using
`waitAsync` and return a nullable byte count. A timeout returns `null`.
A completed attempt retains the underlying pipe's return convention.
Choose stderr with `error = true`. Keep both owners alive across suspension
and retry a partial transfer with the remaining budget.

`std.time.remainingMillis(start, budget)` uses a monotonic instant, rejects
negative budgets and clamps elapsed budgets to zero. `std.time.delayAsync(ms)`
suspends the calling task for a scheduler delay from 0 through 4294967294 ms.
See the [runnable example](../../examples/concurrency/README.md).

On Windows and experimental Linux, `std.process` also supports owned children with separate arguments and binary streaming:

```dart
List<string> s_arguments = new List<string>();
s_arguments.add("--version");
List<string> w_arguments = s_arguments;
process.ChildProcess s_child = new process.ChildProcess("program", w_arguments);
NativeBuffer s_bytes = new NativeBuffer(4096);
```

`ChildProcess` is an ordinary owning class. A fresh strong local or an
embedded field owns its private native resource. A weak reference does
not keep the child alive. Owners cannot be copied or captured by a closure.
The constructor accepts a weak `List<string>`; a null or expired list throws `ProcessError`. Arguments are borrowed only during construction. The executable and arguments are separate; no shell is invoked implicitly. On Windows, an absolute path is used directly; a bare name is looked up with `SearchPathW` using the current `PATH`, adding `.exe` if there is no extension. `PATHEXT` is not used. Windows relative paths containing separators are not yet supported; relative `PATH` entries are relative to the working directory. Windows command-line quoting targets the usual Windows argument parsing rules; programs with custom parsers may interpret arguments differently. Linux uses `posix_spawnp`, accepts relative paths, and requires `posix_spawn_file_actions_addclosefrom_np` to prevent unrelated descriptor inheritance; if unavailable, launch reports `platform` with `ENOSYS`. macOS uses `posix_spawn` with close-on-exec by default. For a name without a slash, the process package searches `PATH` in order, using the system default when unset and the current directory for empty entries. An executable text file without a recognized interpreter reports `start` with `ENOEXEC`. No shell retry occurs. Executable and argument strings must be UTF-8 and contain no NUL.

For Android feasibility testing, generated C uses a separate child-launch path
that requires kernel and sandbox support for `close_range` with
`CLOSE_RANGE_CLOEXEC`; syscall errors report a `start` error. A sandbox that
terminates the child for a forbidden syscall can instead expose a signal exit
status. This does not yet make Android a supported compiler target.

| Method | Result |
| --- | --- |
| `readStdout(buffer, offset, length)`, `readStderr(buffer, offset, length)` | Bytes copied, `0` for no progress, or `-1` for EOF. |
| `writeStdin(buffer, offset, length)` | Bytes accepted into bounded runtime storage, or `0` if busy. Acceptance does not guarantee delivery; a later operation can report a write failure. |
| `closeStdin()` | `true` when closed (including an already-closed stdin), or `false` while a write is pending. |
| `wait(interests, timeoutMs)` | A `process.StreamReady` flags value with the requested ready streams and/or `Exit`; `none` on timeout. |
| `waitAsync(interests, timeoutMs)` | Same readiness result as `wait`. Parks the task until an event or deadline and rechecks the requested interests. Cannot run inside atomic blocks or cleanup. |
| `exitCode()` | `int64?`: `null` while running, otherwise the exit status. Windows returns the unsigned 32-bit status; Linux returns `128 + signal` for signal termination. |

`yield()` gives the next runnable task a turn. `yield(delayMs)` accepts
one positional `int64`. A positive delay parks a scheduled task on the
monotonic deadline queue. A nonpositive value acts like `yield()`.
Without a task scheduler both forms evaluate arguments and continue
immediately. Neither form is a wall-clock sleep guarantee.
[Child readiness](../records/audits/console-process-audit.md#child-ownership-and-readiness)
uses timed yields only when a scheduler is present.

Read and write operations require a strong local `NativeBuffer`, a nonnegative buffer offset, and a positive length within the buffer. Transfers can be partial; callers must retain unsent data and retry. The runtime does not retain the caller's buffer after a method returns. `StreamReady` flags are `Stdout`, `Stderr`, `Stdin`, and `Exit`. A timeout of `-1` waits indefinitely; `0` polls; finite timeouts are milliseconds through `4294967294`. EOF counts as read readiness. Wait only reports requested interests, so omit stdin when waiting only for output. Service both output streams and stdin as needed: an ignored full output pipe can block the child, including when waiting for exit.

Failures throw `process.ProcessError` with an operation and OS error code. If stdin has failed or been closed, waiting for stdin readiness reports an error; unrelated stdout and stderr can still be drained. Other backends report `unsupported`. Scope exit, return, exception and fatal cleanup request termination of the owned Windows job or POSIX process group and release handles. Descendants that leave the group can survive. See [process cleanup](../records/audits/console-process-audit.md#process-cleanup) for the 250 ms wait budget, exit status retention and host requirements. Windows reserves a completion callback before launch so pending pipe storage can outlive scope cleanup safely. Linux and macOS reserve shared reaping capacity before spawning. Linux and macOS use nonblocking pipes, report bytes actually written without retaining a pending write, and use pidfd and kqueue respectively for [exit notifications](../records/audits/console-process-audit.md#child-ownership-and-readiness). Cleanup failures are reported, but the OS may refuse termination or handle release. Tests cover full-duplex binary pressure, timeouts, EOF, launch errors, exceptions, and allocation and handle cleanup; they are not a formal leak-freedom proof.

On Windows, if terminating a child fails with access denied, cleanup waits up to 250 ms for its process handle to signal: the child may already be exiting. If exit is not confirmed, cleanup reports the termination failure; a failed confirmation wait is also reported. A slowly exiting child can therefore still produce a warning, and a genuine OS refusal cannot be guaranteed to stop the child.

See [89_process_streams](../../examples/89_process_streams/app/main.meo) for a runnable example that closes stdin and prints stdout and stderr bytes.
See [90_process_utf8](../../examples/90_process_utf8/app/main.meo) for a full-duplex example with explicit UTF-8 conversion. Child output is not necessarily UTF-8; use the binary API when its encoding is unknown.
See [80_cli_status](../../examples/80_cli_status/app/main.meo) for stderr and exit-code handling.

### Native readiness declarations

A named module with a native provider can declare its owner types and
operations in one module-level block. The following [Signal fixture](../../tests/fixtures/ready_source.meo)
uses a [private C provider](../../tests/fixtures/ready_signal.h).

```meo
extern "C" readiness {
    provider signal_provider;
    owner Signal;
    open Signal empty() signal_empty;
    openWait Signal waitFor(int64, bool, string) signal_create;
    query Signal value signal_value;
    close Signal close;
}
```

The clause names are contextual. Declare the provider first, then owners,
then operations. Owner and operation names are public. C symbols remain
private. Keep the module's private error adapter and the manifest's inline
native inputs. Do not repeat the block in `native.readiness`.

The [seven operation shapes](../records/phase-10/phase-10-readiness.md#1041-signature-mapping)
determine result type, receiver, buffer access and suspension. Use a direct
strong local initializer such as
`sig.Signal s_watch = sig.waitFor(42, true, "abc", 5000);`.
The final optional timeout is in milliseconds. Typed factories take
positional int64, bool or counted string arguments. Empty parentheses
declare zero parameters. Omitting the list preserves the legacy string
and int64 pair. Keep the [owner and cleanup rules](../records/phase-10/phase-10-readiness.md#1044-ownership-and-effects).

### Built-in TCP

Desktop executables can open TCP connections using `std.net`. Its
[readiness block](../../stdlib/net/src/net/ready.meo) declares both
owners and their operations. This
example binds an ephemeral loopback port, connects a client, and sends one
byte to the accepted stream:

```meo
module example;
import std.console { print };
import std.net as net;

void main() {
    try {
        net.TcpListener s_server = net.listen("127.0.0.1", 0);
        net.TcpStream s_client = net.connectAsync("127.0.0.1", s_server.localPort(), 5000);
        net.TcpStream s_peer = s_server.acceptAsync(5000);
        NativeBuffer s_data = new NativeBuffer(2);
        s_data[0] = 42;
        s_client.writeAsync(s_data, 0, 1, 5000);
        int64 v_count = s_peer.readAsync(s_data, 1, 1, 5000);
        if (v_count == 1) { print(s_data[1]); }
    } catch (net.NetworkError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code);
    }
}
```

Use numeric IPv4 or IPv6 addresses, such as `"127.0.0.1"` or `"::1"`.
Zone IDs are unsupported. See the
[network package guide](../guides/phase-24.md) for hostname lookup,
UDP, TCP options and half-close, HTTPS and WebSocket framing.
`listen(address, port)` binds synchronously to the specified interface;
`"0.0.0.0"` and `"::"` bind all interfaces of their respective family.
IPv6 listeners are IPv6-only. Ports are `int64` from 1 to 65535; among TCP operations only
`listen` accepts 0 to request an OS-assigned port. `localPort()` on the
listener returns the bound port.

`TcpListener` and `TcpStream` can be strong locals, initialized directly by
`listen`, `connectAsync` or `acceptAsync` as shown. They have one owner,
cannot be copied, and close automatically on scope exit, including on
exceptions or cancellation. Explicit `close()` is idempotent. Closing the
listener does not close accepted streams.

`connectAsync(address, port)`, `acceptAsync()`, `readAsync(buffer, offset, length)`
and `writeAsync(buffer, offset, length)` accept an optional final `int64`
timeout in milliseconds. Omit it or pass `-1` to wait indefinitely. `0`
does not wait for a future readiness notification. The deadline covers the
whole operation, not each retry. These calls suspend the current task as
needed and return their result directly, not a `Task`. Do not call them
in `finally`. For concurrent work, start a separate `async` block and
create its socket inside that block, or use the experimental indexed
access below for a stream accepted directly into a static map.

Use a strong `NativeBuffer` local with a nonnegative byte offset and a
positive length within its bounds. Both transfers return an `int64` count.
A read returns available bytes, possibly fewer than requested, or zero at
EOF. Only the returned range changes. A write borrows the stable range for each send and
returns its full length once accepted by the local TCP stack. This is not
confirmation of receipt. A failed or timed-out write may already have sent
a prefix; retrying the whole message can duplicate bytes.

Catch `net.NetworkError` for invalid input, timeout, resource limits and OS
failures. `string v_operation` identifies the step (`address`, `port`,
`range`, `timeout`, `startup`, `socket`, `bind`, `listen`, `localPort`,
`connect`, `accept`, `watch`, `read`, `write` or `close`). `int64 v_code`
is platform-specific. Exhausting [shared capacity](../architecture/runtime.md#asynchronous-operation-limits)
reports `watch` when a watch slot is unavailable. Out-of-memory remains fatal with cleanup. See the
[runtime limits and cancellation rules](../architecture/runtime.md#public-tcp).

#### Static TCP stream maps

The Phase 28 experiment supports one additional construction site for an
accepted connection. The isolate owns a strong class static map. The map
owns each stream as an embedded child from construction. A same-isolate
task can use a copied key. No function-local strong binding changes owner.

```meo
import std.net;

class Server {
    static Map<int64, embed net.TcpStream> s_peers = new Map<int64, embed net.TcpStream>();
}

void serveOne() {
    net.TcpListener s_listener = net.listen("127.0.0.1", 8080);
    int64 v_id = 1;
    Server.s_peers.insert(v_id, s_listener.acceptAsync(3000));
    try {
        Task<void> s_job = async {
            NativeBuffer s_bytes = new NativeBuffer(1024);
            int64 v_n = Server.s_peers[v_id]?.readAsync(s_bytes, 0, 1024, 1000) ?? 0;
            if (v_n > 0) {
                Server.s_peers[v_id]?.writeAsync(s_bytes, 0, v_n, 1000);
            }
        };
        await s_job;
    } finally { Server.s_peers.remove(v_id); }
}
```

Only `insert(key, listener.acceptAsync(...))` constructs a stream entry.
An already bound stream cannot be inserted. The map checks the key before
acceptance and at publication. A duplicate fails under the ordinary map
rules. Failed construction, cancellation or allocation failure releases
any unpublished socket. Other entries remain accessible while accept waits.

Use `map[key]?.readAsync(...)` or `map[key]?.writeAsync(...)`. Both return
`int64?`. A missing key skips argument evaluation and returns `null`.
If argument evaluation removes the original entry, the call also returns
`null`, even if the key has been reused. A read returning zero means EOF.
A conflicting transfer while a wait is parked raises `NetworkError` with
operation `busy`. Removing a parked connection wakes its operation with
`watch` and defers native close until the wait registration is removed.

The map supports `count`, `isEmpty`, `containsKey`, `remove` and `clear`.
It cannot expose a stream through iteration, a standalone index, a weak
binding or a copy. Use a fresh ID per client until all tasks holding the
old ID have finished. A later lookup by number sees the current entry.
Keep admission bounded and remove entries in cleanup. A handler finishing
or being cancelled does not remove its map entry. Remaining entries close
at isolate shutdown. Static maps are separate in each isolate.

### Built-in filesystem

The Windows x64 compiler and experimental Linux driver provide synchronous, potentially blocking text reads and writes, bounded binary file reads and writes, file creation and truncation, metadata, and directory operations. Synchronous functions with value-only signatures may also be used as callables. Desktop executables also support [asynchronous text reads](#asynchronous-text-reads).

```meo
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    NativeBuffer s_bytes = new NativeBuffer(1024);
    try {
        NativeBuffer w_bytes = s_bytes;
        int64 v_count = fs.readAt("data.bin", w_bytes, 0);
        print(v_count);
    } catch (fs.FileError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code);
    }
}
```

`std.filesystem` is distinct from user modules, including a module named `filesystem` or `builtin`. The default qualifier is `filesystem`; aliases and selective imports also work. Standalone source files can also use `std.*` imports.

`readAt` takes a UTF-8 `string` path, a mutable local or scoped `NativeBuffer`, and a nonnegative `int64` byte offset. Arguments are evaluated left to right. It opens the file, seeks, reads at most the buffer capacity, and closes the handle before returning the `int64` byte count. Reads may be short; only the returned bytes are valid. A zero-capacity read returns zero on success, but does not establish EOF and still validates, opens, seeks, and closes the file. Concurrent changes are not a snapshot.

Invalid UTF-8 or embedded NUL in paths, empty paths, invalid UTF-8 when reading text, negative offsets, directories, non-disk files, invalid write ranges, and OS failures throw `filesystem.FileError`. Its fields are `string v_operation`, `int64 v_code`, `bool v_closeFailed`, and `int64 v_closeCode`. The operation is `platform`, `path`, `offset`, `length`, `range`, `open`, `type`, `seek`, `read`, `write`, `truncate`, `metadata`, `mkdir`, `list`, `encoding`, `limit`, `remove`, `rmdir`, `rename`, `busy`, `worker`, or `close`; codes are native OS error codes: Windows codes on Windows and `errno` values on Linux. For example, invalid lengths use `length` with `ERROR_INVALID_PARAMETER` on Windows or `EINVAL` on Linux; an offset-plus-length overflow uses `range` with `ERROR_ARITHMETIC_OVERFLOW` or `EOVERFLOW`, respectively. If close also fails after another failure, the primary operation and code are preserved and the close fields report the secondary error. A close-only failure is reported as `close` and also sets the close fields. The read destination or file being written may already be modified on failure. Every acquired handle is closed once before reporting the result; an OS close failure is reported but may not guarantee that the OS released the handle. Out-of-memory remains a fatal runtime failure with cleanup.

Paths are UTF-8 strings; invalid or unrepresentable paths and directory entry names are errors rather than silently replaced. Native error codes and host path semantics differ by OS. Other text encodings, recursive traversal, persistent file handles, async writes and additional platform implementations remain future work.

#### Asynchronous text reads

```meo
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        string v_text = fs.readTextAsync("message.txt");
        print(v_text);
    } catch (fs.FileError v_error) {
        print(v_error.v_operation);
    }
}
```

`readTextAsync(path)` suspends only the current task and returns
an independently owned `string`, not a `Task<string>`. Do not add `await`.
To overlap several reads, start each in an `async` block. This direct-call
API requires an executable scheduler and cannot suspend in `finally`.

Use `fs.readTextAsync("message.txt", 65536)` to impose an optional
nonnegative `int64` byte limit. Neither form reserves the maximum up front.
The file must be regular
and contain strict UTF-8. An exact fit succeeds; a larger file reports
`limit`, a negative bound reports `length`, and invalid UTF-8 reports
`encoding`. No partial text is returned. Catch `FileError` as for `readText`.
The operation `busy` means the [file pool](../architecture/runtime.md#bounded-file-workers)
cannot admit the request or grow its buffer within the shared byte budget.
The default file budget is 16 MiB across all outstanding reads, including paths
and chunk headers. The [process limits](../architecture/runtime.md#asynchronous-operation-limits)
also apply. A large explicit limit does not consume that budget
unless data is read. The call does not wait for capacity or return partial text.
`worker` means native thread creation failed. Cancellation discards the
result but cannot forcibly interrupt an active OS call.

From standard library revision 66, `fs.writeTextAsync(path, text)` stages a
copy of the path and UTF-8 bytes and suspends the caller during the worker
operation. It has the create and truncate behavior of `writeText`. Catch
`FileError` for admission, worker, path, write and close failures.
Cancellation stops delivery and cannot undo a partial write or prevent a
worker already running from finishing.

#### ASCII text files

ASCII is a subset of UTF-8, so the text APIs can read and write ASCII files:

```meo
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        fs.writeText("ascii.txt", "Hello, ASCII!");
        string v_text = fs.readText("ascii.txt");
        print(v_text);
    } catch (fs.FileError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code);
    }
}
```

`writeText` creates or replaces the file. The text APIs do not restrict strings to ASCII: non-ASCII text is written as UTF-8, and a legacy single-byte encoding with bytes that are not valid UTF-8 is rejected by `readText`.

#### Binary files

Use `NativeBuffer` for arbitrary bytes, including values that are not valid UTF-8. This example creates a new file without overwriting an existing one:

```meo
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        NativeBuffer s_bytes = new NativeBuffer(4);
        s_bytes[0] = 0;
        s_bytes[1] = 255;
        s_bytes[2] = 65;
        s_bytes[3] = 128;
        fs.createFile("meo-binary-example.bin");
        NativeBuffer w_bytes = s_bytes;
        int64 v_written = fs.writeAt("meo-binary-example.bin", w_bytes, 4, 0);
        print(v_written);
        if (v_written != 4) {
            print("Short write");
            return;
        }

        NativeBuffer s_read = new NativeBuffer(4);
        NativeBuffer w_read = s_read;
        int64 v_count = fs.readAt("meo-binary-example.bin", w_read, 0);
        print(v_count);
        int64 v_index = 0;
        while (v_index < v_count) {
            print(s_read[v_index]);
            v_index = v_index + 1;
        }
        if (v_count != 4) {
            print("Short read");
        }
    } catch (fs.FileError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code);
    }
}
```

The example reports a short write instead of assuming all four bytes were saved, and inspects only the bytes actually read. For larger files, repeat reads with an updated file offset; a short positive read does not by itself establish EOF. On a short write, retry the unwritten suffix at the updated offset; `writeAt` always starts at index zero of the buffer, so move the suffix to the front before retrying. Stop and report an error if a nonempty write returns zero, rather than looping forever. `writeAt` requires an existing file and does not truncate it.

#### UTF-8 text reads

```meo
try {
    string v_message = fs.readText("message.txt");
    print(v_message);
} catch (fs.FileError v_error) {
    print(v_error.v_operation);
    print(v_error.v_code);
}
```

`fs.readText(path)` reads the entire file without a caller-specified size limit. `fs.readText(path, maxBytes)` provides an optional safety limit. Both return an independently owned string containing the file as strict UTF-8, including any embedded NUL or byte-order mark. The nonnegative `int64` limit counts file bytes, not characters: an empty file succeeds with a zero limit, and a file exactly at the limit succeeds. A negative limit reports `length`; exceeding the limit reports `limit`; malformed or truncated UTF-8 reports `encoding`. On Windows these use `ERROR_INVALID_PARAMETER`, `ERROR_INSUFFICIENT_BUFFER`, and `ERROR_NO_UNICODE_TRANSLATION`, respectively; on Linux and macOS they use `EINVAL`, `EFBIG`, and `EILSEQ`. No partial string is returned.

Arguments are evaluated left to right. Both overloads read incrementally and continue after short reads until EOF, rather than relying on file size metadata. The bounded overload probes for one additional byte at its limit. The overload without a caller-specified limit is still constrained by the maximum `int64` byte length and available memory; exceeding the representable byte limit reports `limit`, while managed allocation failure raises `OutOfMemoryException`. The completed string and its growing buffer must fit in memory.

The result is not a snapshot of a concurrently changing file, and reaching EOF does not prevent later changes. The handle is closed before returning or reporting an error, preserving secondary close failures. Both the handle and the growing buffer are tracked for cleanup on allocation failure. Memory grows with the data read rather than being allocated from `maxBytes` up front.

#### UTF-8 text writes

```meo
try {
    fs.writeText("message.txt", "Hello, Meo!");
} catch (fs.FileError v_error) {
    print(v_error.v_operation);
    print(v_error.v_code);
}
```

`fs.writeText(path, text)` returns `void`. It creates a missing file or truncates and replaces an existing file, without creating parent directories. The string's UTF-8 bytes are written exactly, including embedded NUL or a byte-order mark; no terminator or newline is added. An empty string creates or truncates the file to zero bytes. Arguments are evaluated left to right before opening the file.

The operation retries short writes until all bytes are written; a successful write that makes no progress reports `write` with `ERROR_WRITE_FAULT` on Windows or `EIO` on Linux and macOS. Open, type, write and close failures use the `FileError` contract, including secondary close errors. Creation or truncation happens before writing, so even a later write or close failure can leave the file empty or partially written. The operation is not atomic, does not isolate concurrent changes, follows host path and link semantics, and does not guarantee durable storage. There is no fallible allocation while the file handle is live.

#### Staged text saves

```meo
module app;
import std.console { print };
import std.filesystem as fs;

void main() {
    try {
        fs.saveText("settings.txt", "theme=dark");
    } catch (fs.FileError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code);
    }
}
```

`fs.saveText(path, text)` returns `void` and creates or replaces the destination with the string's exact UTF-8 bytes. Unlike `writeText`, it first creates an exclusive temporary file in the destination directory, writes all bytes, and then asks the OS to rename that file over the destination in one operation. It does not create parent directories. The destination is not modified by this operation before the rename succeeds; short writes are retried and a zero-progress write reports an error.

Pre-replacement failures preserve the destination, except for independent concurrent changes. A failure during the final close is reported as `close` **after** replacement may already have succeeded. Other failures preserve the primary `FileError` and report a secondary close failure in its close fields. If the OS refuses to delete a temporary file after an error, a cleanup diagnostic including its name is written to stderr and the file may remain. Process termination or a system crash can also leave a temporary file behind.

Replacement behavior and atomic visibility depend on the host filesystem and its sharing and link semantics. The new file may have different metadata, permissions, hard-link relationships, or link behavior from the previous destination; existing metadata is not copied. This operation does not guarantee durable storage after a crash. It allocates its path and rename buffers before acquiring the temporary handle, tracks them for cleanup, and does not perform fallible runtime allocations while that handle is live.

#### Bounded writes

`fs.writeAt(path, buffer, length, offset)` writes up to `length` bytes from a local or scoped `NativeBuffer` (including a read-only parameter) at a nonnegative byte offset. The length must be nonnegative and no greater than the buffer capacity; the offset plus length must fit in `int64`. Arguments are evaluated left to right. Invalid paths or ranges are catchable `fs.FileError`s and do not modify the file.

The operation opens an **existing** file only, without creating or truncating it. It may extend the file; the contents of any gap created by writing beyond EOF are not guaranteed. The result is the number of bytes written, which can be less than requested. A zero-length write still validates, opens, seeks and closes the file, but does not establish that a nonzero write would succeed.

Open, type, seek, write and close failures use the existing `fs.FileError` contract, preserving a secondary close error. Every acquired handle is closed once before returning or reporting an error; an OS close failure cannot guarantee that the OS released it. A failure may leave partial file changes and does not report a byte count. Writes are not atomic, do not provide a snapshot against concurrent changes, and do not guarantee durable storage. There is no fallible allocation while the file handle is live.

#### File creation and truncation

`fs.createFile(path)` creates an empty file exclusively and returns `void`. It fails with an `open` error if the path already exists and does not create parent directories or replace existing files.

`fs.truncateFile(path, length)` returns `void` and changes the length of an existing regular file to a nonnegative `int64` byte count. Shrinking discards the removed bytes; extension is allowed, but newly added bytes are unspecified. The path and length arguments are evaluated left to right. Invalid lengths are reported before the file is opened. `readAt` and `writeAt` do not create or truncate files.

Both operations validate the opened handle's type and close it before returning or reporting a `FileError`. Creation may already have succeeded when a later type or close error is reported. Truncation is not atomic or rollback-safe: a failure, including close failure, may leave the file changed. Neither operation guarantees durable storage, isolates concurrent changes, or prevents the OS from following links in the path. Flushing and persistent handles remain future work.

#### Metadata and directories

`fs.info(path)` returns `fs.FileInfo` with `bool v_exists`, `fs.PathKind v_kind`, and `int64 v_size`. Kinds are `Missing`, `File`, `Directory`, and `Other`; size is the byte size for a file and `-1` otherwise. Missing paths are not errors. Links are followed, so a dangling link is missing. Other failures, including a file size that cannot fit in `int64`, are errors.

`fs.createDirectory(path)` exclusively creates one directory, without creating parents; an existing path is an error. Once created, the directory may remain even if a subsequent failure is reported.

`fs.listDirectory(path, w_names, maxEntries, maxBytes)` returns `void` and replaces the contents of the live weak list argument only after successful enumeration and close. It lists immediate entry names, excluding `.` and `..`; order is unspecified and concurrent changes are not a snapshot. Both limits are nonnegative `int64` values; `maxEntries` bounds the number of names and `maxBytes` bounds their combined UTF-8 byte lengths, excluding terminators. A missing destination at commit reports `output`. Exceeding either limit reports `limit`; a failure leaves the destination unchanged. The destination must not be actively iterated. Arguments are evaluated left to right, and path and search handles are cleaned up on allocation failure as well as normal error paths.

`fs.removeFile(path)` removes a file, and `fs.removeDirectory(path)` removes an empty directory without recursive deletion. `fs.rename(source, destination)` moves or renames a file or directory without replacing an existing destination or copying across filesystems. On Linux this requires `renameat2` with `RENAME_NOREPLACE` support from the kernel and filesystem. macOS uses `renamex_np` with `RENAME_EXCL`. Unsupported systems report a `rename` error without falling back to a race-prone replacement. Missing sources and OS errors are reported as `FileError`; paths are evaluated left to right. These operations are synchronous and subject to host filesystem link, sharing, and concurrency semantics.

### Package/build milestone

Packages add a local-only layer over the directory-module and import rules above. Each package has a `meo.toml` manifest and a required `src` directory at its root. A library may have an empty `src`; an application still requires its selected entry file. A package explicitly declares whether it is an application or a library.

The Windows compiler and experimental Linux driver support `meo build` for application packages and standalone C-library packages. The experimental macOS driver supports application packages with local source dependencies, but not standalone C-library package outputs. Remote dependencies are deferred.

For local-only applications, `meo update` can create or refresh a `meo.lock` graph. If one exists, builds reject dependency-graph changes until it is updated; local source edits do not make it stale. `meo build --locked` requires a current lockfile, and `--offline` is accepted for local-only builds. Targeted updates and Git dependency fetching are not yet implemented.

Package names follow Meo module-identifier rules, including supported Unicode identifiers. Package and module names are case-sensitive; module declarations must match directory names exactly. The build tool reports an error if the host filesystem cannot represent or distinguish required names, including case-insensitive path conflicts, or if a required directory or output name is invalid.

Discover modules in immediate subdirectories of `src`; a directory is a module only if it directly contains at least one `.meo` file. Empty directories and directories without directly contained `.meo` files are not modules; importing one reports a missing module. Nested module discovery is deferred. For example, `.meo` files directly inside `src/geometry` belong to `module geometry;`. Discover visible module names to detect collisions, but compile and validate only the entry module and modules reachable from it through imports.

For reachable modules, every directly contained `.meo` file must declare the directory's module name. Missing or mismatched declarations are errors identifying the file. A missing import reports the importing file and requested module; a visible-name collision reports both package locations. Non-`.meo` files and nested directories are ignored for module discovery.

Process a module's source files in lexicographic UTF-8 filename byte order, without locale-dependent sorting. This is compiler processing order, not an initialization order.

After resolving symbolic links, the application entry and module source files must remain within their package's canonical `src` directory. Dependency paths may point to other packages.

The following illustrates the manifest shape:

```toml
[package]
name = "shop"
kind = "application"
version = "0.1.0" # optional metadata
# entry = "src/shop/main.meo" # optional override

[dependencies]
geometry = { path = "../geometry" }
```

An application defaults to `src/<package-name>/main.meo` and can override its entry with a `.meo` file directly inside one of its own `src/<module>/` directories. An override must be relative to the declaring manifest; absolute paths are rejected. A library declares `kind = "library"` and has no application entry. The optional version is release metadata and does not participate in dependency matching. Installed standard library packages must declare the positive integer `package.stdlib_revision`. Applications omit it. See [compiler compatibility](core-packages.md#compiler-compatibility-in-827).

The reader supports TOML 1.0 syntax and then validates the Meo schema. The `[package]` table is required, with required string fields `name` and `kind`; `version` and application `entry` are optional strings. The `[dependencies]` table is optional; each dependency entry requires a `path` string. Equivalent TOML table forms are accepted.

Manifest validation is strict: invalid TOML, missing required fields, unknown fields, incorrect field types, invalid package kinds, dependency-name mismatches and library application entries are errors. Diagnostics identify the manifest path and offending field where possible. Version-format rules are deferred.

Each dependency `path` is a nonempty string naming a package directory containing `meo.toml`, not the manifest file itself. Paths must be relative to the declaring manifest and may use `..` to reach other packages; absolute paths are rejected. A missing directory or manifest is an error. A dependency key must match the target package's declared name. Dependencies must be library packages. A package's identity is its canonical filesystem location, including resolved symbolic links. Within a build, a shared dependency at the same canonical location is built once; different locations remain distinct even if their package names match. Missing packages and dependency cycles are errors; dependency and source resolution must be deterministic.

A package can import its own modules and those of its directly declared dependencies, but does not automatically gain access to transitive dependencies. Module identities are package-scoped, so different packages can each have a `helpers` module when those modules are in separate visibility scopes. If two different modules named `helpers` are visible to the same package, that collision is an error even if neither module is imported. For example, an app directly depending on two libraries that each expose `helpers` has a collision. Existing import syntax is retained.

#### Planned Git dependencies

Git dependencies are **not implemented**. The first planned version accepts a Git URL and exactly one of `tag` or `rev` (a full commit hash), with an optional `subdir` for a package below the repository root. A Git dependency cannot also specify `path`, and the dependency key must match the package name. Branches and semantic-version range solving are deferred.

A build may contain multiple versions of the same Git package. For example, A may depend on C at one commit while B depends on C at another. Those are distinct package instances: their modules and named types are distinct, and a value of a type from one instance is not interchangeable with the corresponding type from the other. Instances share one cached package when the declared repository URL, resolved commit, and resolved package subdirectory match. Repository URLs are compared exactly as declared: differently written HTTPS and SSH URLs are distinct identities. Normalize repository-relative subdirectory paths and resolve symlinks before comparing them; reject paths escaping the checkout.

The existing visibility rules still apply. A and B can each import their own version of C without exposing it automatically to their dependents. If two distinct package instances expose the same module name directly to a single package, that is a visible-module collision, even when neither module is imported.

Git packages may use relative path dependencies within the same checkout, including sibling packages; after resolving symlinks, these paths must stay inside that checkout. Ordinary local packages retain their existing path rules. Git access supports HTTPS and SSH using the user's Git authentication configuration. Manifests and lockfiles must not contain passwords or access tokens. The first implementation uses an installed Git executable and reports clearly when a required Git operation cannot run. Git submodules and Git LFS are deferred: they are not fetched automatically, and required usage is reported as an error. Signed commits and tags are not required initially.

The application-root `meo.lock` is a deterministically generated TOML file intended to be committed to version control. It covers the application's entire dependency graph; dependency packages' own lockfiles do not control that build. Its planned structure is a versioned graph of package instances and named dependency edges, including Git URLs, resolved commits, subdirectories, and the dependency declarations needed to detect graph changes. Local path declarations are recorded without machine-specific absolute paths; local source contents are not locked, so edits take effect on the next build. The exact serialization schema remains to be specified.

A normal first build creates a lockfile when the graph includes Git dependencies. Local-only applications continue to build without one; `meo update` may create a lockfile for them explicitly. Once present, a lockfile is used for subsequent builds: moving a tag does not change its locked commit, and changed dependency declarations require an explicit update before building. `meo build --locked` fails if the lockfile is missing or stale, including for local-only applications.

Normal builds reuse cached dependencies and fetch missing locked commits when needed. `meo build --offline` prohibits network access and fails when required cached content is unavailable; it may be combined with `--locked`. Cache contents used by a build must be verified against the locked commit, including detection of unexpected files that could affect compilation; altered or corrupt content is an error. A locked commit that cannot be obtained is an error, not permission to select another version.

`meo update` refreshes the whole graph. `meo update a.c` targets the dependency path A → C from the application. A targeted update resolves new or changed transitive declarations required by the target, retains still-valid locked resolutions, and removes entries that become unreachable; unrelated resolutions remain unchanged. If multiple paths reach the same package instance, its dependency edge is shared: updating that edge through one path affects all paths to that instance. Updates resolve and validate the proposed graph before atomically replacing the lockfile; failure leaves the existing lockfile unchanged, although downloaded cache entries may remain.

Builds and updates for the same application cannot overlap. Operations on different applications may proceed concurrently, and shared cache entries must be populated atomically so no operation observes a partial checkout.

Run `meo build` from the package directory to build an application and its local library dependencies. It creates `build/` if needed and writes an executable named after the package, with `.exe` on Windows. It prints the executable path on success but does not run it. A missing application entry is an error. A standalone library build instead prints a directory containing its matching generated C header and shared library; see [C library exports](#c-library-exports). Existing compiler commands accepting source files directly remain available, as shown below.

The compiler builds to a temporary output and replaces the executable only after success. On failure it reports the error, returns a nonzero exit code, cleans up temporary files, and preserves any earlier executable, noting that it is from a previous build. Generated C and other intermediate files are temporary implementation details, not promised outputs. A second concurrent build of the same package is rejected with a clear error; builds of different packages may proceed independently.

Host-filesystem validation details, the remaining manifest schema and diagnostic wording are open. Incremental compilation remains a goal. Git dependencies are planned as described above; remote registries, version-range solving and package publishing are deferred.

### C library exports

This is an experimental ABI. A `kind = "library"` package can be built as a
Windows DLL, a Linux shared object using the experimental Linux-hosted driver,
or an Apple Silicon macOS dylib. Its entry module is `src/<package-name>/` and
must contain at least one `.meo` file. It must not define `main`. Imported
modules are compiled as needed. Only explicitly marked, top-level,
non-generic functions in the library package are exported:

```meo
module calculator;
export "C" int64 add(int64 v_left, int64 v_right) {
    return v_left + v_right;
}
```

`public` is independent of `export "C"`: it controls Meo module visibility,
not C exports. C export names must be portable C identifiers and must be unique
within the package; `main`, `context_create`, and `context_destroy` are
reserved, as are `abi_version`, `last_error`, `last_error_message`, and
`buffer_release`. Parameters support all signed and unsigned fixed-width
integer types, `float32`, `float64`, `bool`, `char4`, `string`, and
`NativeBuffer`; results also support `void` and `char4`. Fixed-width integers
correspond to their exact C `intN_t`/`uintN_t` types, floats to `float`/
`double`, and `char4` to `uint32_t` containing a Unicode scalar. For this
library export ABI, `bool` uses the actual C `_Bool` type for parameters and
result pointers. The generated header names this type `meo_bool` (`_Bool` in
C and `bool` in C++); the generated implementation uses `_Bool` as well.
Imported external `bool` parameters and results independently continue to map
to C `_Bool`. C callers passing `char4` must supply a value from U+0000 through
U+10FFFF, excluding surrogates; an invalid scalar returns
`MEO_INVALID_ARGUMENT` without entering Meo. The generated wrapper publishes a
`char4` result as `uint32_t` only when it is a valid scalar; if an invalid value
reaches the result boundary, it returns `MEO_FAILED` without writing the
result.

### Declaring an exported C layout

Use `record` for a layout defined by Meo at a C boundary.
Use `extern "C" struct` for a layout supplied by a C header. The two
directions have different validation rules. A class reference cannot
replace a by-value C parameter.

```meo
record Point {
    int32 v_x;
    int32 v_y;
}

export "C" Point swap(Point v_point) {
    return Point(v_point.v_y, v_point.v_x);
}
```

Declare a [record](#boundary-records) for each Meo layout. The bridge
copies values into the supported C views. The same record can also be a
channel payload when its fields satisfy both contracts.

Changing an existing exported layout declaration from `struct` to
`record` preserves field order, symbol names, the ABI version
and the release contract. See the
[mixed C and C++ client cases](../../tests/fixtures/c_exports_structs.meo).

Nullable scalar parameters/results, managed values outside the forms below, general pointers,
callbacks and generics are not part of this export contract. Non-null,
non-empty, unmanaged export layouts are supported by value when their fields are
fixed-width integers,
`float32`, `float64`, `bool`, `char4`, their nullable forms, enums, flags,
or nested supported structs. The generated
header exposes namespaced struct types and preserves field order and
natural alignment; the generated implementation checks size, alignment and
every field offset against Meo's internal layout at compile time. Struct
arguments are copied into Meo values, and struct results are copied to the
result slot only on success. Nested `char4` inputs are validated before entering
Meo, and nested `char4` results are validated before publishing the result.
These checks verify layout under the compiler used to build the library; they
do not certify mixed integer/floating-point aggregate calling conventions
between unrelated toolchains or platforms. The focused C and C++ mixed-layout
fixture is evidence only for configurations where it is actually run.
Public struct names use a separate `meo_t` namespace and encode the library,
module and struct names as hexadecimal UTF-8 bytes. This avoids collisions with
function exports and different modules. In the exceptional case of identical
module and struct names in separate dependency scopes, a compiler-assigned
scope suffix disambiguates them; that suffix is not stable across graph changes.
The header is authoritative; early experimental `meo_p..._struct_...` typedef
spellings remain available only when they do not conflict with functions or
another public struct. Existing function symbols and the ABI version are
unchanged. Use the new names when an old spelling is ambiguous.
An export parameter written `c_in Nested v_value` instead uses
`const <package-prefixed-struct> *` in C; it must be non-null and is copied
into an ordinary Meo value. The caller retains the input, must keep it readable
and unchanged for the call, and may use the same object as the result slot.
Invalid nested `char4` values and null input return `MEO_INVALID_ARGUMENT`
without writing outputs. `c_inout Nested v_value` instead uses a non-null
mutable pointer. The function receives a value copy; on successful return its
final value is validated and copied back. This includes changes made by
`finally`. On an exception, fatal error, allocation failure, invalid output,
or invalid argument no output is written. Mutable output slots must not
overlap each other, the result, or a `NativeBuffer` output descriptor; overlap
returns `MEO_INVALID_ARGUMENT`. Read-only inputs may alias mutable slots.
Ordinary Meo calls still pass values and discard the copyback.
For exception lowering, eligible unmanaged Meo bindings changed between a
`try` boundary and a caught exception use durable generated storage. Focused
optimized tests cover caught and nested-catch cases; every managed value and
exception-unwinding path has not been independently verified.

**Direct managed structs (ABI `0x00020006`).** A managed export layout can
be a direct export argument or result. Its C representation is a view, not
the Meo object layout. Use the generated header. For example:

```meo
record Report {
    int64 v_id;
    string v_title;
    List<string> e_names;
}
export "C" Report update(c_in Report v_item) {
    v_item.e_names?.add("new");
    return v_item;
}
```

The generated view preserves field order. Numeric, `bool`, and `char4`
fields use the scalar mappings above, nested supported structs use their
views by value, and `string` uses `meo_string_view` (UTF-8 bytes and byte
length, including any embedded NUL). Each owned list, map or set field uses
`{const Item *data; size_t length; meo_bool present;}`. The items follow the
collection rules below, including map pairs and recursive child views.
`present == false` requires null data and length zero. With `present == true`,
zero length means a live empty collection even when data is null.

A by-value layout parameter receives the view directly. `c_in` takes a non-null
pointer to a const view. In both cases C keeps all ranges readable and
unchanged for the call. Meo validates and copies all fields before invoking
the body. Invalid views, including duplicate keys or set elements, return
`MEO_INVALID_ARGUMENT` without changing outputs.

For a managed result the final C argument points to a zero-initialized
`<view>_owned` descriptor containing `const <view> *data` and `uint64_t _token`.
On success `data` points to a read-only snapshot. Release it exactly once
with the header's `struct_release_<view>` function from the same library and
live context, never by freeing fields. As with array results, outstanding
tokens block context destruction, successful release clears the descriptor,
and invalid releases leave it unchanged. Publication is atomic with other
outputs, including on allocation failures, exceptions and fatal errors.

**Additional exported values (ABI `0x00020007`).** Enums and flags use
their exact backing integer type, not C `enum`. Inputs must match a declared
enum member or use only declared flag bits (including zero and combinations).
This applies to direct values, struct fields and collection items.

Nullable integer, floating-point, `bool` and `char4` fields use inline
`{meo_bool present; T value;}` storage. An absent payload is ignored on input
and zeroed on output. Present `char4` must be a Unicode scalar. Nullable
strings, enums and structs are not supported as exported fields.

Managed struct views may be list elements, map values and, when hashable,
map keys or set elements. The same deep-copy and single-root release rules
apply recursively; never release individual elements. Recursive type cycles
through collection fields, weak references, class instances, managed
`c_inout` and managed `c_array_inout` remain unsupported. This does not
change imported `extern "C" struct` layout rules.

For array parameters, `c_array List<T>` passes a read-only pointer and
`size_t` length, while `c_array_inout List<T>` passes a mutable pointer and
length with staged copyback:

```meo
export "C" int64 sum(c_array List<int32> w_values) { ... }
export "C" int32 update(c_array_inout List<int32> w_values) { ... }
```

`T` may be a fixed-width numeric value, `bool`, `char4`, enum, flags, or an unmanaged C export
layout whose fields satisfy the struct-export rules above, including nested
unmanaged structs. The header uses exact C scalar types (`_Bool` for `bool`,
`uint32_t` for `char4`) and package-namespaced struct types. The wrapper
validates length/multiplication bounds and nested `char4` values, and copies
input elements into Meo-owned list storage before calling Meo; it does not
retain the caller's pointer. `NULL` with length zero denotes a null list;
a non-NULL pointer with length zero denotes a present empty list. A NULL
pointer with nonzero length is invalid.

`c_array List<string>` also accepts `const meo_string_view *`, whose elements
contain `const unsigned char *data` and `size_t length`. Each element is
borrowed only for the call and copied into managed list storage; bytes need not
be terminated and may include NUL. Each must be valid UTF-8. A null element
pointer is valid only with zero length; either null or non-null with zero length
means the empty string. Invalid UTF-8 or pointer/length pairs return
`MEO_INVALID_ARGUMENT`; individual byte lengths must not exceed `INT64_MAX`
or equal `SIZE_MAX`. `c_array_inout List<string>` is not supported.

`c_array` also accepts `Map<K, V>`, `Set<K>` and collections nested through
`embed` list elements or map values. Use the generated header's `const` item
pointer and `size_t` count. Lists and sets take a sequence of elements; maps
take a sequence of `{key, value}` pairs. Each embedded child is a typed
`{data, length}` view of its own items. For example, a
`Map<string, embed List<int64>>` pair has a `meo_string_view` key and a
value containing `const int64_t *data` and `size_t length`.

Leaves use the array value types above, including strings and managed struct views. Keys and set
elements must also be valid Meo value keys. Weak references, identity keys
and classes are not supported. Top-level
`NULL, 0` means absent; a non-null pointer with zero count means present
and empty. A zero-length child is always present, even with null data.
Nonzero lengths require non-null pointers at every level.

**Nullable collection items (ABI `0x00020008`).** `c_array` inputs and
`c_array_out` outputs accept nullable primitives, strings, enums, flags and
supported structs as list elements, map keys or values, and set elements.
The usual key restrictions apply. This also works inside nested collections
and owned collection fields. Each item uses a generated `{meo_bool present;
T value;}` type where `T` is the ordinary C representation of the payload.
For example, in package `opt`, `List<int32?>` containing `[0, null, -5]`
uses:

```c
meo_n3_opt_int32 items[] = {{1, 0}, {0, 0}, {1, -5}};
```

An absent item still counts toward the length. Its payload is ignored on
input and zeroed on output. Null is distinct from zero, false and an empty
string. A map or set may contain one null key or element; a second is a
duplicate. Present payloads follow the normal validation, deep-copy and
single-root release rules. This does not allow nullable collection rows or
direct nullable parameters or results. Mutable items follow the rules below.

C owns all descriptors and data and must keep them readable and unchanged
throughout the call. Meo validates lengths, address arithmetic, UTF-8 and
`char4`, and copies each occurrence into independent owned storage without
retaining C pointers. Duplicate map keys or set elements within one collection
are errors under Meo value equality. Invalid inputs return `MEO_INVALID_ARGUMENT`
without calling the exported body or changing outputs. No input release is needed.

`c_array_out` supports the same list, map and set shapes as `c_array`.
The original `List<embed List<int32>>` ABI is unchanged. For package `nested`, the generated
header spells the row and output descriptors as follows (other packages use
their own prefix):

```c
typedef struct meo_p6_nested_list_int32_view {
    const int32_t *data; size_t length;
} meo_p6_nested_list_int32_view;
typedef struct meo_p6_nested_array_list_int32 {
    const meo_p6_nested_list_int32_view *data;
    size_t length, element_size;
    uint64_t _token;
} meo_p6_nested_array_list_int32;
```

The input is a `const meo_p6_nested_list_int32_view *` and a `size_t`
row count. The outer NULL/empty distinction is the same as for other input
arrays. Each row must have a readable `int32_t` range; NULL row data is valid
only for zero length, and either pointer value with zero length denotes a
present empty row, not an absent row. The wrapper checks pointer/length and
arithmetic bounds, then copies every row and value before entering Meo; the
caller must keep the ranges readable and unchanged for the call. Checks
cannot establish the validity or lifetime of arbitrary C pointers.

The output is a pointer to the zero-initialized descriptor. When nonempty,
one library allocation contains the row descriptors and their nonempty value
arrays; empty rows have NULL data and zero length. Its `element_size` is
`sizeof(meo_p6_nested_list_int32_view)`. Both row and value
views are read-only: do not modify or free them separately. Release the whole
result with `meo_p6_nested_array_release_list_int32` using the same library
and live context. The empty outer result also has an ownership token and must
be released. The general descriptor lifecycle, alias and rollback rules
below apply; in particular, input storage may alias output slots because it
is copied before publication, but mutable output ranges may not overlap.
Mutable nested lists use separate writable views, not these read-only rows.

For other nested lists, maps and sets, the outer descriptor has a read-only
typed `data` pointer, `length`, `element_size` and `_token`. `length` counts
outer items, and `element_size` is `sizeof(*data)`, not the total tree size.
Map items are `{key, value}` pairs; sets are sequences. Both retain Meo
iteration order. Embedded children have typed `{data, length}` views, and
strings use `meo_string_view`. Empty children have null data and zero length.
Each nonempty root owns one allocation containing every view, string byte
range and value. Never release a child or modify the data.

For example, `c_array_out Map<string, embed List<int64>> w_groups` in package
`demo` uses `meo_p4_demo_array_map_string_list_int64`. After success,
`groups.data[i].value.data[j]` reads a list element within bounds. Call
`meo_p4_demo_array_release_map_string_list_int64(context, &groups)` once,
even for an empty root. Use the generated header for the exact types and
release names. All outputs are staged together; a failure building any one
of them discards all staged allocations without changing caller slots.

**Fixed-shape copyback (ABI `0x00020009` for the extended forms).**
`c_array_inout` also accepts nested lists, maps, sets and nullable items.
Leaves may be fixed-width numbers, `bool`, `char4`, enums, flags, unmanaged
structs or their nullable forms. Keys and set elements must be hashable.
Strings and managed structs are excluded, including as map keys.

```meo
export "C" void edit(c_array_inout List<embed List<int32>> w_rows) {
    w_rows?.[0]?.[0] = 42;
}
```

For this example, pass a nonempty first row. Use the generated header's
mutable `{T *data; size_t length;}` row type. The outer argument is a pointer
to the rows and a row count. Maps use `{key, value}` pairs, sets use sequences.
Keep every descriptor and buffer valid, writable and unchanged by C through
the call. All nonempty ranges, including descriptor arrays, must be disjoint
from each other and from every other writable output. Invalid input, including
overlap or duplicate keys or set elements, returns `MEO_INVALID_ARGUMENT`
before the Meo body runs.

Every collection must have its original length at its original position
when the call returns. Map keys must compare equal in the same iteration
order. Sets may replace elements while preserving uniqueness and count;
the output sequence follows final iteration order. Nullable items may
change presence. A shape, key or order mismatch returns `MEO_FAILED`.
No row pointer or length is replaced. The caller owns the
provided memory, and Meo does not return or retain an allocation, so no
array-release function is needed. Array elements are staged before
publication. Exceptions, fatal errors, allocation failures, invalid values,
invalid arguments, or a changed list length leave all caller outputs
unchanged. Mutable array ranges must not overlap the result slot, another
mutable output array, a mutable struct-pointer output, or a `NativeBuffer`
output descriptor. Read-only input arrays may alias because they are copied
before the call.

An exported function can also declare `c_array_out List<T> w_values`. The
library creates a present, initially empty Meo list for the call; the function
may append or otherwise mutate it. The C signature receives a pointer to a
generated, element-typed array descriptor instead of caller storage. The
descriptor contains `T *data`, `size_t length`, `size_t element_size`, and an
opaque token, with read-only data for the recursive forms above. Each
element type has a package-prefixed descriptor typedef and matching
`array_release_<type>` function in the generated header. Nested
unmanaged struct arrays use the same namespaced struct types as struct values.
The generated element pointer is naturally aligned and has the declared
element type; `char4` values and nested struct fields are validated recursively
before publication.

`c_array_out List<string>` uses `meo_string_view` elements. The descriptor
array and all nonempty UTF-8 byte sequences are one library-owned allocation;
empty strings have null data and zero length. Strings are validated and
deep-copied before publication. Element data is read-only and remains valid
until the typed array is released; do not free it separately or alter the
element descriptors. The usual array descriptor release and rollback rules
apply to the whole allocation.

Initialize an output descriptor to all zeroes before calling. Nonzero
descriptors and null descriptor pointers are invalid. A successful empty
result is distinct from failure and from a nullable collection: it has
`data == NULL`, `length == 0`, `element_size == sizeof(T)`, and a nonzero
ownership token. A nonempty result has a library-allocated typed array. The
caller must release each successful descriptor exactly once with the
type-specific release function from the same library and the same live
`meo_context`. Successful release frees the allocation and zeros that
descriptor. A descriptor may be copied or moved to transfer responsibility,
but copies share one ownership record, not independent allocations: release
exactly one copy, and do not access the data through any alias afterward.
An invalid, stale-copy, double-released, wrong-type, or wrong-context
descriptor is rejected without freeing or changing it. Tokens are never
reused within a loaded library image, including after context destruction;
if the token space is exhausted, new array outputs fail without publication.
This is not a defense against deliberately forged descriptors. Stale
descriptors must not be used after the library is unloaded. Keep the library loaded
until all array descriptors are released and their context is destroyed.
Destroying a context with outstanding array results returns `MEO_BUSY` and
leaves the context usable. Array release is safe even if a later call has
poisoned the context, because it only releases the library-owned C allocation.
This lifecycle is separate from `meo_buffer` and `buffer_release`; neither
their layout nor their existing ownership contract changes.

All array output allocations and element conversions are staged. Exceptions,
fatal errors, allocation failures, invalid output values, invalid arguments,
or overlapping mutable output ranges leave every caller output unchanged.
An array output descriptor must not overlap another mutable output descriptor,
the scalar/struct result slot, a mutable struct-pointer output, a mutable
`c_array_inout` range, or a `NativeBuffer` output descriptor. Read-only inputs
may alias outputs because the wrapper copies them before calling Meo. Direct
function returns remain scalar/string/struct values; collection output uses
the explicit `c_array_out` parameter form. Other managed elements, general collection
handles, and arbitrary ownership transfers remain unsupported.
Nullable Meo primitives remain supported inside Meo, but there is
deliberately no universal nullable-primitive C ABI representation: C APIs
express optionality according to each API's own convention, such as a pointer,
sentinel, or explicit struct. Passing a nullable scalar across this boundary
requires an API-specific wrapper/conversion that follows that convention.
Direct nullable-scalar export signatures and a generic generated option struct
are intentionally out of scope.
Standalone libraries may use validated native headers and providers as described
below. Native resources still require their explicit ownership and cleanup rules.

The generated header is authoritative for names and signatures. For example,
package `calculator` exports `meo_p10_calculator_add` and matching
`meo_p10_calculator_context_create` and `meo_p10_calculator_context_destroy`.
It also declares `meo_p10_calculator_abi_version()` and the required version
`meo_p10_calculator_ABI_VERSION`. Versions encode a 16-bit major in the upper
half and a 16-bit minor in the lower half. Before using a dynamically loaded
library, callers should resolve the version function and compare its result
with their header's version using `meo_abi_compatible(actual, required)`.
The helper accepts matching majors and an actual minor at least as large as
required. A missing version symbol or incompatible version must be treated as
an error. The current ABI is major 2: nested, map, set or nullable item
copyback reports `0x00020009`; otherwise nullable collection items report
`0x00020008`; otherwise enums, flags, nullable primitive fields
or managed struct elements report `0x00020007`; otherwise direct managed struct exports report
`0x00020006`; otherwise libraries with map, set or additional
nested `c_array_out` outputs report `0x00020005`; otherwise the corresponding
`c_array` inputs report `0x00020004`; otherwise nested int32 row exports
report `0x00020003`; otherwise libraries with string array exports report
`0x00020002`, and other libraries report `0x00020001`. Version
`0x00020000` introduced the breaking change from exported `bool` as `uint8_t`
to C `_Bool`, `0x00020001` adds owned typed array outputs, and `0x00020002`
adds string array descriptors, and `0x00020003` adds the nested int32 row
forms. A new header
rejects a previously defined major-1 header macro, and
dynamic callers must reject a major-1 library version. ABI versioning does not
check that individual package exports are present or compatible. This ABI is
still experimental; incompatible changes must increment the major, while
additive compatible changes increment the minor.
Within a major, the intended runtime ABI contract preserves existing
types, calling conventions, ownership and behavior for old clients; a new
major is not backward-compatible merely because an earlier major was.
This does not freeze an application's exported functions: library authors
must preserve their own names, signatures and behavior for their old clients.
The initial intended ABI platform scope is Windows x64, Linux x64, and Apple
Silicon macOS; the focused results below are evidence, not certification.
The immutable `tests/fixtures/abi_v2` header, package source and clients
capture one representative major-2 package, not every possible API. They are
not regenerated by tests; new coverage belongs in separate fixtures. Tests
link the old C and C++ clients against newly generated libraries and include
a deliberately changed package behavior as a negative control. The separate
opt-in historical compiler comparison accepts caller-supplied compiler
binaries and cannot verify their source provenance; see the
[platform evidence](../records/platform/native-runtime-and-abi.md#exported-bool-abi-v2).
Focused exported-`bool` ABI checks have passed on Windows x64, WSL Linux
x86-64, and Apple Silicon macOS; the macOS result used its platform-specific
package harness rather than the ELF-specific generic library fixture. These
checks are not full-suite passes or C ABI certification; see
[platform support](../records/platform/native-runtime-and-abi.md#exported-bool-abi-v2).
The prefix includes the package name's UTF-8 byte length; ASCII letters and
digits remain unchanged, and each other byte is encoded as an underscore and
two lowercase hexadecimal digits. This separates names belonging to differently
named packages; two independently built libraries with the same package name
still have the same C symbol names. Functions return `meo_status`; a non-void result is written through
the final pointer only on `MEO_OK`. `meo_context` is opaque.

String arguments are UTF-8 bytes and an explicit `size_t` length, including
embedded zero bytes. A null pointer is allowed only for a zero length; invalid
UTF-8 returns `MEO_INVALID_ARGUMENT`. The library copies the input. A string
result is a `meo_buffer` containing bytes and length, not a NUL-terminated C
string. The caller must release every successful result with that library's
`buffer_release` before unloading the library; release resets the buffer.
Only pass buffers returned by the same library (or a zero-initialized buffer)
to its release function. Release an existing result before reusing its slot.

An exported `NativeBuffer s_data` parameter names a mutable temporary owned
by the C export adapter for the duration of the call. This special parameter
does not pass ownership of a Meo object across the C boundary.
Its C arguments are input bytes, input length, and a `meo_buffer *` output.
The library copies the input into a temporary Meo buffer and returns its
final contents as a separate library-owned buffer, which must be released with
`buffer_release`. Input length cannot exceed `INT64_MAX`; null input is valid
only for an empty buffer. Output slots, including the function result, must
not overlap. Multiple outputs are published only on `MEO_OK`; errors leave
them unchanged. Buffer export parameters keep their adapter-owned copy
contract. Direct Meo calls cannot supply an owner or scoped reference to
a resizable export buffer. `NativeBuffer` return values remain
unsupported.

After `MEO_EXCEPTION`, `last_error` copies the exception type name, source path,
and line to a `meo_error`; payload fields are not exposed. Its strings belong
to the library and remain valid until it is unloaded. An accepted subsequent
export call clears the recorded error; an invalid, busy, or reentrant call does
not. `last_error` uses the same context exclusion rules and returns null names
when no exception is recorded.
`last_error_message` formats the exception type and source location into a
caller-owned NUL-terminated buffer. Its `required` output includes the NUL.
Pass a null buffer and zero capacity to obtain the size; insufficient capacity
returns `MEO_BUFFER_TOO_SMALL` without modifying the buffer. With no recorded
exception, the message is empty. The buffer and `required` must not overlap.
Exception payload fields are not formatted.

| Status | Meaning |
| --- | --- |
| `MEO_OK` | Operation completed. |
| `MEO_INVALID_ARGUMENT` | Null required pointer, invalid `char4` scalar, or context from another library. |
| `MEO_BUSY` | Another thread is already using the context. |
| `MEO_REENTRANT` | This thread is already executing inside the same library. |
| `MEO_FAILED` | Context creation or result allocation failed, a `char4` result was invalid, or a context was poisoned by a fatal error. |
| `MEO_PLATFORM_ERROR` | A platform synchronization or thread-state operation failed. |
| `MEO_EXCEPTION` | An uncaught Meo exception was cleaned up; its type and location are available through `last_error`. |
| `MEO_FATAL` | A fatal runtime error was cleaned up and the context is poisoned. |
| `MEO_BUFFER_TOO_SMALL` | The error-message buffer is too small; `required` reports the needed size. |

Create a context before calling exports and destroy it exactly once afterward.
Separate contexts have independent statics and can run concurrently. Calls
sharing a context are excluded, not queued; use external synchronization if
waiting is needed. The caller must prevent all future and racing uses of a
context before destroying it: a busy result cannot protect a stale pointer or
a destroy-versus-new-call race. A context cannot be used with another library,
and must be destroyed before unloading its library. After `MEO_FATAL`, only
destruction is allowed. A failed synchronization operation during destruction
does not free the context. Invalid non-null pointers and native violations of
these lifetime rules are not made safe by the ABI. Fatal errors during
mandatory cleanup abort the process instead of returning an unsafe result.
Library runtimes use compiler thread-local storage to select the active
context for each calling thread.

Each successful build prints a new bundle directory containing
`<package>.h` and `<package>.dll` on Windows, or `lib<package>.so` on Linux
and Android. Bundles are immutable build outputs; rebuilds do not overwrite
previous bundles, which can be removed when no longer used. Normally the
complete bundle is published by a directory rename. On Linux filesystems
without no-replace rename support, the compiler reports its unique hidden
staging directory only after both files are complete. An interrupted build can
leave an unreported staging directory. See the [C consumer example](../../examples/93_c_library/README.md)
and the [stock library example](../../examples/95_stock_library/README.md).

`app/main.meo`

```meo
module app;
import std.console { print };
import geometry as geo;
import geometry { rectangle_area };

void main() {
    print(geo.rectangle_area(2, 3));
    print(rectangle_area(6, 7));
}
```

`geometry/rectangle.meo`

```meo
module geometry;

int64 _multiply(int64 v_left, int64 v_right) {
    return v_left * v_right;
}

public int64 rectangle_area(int64 v_width, int64 v_height) {
    return _multiply(v_width, v_height);
}
```

Run `meo app/main.meo` from the project root, or pass the path to the entry file from another directory.

## Initial C interoperability milestone

This milestone is **partially implemented**. The compiler parses external
declarations, checks unsafe calls, validates supplied headers and native-library
providers, emits C, and links native executables on Windows and experimental
Linux targets. External scalar declarations support all signed and unsigned
fixed-width integers with matching C `intN_t`/`uintN_t` types, `bool` with C
`_Bool`, `float32`/`float64` with C `float`/`double`, and non-null `char4` as
C `uint32_t`. The same supported scalar mappings are available to the
experimental Apple Silicon macOS native build paths. `c_in` and `c_inout`
also borrow fixed-width integer, `float32`, `float64`, and `char4` scalar
locals as synchronous C pointers. Focused scalar, struct, and `char4` paths
have been validated on Windows x64, WSL Linux x86-64, and Apple Silicon macOS;
this is not full C ABI certification. Scoped C structs support the C integer
aliases below, fixed-width integer, `bool`, and non-null `char4` fields,
alongside `float32`, `float64`, opaque native pointer fields, borrowed
`cstring`/C `const char *` fields exposed as `NativeConstPtr`, nested
by-value native C struct fields and [fixed arrays](#fixed-arrays-in-c-records). Opaque native pointers, call-scoped C strings,
native buffers, local owned native resources, typed list/`NativeBuffer` array
borrows, and explicit type-erased `c_ptr` pointer results and pointer-to-pointer
parameters are also supported. Explicit `NativeResource` transfers with
binding-declared result policies are supported as described below; they do not
provide general ownership transfer. The remaining
scope and native contracts are qualified below.
Borrowed `const char *` returns are supported as nullable `NativeConstPtr` values,
not automatic strings. Imported `c_borrow` scalar pointer results are copied
into nullable Meo values as described [below](#borrowed-scalar-results).
There is no generic by-value nullable primitive C ABI; other conventions
require an API-specific wrapper/conversion. Nullable scalar by-value
arguments and exported nullable scalar types remain unsupported. Imported
nullable scalar `c_in`/`c_inout` parameters are supported as described in the
[scoped pointer contract](#scoped-pointers-to-scalar-values). Nullable
value-type struct fields, automatic owned-string conversion, callbacks,
exported C struct-by-value ABI, general ownership transfer beyond the typed
`c_owned`/`c_owned_out` contracts (including their implemented conditional
output predicates), and forms beyond the narrow explicit native transfer
contracts remain unsupported or future work.

An external declaration names a precompiled C function, and each call requires an explicit unsafe block:

```meo
import std.console { print };
extern "C" int64 add(int64 v_a, int64 v_b);

void main() {
    unsafe {
        int64 v_result = add(1, 2);
        print(v_result);
    }
}
```

External declarations are module-private, non-generic, fixed-arity top-level
functions using the platform's default C calling convention. Other modules
use ordinary public Meo wrappers. Every call still requires `unsafe`.

### Explicit C binding names

Phase 14.5 approves `as` after the local record name or the parameter
list of an imported function. This decision changes only the spelling of
an import. It adds no ownership, call conversion or export ABI.

```meo
extern "C" struct Point as "VendorPoint" { c_int v_x as "x"; }
extern "C" struct Pair as "struct VendorPair" { Point v_first as "first"; }
extern "C" c_int readPoint(Point v_p) as "vendor_read";
```

- Without `as` the function name is the exact C symbol and a record
  name denotes the corresponding `struct` tag. Both must be portable
  ASCII C identifiers.
- With `as` the local name follows Meo rules. The quoted C function
  name is a portable C identifier. For records, `"VendorPoint"` uses
  the header typedef, including a chain ending at an anonymous struct.
  `"struct VendorPair"` uses the named tag. Use exactly one separating
  space. Arbitrary C expressions, pointers and escaped names are invalid.
- Meo lookup and rename use the local name. Native selection, linked symbol
  lists, header checking, calls and releases use the C spelling. Two
  declarations of one C function must agree on the complete contract.
  An explicit alias cannot introduce a second binding for that symbol
  in its module or a competing declaration in another package.
- Use one binding per C record identity. Duplicate tags, duplicate typedef
  names and incompatible declarations fail. Clang also checks whether
  distinct typedefs name the same record. A declaration ending in `;`
  is opaque and usable only through the supported pointer forms. A record
  passed by value needs a complete matching header definition. For
  an opaque typedef, the header author remains responsible for its hidden
  representation. Meo checks the declared pointer signature and never
  inspects the hidden layout.
- Use a [C adapter](../architecture/c-interop-review.md#verified-c-types-in-phase-145)
  when a vendor representation has no direct Meo layout.

Non-null fixed-width integers map to their corresponding C `int8_t`, `int16_t`,
`int32_t`, `int64_t`, `uint8_t`, `uint16_t`, `uint32_t`, and `uint64_t`
types. `bool` maps to C `_Bool`; `float32` and `float64` map to `float` and
`double`. Non-null `char4` maps to C `uint32_t`, not C `char` or `wchar_t`;
supplied-header validation requires the matching `uint32_t` signature.
`NativePtr` maps to C `void *`, and `NativeConstPtr` maps to C `const void *`;
their null values map to null C pointers,
and `void` is allowed as a result. Nullable Meo primitive arguments/results
are deliberately not mapped to one generic C representation. C APIs encode
optionality individually (for example with a pointer, sentinel, or explicit
struct), so crossing that boundary requires an API-specific wrapper/conversion
using the actual C convention. The explicit `c_borrow` result form below
handles one such pointer convention; direct nullable-scalar arguments and
exports and a generic generated option struct remain out of scope.
External declarations may use `cstring` for a C `const char *` result
(represented by a nullable `NativeConstPtr`), or a C `const char *` parameter.
External parameters may also use
`nativebuffer` for C `void *`, or `const nativebuffer` for C `const void *`.
Supplied-header validation checks the declared C signature against these
mappings; the declaration and header must agree. A C function's `char4`
result is checked after the native call. In a generated application, an
invalid scalar triggers the existing fatal runtime cleanup and diagnostic
`MEO invalid Unicode scalar from native function`. If that call occurs while
an exported-library function is executing, the fatal boundary instead returns
`MEO_FATAL` and poisons that context; destroy the context rather than reusing
it. For exported-library `char4` arguments, an invalid scalar is rejected
with `MEO_INVALID_ARGUMENT` before Meo is entered. This leaves result and
error outputs unchanged and the context reusable. Nullable primitive argument
and direct result declarations, including `char4?`, are not accepted.
`c_borrow` results use an explicit pointer convention instead. Other C
optionality conventions require a wrapper/conversion. Scalar `c_in`/`c_inout`
borrows and typed byte-array views are described below. Opaque `NativePtr` remains
nullable, with null represented as C `NULL`. Calls are direct and positional
only, with no default arguments or callable values. Arguments evaluate left
to right. Native calls are synchronous on the calling thread; bounded-worker
integration is later work.

The following C integer aliases are accepted as external function parameters
and results, as `c_in`/`c_inout` and `c_borrow` pointee types, and as `extern "C" struct` fields.
They are ABI declaration types,
not ordinary Meo value types.
The generated declaration retains the exact C type shown; supplied-header
validation checks that type, not just its size.

| Meo alias | Exact C type | Meo parameter and result type | Checked argument range |
| --- | --- | --- | --- |
| `c_char` | `char` | `int64` | `CHAR_MIN` through `CHAR_MAX` |
| `c_signed_char` | `signed char` | `int64` | `SCHAR_MIN` through `SCHAR_MAX` |
| `c_unsigned_char` | `unsigned char` | `uint64` | 0 through `UCHAR_MAX` |
| `c_short` | `short` | `int64` | `SHRT_MIN` through `SHRT_MAX` |
| `c_unsigned_short` | `unsigned short` | `uint64` | 0 through `USHRT_MAX` |
| `c_int` | `int` | `int64` | `INT_MIN` through `INT_MAX` |
| `c_unsigned_int` | `unsigned int` | `uint64` | 0 through `UINT_MAX` |
| `c_long` | `long` | `int64` | `LONG_MIN` through `LONG_MAX` |
| `c_unsigned_long` | `unsigned long` | `uint64` | 0 through `ULONG_MAX` |
| `c_long_long` | `long long` | `int64` | `LLONG_MIN` through `LLONG_MAX` |
| `c_unsigned_long_long` | `unsigned long long` | `uint64` | 0 through `ULLONG_MAX` |
| `c_size_t` | `size_t` | `uint64` | 0 through `SIZE_MAX` |
| `c_ptrdiff_t` | `ptrdiff_t` | `int64` | `PTRDIFF_MIN` through `PTRDIFF_MAX` |
| `c_intptr_t` | `intptr_t` | `int64` | `INTPTR_MIN` through `INTPTR_MAX` |
| `c_uintptr_t` | `uintptr_t` | `uint64` | 0 through `UINTPTR_MAX` |
| `c_intmax_t` | `intmax_t` | `int64` | `INTMAX_MIN` through `INTMAX_MAX` |
| `c_uintmax_t` | `uintmax_t` | `uint64` | 0 through `UINTMAX_MAX` |

Signed aliases use the Meo `int64` source/result range
`-9223372036854775808` through `9223372036854775807`. Unsigned aliases use the
Meo `uint64` source/result range `0` through `18446744073709551615`; a signed
`int64` argument is also accepted when it is nonnegative, and is checked
before conversion. Each argument is additionally limited by the target-C
range shown in the table. The target's limits (including plain `char`
signedness) are used; a target C range wider than the mapped Meo `int64` or
`uint64` range is unsupported for conversions that must represent native
results in Meo values. External `c_int` results check for an unsupported wider
target type; an unrepresentable result fails after the native call, so native
side effects have already occurred. Most struct field conversions also guard
wider types, but `c_int` and `c_size_t` field writes do not; do not use these
field mappings on a wider target. An unrepresentable `c_size_t` result fails
after the native call, so native side effects have already occurred. Guard
failures use normal fatal cleanup.
Values outside the actual target C type's range fail before the native call. Header validation checks
the declared parameter and result types against these exact C types, not just
their sizes.
For typedef-based types, the supplied target header must make the declarations
visible (normally `<stddef.h>` for `size_t` and `ptrdiff_t`, and `<stdint.h>`
for `intptr_t`, `uintptr_t`, `intmax_t`, and `uintmax_t`); the compiler's
target limits determine the checked ranges.
The `c_int` result width guard and `c_size_t` result conversion reject target
results that cannot fit Meo storage; wider-result behavior was simulated, not
run on a wider target. No C integer type wider than 64 bits has been tested
or is claimed here.
`c_char` uses the target's plain C `char` signedness and limits; it is a C
byte type, not Meo `char4`. The tested Windows x86-64 target uses a 32-bit
C `long`, while the tested Linux x86-64 and Apple Silicon macOS targets use
a 64-bit C `long`.

All 17 aliases are also allowed as C struct fields; none is an ordinary
local/value type or a C library export type. The
`c_size_t` mapping uses Meo `uint64` and covers its full range on tested 64-bit
targets, including `SIZE_MAX`. Tests simulate an unrepresentable result using
`unsigned __int128`; this is not evidence from a real wider target. No 32-bit
or greater-than-64-bit target has been tested. See
[platform support](../architecture/platform-support.md) for focused
cross-platform evidence and its limits.

### C enum calls through integer aliases

A C enum function may be declared with `c_int` or `c_unsigned_int` only
when the target compiler makes that enum compatible with the corresponding C
integer type and supplied-header validation accepts the signature. For example,
given a header declaring `enum NativeMode { N_LOW = -3, N_HIGH = 7 };` and
`enum NativeMode native_mode(enum NativeMode);`, a compatible target can use:

```meo
import std.console { print };
extern "C" c_int native_mode(c_int v_value);
enum Mode : int64 { Low = -3, High = 7 }

void main() {
    unsafe {
        Mode v_result = Mode.fromInt64(native_mode(Mode.Low.toInt64()));
        print(v_result == Mode.High);
    }
}
```

The binding author must align numeric values manually; neither C enum mapping
nor member-name validation is automatic. `c_int` returns `int64`, while
`c_unsigned_int` returns `uint64`: convert the latter explicitly to `int64`
where representable before `fromInt64` or `tryFromInt64`. Unknown values are
handled by those existing conversions: `fromInt64` raises
`EnumConversionError`, and `tryFromInt64` returns null. Integer range checks
still apply. Compatibility depends on the target header and compiler, not on
the Meo enum backing type. See [platform evidence](../records/platform/native-runtime-and-abi.md#c-enum-integer-alias-probe).

### Scoped pointers to C structs

```meo
// C header: #include <stdint.h>
//           struct CPoint { int x; int16_t delta; _Bool valid; };
//           void read_point(const struct CPoint *);
//           void move_point(struct CPoint *);
//           struct CPoint translate_point(struct CPoint);
extern "C" struct CPoint {
    c_int v_x as "x";
    int16 v_delta as "delta";
    bool v_valid as "valid";
}
extern "C" void read_point(c_in CPoint v_point);
extern "C" void move_point(c_inout CPoint v_point);
extern "C" CPoint translate_point(CPoint v_point);

void main() {
    CPoint v_point = CPoint(40, 2, true);
    unsafe {
        move_point(v_point);
        read_point(v_point);
        CPoint v_copy = translate_point(v_point);
    }
}
```

The private declaration names a C struct tag or [explicit typedef](#explicit-c-binding-names) and maps each Meo field to an
explicit C member name. Supported fields are the 17 C integer aliases in
the table above, all fixed-width signed and unsigned integer types (`int8`
through `int64` and `uint8` through
`uint64`) with their corresponding C `intN_t`/`uintN_t` member types, `bool`/
C `_Bool`, `float32`/C `float`, `float64`/C `double`, and non-null `char4`/
C `uint32_t`, `NativePtr`/C `void *`, `NativeConstPtr`/C `const void *`, and
`cstring`/C `const char *` exposed in Meo as `NativeConstPtr`. A field may
also be an already-defined `extern "C" struct`, embedded by value:

```meo
// C header: struct Inner { int x; };
//           struct Outer { struct Inner inner; };
extern "C" struct Inner { c_int v_x as "x"; }
extern "C" struct Outer { Inner v_inner as "inner"; }
```

The corresponding C member must have the declared struct type, not merely
an identical layout. Both declarations must define the child before its
parent. Meo records, forward-defined children, recursive inline
structs, and nullable nested values are not supported.
For `cstring`, the header must use exactly `const char *`, not `char *` or
`const void *`.
The declared C type must match; matching size alone is not sufficient.
Pointer fields are inherently nullable: default initialization and `null`
produce null pointers; `NativePtr?`, `NativeConstPtr?`, and `cstring?` are not
valid field types. These fields are opaque and non-owning: the user must
ensure pointee lifetimes and any required release. Reading or assigning a
`cstring` field only reads or stores the borrowed address; Meo does not
automatically copy, retain, or free the native string. Its const qualification
is preserved when converting the field to or from `NativeConstPtr`.

```meo
// C header: struct TextView { const char *text; };
extern "C" struct TextView {
    cstring v_text as "text";
}
```

To obtain an independent Meo string, call
`v_view.v_text.copyUtf8Z(v_readableBytes)` inside `unsafe`. The positive
bound must be the actual readable byte extent, including the terminating NUL;
the bytes must remain readable and unchanged during the copy. A null pointer
or invalid bound/UTF-8 sequence follows the `NativeStringError` behavior
described in [borrowed native strings](#borrowed-native-strings). The pointer
remains borrowed and is not released by the copy. Native code and the Meo
caller must honor the provider's constness and lifetime contract.
Neither `NativeConstPtr` nor `cstring` fields are allowed in ordinary managed
class or struct fields.

```meo
// C header: struct Handles { void *mutable_value; const void *readonly_value; };
extern "C" struct Handles {
    NativePtr v_mutable as "mutable_value";
    NativeConstPtr v_readonly as "readonly_value";
}
void main() {
    Handles v_handles = Handles(null, null);
}
```

#### Fixed arrays in C records

In an `extern "C" struct` a field can use `uint8[N]` or `c_int[N]`.
The bound is a positive decimal integer literal or a positive representable integer module `final`. The element count and
byte extent must be representable on the target. Use one dimension only.

```meo
// C header declares struct Packet { uint8_t bytes[4]; int slots[3]; };
extern "C" struct Packet {
    uint8[4] v_bytes as "bytes";
    c_int[3] v_slots as "slots";
}
void main() {
    Packet v_packet = Packet();
    v_packet.v_slots[2] = 42;
    Packet v_copy = v_packet;
    v_copy.v_slots[2] = 7;
    print(v_packet.v_slots[2]); // 42
}
```

A record declaring any such field takes zero constructor arguments.
`Packet()` initializes all its fields to their zero values. Ordinary record
assignment and by-value calls copy the elements independently. The existing
pointer field lifetime rules still apply to other fields. Consider the size
of each copy and available stack space before binding large records.

Each array field requires an index. The index has type `int64`, is evaluated
once and must be in `0 <= index < N`. Assignment checks the index before
evaluating the right side. A bad index or a `c_int` store outside the
target range triggers fatal cleanup. A byte element has type `uint8` and a
`c_int` element has type `int64`. Ordinary conversion rules apply.

The array has no standalone value, borrow, implicit pointer conversion or
separate owner. Use a whole record for a scoped native call. Use a checked
adapter for other element types, flexible members or additional dimensions.
[Array parameters](#typed-byte-array-pointers) retain their existing rules.

#### Native record calls and layout

Alias fields use the table's Meo value types and target ranges;
construction and assignment outside those ranges fail with normal cleanup.
Struct tags must be unique across the program. C
structs cannot declare Meo methods or constructors in this milestone.

`c_in` passes `const struct CPoint *`; `c_inout` passes `struct CPoint *`.
Arguments must be matching, non-null local values, and calls require `unsafe`.
The actual local is borrowed without copying, so repeated arguments alias and
other arguments are evaluated before the call as usual. C may mutate the struct through
`c_inout` but not through a `c_in` pointer. This constness is shallow: a C
function can still have mutable effects through a `void *` field. Such native
effects and pointee validity remain unsafe user responsibilities.
Native code must not free or
retain either pointer, return it for later use, or access it after the call.
These are native-code obligations, not guarantees the compiler can enforce.
After a native call, each `char4` field, including nested fields, of every
`c_inout` argument is validated as a Unicode scalar, including repeated aliases. An invalid field
causes the same fatal cleanup and diagnostic as an invalid native `char4`
result: an application terminates, while an exported-library call returns
`MEO_FATAL` and poisons its context. This also applies to native resource
factories; an acquired handle is released during cleanup.

The supplied header's actual struct definition is used in generated C.
Validation checks declared field types, offsets, total size and alignment
against a naturally laid-out declaration. All fields must be described in C
order; the compiler cannot detect every omitted member, including a member
that fits in padding or a flexible array. The binding author must ensure the
header contains no such omitted fields or unsupported ownership. Packed
layouts, bitfields, unions, flexible arrays, other pointer field types, nullable
value fields and managed values are not supported. The emitted C includes the
supplied headers by resolved path; recompiling it elsewhere requires those
headers at the recorded paths.

An imported external function can also accept or return a non-null declared
C struct by value, as in `translate_point`. The argument must have the exact
struct type and is copied before the call; a returned value has that same
declared type. Header validation checks the actual function signature and
struct definition. Each returned `char4` field, including nested fields, is
validated before use, even when the result is discarded; an invalid scalar
causes fatal cleanup and, in a library call, `MEO_FATAL` and context poisoning. C integer alias fields use
the checked mappings above. Exported Meo unmanaged structs have a separate
[C library contract](#c-library-exports). Focused by-value tests on Windows
x64, WSL Linux x86-64, and Apple Silicon macOS are not full ABI certification;
see [nested struct verification](../records/platform/native-runtime-and-abi.md#nested-by-value-c-structs).

### Scoped pointers to scalar values

Imported `extern "C"` function parameters may use `c_in` or `c_inout` with
these scalar Meo types, optionally followed by `?` for a nullable parameter:

| Meo type | Exact C pointee type | `c_in` parameter | `c_inout` parameter |
| --- | --- | --- | --- |
| `int8` through `int64` | corresponding `intN_t` | `const intN_t *` | `intN_t *` |
| `uint8` through `uint64` | corresponding `uintN_t` | `const uintN_t *` | `uintN_t *` |
| `float32` | `float` | `const float *` | `float *` |
| `float64` | `double` | `const double *` | `double *` |
| `char4` | `uint32_t` | `const uint32_t *` | `uint32_t *` |
| `bool` | `_Bool` | `const _Bool *` | `_Bool *` |
| All 17 C integer aliases above | exact C type in the alias table | `const T *` | `T *` |

For example, the C declarations for `read_count` and `update_scalar` below
must use `const int32_t *` and `uint32_t *` respectively:

```meo
extern "C" void read_count(c_in int32 v_count);
extern "C" void update_scalar(c_inout char4 v_scalar);
// C header: void update_count(int *); void update_flag(_Bool *);
extern "C" void update_count(c_inout c_int v_count);
extern "C" void update_flag(c_inout bool v_flag);

void main() {
    int32 v_count = 4;
    int64 v_native_count = 4;
    bool v_flag = true;
    char4 v_scalar = 'a';
    unsafe {
        read_count(v_count);
        update_scalar(v_scalar);
        update_count(v_native_count);
        update_flag(v_flag);
    }
}
```

The supplied header must declare the exact pointee C type and const
qualification; matching size alone is insufficient. In particular, a `bool`
pointee is C `_Bool`, not `uint8_t`.
Calls require `unsafe`; literal values, fields, and other expressions are
rejected except that a nullable parameter accepts the literal `null`.
Non-null parameters require a matching non-null local. Nullable parameters
accept `null`, a matching nullable local, or a matching non-null local. This
does not permit passing a nullable local to a non-null parameter. Fixed-width integer, float,
and `char4` non-null borrows pass the actual local address without a copy.
`bool` and C integer aliases instead use exact-C-type staging locals: `bool`
borrows require a Meo `bool` local, signed aliases (including `c_char`)
require `int64`, and unsigned aliases require `uint64`. For nullable aliases,
the corresponding local can also be nullable `int64?` or `uint64?`. The alias itself is
not a Meo local type. Unlike by-value unsigned arguments, signed `int64`
locals are not accepted for unsigned alias borrows.

Staging reads the local after all other arguments have been evaluated,
checks the target C argument range before the call, and passes the temporary's
address. Repeated borrows of one local with the same native pointee type share
one address, including mixed `c_in`/`c_inout` uses. Borrowing one local with
different native pointee types in a single call is rejected even if those
types have the same size or are compatible typedefs on the host. `c_in` is
read-only by contract and does not copy back staged storage. If any matching
borrow is `c_inout`, staged storage is converted back once after the native
call; bool is normalized to true/false and alias results use checked native
integer conversion. This applies to void calls, value results (including C
structs), and native resource factories. A fatal result conversion can stop
execution before copyback completes; copyback is not transactional, and native
side effects are not rolled back. Existing wider-target conversion limitations
above also apply to staged aliases; no real wider-than-64-bit target is supported.

Nullable parameters have the same exact C pointee type and const qualification
as their non-null counterparts. An absent nullable local is passed as `NULL`;
`c_inout` does not use pointer nullness to copy back or make the Meo value
present. Present nullable values use call-scoped exact-C-type storage so
mutations cannot change their presence bit. Repeated nullable borrows of one
local with the same native pointee type share one address, including mixed
`c_in`/`c_inout` uses. A non-null local may be borrowed simultaneously by
nullable and non-null parameters of the same native pointee type, preserving
the same address and once-per-call staged copyback.

These are call-scoped synchronous borrows. Native code must not free, retain,
or store a borrowed pointer, or access it after the call. It may return one only
through the immediate-copy `c_borrow` result described below, not as an
escaping opaque pointer. Explicit `c_ptr T` results and pointer-slot parameters
are a separate, type-erased interface described below. These are unsafe native-code obligations, not guarantees the compiler can
enforce. A `char4` passed through `c_inout` is checked as a Unicode scalar
after the native call when the local is present,
including on void and non-void calls. An invalid value triggers ordinary fatal
cleanup in an application; during an exported-library call it returns
`MEO_FATAL`, poisons that context, and cleanup releases owned native resources.

Typed array borrows and explicit `c_ptr T` forms are described separately.
Other arbitrary typed-pointer expressions, dereferencing, and pointer
arithmetic remain unsupported. See the
[typed byte-array pointer contract](#typed-byte-array-pointers).
This subset does not change the separate opaque
`NativePtr`/`void *` contract or make scalar borrows available as C library
export parameters. Focused tests cover these scalar borrows on Windows x64,
WSL Linux x86-64, and Apple Silicon macOS; see
[platform support](../architecture/platform-support.md).

### Borrowed scalar results

Imported functions may declare `c_borrow T` for C `T *` or
`const c_borrow T` for C `const T *`. `T` is one of the scalar types in
the table above, including all 17 C integer aliases. For example:

```meo
import std.console { print };
// C header: const int *find_count(void);
extern "C" const c_borrow c_int find_count();
void main() {
    unsafe {
        int64? v_count = find_count();
        print(v_count ?? 0);
    }
}
```

The call requires `unsafe` and the supplied header must match the exact
pointee type and qualification. C `NULL` becomes Meo `null`; otherwise Meo
immediately copies one scalar into `T?`, so a real zero is present, not null.
Aliases produce `int64?` or `uint64?` according to the alias table, with
checked native conversion; they are not Meo value types. Do not write `?` in
the `c_borrow` declaration. An invalid `char4` uses the fatal cleanup and
library context-poisoning behavior described above.

The pointer is not exposed to Meo, freed, or transferred. Use provider-owned
or otherwise separately managed memory whose non-null pointee is valid,
properly aligned and readable through the immediate copy. The copy precedes
argument borrow copyback and temporary cleanup. It may therefore point to a
compatible scalar borrow or a call-scoped `cstring` temporary, provided the
pointee satisfies those requirements. This exception is only for the
immediate `c_borrow` copy: C must not retain, free, or use a scoped borrow
beyond the call, and cannot return it as an escaping opaque pointer. Native
code can violate these obligations. `c_borrow` does not provide owned
results, array returns, or arbitrary typed-pointer returns; the separate
`c_ptr T` form provides only the documented opaque non-owning typed pointer
result. See
[focused platform evidence](../records/platform/native-runtime-and-abi.md#borrowed-scalar-results).

`NativePtr` is an inherently nullable, opaque, non-owning native address value. It defaults to `null`, can be passed or returned by functions, and supports equality and null comparisons. It is not a strong owner or managed object. It cannot be dereferenced, ordered, converted to an integer or managed reference, stored in ordinary class or struct fields or collections, used as a generic type argument, or captured by a closure. A header-backed C struct may store a native pointer. A closure or task cannot capture that struct, including through nested C fields. Copy eligible fields first. See [capture and communication](type-capabilities.md#capture-suspension-and-communication). Its lifetime and any release required by the native API remain the caller's responsibility; the compiler does not validate the address or free it. `NativePtr?` is invalid because the type is already nullable.

`NativeConstPtr` has the same nullable, non-owning and opaque restrictions,
and maps to C `const void *` in external declarations. It cannot be assigned
to `NativePtr` or passed to a mutable C `void *` parameter. Both pointer
types support `copyUtf8Z` only inside `unsafe`; the caller must guarantee the
readable extent and lifetime described below.

### Native opaque pointer types

An incomplete C tag may be declared for pointer-only use:

```meo
extern "C" struct Handle;
extern "C" c_ptr Handle lookup_handle();
extern "C" const c_ptr Handle lookup_const_handle();
extern "C" c_int use_handle(c_ptr Handle v_handle);
```

`extern "C" struct Handle;` describes a C `struct Handle;` declaration, not a
layout. The incomplete tag can be used as the pointee of supported native
pointer and ownership declarations only; it cannot be instantiated, used as a
value, array element, field, or generic argument. Complete header-backed C
structs and supported scalar types may also be pointees.

Use `c_ptr T` for a mutable C `T *` result or parameter and `const c_ptr T`
for `const T *`. A nullable Meo pointee type (`T?`) and array pointees are
rejected; the C pointer value itself may still be NULL. Results are
non-owning `NativePtr` or `NativeConstPtr` values and NULL maps to `null`.
They are opaque at the Meo boundary: they do not expose an address as an
integer or managed reference, validate the address, or acquire ownership.
The caller is responsible for exact pointee type, constness, alignment,
accessible bounds, and lifetime. A call-scoped string or borrowed argument
must not escape via `c_ptr`.

Pointer-to-pointer parameters use explicit slots. For C `T **`, declare
`c_inout c_ptr T`; for C `T *const *`, declare `c_in c_ptr T`. For const
pointees, use `const c_ptr T`: `c_inout const c_ptr T` corresponds to
`const T **`, while `c_in const c_ptr T` corresponds to
`const T *const *`. Thus the outer pointer's read-only qualification is
selected by `c_in` versus `c_inout`, independently of the inner pointee's
`const`. The Meo argument is a local whose value is `NativePtr` or
`NativeConstPtr` as required, for example:

```meo
extern "C" c_int read_slot(c_in const c_ptr c_int v_slot);
extern "C" void replace_slot(c_inout c_ptr c_int v_slot);
extern "C" void replace_const_slot(c_inout const c_ptr c_int v_slot);
extern "C" void replace_nullable_slot(c_inout c_ptr c_int? v_slot);

void main() {
    unsafe {
        NativePtr v_slot = null;
        NativeConstPtr v_constSlot = null;
        read_slot(v_constSlot);     // non-NULL outer slot; inner const T * is NULL
        replace_slot(v_slot);       // C may replace the inner pointer
        replace_const_slot(v_constSlot);
        replace_nullable_slot(null); // NULL outer pointer is allowed here
    }
}
```

Append `?` to the pointer-slot parameter type when the outer slot pointer may
itself be NULL, e.g. `c_inout c_ptr c_int?`. Passing `null` then supplies a
NULL outer pointer. Passing a local whose `NativePtr` value is `null` supplies
a non-NULL address of a slot containing a NULL inner pointer. These are
different C states. The slot is call-scoped; C must not retain its address or
use it asynchronously. `c_inout` can copy pointer replacement back to the
local; `c_in` promises a read-only outer slot. Repeated identical slots
preserve address/identity; incompatible pointee, constness, ownership, or
local constraints are rejected. Header validation checks the declared C
pointer depth and qualifiers.

These forms do not transfer ownership, implement `detach`, dereference
arbitrary memory, or guarantee that C returns a pointer to the declared
pointee. `c_owned` and `c_owned_out` are separate unique-ownership forms.
`NativePtr` and `NativeConstPtr` remain non-owning values; their lifetime and
any required release remain the caller's responsibility.

### Bounded native views

```meo
NativeBuffer s_buffer = new NativeBuffer(100);
NativeView s_view = new NativeView(s_buffer, 10, 20);
s_view[0] = 42;        // byte 10 of s_buffer
print(s_view.count()); // 20; metadata only, does not access the backing
print(s_view[19]);     // last byte in the view
// print(s_view[20]);  // fatal before touching storage
```

Views use the existing explicit strong-local `new` construction syntax, rather
than introducing owner-returning `.view()` expressions. A view owns its small
descriptor, **not** the backing storage. Its first argument must be a strong
`NativeBuffer` or `NativeResource` local, a scoped buffer parameter or a supported buffer export
parameter. All three arguments are positional. Offsets and counts are
nonnegative `int64` byte quantities; their sum must fit both `int64` and
`size_t`. Buffer ranges must lie within the current buffer length. Empty views
are allowed, including at the end of a buffer, but have no valid index.

For native memory the same construction requires `unsafe`:

```meo
unsafe {
    NativeResource s_data = new NativeResource(native_open(), native_close);
    // Binding-specific promise: s_data's address exposes at least 64 readable/
    // writable bytes which remain accessible until close or consumed transfer.
    NativeView s_native = new NativeView(s_data, 0, 64);
    s_native[0] = 42;
    s_data.close();
    // print(s_native[0]); // fatal: closed, checked before accessing native memory
}
```

The resource must be open, including for an empty view. Its handle must be an
actual byte-addressable memory base, not an integer-like OS handle. The caller
promises that the entire declared half-open range
`[offset, offset + count)` is accessible for the view's lifetime while the owner
remains open; a mutable resource promises writable as well as readable memory.
Pointer-address overflow is rejected, but Meo **cannot verify native extent,
external lifetime, alignment requirements, concurrent access, or this contract**.
Native code must not free, replace, resize or asynchronously use the storage
behind Meo's back. Contract violations can still cause memory corruption or
native faults outside cleanup guarantees. Arbitrary `NativePtr`/`NativeConstPtr`
values cannot back views because they supply no tracked owning lifetime.
Typed `const c_owned T` resources and closed owners with const release
signatures produce read-only views: reads work, indexed writes are rejected
at compile time, with an additional runtime write guard.

Indexed reads return `int64` bytes (0–255); stores require that same range.
Every access checks weak backing identity, open state, structural epoch,
and bounds **before** touching storage. A store checks before evaluating its
value, then rechecks after value evaluation, which may mutate the owner.
Invalid creation, invalidated/out-of-range access, or invalid stored bytes use
the existing fatal cleanup path, not a catchable exception. Exported-library
calls return `MEO_FATAL`, leave outputs untouched and poison only that context.
Ordinary argument/value exceptions retain their existing unwind behavior.

Any successful size-changing resize invalidates **all** existing buffer views,
even if their ranges still fit or the buffer is later resized back.
Unchanged-size resize preserves views. Allocation failure preserves storage
and identity until normal fatal cleanup. Byte writes do not invalidate views;
overlapping views observe each other's writes. Closing or consuming a resource
invalidates all its views. A conditional transfer which does not consume it
preserves views. Reacquiring an owned output into a previously closed/consumed
owner never revives old views, even if the native allocator reuses the address.
Create a new view for the new storage.

Views hold a reference-counted weak control, not a cached address or a pointer
to a stack owner slot. Owner destruction cannot produce a dangling access.
Descriptor allocation and weak-control allocation failures clean up normally.
An exhausted structural epoch never wraps: existing views fail and new view
creation is refused. The resource-owner moves described below retain the
backing object and preserve its views.

This milestone supports strong-local descriptors with only `count()` and
indexed byte access. Returning, capturing, field/collection storage, weak
aliases, ordinary/exported parameters, iteration, view-of-view construction,
native pointer export and general ownership transfer of views are unsupported
and rejected. Views do not add callback, concurrency, isolation, additional
release-status policies or general owner-move support.

### Unsafe bounded native-buffer copies

`NativePtr` and `NativeConstPtr` provide `copyToBuffer(buffer, bufferOffset,
nativeOffset, nativeBound, count)`. `copyToBuffer` copies from native memory
into the supplied writable `NativeBuffer`; `NativePtr` additionally provides
`copyFromBuffer` with the same arguments to copy buffer bytes into native
memory. Both methods require `unsafe`, exactly five positional arguments, and
a local or scoped `NativeBuffer`. Only `copyFromBuffer` accepts a read-only buffer.
`NativeConstPtr` cannot be the receiver of
`copyFromBuffer`.

All offsets, bound, and count are `int64` byte quantities and must be
nonnegative. The checked half-open ranges are
`buffer[bufferOffset, bufferOffset + count)` within the buffer's current
length, and `native[nativeOffset, nativeOffset + count)` within
`[0, nativeBound)`. `nativeBound` must also fit `size_t`. Invalid or
overflowing ranges, or a NULL native pointer with nonzero `count`, cause a
fatal `MEO native pointer copy range out of bounds` failure; this is not a
catchable exception. Applications take fatal cleanup, while an exported
library call uses its fatal boundary (`MEO_FATAL` and poisoned context). A
NULL native pointer is permitted when `count` is zero, but all range checks
still apply. The
caller must ensure that the native range is actually readable (`copyToBuffer`)
or writable (`copyFromBuffer`), alive, properly aligned as required by the
provider, and not concurrently mutated; the bound is a caller-supplied claim,
not a memory validation.

The copies use overlap-safe `memmove`; no pointer escapes and no native
allocation is freed. Method argument expressions are evaluated before the
copy. If an expression throws, that exception propagates normally and the
copy has not occurred. Native memory faults remain outside Meo's cleanup
guarantee.

`cstring` is an external declaration type, not a general Meo value type. A
parameter argument must be a non-null Meo `string`. Each argument is copied to
a separate NUL-terminated UTF-8 buffer for the duration of the synchronous
call; embedded NUL causes an explicit runtime failure with normal cleanup. The
C function must not retain or free that temporary buffer or use it after
the call. It may return a compatible pointee only for the immediate
`c_borrow` copy above, not as an escaping pointer. Native code can violate
this contract, so such calls remain `unsafe`. A `cstring` result has a different, borrowed contract described
[below](#borrowed-native-strings).

`NativeBuffer` is a zero-initialized byte buffer held only by a strong local: `NativeBuffer s_data = new NativeBuffer(v_length);`. Its size is a nonnegative `int64`; `s_data.count()` returns that size. `s_data[v_index]` reads an `int64` in the range 0–255, and indexed assignment accepts an `int64` in that range. `s_data.resize(v_length)` returns `void`, preserves the bytes within the new size, zero-initializes newly added bytes, and discards bytes removed by shrinking. Resizing to zero is allowed; resizing to the current size does nothing. A failed resize raises `OutOfMemoryException` and leaves the old buffer intact. Invalid sizes, indexes and byte values cause explicit runtime failures with normal cleanup. The index is checked before evaluating the assigned value. Buffers cannot be returned, captured, stored in fields or collections, or iterated. Ordinary functions and concrete methods can accept [scoped buffer parameters](#scoped-buffer-parameters). Imported C declarations can borrow them through the native pointer forms described below.

```meo
NativeBuffer s_data = new NativeBuffer(1);
s_data[0] = 42;
s_data.resize(3);
print(s_data[0]); // 42
print(s_data[2]); // 0
```

#### Scoped list parameters

List parameters use ordinary weak access. Declare a weak reference in the
caller before passing a local owner. The same argument rule applies to Meo
functions, methods, constructors, callables and collection methods.

```meo
void addName(List<string> w_names) { w_names?.add("Ada"); }
void main() {
    List<string> s_names = new List<string>();
    List<string> w_names = s_names;
    addName(w_names);
}
```

`swapContents` takes an explicit weak local or parameter of the same value
list type. A weak receiver uses `w_names?.swapContents(w_pending)`. A missing
receiver skips dispatch. An expired argument fails before mutation. Active
iteration prevents the exchange. Each list retains its own allocation unless
it needs to grow. Growth completes before values change. Both lists keep
their identities. The filesystem package stages names separately and
exchanges the values only after directory enumeration and close succeed.

See [streaming workers](native-packages.md#scoped-outputs-and-streaming-workers)
for the three-argument native adapter accepted by `NativeBuffer.runAsync`.

#### Scoped buffer parameters

Use `NativeBuffer w_data = s_data;` to refer to a local buffer. This
binding must have an initializer and cannot escape its source scope. It
shares the same storage without allocating a second owner or registering
a second destructor. A parameter uses `NativeBuffer w_data` for exclusive
writes or `const NativeBuffer w_data` for shared reads. Forwarding or
creating another reference preserves read-only access and alias identity.

```meo
int64 first(const NativeBuffer w_data) {
    if (w_data.count() == 0) { return -1; }
    return w_data[0];
}

void putFirst(NativeBuffer w_data, int64 v_byte) {
    if (w_data.count() > 0) { w_data[0] = v_byte; }
}
```

Pass an explicit `w_` reference or another compatible parameter. Multiple parameters
may name the same buffer only when all are read-only. A mutable parameter
may be forwarded for reading. A read-only parameter cannot be forwarded
for writing, including through a native pointer, filesystem read or local
`NativeView`. Views inherit the backing parameter's access and still check
their byte ranges. A call may modify bytes before throwing. Callers that
need all-or-nothing updates must stage their output.

Neither form permits replacement, resize, capture, escape, `runAsync` or
direct or indirect suspension. Use a concrete method or function. Virtual
and interface contracts do not carry scoped buffer parameters. A C export
still receives a separate mutable copy from its C caller. Do not forward a
scoped parameter into an export that could resize it.

#### Synchronous native buffer arguments

`nativebuffer` and `const nativebuffer` are external parameter types only. Both accept a compatible scoped parameter or a strong `NativeBuffer` local and pass its address without copying for that synchronous unsafe call; lengths must be passed separately. The former maps to C `void *`; the latter maps to C `const void *` and native code must not modify the buffer during the call, including through another alias. A zero-length buffer still supplies a non-null address, but no bytes may be accessed. Native code must not free, retain or return either address, use it after the call, or access outside the buffer. Resizing may change the address and must not overlap native access. Calls are currently synchronous and callbacks into Meo are not supported. These rules cannot be enforced inside native code. Custom alignment, asynchronous access and ownership transfer remain future work.

#### Typed byte-array pointers

Imported array parameters use `c_in T[]` for C `const T *` and
`c_inout T[]` for C `T *`. Supported element types are fixed-width signed and
unsigned integers (`int8` through `uint64`), `float32`, `float64`, `char4`,
`bool`, all 17 C integer aliases in the alias table, and already-defined
header-backed native C structs (including nested native structs). `char4`
uses `uint32_t`, `bool` uses C `_Bool`, and each C alias uses its exact C
type. The supplied header must match the element type and pointer constness.
`uint8[]` also accepts a local or compatible scoped `NativeBuffer`; all other typed arrays require
a strong `List<T>` local of the matching element type. C integer aliases are
not Meo element types: use `List<int64>` for signed aliases and
`List<uint64>` for unsigned aliases, as specified in the alias table.

Fixed-width integer, float, `char4`, and native-struct list storage is borrowed
as typed storage. `bool` and all C-alias arrays use call-scoped staging in the
exact C element type, with checked conversion and mutable copyback. Native
struct array storage uses the already-validated C layout; char4 fields,
including nested fields, are validated after mutable calls. A void or
non-void C result does not imply ownership or a transfer of list elements.

An optional array parameter is spelled, for example, `c_in uint8[]?`. Passing
`null` supplies a NULL outer array pointer. Passing a present-empty list,
including a list with reserved capacity or a just-cleared list, supplies a
non-NULL pointer and count zero. A zero-length `NativeBuffer` likewise
supplies a non-NULL address. Neither present-empty form has accessible
elements. Lengths are separate arguments and are not inferred or checked;
native code must honor the actual current count and not access beyond it.

Storage is obtained after all argument expressions have been evaluated, so a
later argument may resize the buffer or grow the list before the borrow
begins. Compatible repeated borrows of the same list preserve pointer
identity, including when the same list is passed through compatible nullable
and non-null parameters. The borrow lasts only for the synchronous call:
native code must not free, retain, return, or access the pointer afterward,
write through a `c_in` pointer, or structurally mutate the list during the
call (including through another alias). These native obligations cannot be
enforced. Invalid mutable `char4` array elements cause fatal cleanup, or
`MEO_FATAL` and context poisoning inside a library call; native side effects
are not rolled back. No general arbitrary-pointer dereference or pointer
arithmetic is provided.

#### Synchronous UTF-8 inputs and managed string results

`c_in string` passes a non-null scalar string as a borrowed
`struct meo_utf8_view` with `const char *bytes` and `size_t length`.
The view permits embedded NUL and expires on return.

`extern "C" c_out string` declares a function producing a non-null Meo
string. C returns void and receives a leading
`const struct meo_string_sink *` followed by the declared inputs.
Use zero or more scalar inputs (fixed-width integers, Boolean, Char4,
floating point) or `c_in string`. The usual unsafe direct call and
atomic safety rules apply. See the [managed result contract](native-packages.md#managed-string-results)
for buffer lifetime, overflow and UTF-8 validation.

#### Read-only string arrays

When Meo calls an external C function, use a strong `List<string>` local
for either of these flat representations. Use an explicitly embedded list
at each additional level for nested views.

```meo
extern "C" void send_names(c_in cstring[] v_names, c_size_t v_count);
extern "C" void send_text(c_in string[] v_items, c_size_t v_count);
extern "C" void send_rows(c_in string[][] v_rows, c_size_t v_count);

void main() {
    List<string> s_names = new List<string>();
    s_names.add("Alice");
    List<embed List<string>> s_rows = new List<embed List<string>>();
    s_rows.add(new List<string>());
    s_rows[0]?.add("Bob");
    unsafe {
        send_names(s_names, s_names.count());
        send_text(s_names, s_names.count());
        send_rows(s_rows, s_rows.count());
    }
}
```

Matching C header:

```c
#include <stddef.h>
struct meo_utf8_view_1 { const unsigned char *data; size_t length; };
struct meo_utf8_view_2 { const struct meo_utf8_view_1 *data; size_t length; };
void send_names(const char *const *names, size_t count);
void send_text(const struct meo_utf8_view_1 *items, size_t count);
void send_rows(const struct meo_utf8_view_2 *rows, size_t count);
```

- `cstring[]` is flat. Each string has a trailing NUL and the vector has
  a final NULL pointer not included in the count. Embedded NUL triggers
  fatal cleanup before C runs. This does not accept a writable `char **`.
- `string[]` preserves embedded NUL. Lengths are UTF-8 byte counts, not
  character counts; there is no terminator requirement. Each extra `[]`
  adds a numbered view with a `const` pointer to the preceding view type
  and a count of child items. Supply the exact tagged structs in the C header.
  Empty strings and empty child lists use null data and length zero.
- The outer count is a separate argument, not inferred or bounds-checked.
  Empty outer lists pass non-null pointers; a trailing `?` on the array type
  also permits explicit `null`. Only `c_in` is supported.
- Meo stages the copies after evaluating all arguments. Repeat uses of the
  same local with the same representation share one temporary. C must not
  modify, free, retain or return any of these pointers. Meo releases the
  temporary storage after the call or on failure. Unlike `c_array_out`
  results from an exported library, these require no C release function.

### Counted UTF-8 conversion

`NativeBuffer.readUtf8(offset, length)` reads a complete UTF-8 byte
range and returns an independent `string`. Both arguments are positional
`int64` byte counts. Local buffers and scoped parameters, including
`const NativeBuffer`, support this synchronous operation. No import or
`unsafe` block is required for conversion. Import `std.native` to name
`NativeStringError` in a catch clause.

```meo
NativeBuffer s_bytes = new NativeBuffer(8);
int64 v_written = s_bytes.writeUtf8("café", 0, 1);
string v_text = s_bytes.readUtf8(1, v_written);
s_bytes.resize(0);
print(v_text); // café
```

Use the initialized count returned by a producer. Capacity can include
unwritten bytes. Embedded NUL is data. There is no terminator scan.
The buffer remains owned by the caller, and changing or releasing it
does not affect the result. An empty range at the end is valid.

| Failure | `v_reason` | `v_offset` |
| --- | --- | --- |
| Negative offset or length, or range outside the current buffer | `range` | `-1` |
| Invalid lead, overlong scalar, surrogate or value above U+10FFFF | `utf8` | Lead byte within the selected range |
| Invalid continuation | `utf8` | Offending byte within the range |
| Incomplete trailing scalar | `utf8` | Start of that scalar within the range |

All offsets are zero-based. A failed conversion publishes no partial
string. `writeUtf8` remains the reverse operation and may split a scalar
when space runs out. For arbitrary chunks use the streaming decoder.
For a borrowed NUL-terminated pointer use the bounded `copyUtf8Z` API.

### Streaming UTF-8

For UTF-8 byte streams, `import std.native as native;` provides a reusable `native.Utf8Decoder`. The legacy `builtin.native` spelling selects the same class. Ordinary class rules apply. An `s_` local or an `e_` field can own a decoder. A `w_` reference shares its stream state without extending its lifetime.

```meo
native.Utf8Decoder s_decoder = new native.Utf8Decoder();
string v_part = s_decoder.decode(s_buffer, v_offset, v_count);
// At EOF, after processing every chunk:
s_decoder.finish();
```

`decode` accepts a local or scoped `NativeBuffer` and a nonnegative byte offset and length within it, including a zero-length slice. It returns an independently owned string containing all complete UTF-8 scalars, including embedded NUL. The decoder retains at most three trailing bytes, never a buffer reference; use separate decoders for independent streams. `finish()` returns void and rejects an incomplete final sequence. It does not close the decoder: after a failed finish, additional bytes can complete the sequence. Each result allocation is bounded by the current slice plus at most three pending bytes, not the total stream length.

Malformed input, including overlong sequences, surrogates and out-of-range scalars, throws `native.NativeStringError` with reason `utf8`. Its byte offset is relative to the pending bytes followed by the current slice; a bad continuation may be identified rather than its lead byte. For an incomplete sequence at `finish`, the offset is zero. Invalid ranges throw the same exception with reason `range` and offset `-1`. On either error, decoder state is unchanged and no partial result is returned. Allocation failure is fatal with normal owner cleanup.

Inside `unsafe`, `s_buffer.runAsync(adapter, v_ms)` runs a native adapter on
a bounded worker pool. Insert any matching read-only resource owners and
then an optional error buffer before the timeout, for example
`s_buffer.runAsync(adapter, s_left, s_right, s_errors, v_ms)`.
Buffers must be distinct strong locals. The primary buffer may be empty.
Each resource must be a distinct strong local or an independent
[owning field](#direct-resource-field-construction). For example,
`s_buffer.runAsync(adapter, this?.e_file, v_ms)` borrows the open field.
The worker receives only its native handle. Closing the field revokes delivery
and the runtime defers release through the worker's last access.
The result is an `int64` byte count or a negative status.
The compiler treats the call as a suspension point. See the
[adapter signature and status table](async-runtime.md#package-operations-789).

`s_buffer.writeUtf8(v_text, v_sourceByteOffset, v_bufferOffset)` copies as many UTF-8 bytes from the string as fit and returns the byte count. Both offsets may equal their respective lengths, yielding zero progress; out-of-range offsets throw `NativeStringError` with reason `range` and offset `-1`, without modifying the buffer. Offsets and counts are bytes, not characters: a copy may split a multibyte scalar, so preserve the byte order when sending successive chunks.

### Native resource ownership

A `NativeResource` owner is a strong local, a supported owning instance
field or a temporary root used during a move or return. Each open owner
holds one unique native handle and its matching release contract.
A closed owner holds no handle. An uninitialized resource field is closed
even before its wrapper is allocated.

| Operation | Ownership and failure behavior |
| --- | --- |
| Acquire | Prepare a tracked owner before calling C. Register each distinct eligible result before fallible validation. A null result leaves the owner closed. |
| Borrow | Check the handle after evaluating arguments. The owner retains responsibility for release. |
| Move within Meo | Prepare a closed replacement before detaching the source. Move the wrapper with its release contract and view identity. The source becomes closed. |
| Replace a field | Stage the incoming owner first. Publish the new child before destroying the old child. A failure before publication leaves the old field installed. |
| Return | Keep the result rooted across finalizers. If a finalizer throws, release the pending handle before forwarding the exception. |
| Transfer to C | Only a matching native transfer predicate consumes the handle. Consumption closes the owner and invalidates its views without invoking its release function. |
| Close or destroy | Invalidate the handle and its views before calling the release function once. Closing a closed owner does nothing. |

A move that fails while allocating the closed replacement leaves the source
intact. These guarantees apply to each ownership transition. They do not
undo side effects of evaluating arguments, native calls, or finalizers.
A moved-from owner and an explicitly closed owner have the same runtime
state. A matching owned output can reopen either without reviving old views.

#### Compile-time resource flow

Within a function, the compiler tracks open, closed and transferred owners.
It rejects a borrow, view construction or move when every path reaching
that use has a closed or transferred source. A definitely open owner cannot
receive a native owned output. Repeated `close()` and `isOpen()` remain valid
after close or transfer. A matching owned output can reopen the source.
The string conversion `copyUtf8Z` retains its catchable closed-resource error.

An `isOpen()` guard narrows the state on each branch. For example, after
`if (s_r.isOpen()) { s_r.close(); }` both paths leave the owner closed.
The compiler combines paths through branches, loop back edges, breaks,
continues and exception handlers, including exits through `finally`.
It uses native success predicates to distinguish conditional transfers
and eligible outputs. A result saved directly in a declaration can refine
the owner until the result or owner changes. An eligible output can still
be null.

The compiler tracks fields separately on owners it can prove unexposed.
A weak local that only tests for null or calls a resource field's
`isOpen()` shares the original field's facts. A direct internal helper
can inspect a weak parameter under the same restrictions. The weak
reference never extends the owner's lifetime.

For example, if `s_box` owns `e_item`, the test below refines that field.

```meo
Box w_check = s_box;
bool v_ready = w_check?.e_item.isOpen();
if (v_ready) { s_box.e_item.close(); }
```

Closing, replacing or transferring the field invalidates a saved test.
Reassigning a weak local changes its target. It does not change the
original field or a saved test of that field. At a branch or loop join,
a new test through the alias refines a field only when every incoming
path identifies the same live owner. Leaving scope still expires weak
references to that owner.

The compiler follows forwarded arguments, recursive helpers and actual
weak captures when it can check all relevant bodies. For virtual and
interface calls, every possible target must preserve the field. An
unknown callable, a reference stored outside the analyzed scope or a
possible mutation through an alias prevents the proof for the affected
field. Other independent resource fields can still be checked. Runtime
checks remain in place, including when a factory can return null. Successful
local replacement marks the destination open and the source transferred.

#### Weak resource parameters

An internal function or concrete class method can receive a native resource
by weak reference. The caller retains ownership. Use a `w_` name for the
parameter and `?.` to call its methods. Generic declarations can use
the same weak parameter with a fixed typed release function. For example,
`void inspect<T : value>(const NativeResource<release> w_item, T v_label)`
can infer `T` from the label. The release contract supplies no inference
evidence. Each specialization enforces the ordinary restrictions on
aliases, mutation, escape and suspension. A read-only parameter cannot be
forwarded to a mutable parameter. Calling a generic helper that may yield
is forbidden while the weak resource parameter is in scope. The caller
can yield after the helper returns and that access ends.

```meo
extern "C" void release(c_inout uint8 v_p);
extern "C" c_int read_byte(c_in uint8 v_p);
extern "C" void clear_byte(c_inout uint8 v_p);

int64 inspect(const NativeResource<release> w_item) {
    if (w_item?.isOpen() == true) {
        unsafe { return read_byte(w_item); }
    }
    return -1;
}

void clear(NativeResource<release> w_item) {
    if (w_item?.isOpen() == true) {
        unsafe { clear_byte(w_item); }
    }
}

void reset(NativeResource<release> w_data) {
    if (inspect(w_data) > 0) { clear(w_data); }
}
```

- `const NativeResource<release>` permits shared reads, including
  read-only views and native `c_in` access.
- `NativeResource<release>` permits exclusive access to the pointee.
  It requires a mutable release contract. It can be forwarded for reading
  or writing. A read-only reference cannot be forwarded for writing.
- Pass a compatible weak resource parameter or `null`. Direct owner
  arguments and local `NativeResource w_` aliases are rejected.
  Non-null arguments must match the exact typed release declaration. A local
  can appear in multiple resource positions only if all are read-only.
- Neither form permits closing, reopening, replacing, transferring, capturing
  or storing the reference. Functions with these parameters cannot suspend
  directly or through a callee. Ownership transfers to native C functions
  retain their existing explicit contracts.

`w_item?.isOpen()` yields
`false` for a live closed owner and `null` for a missing or expired target.
Access to native data still requires an open handle. Unsafe C functions must
honor the declared access mode and must never retain the pointer.

Argument evaluation finishes before the callee registers weak references.
If registration fails, unwinding releases any earlier references. Earlier
argument side effects remain in effect. A reference follows resource identity
across a move. It expires when its target is destroyed or the observed handle
generation changes. Reopening a slot cannot revive a previous reference,
even if the native address is reused. Each call releases its weak references
on all supported exits.

Resource field arguments, virtual dispatch and exported C signatures are outside
this parameter form.

#### Local resource construction

A strong local can own an opaque pointer returned by a native factory.

```meo
import std.console { print };
extern "C" NativePtr native_open(cstring v_name);
extern "C" void native_close(NativePtr v_handle);
extern "C" c_int native_use(nativeresource v_handle);
void main() {
    unsafe {
        NativeResource s_handle = new NativeResource(native_open("example"), native_close);
        if (s_handle.isOpen()) {
            print(native_use(s_handle));
            s_handle.close();
        }
    }
}
```

The constructor requires a direct external factory call and a matching external release declaration with one pointer parameter and either a `void` result or the status-release contract below. A `NativePtr` factory uses a `NativePtr` release; a `c_owned T` scalar or complete/incomplete native-struct pointer factory uses a release with matching pointee type and constness. Typed `c_in`/`c_inout` resource borrows use that same exact declared pointee, with const resources restricted to read-only borrows. The release name is a constructor-only declaration reference, not a callable value. Owner storage is allocated and tracked before the factory runs, and its result is registered immediately. A null result creates a closed resource. `isOpen()` checks it; `close()` invalidates it and releases an open handle once, and repeated close is harmless. Scope exit, return, exceptions and Meo runtime failures also release open handles. These operations do not guarantee flushing.

#### Status-returning releases

The implemented status slice is a C `int` result (`c_int`) with a
binding-specific nonzero failure predicate:

```meo
extern "C" NativePtr native_open();
extern "C" c_int native_close(c_release_if_nonzero NativePtr v_handle);
void main() { unsafe {
    NativeResource s_resource = new NativeResource(native_open(), native_close);
    int64? v_status = s_resource.close();
    // null means no native call; otherwise v_status is the exact C int.
} }
```

Typed owners instead use `c_release_if_nonzero c_inout T` or
`c_release_if_nonzero c_in T`, matching the factory's pointee and constness.
The release declaration must have exactly this one non-nullable parameter and
a `c_int` result; the annotation is only usable as a `NativeResource` release,
not as a directly callable C function. Typed `T` must match the factory's exact
pointee type and constness. An initially closed owner can use
`new NativeResource(null, native_close)`. The generated C verifies that target
`int` fits `int64`; normal C header signature checks apply. Other result types
and release predicates are not implemented.

**Binding contract:** the C release consumes the handle on **every return**,
including nonzero failure. It must return normally and must not abort, longjmp,
suspend, or re-enter Meo. Meo invalidates the owner and its views before the
call. Explicit close returns the raw status, or null if already closed, and
does not report failures. A zero status emits no automatic-cleanup diagnostic;
each nonzero status prints a fixed failure line to stderr. Automatic scope,
replacement, exception, cancellation, fatal and library cleanup continues after each such failure,
without allocating or replacing a primary exception, fatal outcome, or
library-call result. See [release and failure priority](ownership.md#release-and-failure-priority).
Stderr reporting is best effort, not a structured library
diagnostic channel; failures of the diagnostic sink itself cannot be reported.
The binding is unsafe: Meo cannot verify that native code fulfills these
promises.

`nativeresource` is an external-only parameter mapped to C `void *`; it accepts an open strong `NativeResource` local or supported owning field and supplies a synchronous borrowed handle. Passing a closed resource fails explicitly with normal cleanup. Resource owners cannot be implicitly copied, aliased, captured or stored in collections. The [worker adapter](async-runtime.md#package-operations-789) permits checked asynchronous access to an independent handle. Factories and borrowed calls require `unsafe`: the factory must return a uniquely owned handle, and native code must not retain, return, or release a borrowed handle or otherwise invalidate it. A void release must not fail, suspend, or re-enter Meo. Such native contracts cannot be enforced by Meo; crashes, contract violations and process termination are outside the cleanup guarantee. Deferred release belongs to internal runtime operations only. It does not extend the lifetime of a C argument.

#### Explicit resource transfers

Every `transfer` expression must appear inside an explicit `unsafe` block
in the current function, method, constructor, closure, task or isolate.
This applies to transfers between Meo slots, typed returns and arguments
to native transfer parameters. An enclosing caller's block or a block
around the creation of a closure, task or isolate cannot authorize its body.
The compiler reports `transfer requires an unsafe block` at the keyword.

Use the smallest block that covers the transfer and any use of a new
local declared in that block. Leaving the block cleans up its local owners.
An ordinary caller can use a wrapper that performs the transfer internally.
Standard packages use [direct field construction](#direct-resource-field-construction)
instead and keep each handle with one owner throughout its lifetime.
Managed strong bindings remain permanent, including inside `unsafe`.

Use `transfer` to move a native resource to one owner. The source and destination
must use the same resolved release declaration, including its pointer type,
constness and release policy. The compiler infers the contract of a new local.
A weak parameter can never supply or receive ownership. An owning field can
be reached through a live weak parent.

| Source | New local | Existing local | Owning instance field | Typed return |
| --- | --- | --- | --- | --- |
| Open strong resource local | Yes | Yes | Yes | Yes |
| Open resource field, including nested fields | Yes | Yes | Yes | Yes |
| Internal resource function result | Yes | Yes | Yes | Yes |
| Concrete resource method result | Yes | Yes | Yes | Yes |
| Weak resource parameter | No | No | No | No |

```meo
unsafe {
    NativeResource s_dst = new NativeResource(transfer s_src);
    s_dst = transfer s_box.e_item;
    s_dst = transfer makeItem();
    s_dst = transfer s_box.take();
    s_pair.e_right?.e_item = transfer s_pair.e_left?.e_item;
}
```

The source becomes closed. Its resource object, handle and live views move
together. Views of the replaced destination expire, even if that wrapper is
later reopened through an owned output. Replacing an open destination invokes
its automatic release once. A nonzero status is reported and replacement
completes. Direct local self-transfer is rejected at compile time. A closed
source or overlapping field slots detected at runtime fail with cleanup.

Existing locals and populated fields can exchange wrappers without allocating.
A field-to-field move relinks the resource directly and clears the source slot.
A first move from a local into an empty field needs a closed replacement for
the local. Resolving nested weak receivers can also allocate.

A call result is staged under a separate owner until return and cleanup
succeed. An allocation failure, exception or cancellation before commit
leaves the destination unchanged by the transfer. Side effects of evaluating
the source still apply. Scope exit releases all remaining owners. Native C
factory results still require the existing explicit construction and release
contract. The native parameter transfer policies are unchanged.

Internal functions and concrete class methods can declare a typed release contract, and
instance class fields can use the same contract:

```meo
NativeResource<release_item> makeItem() {
    unsafe {
        NativeResource s_item = new NativeResource(acquire_item(), release_item);
        return transfer s_item;
    }
}
class Holder { NativeResource<release_item> e_item; }
// With a strong local s_holder:
unsafe {
    s_holder.e_item = transfer makeItem();
    NativeResource s_item = new NativeResource(transfer s_holder.e_item);
}
```

The contract must name the same external release declaration as the source,
with a non-nullable exact `c_in T` or `c_inout T` pointer, including constness.
Both `void` and the documented `c_int` status release are supported.
Return expressions require explicit `transfer` of a local, supported field,
or direct resource-returning call. A pending return remains owned through
`finally`; if a finalizer throws, it is released before propagation.
Resource fields start closed.

#### Direct resource field construction

Use `new NativeResource` inside `unsafe` to initialize a closed, independent
resource field in its owning object. Constructor code uses `this.e_file`.
An ordinary method uses `this?.e_file`.

```meo
class Reader {
    NativeResource<closeFile> e_file;
    constructor(string v_path) {
        unsafe { this.e_file = new NativeResource(openFile(v_path), closeFile); }
    }
}
```

The factory must be a direct external call with an owned result. The
release declaration must match the field exactly. A factory returning a
null pointer leaves the field closed. A literal `null`, a transferred owner,
a dependent field, and factories with owned outputs, consuming parameters
or callback registration are outside this construction form.

The compiler rejects a field known to be open. At runtime, a missing weak
receiver skips the arguments. After argument evaluation Meo rechecks the
original receiver and skips the factory if it expired. A still-open field
fails before entering C and receives normal cleanup. Close the field before
opening it again. Meo prepares the field's tracked storage before acquisition
and registers the result there immediately. Constructor failure releases
every acquired handle.

#### Resource-owning classes

A resource field belongs to its enclosing object. A constructor can use
`this.e_item` directly. Instance methods use the ordinary weak receiver
`this?.e_item`. An embedded receiver also requires guarded access, as in
`s_outer.e_box?.e_item.close()`. Destroying a partially constructed derived
object releases acquired fields, including those in its base class.

```meo
class Box {
    NativeResource<release_item> e_item;
    constructor() { unsafe { this.e_item = transfer makeItem(); } }
    void replace() { unsafe { this?.e_item = transfer makeItem(); } }
    void close() { this?.e_item.close(); }
    NativeResource<release_item> take() {
        unsafe { return transfer this?.e_item; }
    }
}
```

The old field remains owned until the replacement is ready. If the destination
expires while evaluating the source, cleanup releases the staged result.
A missing weak method receiver skips its arguments. If it expires during
argument evaluation, the method is skipped. A skipped resource call leaves a
new local closed and an existing destination unchanged. A return still
requires an open resource.

On an expired parent, `isOpen()` reports false and `close()` does nothing.
Operations requiring a live field, including a native borrow or an explicit
move from that field, fail with cleanup. Fields support compatible synchronous
C borrows, [worker access](async-runtime.md#package-operations-789), explicit
native transfers and owned outputs. A new `NativeView`
still requires a local owner or compatible weak parameter.

Resource signatures support concrete instance and static methods. Virtual,
override, interface and exported C resource signatures remain unsupported.
The library C ABI and C ownership contracts are unchanged.

#### Resource dependencies

A dependent resource must close before the resource it uses. Declare
`dependsOn` on an instance field to enforce that order within one object.

```meo
class Session {
    NativeResource<release_db> e_db;
    NativeResource<release_stmt> e_stmt dependsOn e_db;
    NativeResource<release_row> e_row dependsOn e_stmt;
}
```

Here a row needs an open statement, and a statement needs an open database.
The object owns all three. Automatic cleanup releases the row first, then
the statement, then the database. No additional strong reference is created.

- A field may name one earlier resource field on the same object, including
  an inherited one. Several fields may depend on the same provider. The
  declaration order excludes self-dependencies and cycles.
- Acquire the provider first. Transfer an open resource into the dependent
  field or use an existing owned-output binding. The provider must be open
  at transfer commit or before native entry for an output. A null or
  ineligible output establishes no dependency.
- The dependency lasts from publication until close or replacement. While
  it is live, closing, moving, replacing or passing the provider to a
  consuming native parameter fails with cleanup. A native call cannot
  consume a provider and create a dependent on it in the same call.
  These checks include weak aliases. They run before native consumption.
- A dependent can be read, closed, reopened or replaced when it has no
  live dependents of its own. Reading an open field remains valid while
  it has dependents. Moving a declared dependent out of its field is a
  compile-time error, including a return or a native transfer.
- A failed result or interrupted replacement leaves the old relationship
  intact unless evaluating the source explicitly changed it. Before
  publication, native code and the caller remain responsible for any
  lifetime requirements of a staged handle.

The declaration enforces release order. It cannot verify which native
handles a C library actually uses. Existing C signatures, pointer lifetime
rules and release contracts still apply. See the
[composition fixture](../../tests/fixtures/native_composition.meo).

### Owned native output slots

For synchronous APIs returning ownership through `T **`, bind an explicit
`c_owned_out T` parameter (or `const c_owned_out T` for `const T **`).
For APIs that transfer an output only under a raw-result condition, use one of
`c_owned_out_if_true T`, `c_owned_out_if_false T`,
`c_owned_out_if_zero T`, `c_owned_out_if_nonzero T`,
`c_owned_out_if_null T`, `c_owned_out_if_nonnull T`,
`c_owned_out_if_eq(N) T`, or `c_owned_out_if_ne(N) T`. Prefix any form with
`const` when the pointee is const:

```meo
import std.console { print };
extern "C" c_int text_open(c_owned_out_if_nonzero c_char v_out);
extern "C" void text_release(c_inout c_char v_text);
void main() {
    NativeResource s_text = new NativeResource(null, text_release);
    unsafe {
        int64 v_status = text_open(s_text);
        // The output is owned only when the raw status is nonzero.
        if (s_text.isOpen()) { print(s_text.copyUtf8Z(64)); }
        print(v_status);
    }
}
```

The readable bound in this example must be guaranteed by the actual C API.
The `null` constructor pre-registers an initially closed strong owner. Its
release must be an external `void` function or an implemented status-release binding with exactly one non-nullable
typed pointer parameter: `c_inout T` for mutable ownership or `c_in T` for
const ownership. This fixes the owner's exact native pointee and constness;
even ABI-compatible but differently declared types cannot substitute.
Supported pointees are C character/integer aliases, fixed-width scalars,
complete header-backed native structs (including nested native structs), and
declared incomplete C struct tags used opaquely.

An owned-out call requires `unsafe`, a matching owner local, and an owner that
is closed after **all** arguments have been evaluated. The owner cannot occur
again in the same call, including as another output or a borrow. If an open
owner is detected at runtime, the call fails before native entry with normal
cleanup. Every slot is a call-scoped,
exactly typed `T *` initialized to NULL, never a cast from `void **`.
Neither the slot nor its address escapes or becomes an ordinary Meo pointer.
Borrowed `c_inout c_ptr` outputs do not adopt ownership and cannot use an owner.

**Binding contract:** `c_owned_out` requires that on **every** return,
irrespective of status, each slot contain NULL or a unique owned handle
releasable by that owner's release. For a conditional form, the condition
controls that contract independently for each slot: when it matches, C must
write NULL or a unique owned handle for that owner's release; when it does not
match, C retains or releases whatever it wrote and transfers no outstanding
ownership to Meo. On a nonmatching result Meo does not read, compare, validate,
free, or otherwise evaluate that slot; it may be indeterminate or dangling.
C remains responsible for fulfilling these unsafe binding contracts.
C must not free or retain the slot, retain its address, release an existing
borrowed handle, or use it asynchronously. APIs with a different error-path
contract need a C adapter; Meo does not assume that C releases outputs on error.
All distinct eligible non-NULL outputs are registered immediately upon return,
before any fallible result conversion, copyback, or scalar/nested-struct
validation. Nonmatching slots are left untouched. NULL leaves an owner closed.
Output status is returned normally and is not replaced with a success-shaped
value. Acquired handles remain owned on native error status and are released
once by close, scope exit, exceptions, or fatal cleanup.

Same-call eligible output aliases of existing current owners, or duplicate
eligible outputs, are contract errors: Meo registers each distinct new handle
once before failing, and never releases an alias twice. Ineligible slots are
not inspected by alias checks. Consumed transfer inputs are cleared before
these checks, so a freed address immediately reused for an output is treated as
a new handle rather than an alias of its former owner. This is not a global
provenance check; uniqueness and validity outside those detectable aliases
remain the unsafe caller's responsibility. Fatal library calls poison their
context and leave exported result slots unchanged, not the already-acquired
owner state.

The conditional predicate uses the exact raw C result, before Meo conversion.
`true`/`false` require `_Bool`; `zero`/`nonzero` and `eq`/`ne` require an
integer result; `null`/`nonnull` require a pointer result. For `eq(N)` and
`ne(N)`, `N` is a decimal integer literal, optionally negative, in
`-9223372036854775808` through `18446744073709551615`, and must also fit the
target C result type. Both normal header validation and generated C enforce
that target limit. `c_owned_out` is the unconditional policy; the conditional
forms do not add an unconditional `always` spelling.
Releases must not fail, suspend, or re-enter Meo; directly invoking the
registered release on its owner is rejected, and library entry rejects
reentry. No general detach, callbacks, or concurrency is introduced; the
explicit transfer contract below is the only implemented additional
ownership-transfer form.

### Conditional native ownership transfer (pilot)

Synchronous external C declarations may annotate one or more parameters with
an explicit transfer policy. For example, `c_take_if_true` uses the exact
Meo `bool` / C `_Bool` result:

```meo
extern "C" struct Item { c_int v_id as "id"; }
extern "C" c_owned Item item_acquire();
extern "C" void item_release(c_inout Item v_item);
extern "C" bool queue_take(c_take_if_true Item v_item);

void submit() {
    unsafe {
        NativeResource s_item = new NativeResource(item_acquire(), item_release);
        bool v_taken = queue_take(transfer s_item);
        if (v_taken) {
            // C now owns the item; s_item is closed and will not release it.
        } else {
            // Meo still owns the item; it can be used or explicitly closed.
            s_item.close();
        }
    }
}
```

The matching C declaration is `_Bool queue_take(struct Item *item);`.
`transfer` is required at the call site and is accepted only for an open
`NativeResource` local whose native pointee type and constness exactly match
the parameter; a closed owner is rejected before native entry. The pointee
must be a supported scalar or C struct pointee (a complete header-backed
struct or a declared incomplete opaque tag). Transfer parameters cannot be
nullable or arrays; calls require `unsafe` and the default C calling convention.
Other ordinary, borrowed and owned-output parameters may accompany them.

| Parameter annotation | Owner consumed when | Required raw C result |
| --- | --- | --- |
| `c_take_if_true`, `c_take_if_false` | `_Bool` is true, false respectively | `bool` / `_Bool` |
| `c_take_if_zero`, `c_take_if_nonzero` | integer is zero, nonzero respectively | supported integer, not `bool` or `char4` |
| `c_take_if_eq(N)`, `c_take_if_ne(N)` | integer equals, differs from `N` respectively | supported integer, not `bool` or `char4` |
| `c_take_if_null`, `c_take_if_nonnull` | pointer is NULL, non-NULL respectively | pointer result, including `NativePtr`, `NativeConstPtr`, `cstring`, `c_ptr`, `c_borrow`, or `c_owned` |
| `c_take_always` | on every return | any supported result, including `void` |

`N` is a decimal integer literal, optionally preceded by `-`, in the range
`-9223372036854775808` through `18446744073709551615`. It must also be
representable by the target C result type; target header validation and
generated C reject out-of-range literals. Named constants, expressions, masks,
and ranges are not supported. The comparison uses the exact raw result type,
without converting a signed result to an unsigned comparison.

Each annotation also permits `const` before it for a const pointee. Policies
are independent: all conditions refer to the **same exact raw result**, not
a converted or success-shaped value. Opposite policies or `always` may be
combined where their result requirements agree. For example:

```meo
extern "C" c_int exchange(c_take_if_zero Item v_first,
                          c_take_if_nonzero Item v_second,
                          c_take_always Item v_third);
// exchange(transfer s_first, transfer s_second, transfer s_third)

extern "C" c_int submit(c_take_if_eq(42) Item v_item);
// submit(transfer s_item) consumes s_item only if the raw result is 42.
```

The binding author guarantees each condition's meaning on every return; zero,
true, or NULL does not inherently mean success. Arguments are evaluated in
source order; after their side effects the owners must still be open. The
external C call itself remains positional; an enclosing Meo call may use
named arguments and evaluate a transfer call as an argument value. If argument
evaluation throws or fails before native entry, no transfer has occurred. The
same owner cannot appear as another argument of the call. Distinct resource
owners with the same handle, when at least one is transferred, are rejected
before native entry; fatal cleanup releases that handle once. This check is
limited to owners visible in the call, not arbitrary native aliases.

The call executes once. Immediately on return all consumed owners are cleared
without releasing or reading their pointees, before output acquisition,
result conversion, validation or other fallible work. C may already have
freed them. Retained owners remain responsible for release and their applicable
`char4` and nested-struct invariants are validated. Owned outputs and direct
factory results are acquired independently on every return under their own
unique-ownership contract. Aliases are checked against *current* owners,
not old addresses of consumed inputs: C may free and immediately reuse those
addresses. Scope exit, close, exceptions and fatal cleanup release each
remaining owned handle once; native contract violations outside detectable
aliases remain unsafe.

The C implementation must honor the binding's contract on every call. Meo
cannot infer, enforce, or roll back native ownership behavior; a mismatched
binary, invalid pointer, or native contract violation can still leak, corrupt
memory, or crash. This pilot adds no general `forget`/`detach`, no managed
object or `NativePtr` transfer. Other ownership predicates, asynchronous
transfers and other C calling conventions need an API-specific adapter or
remain unsupported.

### Owned native strings

The owned operation covers NUL-terminated UTF-8 data owned by a `NativeResource`. A resource may be acquired through the documented `NativePtr` or typed `c_owned T` factory, with a matching release declaration. If a native API's factory or release signatures do not match those declarations, the caller must supply a compatible C adapter.

`s_resource.copyUtf8Z(v_maxBytes)` is a synchronous operation requiring `unsafe`. The receiver can be a strong local `NativeResource` or an owning field. Worker access must have finished before copying. `v_maxBytes` is a positive `int64` count of bytes guaranteed readable from the native address, **including** the terminator. It is an actual accessibility guarantee supplied by the native API, not a guessed scan limit. The native allocation must stay readable and unchanged throughout the copy. A bad pointer, incorrect bound, concurrent mutation, or other native contract violation can still cause memory corruption or a crash.

The operation searches no further than the supplied bound for the first NUL, strictly validates the preceding bytes as UTF-8, and returns a separately owned immutable Meo `string`. An initial NUL produces the empty string; a terminator at the final byte of the bound is valid. The result does not alias native storage and remains valid after the resource is closed. No native pointer escapes into the result.

Conversion failures are catchable through `std.native.NativeStringError`, imported explicitly to avoid global naming conflicts. The import is only required when naming the exception type. It has `string v_reason` and `int64 v_offset`:

| Reason | Meaning | Offset |
| --- | --- | --- |
| `closed` | The resource is closed, including a null factory result. | `-1` |
| `bound` | The bound is nonpositive or cannot be represented by the runtime. | `-1` |
| `unterminated` | No NUL occurs within the bound. | The supplied bound. |
| `utf8` | The bytes before NUL are not valid UTF-8. | The start of the invalid sequence, in bytes. |

Validation rejects overlong encodings, surrogates, out-of-range scalars and truncated sequences. A failing conversion produces no string and does not close or consume the resource. The existing owner remains responsible for exactly-once release on explicit close, scope exit, return, exception propagation and allocation failure. If an error is caught while the owner remains in scope, the resource remains open until closed or the scope exits. Exception storage and string allocation failures raise `OutOfMemoryException`. Native release retains its non-failing, non-reentrant contract.

For example, `native_capacity` must return the actual readable extent of the returned allocation.

```meo
module app;
import std.console { print };
import std.native as native;

extern "C" NativePtr native_result();
extern "C" void native_release(NativePtr v_pointer);
extern "C" c_size_t native_capacity(nativeresource v_resource);

void main() {
    unsafe {
        NativeResource s_result = new NativeResource(native_result(), native_release);
        if (s_result.isOpen()) {
            int64 v_bound = native_capacity(s_result).toInt64();
            try {
                string v_text = s_result.copyUtf8Z(v_bound);
                print(v_text);
            } catch (native.NativeStringError v_error) {
                print(v_error.v_reason);
                print(v_error.v_offset);
            }
        }
    }
}
```

Regression tests cover empty and multibyte strings, terminator boundaries, invalid UTF-8 and bounds, closed resources, independent result lifetime, source-file and package imports, exceptions and allocation failures. Native allocation/release accounting checks exactly-once release, including conversion and exception-storage failures; guarded-memory tests check bounded reads. These checks are regression evidence, not proof of safety against arbitrary native code.

### Borrowed native strings

`extern "C" cstring native_text();` declares a function returning exactly
C `const char *`; the supplied header must agree. The call requires `unsafe`
and produces an inherently nullable `NativeConstPtr` (`NULL` maps to `null`).
There is no automatic string copy or ownership transfer. The pointer is
non-owning: Meo does not retain or free the native storage, and the caller
must respect the provider's constness and lifetime rules.

Inside `unsafe`, `v_pointer.copyUtf8Z(v_maxBytes)` synchronously copies the
first NUL-terminated UTF-8 sequence into an independent Meo `string`. The
positive `int64` bound is the actual readable byte extent, including the NUL;
the first NUL must occur within it. The pointer and bytes must remain readable
and unchanged throughout the copy, but need not remain valid afterward. The
result remains valid independently. Invalid pointers, incorrect bounds or
concurrent mutation can crash or corrupt memory; the runtime cannot verify
the native contract. The operation neither retains nor frees the pointer.

`std.native.NativeStringError` reports `null` with offset `-1` for a null
pointer, `bound` with `-1` for a nonpositive or unrepresentable bound,
`unterminated` with the supplied bound when no NUL is found, and `utf8` with
the byte offset of the invalid sequence for malformed UTF-8. Null is checked
before the bound. A failed conversion produces no string; allocation and
exception-storage failures are fatal with normal cleanup. This does not change [owned native strings](#owned-native-strings).
`c_owned c_char` results can be wrapped in a `NativeResource` with a matching
release function; automatic conversion of an owned `char *` result to a Meo
string is not supported.

```meo
import std.console { print };
import std.native as native;
extern "C" cstring native_text();

void main() {
    unsafe {
        NativeConstPtr v_text = native_text();
        try {
            string v_copy = v_text.copyUtf8Z(64); // only if 64 bytes are readable
            print(v_copy);
        } catch (native.NativeStringError v_error) {
            print(v_error.v_reason);
        }
    }
}
```

### Synchronous scalar replies

A C provider may ask a named Meo handler for an immediate scalar answer
during one unsafe call. The two type arguments to `c_reply<Input, Output>`
specify the handler's positional input and return type. For example, this
predicate returns a Boolean for an integer input. The explicit symbol
mapping avoids the system socket function named `accept`.

```meo
extern "C" bool accept(int64 v_seed, c_reply<int64, bool> v_policy) as "scalar_accept";

bool positive(int64 v_input) {
    return v_input > 0;
}

bool permitted() {
    unsafe { return accept(42, positive); }
}
```

Each type may independently be `int8`, `int16`, `int32`, `int64`, `uint8`,
`uint16`, `uint32`, `uint64`, `float32`, `float64`, `bool` or `char4`.
All 144 pairs have exact C signatures. Nullable types, strings, C integer
aliases, pointers, resources, records and collections are excluded.

The marker can appear only as the second and last parameter of an ordinary
`extern "C"` declaration. Its input must match the first parameter by value.
Its output must match the provider result. An `atomic_safe` declaration is
invalid. The first argument evaluates once before entry. The second names
a visible, non-generic, top-level Meo function taking one positional input
and returning exactly the declared output. Locals, closures, callable
aliases, methods and external functions cannot supply this argument.

The compiler checks the entire direct helper graph. Handlers may use scalar
parameters and locals, scalar literals, checked integer arithmetic, ordinary
floating-point operations, comparisons, branches, direct scalar helper
calls, returns and throws of empty exceptions. Helpers take zero or more
scalar inputs and return a scalar. Recursion, loops, indirect calls, unsafe
or atomic blocks, shared state, managed captures, tasks, waits and other
operations outside this subset are rejected. Reply providers cannot be
entered from `finally`, including through helpers. The
[C ABI and cleanup rules](io-and-native.md#synchronous-callback-feasibility)
distinguish a successful `false` answer from a request to stop.

#### Synchronous integer replies

The existing declaration remains valid.

```meo
extern "C" int64 query(int64 v_seed, c_reply_int64 v_policy);
```

`c_reply_int64` and `c_reply<int64, int64>` select the same C signature,
runtime guard and handler checks. Existing packages need no migration.

### Ordered synchronous replies

Parenthesize one or more positional inputs when the provider chooses
their values. The provider can take zero or more seeds and returns an
independent scalar. Each expanded C prototype has at most 32 parameters,
including the function pointer, ticket, counts and output slots where
applicable. This allows 30 scalar seeds and 30 scalar inputs independently.
The unparenthesized forms retain their original constraints.

```meo
extern "C" int64 decide(int64 v_seed, c_reply<(int64, int64), bool> v_policy);

bool less(int64 v_a, int64 v_b) { return v_a < v_b; }

int64 checkOrder() {
    unsafe { return decide(2, less); }
}
```

The provider can compare the seed with a computed value, make another
comparison or stop. Only the provider arguments are expressions. Evaluate
each once in order before entering C. Pass a visible non-generic top-level
function or an enclosing `s_` callable local initialized directly by a
closure literal. Parameter types and order must match exactly. A scoped
closure can capture scalar, string and verified record copies or weak class
observations. The invoking task owns the closure for the entire call.
Indirect calls, recursion, suspension, unsafe handler code and entry
from `finally` remain invalid. The provider call requires `unsafe`.

| Marker slot | Handler binding | Permitted answer |
| --- | --- | --- |
| Any scalar from the scalar form above | Ordinary `v_` value | Scalar, approved record or copied string |
| Complete pointer-free `extern "C" struct` | Independent `v_` record, including nested records and checked fixed fields | Same choices as scalars |
| `copy string` | Owned UTF-8 string value, with local copies and comparisons | Use `copy string` to return text |
| `borrow bytes` (sole input) | `const NativeView s_bytes`, read only during dispatch | Scalar only |
| `copy List<T>` | Read-only `w_` snapshot of scalars, verified C records, strings or plain text records | Scalar or explicit collection output |
| `copy Map<K, V>`, `copy Set<K>` | Hashable scalar keys and scalar map values | Scalar or explicit collection output |
| `copy List<embed List<T>>` | One level of embedded scalar rows | Scalar or explicit collection output |
| `weak Item`, `copy List<weak Item>` | Existing weak observations via call-only IDs | Scalar or explicit collection output |

An ordered handler may use `for (int64 v_item in w_values)` on a direct
`copy List<int64>` input, and likewise for other primitive scalar elements.
The snapshot is private and read-only. Ordinary labels, `break`, `continue`,
return and throw retain their cleanup rules. Sequential loops are allowed.
Each site visits at most the admitted element count once per invocation.
The copy is paid once per input. A membership scan inside a loop can still
make work quadratic. Helpers must form an acyclic graph without loops.
Nested loops, iteration over captures or outputs, and other loop forms
are rejected. These bounds apply per dispatch, not to C provider behavior.

A borrowed view permits only `s_bytes.count()` and checked `s_bytes[i]`
reads. Never assign, pass on, capture or store the view. A failed range
check stops publication. See the [ABI](io-and-native.md#ordered-reply-abi).

Use count, checked indexing, lookup and membership where defined. The
usual `?.` and `??` rules apply. Input snapshots are read-only. Supply
`weak List<weak Item>` or `weak List<embed Item>` as a provider parameter
to authorize a list of observations. Expired entries disappear. Aliases
and the relative order of live entries are preserved.

A text record is a nonempty `record` with only non-null
`string` fields and no explicit constructor. In `copy List<Label>` the
bridge constructs a private value for each complete group of UTF-8 views.
The field order is declaration order. A handler may copy an element into
a local and compare its fields. A missing field, nullable field, nested
record, weak reference or owner is ineligible. This encoding is input-only.
See the [complete example](../../tests/fixtures/reply18_text/main.meo).

A collection answer adds a final `w_` parameter to a Boolean handler.
The bridge owns this initially empty list, map or set. Only its handler
may populate it by guarded addition or insertion. Returning `true`
requests publication. Returning `false` discards all staged changes.
The caller supplies separate writable storage. Flat scalar collections,
verified record lists and lists of individually authorized weak IDs are
eligible. Nested, string and embedded-object results need explicit
adapters. Construct fresh children under their destination owner.

```meo
extern "C" int64 collect(c_reply<(int64), copy List<int64>> limits(2048, 64) v_policy);

bool fill(int64 v_n, List<int64> w_out) {
    w_out?.add(v_n);
    return true;
}
```

A guarded call on a single weak class observation may invoke an exactly
resolved nonvirtual method with scalar arguments and scalar or void
result. The compiler verifies the method and its direct helpers. Only
scalar writes through the method's own `this` can be staged. Aliases
read the staged value immediately. Publish it after the handler and
answer checks and final cancellation checkpoint succeed. A later callback
is a separate transaction. Direct weak assignment and shared static
mutation remain invalid.

```meo
class Item { int64 v_number; }
extern "C" int64 consult(weak Item w_source, c_reply<(weak Item), int64> v_read);
int64 number(Item w_item) { return w_item?.v_number ?? -1; }
```

Pass a matching existing local owner or weak local. Observe an embedded
child through a weak local. An expired observer reads as null. An unknown
ID stops dispatch before any field read. See the [C layouts and ownership
rules](io-and-native.md#ordered-reply-abi) and the [working examples](../../tests/fixtures/reply17/main.meo).

### Retained native callbacks

Desktop executables can register a named `void(int64)` Meo function for
notifications from C. The native thread posts a copied integer, not a call
into Meo. Each `dispatchAsync()` consumes **one** notification on the owning
task. There is no background Meo handler.

```meo
import std.console { print };
extern "C" NativePtr subscribe(c_callback_int64 v_post, NativePtr v_context, c_callback_done v_done);
extern "C" void unsubscribe(NativePtr v_handle);

void onValue(int64 v_value) {
    print(v_value);
}

void main() {
    unsafe {
        NativeCallback s_events = new NativeCallback(subscribe, unsubscribe, onValue);
        if (s_events.isOpen()) {
            s_events.dispatchAsync();
            s_events.close();
        } else {
            print("registration failed");
        }
    }
}
```

The matching C header must declare the following signatures (names may vary):

```c
#include <stdint.h>
void *subscribe(int (*post)(void *context, int64_t value),
                void *context, void (*done)(void *context));
void unsubscribe(void *handle);
```

`NativeCallback` is a strong local, not a copyable function pointer. Construct
it in `unsafe` with the start and stop declarations and either a named
Meo handler or an enclosing strong local initialized with a
`void Function(int64)` closure. Only the Meo owner borrows this local.
The registration never receives the environment. Close disconnects the
handler before stop. The native queue remains valid until acknowledgement.
See the [two-subscription example](../../tests/fixtures/events162/api.meo).
The external-only types `c_callback_int64` and `c_callback_done` describe
the adapter and acknowledgment, not general-purpose C function pointers.
Use a native shim for other provider signatures.

- If shared request or queue capacity is exhausted, construction leaves a closed callback and skips the native start call.
- Start may post immediately. Return a non-null native handle for success.
  A null result means failure: all calls must have returned, no pointers
  may be retained, and neither stop nor `done` will run. The owner is closed.
- `post(context, value)` may run on any thread. It returns `0` for queued,
  `1` for full (four pending values), or `2` for closed. A full queue does
  not overwrite earlier values. Acceptance does not guarantee delivery.
- `dispatchAsync()` waits if needed, calls the handler and returns `true`
  on normal completion. It returns `false` when closed. The handler may
  suspend or throw; errors propagate to the dispatch caller, never to C.
  A thrown notification is consumed. Dispatch is not allowed in `finally`.
- `close()` is idempotent. Owner cleanup also closes delivery and discards
  pending values. Stop receives the native handle and must request
  unregistration without blocking the scheduler. Call `done(context)`
  **exactly once** after all posts have returned and future calls are
  impossible. This can happen inside stop or later on another thread.
  Do not touch the context afterward. Shutdown waits for acknowledgment.

See the [Meo fixture](../../tests/fixtures/callback_int64.meo) and
[C provider](../../tests/fixtures/callback_int64_provider.c) for a working pair.

### Native calls and build inputs

To permit a native function inside an [atomic block](concurrency.md#using-atomic-blocks),
put `atomic_safe` immediately after `extern "C"`, as in
`extern "C" atomic_safe int64 atomic_increment(int64 v_value);`.
This is an unsafe promise by the declaration author. Calls still require
an `unsafe` block, and the usual C header and signature checks apply.

```meo
import std.console { print };
extern "C" int64 native_read(nativebuffer v_data, int64 v_length);
extern "C" int64 native_write(const nativebuffer v_data, int64 v_length);
void main() {
    NativeBuffer s_data = new NativeBuffer(1024);
    unsafe { print(native_read(s_data, s_data.count())); }
    print(s_data[0]);
    unsafe { print(native_write(s_data, s_data.count())); }
}
```

```meo
extern "C" NativePtr native_open(cstring v_name);
extern "C" void native_close(NativePtr v_handle);

void main() {
    unsafe {
        NativePtr v_handle = native_open("example");
        if (v_handle != null) { native_close(v_handle); }
    }
}
```

This example releases the native handle explicitly; `NativePtr` does not provide automatic or exception-safe resource cleanup.

An `unsafe` block is a normal lexical block for scope, control flow and cleanup. It permits these external calls but does not disable Meo ownership rules or runtime checks. An enclosing unsafe block does not make a separately executed closure body unsafe. C can still crash, corrupt memory or block; a header cannot prove a binary matches its declaration.

Source-file builds accept repeatable `--c-header` and `--native-lib`
for precompiled providers. Each linked function needs a matching header
declaration and exactly one provider. A macro or static inline function
cannot supply an external link symbol. The compiler does not automatically
generate bindings.

Packages can also provide `source` or ordered `sources` for inline C,
`units` for [independent C compilation](native-packages.md#independent-c-units-and-embedded-providers)
and [validation headers](native-packages.md#source-only-validation-headers)
without a library. To combine inline C and precompiled providers, declare
[linked symbols](native-packages.md#r1-mixed-native-providers). These
are package inputs, separate from the raw CLI options.

For example, `meo --c-header api.h --native-lib api.dll app.meo` links an executable against a supplied DLL. Users deploy DLLs separately under the supplied filename; the compiler does not copy them. A static library is linked into the executable. `meo --emit-c --c-header api.h app.meo` validates the declarations and compiles the generated C without linking before emitting it; it does not require native libraries. If `--native-lib` is supplied with `--emit-c`, the explicitly listed libraries must provide each external function exactly once.

Desktop package manifests may configure precompiled native inputs:

```toml
[native]
headers = ["native/api.h"]
libraries = ["native/api.a"]
```

Both fields are optional ordered arrays of nonempty file paths. Each path is relative to the declaring package and, after resolving symbolic links, must name a file inside that package. Absolute paths, missing files and paths escaping the package are errors. Application and standalone library builds collect selected inputs from reachable providers and their transitive native dependencies. Packages are ordered deterministically with each dependent before its dependencies, including shared dependencies; entries retain their manifest order within a package. Repeated paths are used once. All collected headers and libraries participate in the same declaration and provider checks as source-file builds. Package-native configuration and local file contents are not pinned by the current local graph lockfile. Native shared providers are not copied into library bundles; consumers must deploy them separately using their platform's loader rules.

The Windows Clang backend reads x64 DLL exports and indexed x64 COFF archives without loading the libraries. Forwarded DLL exports and other archive formats are not yet supported. DLL export tables do not encode C signatures; inspection checks that an export is in an executable section but cannot prove it is callable or matches the header. Header validation treats Clang warnings as errors and supports Unicode header paths.

On Windows, executable builds stage and lock the library bytes before validation and link those same snapshots, without loading the DLLs. Explicit providers take priority over same-named implicit CRT symbols, and the linked executable's imports are checked against the selected providers. Names defined by the compiler's startup or runtime are rejected because overriding them would make startup or generated code unsafe. Repeated paths and hard links to the same library count once. Distinct DLLs with the same filename are rejected because Windows cannot distinguish their deployment names. DLL filenames must have an extension and be representable in the active Windows code page; Unicode parent directories are supported. Libraries are passed in the supplied order, so static-library dependencies must be ordered accordingly. Failed builds preserve any existing executable.

Standalone library builds use the same staged inputs and provider checks. Their
export tables expose only the generated C interface, not symbols contributed by
static providers. A shared provider cannot have the same loader name as the
output library. A failed build leaves previously published bundles unchanged.

On Linux, shared-object inspection uses the dynamic symbol and hash tables and accepts default symbol versions and indirect-function resolvers. It cannot prove the binary function's signature. Source and local package builds link sealed snapshots. For archive providers, they verify that each called function resolves to the inspected provider, including when startup or runtime code defines the same name. Shared providers follow the normal ELF dynamic-loader rules: search paths, interposition, and `LD_PRELOAD` can change the runtime library or function. Sealing protects the build, not the deployed library. Deploy shared objects under their SONAME, or their input basename when no SONAME is present; distinct shared inputs with the same dependency name are rejected. Provider mismatches for archives and unsupported ELF relocation formats, including RELR, fail the build; existing outputs are preserved. Standalone libraries require position-independent static providers and a backend supporting symbolic shared linking; references to definitions inside the resulting library bind locally rather than being interposed. Linux linking requires `memfd_create` sealing, `/proc/self/fd`, and a C backend supporting relocatable links and assembler input. Clang and GCC have been exercised for executables on x86-64 Ubuntu WSL2; provider-linked standalone libraries have been exercised with GCC and Clang.

On experimental macOS source-file and application package builds, native libraries must be compatible
host-architecture dylibs, including standard universal binaries, but not
archives or fat-64 containers. Source builds use `--native-lib` and `--c-header`;
packages use their manifests. Headers and
exports are validated without loading the dylibs; re-exports are rejected.
Executable builds use Clang and validated deferred bindings; this does not
pin the dylib loaded at runtime. Deploy dylibs separately under their install
names. Imported struct-by-value calls use the limited contract above.

Windows with the bundled Clang/LLD toolchain is the primary supported target.
Linux and macOS use Clang/LLVM production backends, with platform validation
continuing. Other targets, including iOS, require their own toolchains and ABI
validation. Broader native linking, platform and asynchronous rules remain as
described in the FFI design.

## Enums and switch

Enums use fixed-width backing storage. The backing type is optional and defaults to `int32`; members may have explicit integer values, and automatic values continue from the preceding member.

```meo
import std.console { print };
enum Status : uint8 {
    Ready = 5,
    Busy,
    Done
}

void main() {
    Status v_status;
    print(v_status == Status.Ready);
    print(Status.count);
    print(Status.Ready.name());
    for (Status v_member in Status) {
        print(v_member.name());
    }
}
```

The first declared member is the default value. Nullable enums use `Status?`. `Status.fromInt64(value)` validates and returns an enum or raises `EnumConversionError`; `Status.tryFromInt64(value)` returns a nullable enum. `value.toInt64()` and `value.name()` provide conversions and name lookup. Enum members are stored in immutable static metadata; iteration follows declaration order and does not allocate.

### Flags

Flags are distinct value types representing combinations of declared bits:

```meo
flags Permission : uint32 {
    Read,
    Write,
    Execute = 8
}

Permission v_access = Permission.Read | Permission.Write;
print(v_access.has(Permission.Read));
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

Nullable flags, value copying, record and class fields, lists, maps and sets follow existing enum value rules. Declared members can be iterated in declaration order; `count` counts only those members. `name()` is not supported on flags combinations. A flags switch requires a `default`, because combinations are not limited to individual members.

A type pattern uses the same compatibility rule as `is`. Two concrete
classes must be related by inheritance. When either side is an interface,
the dynamic object must satisfy the target at runtime. This includes
inherited implementations. An expired reference can match `null` and
cannot match a type pattern. A successful binding is weak. Duplicate
constant labels are compared at subject precision, so `0` and `-0` overlap.

Switch statements and expressions use these forms:

```meo
switch (v_status) {
    case Status.Ready: print("ready");
    case Status.Busy: print("busy");
    case Status.Done: print("done");
}

string v_label = switch (v_status) {
    case Status.Ready => "ready",
    case Status.Busy => "busy",
    case Status.Done => "done"
};
```

Switch patterns match constant values, including enum members, null and runtime class types.

```meo
switch (w_animal) {
    case is Dog w_dog: print(w_dog?.v_name);
    case null: print("expired");
    default: print("other");
}
```

A match on a local or parameter can narrow the subject itself. For example,
after this switch the only continuing path has a present value.

```meo
int64 checked(int64? v_n) {
    switch (v_n) { case null: return 0; }
    return v_n;
}
```

In a `case is Dog w_dog` arm, a direct weak subject also has the Dog
view. Both references can expire. Assigning the subject removes its
proof. Repeated field reads and function calls receive no such refinement.
Value patterns accept literals (including negative numbers), enum
members and `null`. Calls, variable reads and strings with substitutions
cannot serve as case labels. Numeric labels that represent the same
value at the subject's precision are duplicates. For example, `-1` and
`-2` are distinct, while `0` and `-0` match the same value.
See the [indexed iterator and switch example](../../tests/fixtures/indexed_iteration_switch.meo).

A switch on `bool?` needs a null arm or a default in addition to both
Boolean cases to cover every value. A statement may leave a path unmatched.
These rules apply at every nesting depth.

Object pattern bindings use `w_` and remain weak. Read fields explicitly through a live object.

## Unsupported syntax

| Unsupported form | Supported alternative |
|---|---|
| Arithmetic compound assignment, postfix increment, chained assignments and assignments inside expressions | Write separate statements such as `v_n = v_n + 1;`. Nullable destinations also support `??=`. |
| Ternary `?:` | Use an `if` statement or an exhaustive switch expression. |
| C-style `for` and `do`/`while` | Use `for ... in` for iteration or `while` for a condition. |
| Default or variadic parameters and overloads distinguished only by type | Supply all arguments. Top-level functions, class methods and class constructors may [overload by arity](#function-overloads-and-named-parameters). |
| Ordinary struct declarations and positional patterns | Use [classes and explicit field access](#migrating-struct-behavior). |
| Multiple keys in one index operation | Pass one key per index operation. |
| Switch guards and collection patterns | Test conditions or inspect collection elements in ordinary control flow. |

Bit shifts such as `<<` are also unsupported. See the [operator table](#operators)
for the complete set of expression operators.

## Still to specify

- The complete keyword list is deferred.
- Remaining package manifest details, discovery and collision diagnostics, host-filesystem validation, build diagnostics and version-range semantics. Remote registries, remote dependency solving and publishing are deferred from the initial local-only milestone.
- Exact comment nesting and documentation rules.
- Layout queries.

## Generic functions

Callable signature aliases can declare constrained type parameters:

```meo
alias Transform<T : value> = T Function(T);

class Labels {
    static string apply(Transform<string> v_transform, string v_input) {
        return v_transform(v_input) ?? "unavailable";
    }
}
```

Each specialization is a concrete callable type; `Transform<string>` is distinct from `Transform<int64>`. Generic alias parameters support the same constraints as generic functions. Aliases can be used in functions, static and instance methods, callable fields and local variables, and imported through modules. A generic function can infer type arguments from a typed generic callable argument, the signature of a function or bound method, or typed lambda parameters. A single direct return expression can also supply result evidence. Callable ownership and capture rules remain unchanged: strong closure owners are local or embedded, while copied callable handles do not extend their lifetime. This does not make an individual closure polymorphic. See [52_callbacks](../../examples/52_callbacks/main.meo).

Captured bindings are read-only in closures, tasks and isolates. To change
a snapshot, initialize a fresh local from it. A captured weak handle can
still be used to call methods on its live target. Meo rejects a returned
handle known to depend on a local closure owner or local method receiver.
See [callable ownership](functions-and-closures.md#callable-ownership).

Closures may be nested. Values referenced only by an inner closure are carried through the enclosing closures as needed: each closure snapshots its values when it is created, while captured weak references remain weak. An inner closure cannot capture an outer strong owner or embedded object, even indirectly. To reference an outer closure, [copy its callable handle](functions-and-closures.md#callable-ownership) into a `w_` or `v_` binding before capture. A catch binding cannot be captured. Copy eligible fields first. An embedded inner closure may outlive the invocation that created it; a copied callable handle, including one in a static field, does not keep its owner alive.

Instance methods can be used as callable values with an expected matching signature: `Transform<string> v_format = s_menu.format;` or `w_menu?.format` for a weak receiver. The bound receiver is always weak, even when created from a strong local. The callable can be copied, stored, passed, or returned without extending the receiver's lifetime. Calls through it return null if the receiver is null or expired; void calls are skipped. An ordinary call evaluates arguments before checking availability. An explicit `?.(...)` checks availability both before argument evaluation and before dispatch. Virtual and interface methods dispatch normally. Generic methods can be specialized from the expected callable signature or with explicit type arguments, such as `s_menu.identity<string>`. See [52_callbacks](../../examples/52_callbacks/main.meo).

```meo
import std.console { print };
T identity<T : value>(T v_input) {
    T v_copy = v_input;
    return v_copy;
}

void main() {
    print(identity<int64>(42));
    print(identity("Bình"));
}
```

- A top-level generic function declares one or more type parameters, each with a constraint such as `T : value`. A call can omit the type arguments, as in `identity("Bình")`, or supply the full list explicitly, as in `identity<string>("Bình")`. For an explicit call, place `<` immediately after the function name.
- A nested pattern such as `Pair<T>` can infer `T` from a `Pair<int64>` argument or an expected `Pair<int64>` result. Matching recurses through specializations of the same declaration, including its module.
- Inference matches positional and named arguments to their parameter types. A typed argument provides its value type. An expected result type can fill an unresolved parameter, as in `string v_text = default_value();` for a function returning `T`. Numeric literals use a type already determined by the call when possible and otherwise default to `int64` or `float64`. A bare `null` needs another source of type information. Missing or conflicting inference produces a compiler error.
- Nested calls share type information before literal defaults are chosen. Given `T echo<T : value>(T v_input)`, `int8 v_n = echo(echo(3));` uses the same specialization as `echo<int8>(echo<int8>(3))`. Numeric arithmetic and switch arms made entirely of numeric literals also accept a contextual width. A fractional literal selects `float64` when a slot has no stronger evidence.
- A nullable result context can lift an integer or numeric result into nullable storage. The type argument itself still satisfies the numeric constraint. The left operand of `??` receives a nullable context. Inference preserves the declared ownership of each argument and never converts an owner into a copyable value.
- A `value` type argument can be a supported primitive, string, nullable value, enum, flags type or callable alias. Value parameters use `v_` or `_v_`. A generic function may also return `void`.
- `Sender<T>` and `Receiver<T>` satisfy `value`, `unmanaged` and `hashable` in explicit and inferred calls. A token preserves its direction and generation. Copying it leaves channel ownership unchanged.
- A parameter such as `Sender<T> v_tx` infers the message type from a sender, including inside `List<Sender<T>>`. Receivers preserve their own direction. A sender's message type supplies the expected argument type to `send` and `trySend`. Endpoint tokens cannot themselves be sent as messages, even inside a collection in a record.
- Collection inference matches each nested ownership qualifier. For example, `Map<string, embed List<T>>` can infer `T` from `Map<string, embed List<int64>>`. A map of weak lists cannot substitute for a map of embedded lists.
- A complete C record may be a generic value argument when its by-value fields contain no native pointers. The restriction follows nested records and nullable payloads, including borrowed `cstring` fields. It does not change the record layout or direct C calls.
- Function and method parameters can also use `unmanaged`, `numeric`, or `integer`. `unmanaged` accepts supported numeric and boolean values, `char4`, enums, and their nullable forms; it rejects strings and objects. The implemented `numeric` constraint accepts all signed and unsigned integer widths plus `float32` and `float64`; `integer` accepts all signed and unsigned integer widths. Neither constraint includes `bool` or `char4`. Nullable type arguments do not satisfy `numeric` or `integer`; a parameter of type `T?` may nevertheless use an underlying non-nullable `T` satisfying the constraint.
- `T : hashable` accepts exactly the supported `Map` key and `Set` element value types, including nullable hashable values. This includes all fixed-width integer types and `char4`; it rejects floating-point types (including nullable floats), callable values and objects. Functions, methods, classes and interfaces can use `hashable` directly or combine it with `unmanaged`, for example `T : unmanaged & hashable`.
- A function, method, class, or interface type parameter may name a class or interface constraint, such as `T : Base` or `T : Reader<int64>`. A class bound accepts that class or a subclass. An interface bound accepts that interface or a class implementing it directly or through a base class. Generic interface and base specializations are invariant. A constraint can refer to other type parameters, as in `T : Reader<U>`. Type names follow the declaration's module visibility rules.
- `T : message` accepts value arguments eligible for channel snapshots, including strings and eligible nullable and nested records. The recursive check excludes object references, callable handles, endpoints and C records. Numeric types satisfy `message`. Isolate results follow separate rules. This constraint gives no new ownership rights.
- Join constraints on one parameter with `&`, for example `T : Base & Reader` or `T : numeric & integer`. The argument must satisfy every constraint. Object constraints, including named classes and interfaces, cannot be combined with value constraints. Classes and interfaces can mix value and object constraints on separate parameters.
- A named constraint restricts the class type, not ownership. Function parameters still use weak references, and generic class fields use the usual weak or embedded rules. An interface type satisfies `object` and its own named bound. Its instances are weak views. A specialization requiring embedded interface storage is invalid.
- Generic functions follow the existing module visibility and import rules. One generic declaration per name per module is supported. For a call without explicit type arguments, an ordinary function of the same name and arity takes precedence under the current overload rules.
- The compiler checks the body for each used type tuple and emits one concrete C function per tuple. Recursive calls reuse an existing specialization with the same arguments. The compiler allows 1,024 distinct specializations per build in each of three groups. Functions and methods share one group, classes and interfaces share another, and callable aliases use the third. A repeated use of an existing specialization is valid at the limit. A new tuple beyond the limit produces a diagnostic with the request site and up to eight preceding specializations when available. These compiler budgets do not limit runtime calls.
- Explicit and inferred calls share the same specialization for the same type tuple. It uses normal value copying and scope cleanup, including cleanup of live string values in both caller and callee when an allocation fails.
- Partial type-argument lists and other function constraints are future milestones.

### Generic methods

Classes, including generic classes, can declare generic methods with the
same constraints, explicit arguments, inference and specialization rules
as generic functions. Class methods may also be `static`.

```meo
import std.console { print };
class Report {
    string line<T : value>(string v_label, T v_value) {
        return `${v_label}: ${v_value}`;
    }
}

void main() {
    Report s_report = new Report();
    print(s_report.line("Quantity", 3));
    print(s_report.line<bool>("Paid", true));
}
```

On a generic type, the owner type arguments are fixed by the receiver and the method's own arguments are explicit or inferred independently. Static calls use `GenericClass<Concrete>.method<T>(...)`. A method type parameter cannot reuse an enclosing type parameter's name. Class instance methods use a weak receiver. Generic method calls use the existing value and weak-reference cleanup rules, including exception and allocation-failure cleanup. Generic instance methods support `virtual`, `abstract` and `override`. Each override must preserve the base signature, maintain or widen visibility and accept every type tuple allowed by the base. Dispatch selects the implementation on the actual receiver for the requested tuple. Static methods remain nonvirtual. Generic enum methods are unsupported.

### Generic interfaces

```meo
import std.console { print };
interface Reader<T : value> { T read(); }
class Counter implements Reader<int64> {
    int64 read() { return 42; }
}

void main() {
    Counter s_counter = new Counter();
    Reader<int64> w_reader = s_counter;
    print(w_reader?.read());
}
```

Generic interfaces accept one or more parameters with any value or object constraint, including named class and interface bounds. Each explicitly supplied type tuple defines a distinct, invariant interface type; `Reader<int64>` and `Reader<string>` are not interchangeable. An object-constrained parameter can be used as a weak method parameter under the usual object rules. Ordinary and generic classes can implement a concrete interface specialization, including one formed from the generic class's own type parameters. Implementations must match the substituted signature and follow the same visibility and dispatch rules as non-generic interfaces.

Interfaces, including generic interfaces, can declare generic methods:

```meo
interface Converter { T convert<T : integer>(T v_value); }
class Example implements Converter {
    T convert<T : numeric>(T v_value) { return v_value; }
}
```

An implementation must be public and match the type-parameter count and the substituted parameter and result types, including ownership, nullability, and named parameter labels. Its constraints may be broader: `numeric` accepts every argument permitted by `integer`. The compiler proves supported built-in and named-bound relationships, including dependent bounds and generic inheritance; it reports an error when it cannot prove the relationship. Calls through interface views use explicit or inferred method type arguments and dispatch to the corresponding concrete specialization.

Interface views remain weak and share the object's weak control block. They may also be stored in weak lists or maps; they never own or extend the lifetime of the target. Inference can follow an implemented generic interface through the static class and its base classes. When several specializations are visible, inference checks fixed arguments, repeated parameters and evidence from other arguments or the expected result. It retries unresolved views after another view supplies a binding. If more than one specialization still fits, supply explicit type arguments. A cast uses the exact runtime specialization.

For example, given a class that implements both `Tag<int64, string>` and `Tag<string, int64>`, a parameter `Tag<int64, T> w_view` infers `T = string`. A parameter `Tag<K, V> w_view` alone leaves two choices. A second parameter `K v_key` supplied with a string selects the second view. The order of interface declarations does not decide the result.

### Weak parameters constrained by object

```meo
import std.console { print };
class Note {}

bool expired<T : object>(T w_item) {
    return w_item == null;
}

void main() {
    Note w_saved;
    {
        Note s_note = new Note();
        w_saved = s_note;
        print(expired(w_saved)); // false
    }
    print(expired(w_saved));     // true
    print(expired<Note>(null));  // true
}
```

- A class or interface argument supplies the static reference type for `T`. The parameter uses `w_` or `_w_` to specify weak ownership. A `T : object` type parameter can appear as a weak parameter or be forwarded to another generic call.
- Generic functions and methods can also take a named weak parameter such as `Note w_note`, `Box<T> w_box` or `Reader<T> w_reader`. After substitution the ordinary weak argument rules apply. A matching weak class or interface view can supply nested arguments. The nested arguments remain invariant.
- Inference uses the static class of the argument, including an expired weak reference. A bare `null` supplies no class. A matching weak result destination can determine a missing class argument. Supply it explicitly when neither inputs nor the destination determine it. Conflicting inferred classes produce a compile-time error. Explicit calls can use the ordinary weak upcast rules.
- Use a weak observation of an owner as the argument. A direct `s_` argument is rejected. The call uses the ordinary weak-reference lifetime rules, so it releases its temporary handles on return or runtime failure and cannot extend the object's lifetime. Access through `?.` skips expired targets.
- Function signatures support class type arguments in weak parameters and weak returns. Embedded or strong parameters and ownership returns are outside the supported syntax.

A collection, native resource, buffer, view, native callback, I/O handle,
task, isolate or channel owner cannot itself be a generic type argument.
A concrete weak parameter may still refer to a supported owner type.
For example, `List<T> w_items` infers the element type without copying
the list owner. A channel endpoint is a non-owning token. See the
[type capability table](type-capabilities.md#generic-eligibility).

## Generic callable references

```meo
import std.console { print };
alias Transform<T : value> = T Function(T);
T echo<T : value>(T v_input) { return v_input; }
class Worker {
    T pass<T : value>(T v_input) { return v_input; }
}
void main() {
    Transform<string> v_free = echo;
    Transform<string> v_explicit = echo<string>;
    Transform<string> v_bound;
    {
        Worker s_worker = new Worker();
        v_bound = s_worker.pass;
        print(v_bound("live") ?? "missing");
    }
    print(v_bound("after") ?? "expired");
}
```

The expected alias supplies the concrete parameter and result types. Free
functions, imported functions and static methods need no receiver. A bound
method stores a weak receiver and preserves interface dispatch. In this
example the second call produces `"expired"` after the worker leaves scope.

Ordinary functions take precedence by arity, including when referenced as
values. A mismatch with that overload is an error. Supply an explicit tuple
to select a generic declaration of the same name. Named parameters cannot
be represented by a positional alias. When neither the callable signature
nor other arguments determine a type parameter, provide explicit arguments.
Lambda parameter types remain explicit. A lambda with multiple statements
needs independent evidence for any unresolved result type.

## Generic classes with embedded and weak fields

```meo
import std.console { print };
class Note {
    int64 v_value;
    constructor(int64 v_value) { this.v_value = v_value; }
}

class Owner<T : object> {
    T e_item;

    constructor(int64 v_value) {
        this.e_item = new T(v_value);
    }
}

void main() {
    Note w_note;
    {
        Owner<Note> s_owner = new Owner<Note>(42);
        w_note = s_owner.e_item;
        print(w_note?.v_value ?? -1);
    }
    print(w_note == null);
}
```

- A class can combine value and object parameters, as in `class Store<T : value, U : object> { T v_item; U w_view; U e_child; }`. Each specialization has independent static storage. Declare every class type argument explicitly. A matching constructor can reuse the declared arguments, as in `Store<string, Note> s_store = new Store();`. The same rule applies to static owners and embedded fields. A constructor for another class or module cannot inherit this tuple. A fully specialized generic class can serve as a class argument, as in `Owner<Owner<Note>>`.
- Use `e_` or `_e_` for an embedded child of an object parameter. Initialize the field with `new T(...)` under the ordinary embedded-field rules. The compiler checks the constructor arguments against the concrete class.
- The compiler emits one concrete class per type tuple. Each instance owns its embedded children. Destroying the owner destroys those children and expires weak observers. If a constructor fails, unwinding releases the child being constructed, any children already attached to the owner, and the owner itself.
- Generic classes currently support constructors, abstract and ordinary methods, interface implementations, inheritance from class specializations, and module imports.

### Weak fields

```meo
class Observer<T : object> {
    T w_item;
}
```

- `T w_item` and `T _w_item` specialize to weak fields of the supplied class. A newly created weak field defaults to `null`. Assign a compatible reference or `null` using the ordinary weak assignment rules.
- When the target is destroyed, the field reads as `null` and `?.` skips access. Replacing or clearing the field releases its previous weak handle. Destroying the observer, including unwinding a failed constructor, releases its handles without destroying any live target.
- One specialization can use both `T e_item` and `T w_alias`. The embedded field owns its child, and the weak field can observe that child.

## Generic structs

Use a [generic class](#generic-classes-with-embedded-and-weak-fields) with
explicit ownership for aggregate state. An unused generic struct fails at
its declaration. Type parameters constrained to values still work with
scalars, strings and eligible built-in or declared values. See
[generic class copying](../../examples/47_generic_structs/main.meo).
