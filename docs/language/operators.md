# Operators and evaluation order

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Resolve a skipped value before applying other operators. Write `(p?.age ?? 0) + 1`. Keep prefix projection and binary AND distinct. The earlier examples below describe the Phase 47 baseline.

## Operators

All eight fixed-width integers support bitwise AND `&`, OR `|`, XOR `^` and
complement `~`. Typed mask operands must have the same integer type.
Complement flips every bit within that width. [Flags](types.md) retain
their declared-bit mask. Prefix `&` remains weak projection.

Contiguous `<<` and `>>` shift integers only. The left operand determines
the result type and width. Left shift discards outgoing bits and fills
with zeros. Right shift copies the sign bit for signed types and fills
with zeros otherwise. For a uint32 color, `(color >> 8) & 0xFF` extracts
the green byte from RGB. There is no `>>>`, `<<=` or `>>=`.

The count may have any integer type and must be nonnegative and less
than the left width. Invalid constant counts fail compilation even in
skipped branches. Dynamic counts fault with cleanup only when executed.
For example, shifting a uint8 by 8 is invalid. Counts never wrap.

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
| Prefix `-`, `!`, `~`, `&`, `await`, `transfer` | Right to left |
| `*`, `/`, `%` | Left to right |
| `+`, `-` | Left to right |
| `<<`, `>>` | Left to right |
| `<`, `<=`, `>`, `>=`, `is`, `as`, `as?` | Left to right |
| `==`, `!=` | Left to right |
| `&` | Left to right |
| `^` | Left to right |
| `\|` | Left to right |
| `&&` | Left to right |
| `\|\|` | Left to right |
| `??` | Right to left |

For example, `24 / 3 * 2` groups as `(24 / 3) * 2`, while
`aValue ?? bValue ?? cValue` groups as `aValue ?? (bValue ?? cValue)`. The left side
of `??` is still evaluated first. In a named argument such as
`numberValue = 30 / 5`, the label is `numberValue` and the expression divides 30 by 5.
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

---

[Language reference](README.md) · [Documentation index](../README.md)
