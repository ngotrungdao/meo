# Identifiers, comments and statements

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Identifier rules

- Identifiers are case-sensitive.
- Unicode letters are allowed.
- Identifiers, module names and package names cannot begin with a Unicode decimal digit (Unicode 17.0.0 category Nd). See the 11.7 migration.
- Digits are allowed after the first character. V1 preserves other non-ASCII spellings, including symbols and combining marks, without normalization.
- `_` is allowed inside identifiers to join words.
- A space separates identifiers. It does not join words into one identifier.
- These examples are legal identifiers:

```meo
đôi_mắt
_private
số2
```

## Keywords and separators

Keywords are reserved in all identifier positions, including function names,
fields, parameters, labels and module names. This includes `final`, `own`,
`weak`, `embed`, `alias` and the exception keywords. The generic bounds
`value` and `object` remain valid names outside their bound context.
[The symbol index](symbols.md) also includes built-in types and members.

A comma separates two items. A trailing comma is illegal in every Meo list,
including multiline declarations, imports, calls, enums and switch expressions.
Whitespace and comments after a comma do not count as another item.

## Comments

Block comments end at the first `*/` and do not nest.

These forms are accepted:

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
// stdout: Có 23 đôi mắt.
import std.console { print };

final int64 đôi_mắt = 23;

int64 trả_tiền_thối() {
    return đôi_mắt;
}

void main() {
    print(`Có ${trả_tiền_thối()} đôi mắt.`);
}
```

## Statement terminators

Simple statements end with a required semicolon (`;`). This includes variable declarations, assignments, return statements, and standalone function calls. The closing brace of a function declaration ends the declaration.

## Unsupported syntax

For example, `n += 1;` reports `arithmetic compound assignment is unsupported`.
For a simple local write `n = n + 1;` instead. Preserve single evaluation
when rewriting an indexed or computed destination. Octal literals such as
`0o7` are unsupported. Use `7` for the same value.
See the [Phase 51 migration guide](../guides/migration.md#phase-51-migration).

| Unsupported form | Supported alternative |
|---|---|
| Arithmetic compound assignment, postfix increment, chained assignments and assignments inside expressions | Write separate statements such as `nValue = nValue + 1;`. Weak destinations also support `??=`. |
| Ternary `?:` | Use an `if` statement or an exhaustive switch expression. |
| C-style `for` and `do`/`while` | Use `for ... in` for iteration or `while` for a condition. |
| Default or variadic parameters and overloads distinguished only by type | Supply all arguments. Top-level functions, class methods and class constructors may [overload by arity](functions.md#function-overloads-and-named-parameters). |
| Ordinary struct declarations and positional patterns | Use [classes and explicit field access](records.md#migrating-struct-behavior). |
| Multiple keys in one index operation | Pass one key per index operation. |
| Switch guards and collection patterns | Test conditions or inspect collection elements in ordinary control flow. |

Bit shifts such as `<<` are also unsupported. See the [operator table](operators.md#operators)
for the complete set of expression operators.

---

[Language reference](README.md) · [Documentation index](../README.md)
