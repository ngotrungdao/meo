# Functions, arguments and overloads

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Function declarations

For returning a bound method or a capturing closure, see [callable lifetimes](closures.md).

Declare a return type, a name and typed parameters. A function that returns a value must supply one on each normally completing path.

```meo
int64 doubleValue(int64 v_input) { return v_input * 2; }
```

## Borrowing an object

Use the [argument table](type-capabilities.md#passing-arguments) to pass a
value or weak pointer. Here the caller owns the box, and the box owns
its child. The ordinary call still runs if its argument is null.

```meo
// stdout: 7\n0
import std.console { print };
class Item { int64 v_number = 7; }
class Box { Item e_item; }
void show(Item w_item) { print(w_item?.v_number ?? 0); }
void main() {
    Box s_box = new Box();
    s_box.e_item = new Item();
    Item w_item = s_box.e_item;
    show(w_item);
    s_box.e_item = null;
    show(w_item);
}
```

```meo
// error: embedded argument 'e_item'
class Item {}
class Box { Item e_item; }
void use(Item w_item) {}
void main() {
    Box s_box = new Box();
    use(s_box.e_item);
}
```

An optional invocation such as `w_box?.save(next())` skips `next()` if the
receiver starts absent. If it expires during argument evaluation, effects
already performed remain and dispatch is skipped.

## Function overloads and named parameters

Top-level functions, class methods and class constructors support overloading by parameter count. Calls select the overload by the total number of arguments. Two ordinary declarations in one scope cannot share a name and parameter count. A top-level generic declaration can have the same name and arity as an ordinary function. A call without type arguments selects the ordinary function first. Explicit type arguments select the generic declaration.

Use `Type.method()` for a static call, including an inherited or generic method.
The type name has no receiver that can expire. Use `??` only when the method
returns a nullable value. A weak instance still uses `?.`.
Class method selection precedes virtual dispatch. A method reference without
a call must identify a single arity.

Put named parameters in braces after any positional parameters. All named parameters are required. The `required` keyword is optional. After the positional arguments, supply each named argument once in the form `name = expression`. The named arguments may appear in any order.

```meo
// stdout: 123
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
value 6. The local remains 12. See the [runnable example](../../tests/language/functions/runtime/named_equals.meo).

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
is checked again before dispatch. Neither form keeps the object alive. See the [invocation example](../../tests/language/expressions/runtime/invocation_consistency.meo).

---

[Language reference](README.md) · [Documentation index](../README.md)
