# Keywords, operators and symbols

> **Status:** current · **Authority:** navigation · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Remove the value suffix `T?`. Keep `as?`, `?.`, `?.[`, `?.(`, `??` and weak `??=`. Keep native pointer annotations. The earlier examples below describe the Phase 47 baseline.

Search for the literal spelling. This includes contextual words and lexer
spellings. Follow each link for where the form is legal. For a method
name use the [collection index](collections.md#built-in-method-index).


## Declarations and control flow

- `module` `import` `builtin` — [Module names and imports](modules.md)
- `public` `protected` `class` `constructor` `extends` `new` `override` `virtual` `this` `super` — [Construction, visibility and dispatch](classes.md)
- `abstract` `interface` `implements` `is` `as` `as?` — [Contracts, type tests and narrowing](interfaces.md)
- `static` — [Shared properties and methods](static.md)
- `copy` `noncopyable` — [Exact class copies](../memory/copying.md)
- `value` `object` — [Generic bounds](generics.md)
- `record` — [Channel messages](records.md)
- `alias` `Function` — [Callable types and braced bodies](closures.md)
- `=>` — [Switch expression arms](control-flow.md)
- `required` `return` `void` — [Parameters and results](functions.md)
- `final` — [Immutable value bindings](variables.md#final-values)
- `break` `case` `continue` `default` `else` `for` `if` `switch` `while` — [Branches and loops](control-flow.md)
- `in` `iterable` `iterates` `indexed` — [Traversal and indexing](iteration.md)
- `catch` `exception` `finally` `rethrow` `throw` `try` — [Failure and cleanup](exceptions.md)

## Values and punctuation

- `own` `weak` `embed` — [Ownership and observation](../memory/ownership.md)
- `List` `Map` `Set` — [Element roles and collection methods](collections.md#built-in-method-index)
- `bool` `true` `false` `enum` `flags` `none` `all` `char4` `float32` `float64` `int8` `int16` `int32` `int64` `uint8` `uint16` `uint32` `uint64` — [Scalar types, flags and constants](types.md)
- `string` — [Text and interpolation](strings.md)
- `?` `null` `??` `??=` `?.` `?.[` `?.(` — [Optional values, fallback and guarded access](nullable.md)
- `&` — [Explicit weak projection](variables.md) in prefix position and [bitwise AND](operators.md) between operands
- `<<` `>>` `==` `!=` `<=` `>=` `<` `>` `+` `-` `*` `/` `%` `&&` `||` `!` `^` `~` `=` `|` — [Shifts, masks, comparison, arithmetic, logic, flags and assignment](operators.md)
- `{` `}` `(` `)` `,` `;` `:` — [Blocks, grouping, separators and terminators](lexical.md)
- `[` `]` — [Subscripts](iteration.md#indexing-syntax)
- `.` — [Member access and calls](functions.md)

## Concurrency and C

- `atomic` `atomic_safe` — [Restricted calls](../concurrency/atomic.md)
- `Task` `await` — [Local tasks and waiting](../concurrency/tasks.md)
- `async` — [Provider operations](../concurrency/async.md)
- `Isolate` `isolate` — [Independent workers](../concurrency/isolates.md)
- `Channel` `Sender` `Receiver` `ReceiveResult` — [Messages and guarded receipt](../concurrency/channels.md)
- `extern` `unsafe` — [Foreign declarations and unsafe calls](../interop/c-import.md)
- `export` `struct` — [C layouts only, ordinary structs are unsupported](../interop/c-export.md)
- `const` `c_in` `c_inout` `c_ptr` `c_owned` `c_borrow` `cstring` — [Native types and pointer parameters](../interop/native-types.md)
- `c_char` `c_signed_char` `c_unsigned_char` `c_short` `c_unsigned_short` `c_int` `c_unsigned_int` `c_long` `c_unsigned_long` `c_long_long` `c_unsigned_long_long` — [C integer widths](../interop/native-types.md)
- `c_intmax_t` `c_uintmax_t` `c_size_t` `c_ptrdiff_t` `c_intptr_t` `c_uintptr_t` — [C size and address types](../interop/native-types.md)
- `nativebuffer` `c_out` — [Buffers and scoped access](../interop/native-views.md)
- `c_array` `c_array_inout` `c_array_out` — [Export arrays](../interop/c-export.md)
- `c_callback_done` `c_callback_int64` `c_reply` `c_reply_int64` `borrow` `limits` — [Callback protocol](../interop/callbacks.md)
- `c_owned_out` `c_owned_out_if_true` `c_owned_out_if_false` `c_owned_out_if_zero` `c_owned_out_if_nonzero` `c_owned_out_if_eq` `c_owned_out_if_ne` `c_owned_out_if_null` `c_owned_out_if_nonnull` — [Output slots](../interop/native-results.md#owned-native-output-slots)
- `dependsOn` `c_release_if_nonzero` `nativeresource` `transfer` — [Handle ownership](../interop/native-resources.md)
- `c_take_always` `c_take_if_true` `c_take_if_false` `c_take_if_zero` `c_take_if_nonzero` `c_take_if_eq` `c_take_if_ne` `c_take_if_null` `c_take_if_nonnull` — [Consumption by raw return](../interop/native-results.md#conditional-native-ownership-transfer-pilot)

Angle brackets also enclose [generic arguments](generics.md).
The dot also selects [static members](static.md). For `?.` on a weak
receiver see [optional calls](functions.md#borrowing-an-object).
See also [imported C structs](../interop/c-import.md).

---

[Language reference](README.md) · [Documentation index](../README.md)
