# Conditions, loops and switch

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Resolve guarded subjects before switching or comparing. Ordinary Boolean switches cover true and false. Keep weak lifetime and channel proofs separate.

## Control flow

For type patterns, check [interface compatibility and narrowing](interfaces.md#abstract-classes-and-interfaces)
before relying on a case binding or capturing the subject.

`if` and `while` require a parenthesized `bool` condition and a braced body. An `if` can be followed by any number of `else if` clauses and an optional `else` block. A `while` checks its condition before each iteration.

A switch statement runs only the matching arm. Reaching its end exits
the switch without falling through. Use `break;` to exit early. A switch
expression uses `=>` between the pattern and result. Separate arms with
commas following the [comma rule](lexical.md#keywords-and-separators).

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


The supported comparisons are `==`, `!=`, `<`, `<=`, `>`, and `>=`. Numeric comparisons use matching operand types, with numeric literals typed by context. Boolean and `char4` operands support equality and inequality only, not ordering. The prefix operator `!` inverts a non-null `bool` and binds at unary precedence. Write `!(petView is Dog)` to negate a type test. It evaluates the operand once. Postfix `!` is invalid. The operators `&&` and `||` require boolean operands and evaluate their right operand only when needed. See the [operator table](operators.md#operators) for grouping.

```meo
// stdout: Mỗi người nhận 1 chiếc, còn lại 17 chiếc.\n1\n3
import std.console { print };
void main() {
    int64 số_bánh_kẹo = 50;
    int64 lượng_người = 33;

    if (lượng_người <= 0) {
        print("Cần ít nhất một người.");
    } else if (số_bánh_kẹo < lượng_người) {
        print("Mỗi người nhận tối đa một chiếc.");
    } else {
        int64 mỗi_người = số_bánh_kẹo / lượng_người;
        int64 còn_lại = số_bánh_kẹo % lượng_người;
        print(`Mỗi người nhận ${mỗi_người} chiếc, còn lại ${còn_lại} chiếc.`);
    }

    int64 iValue = 0;
    while (iValue < 5) {
        iValue = iValue + 1;
        if (iValue == 2) {
            continue;
        }
        if (iValue == 4) {
            break;
        }
        print(iValue);
    }
}
```

## Conditions and control transfers

| Construct | Required analysis |
|---|---|
| `x is T` | On success add the tested view for an eligible local. Keep stronger compatible facts. On failure make no new positive type claim. |
| `x != null`, `null == x` and reversed forms | Check weak liveness without retaining the target. |
| Boolean inversion | Exchange true and false outcomes for `!condition` and equivalent Boolean comparisons such as `condition == false`. |
| `a && b` | Analyze `b` only from the true output of `a`. Merge the two possible false outputs. |
| `a \|\| b` | Analyze `b` only from the false output of `a`. Merge the two possible true outputs. |
| `??` and `??=` | Evaluate the fallback only on absence. Respect existing revalidation before a conditional write. |
| `if` and guards | Analyze each arm from its own input. A missing else contributes the false path. Merge only ordinary continuations. |
| Switch statement or expression | Evaluate the subject once. Scope pattern bindings per arm. Refine the original subject only when stable. Include unmatched paths unless exhaustive. Route switch breaks to the switch exit. |
| `while` and `for-in` | Join entry with body fallthrough and targeted continues until the header stops changing. Reapply the test on each iteration. Join false or exhausted paths with targeted breaks. Include zero iterations when possible. |
| Return, throw, rethrow, break and continue | End normal flow. Carry the exit kind, destination and facts through intervening cleanup. A switch does not consume a loop continue. |
| Try, catch and finally | Route possible failures to matching catches and preserve uncaught exits. Apply finally on each incoming exit separately. Resume the original exit only on normal completion of cleanup. Preserve existing failure priority. |
| Suspension and unknown calls | Retain only facts on unchanged storage. Recheck weak liveness on use. Invalidate observations of mutable shared state and respect atomic and resource restrictions. |

An enum switch without a default must cover each member and any null case.
Flags require a default. A Boolean statement switch may be partial. A
Boolean expression switch needs both values and any null case, or a default.
Constructor initialization and missing-return checks use the same coverage.
An empty `finally {}` is a valid clause. Exceptions still propagate through
it. A bare `try` requires a catch or a finalizer.

Cancellation and fatal unwinding must run applicable cleanup under the
existing runtime guarantees. Neither path establishes reachability after
the construct. Do not turn either into an ordinary catchable exception.
Keep staged results and partially initialized values subject to existing
commit, cleanup and failure-priority rules.

### Prefix Boolean negation

Recognize standalone `!` while preserving `!=` as one token. Parse it
at unary precedence. Require a non-null `bool` operand and produce a
`bool`. Evaluate the operand once and swap its true and false flow facts.
Preserve short-circuit evaluation, weak expiration checks and cleanup.
No implicit truth conversion or postfix force unwrap is introduced.

Test `!flag`, `!!flag`, `!(petView is Dog)`, grouped conditions, calls with
side effects and existing `!=` expressions. Reject non-Boolean operands
and unresolved guarded values. Verify that a returning
negated guard preserves the tested type on the continuing path.

### Example targets

```meo
string describe(weak Animal petView) {
    if ((petView is Dog) == false) { return "other"; }
    return petView?.name() ?? "expired";
}
```

The returning path contributes no facts to the following statement.
The remaining path knows the receiver type and still checks its lifetime.

---

[Language reference](README.md) · [Documentation index](../README.md)
