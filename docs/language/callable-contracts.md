# L24.4 · Checked non-suspending callable contracts

> **Status:** current · **Authority:** normative language design · **Owner:** callables

**Decision — defer new syntax.** Keep inference and conservative rejection
in V1. A checked callable type is feasible and would help APIs that accept
replaceable cleanup callbacks through shared weak handles. The current
[read-only example](../../tests/fixtures/suspension_weak.vo4) already works
without an annotation. The remaining fixtures demonstrate a precision gap,
but the standard library review found no Vo4 callable declaration that
requires this feature. Revisit when a concrete API needs that guarantee
across a boundary where the compiler loses the target.

## What the contract would buy

Two existing tests show why checking a storage location matters.

| Existing program | Current result | With a checked field and fallback |
|---|---|---|
| [Independent weak alias](../../tests/fixtures/reject_suspend_weak_alias.vo4) | The compiler loses the identity of the callback and rejects the call in `finally`. | Accept the call if every value that can enter the field satisfies the contract. |
| [Mutation through a weak parameter](../../tests/fixtures/reject_suspend_weak_write.vo4) | The callback is unknown at the call. | Reject the assignment of `pause` at the write, even if nobody calls it. |
| [Suspending fallback](../../tests/fixtures/reject_suspend_weak_fallback.vo4) | The fallback can yield. | Reject the conversion of the combined value to a checked callable. |

Illustrative syntax only. The compiler does **not** accept this proposal.

```vo4
alias Cleanup = nonsuspending void Function();
class Box { Cleanup v_job; }

void safe() {}
void pause() { yield(); }

void finish(Box w_box) {
    Cleanup v_run = w_box?.v_job ?? safe;
    try {} finally { v_run(); }
}

void replace(Box w_box) {
    w_box?.v_job = pause;  // Proposed error at the write.
}
```

The property belongs to the callable signature. Marking a single function
would leave later writes through a different alias unchecked. An assertion
at the call site would move the failure into cleanup. Neither mechanism
provides a stable guarantee for a mutable field.

## Rules if adopted

- Invoking a live checked value cannot suspend the current task, including
  through nested calls. It may still throw, allocate, block the host thread
  or run indefinitely. It does not promise availability or successful cleanup.
- Preserve existing signature and alias compatibility rules. Where a
  conversion is otherwise legal, a checked value can lose the guarantee.
  To gain it, prove every possible target safe. Reject unknown ordinary
  values, including after a round trip through unchecked storage. A checked
  value from validated storage keeps the guarantee even if its identity
  becomes unknown.
- Check initialization, reassignment through every alias, arguments,
  returns, captures, default values, generic substitutions and overrides.
  Keep writable containers invariant. A caller must never gain an unchecked
  write path into a checked slot. Check every possible virtual implementation
  and every input allowed by the signature, including higher-order arguments.
  A safe call observed today cannot establish a universal guarantee.
- Keep ordinary callable inference unchanged. Join all branches, nullable
  fallbacks and recursive dependencies before accepting a proof. An
  unresolved analysis result cannot certify a new conversion.
- A checked value satisfies only the suspension part of `finally` and
  scoped borrow checks. Preserve all other lifetime and escape rules.
  In `atomic` and static initialization, independently prove the absence
  of prohibited effects, including isolate creation and unapproved native
  calls. An unknown checked target alone is insufficient there.
- Keep the public C ABI unchanged. Raw function pointers and foreign
  callbacks cannot originate checked values. Keep existing native trust
  boundaries explicit. The unsafe `atomic_safe` promise cannot establish
  a compiler-verified guarantee about foreign code.

## Compiler and ownership impact

The [parser](../../compiler/src/frontend/parser_declarations.c) records
callable parameters and results. [Callable matching](../../compiler/src/sema/sema_callable.c)
and [generic inference](../../compiler/src/sema/sema_inference.c) would
need to preserve the qualifier. Record conversion obligations during
semantic checking and discharge them with the existing
[suspension solver](../../compiler/src/lowering/emit_c_suspension.c).
Today that solver can skip programs with no restricted calls. A future
implementation must also run for checked writes in otherwise unrestricted
code. Keep the independent atomic restriction when handling unknown targets.

Use compile-time metadata only. Preserve the existing
[callable invocation and weak target checks](../../compiler/src/lowering/emit_c_callable.c)
and [ownership rules](type-capabilities.md). A checked handle cannot root
a closure, extend a receiver's lifetime, revive an expired target or transfer
ownership. Add no runtime wrapper, registry, allocation or retained reference.
Compiler facts must share the compilation lifetime and be released on
success and diagnostics.

## Verification required before adoption

1. Pair ordinary and checked versions of the three fixtures above. Test
   unused invalid stores, later reassignment, nullable fallback, alias
   widening, generic containers, recursion, overrides and captured callbacks.
2. Separate cleanup, scoped borrowing and atomic tests. Include a callback
   that creates an isolate without suspending, plus native calls with and
   without the existing unsafe promise.
3. Compare generated storage, ABI, weak expiration and destruction counts
   with ordinary callbacks. Sweep allocation failures on normal, exceptional
   and cancelled exits. Check compiler memory on successful and rejected
   builds and run runtime leak checks on Windows, Linux WSL and macOS.

This evaluation changes documentation only. No new syntax, memory behavior
or implementation test results are claimed.
