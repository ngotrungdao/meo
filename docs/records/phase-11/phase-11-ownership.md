# 11.10 — Ownership and lifetime analysis

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

The [ownership contract](../../language/ownership.md) governs lifetime and destruction.
The [native contract](../../language/native-packages.md) governs borrowed storage and final
access. V1 syntax, public ABI, runtime sources and revision 49 packages are
unchanged. The matched reference is 78dff4a.

## 11.10.1 and 11.10.3 — Release obligations

[Owner stack and weak controls](../../../runtime/memory/object_runtime.h)
implement lexical cleanup. A saved boundary marks the previous owner stack
head. On exit meo_cleanup_to repeatedly calls meo_release_owner until it reaches
that boundary. A transfer must disarm the old obligation exactly once.
The following table traces the paths exercised by the ownership matrix.

| Acquisition | Owner and commit point | Failure or release | Fixture |
| --- | --- | --- | --- |
| Strong local | Fresh root tracked by meo_track_owner | Lexical exit unwinds roots in reverse order, including jumps and throws | strong_scope_cleanup, cleanup_nested_routes |
| Constructor arguments | Each managed temporary belongs to the argument scope | A throwing argument unwinds prior temporaries before any replacement | construction_partial |
| Base and derived construction | Staged tree owns initialized fields until publication | Base or derived failure tears down the partial tree and keeps the previous embedded value live | construction_partial |
| Embedded replacement | The parent owns the committed slot | Invalidate the replaced subtree before reclaiming children and parent. A replacement never revives an old control block | embedded_lifetime |
| Managed text, values and weak temporaries | meo_track_text, meo_track_value and meo_track_weak register drops before further evaluation | Scope cleanup releases discarded results, retained handles and skipped writes | nullable_revalidate, nested_weak_lists |
| Weak collection access | Hold a control block during operand evaluation, then reload its target | No commit after expiry. End the temporary scope on normal and exceptional exits | indexed_weak, struct_collection_weak_expiry |
| Iteration | Cursor and each iteration have distinct lifetimes | Reload the target on each step, release yielded values on exit and reject active-source mutation | iterator_weak, iterator_generic_weak, cursor_pair_weak, iterator_mutate_weak |
| Task and isolate | Suspending frames retain their own locals. Endpoints pass messages across isolate boundaries | Resume with fresh receiver validity. Await both isolate exits and unwind each owner stack | suspension_weak, channel_isolates |
| Conditional native handoff | The caller owns the handle until the take predicate succeeds | False leaves release to scope cleanup. True lets the provider release and closes the source. The test provider aborts on an unexpected owner or duplicate release | transfer |

See [binding staging](../../../compiler/src/lowering/emit_c_statement_bindings.c),
[assignment](../../../compiler/src/lowering/emit_c_assignment.c),
[temporary tracking](../../../compiler/src/lowering/emit_c_values.c) and
[iteration](../../../compiler/src/lowering/emit_c_statement_control.c).

## 11.10.2 — Weak revalidation

[Semantic flow](../../../compiler/src/sema/sema_flow.c) owns the single explicit
reset of the transient live-this proof. Calls, mutation, scope changes, loop
analysis and suspension use flow_invalidate_receiver. Saved branch facts
still merge at their original control-flow boundaries. A local presence
fact cannot extend the lifetime of an aliased object.

The C writer shares emit_c_guard_weak for the initial live test and
emit_c_revalidate_collection for guarded list and map reloads. Both use the
existing meo_weak_target runtime lookup. Guarded calls and assignments retain
the control block across arguments and right-hand sides. Iteration uses its
own break condition on a fresh lookup. A nullable conditional write checks
both target validity and slot presence again after a suspending value.
Specialized field, cursor and dispatch code retains its original branching.

## 11.10.4 — Native flow

[Resource analysis](../../../compiler/src/ownership/sema_resource_flow.c) depends
on the semantic flow engine and a target enumeration callback. It owns the
alias proof, open, closed and moved states, result correlation, exceptional
edges and first invalid-use diagnostic. Every argument is checked against
the same pre-call snapshot. Reassignment or mutation invalidates saved
predicate relations. Unknown targets invalidate a read-only proof and mixed
states retain runtime borrow checks. State and summaries stay in the compiler
arena. The pass neither emits C nor owns a native handle.

**Remaining dependency for 11.11.** The driver still schedules this check
after recording virtual targets and before suspension and static-cycle checks.
[Dispatch enumeration](../../../compiler/src/lowering/emit_c_suspension.c)
supplies the exact call target set and argument permutation. The current
check-only frontend lacks those facts. Move their production before emission
before moving the scheduling point. Runtime checks for aliases, busy handles,
borrow duration and final-access acknowledgement remain necessary.

## Reproduction and results

Run sequentially from the repository root with fresh directories, separate
matched installations and the retained 11.1 baseline. On Windows point TEMP
and TMP at a writable, case-correct scratch directory. The first sandbox
temporary path failed Clang's include path case check. The workspace retry
passed without changing compiler flags.

```sh
python3 -B tests/fixtures/native_resource_flow_tests.py --compiler "$new"
python3 -B tests/harness/phase11_rules.py --base "$base" --record docs/design/phase-11-baseline.json --candidate "$new" --ownership-reference "$old" --save own
```

Repeat the [11.9 regression commands](phase-11-validation.md#reproduction-and-rollback)
against the matched 11.9 compiler. The ownership option compares C byte for
byte after normalizing the installed stdlib prefix, then runs each candidate
once with runtime validation and allocation tracking. Check the expected
failure of iterator_mutate_weak as well as the successful programs.

| Host | Compiler bytes | Largest observed program peak in bytes | Final tracked bytes |
| --- | ---: | ---: | ---: |
| Windows | 1,293,824 | 5,128 | 0 |
| Linux WSL | 1,294,832 | 9,160 | 0 |
| macOS | 1,187,608 | 6,000 | 0 |

Each host passed 15 ownership programs with 993 allocation attempts in total,
89 native diagnostics, 46 accepted native cases and cross-module release
protection. All passed the 88 compatibility cases, 35 validation cases,
nine CLI comparisons, five call paths, four lifetime probes and nine
architecture controls. The graph has 250 inputs, 4,998 dependencies and
641 policy entries. The compiler success, rejection and success sequence
peaked at 360,448 bytes and ended at zero. Same-path C matched 11.1. Basic
and text C matched 11.9 after normalizing scratch and installation paths.
[Measurements](phase-11-ownership.json) include the compiler and library
hashes, output digests, allocation counts and single-run timings.

WSL repeated the four compiler probes with --sanitize. Compile each saved
program.c with Clang, -pthread, -DMEO_RUNTIME_VALIDATE, -DMEO_WORKERS=1,
-fsanitize=address,undefined, -fno-sanitize-recover=all and -lm. Include
item.c for transfer. Run with ASAN_OPTIONS=detect_leaks=1:halt_on_error=1.
All 15 passed. ASan warns that makecontext and swapcontext support is partial.
On macOS /usr/bin/leaks --atExit -- reported zero leaked bytes for the
context probe and every ownership check.exe with the count argument.
Windows used tracked allocations. No live TCP, stress or fault sweeps ran.

For rollback use the retained 11.9 compiler and stdlib pair in context11/windows
or 11.9-rule001/install on POSIX. Restore the matching source list and edge
policy when reverting the move.
