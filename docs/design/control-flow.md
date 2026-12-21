# Control flow and smart casts

This is the design contract for Phase 7.6. The [audit](#implementation-audit)
describes current behavior. The rules above the audit are the target for
implementation. Track work in the [7.6 checklist](../roadmap.md#phase-76--smart-casts-and-control-flow-analysis).

## Non-negotiable lifetime rules

1. A smart cast never creates an owner, transfers ownership or changes a release contract.
2. A smart cast never extends a lifetime. A weak reference can expire immediately after a successful test.
3. A smart cast never bypasses cleanup, weak access checks, native validation or suspension restrictions.

The existing [ownership rules](ownership.md), [type capabilities](type-capabilities.md)
and [object cast semantics](syntax.md#object-casts) govern storage. Strong
roots stay in their permitted local or static slots. Embedded children
belong to one parent. Normal scope exit and unwinding release each owner
once. An analysis fact is compiler data only. It must never retain a runtime
handle, allocate an owning temporary or cause a second evaluation.

## Eligibility

A stable binding is a resolved declaration whose stored value cannot
change between the proof and the use on any reaching path. A mutable local
can be stable over such an interval. Invalidate a fact whenever this
cannot be proved. Track referent type separately from value presence.

| Subject | Permitted fact | Safety boundary |
|---|---|---|
| Weak class or interface local or parameter | If live, the target satisfies every proven type test | Still use `?.`. Expiry is always possible. |
| Generic weak reference | Same rule after substitution | Match the exact specialization and valid inherited or implemented views. Preserve nested invariance. |
| Stable nullable primitive, enum or flags value | Present payload after a successful null guard | Preserve declared storage, numeric width and assignment rules. |
| Stable nullable string or struct | Present payload after a successful null guard | Reads, copies, replacements and partial failures use existing managed-value cleanup. |
| Nullable generic value | Use its concrete payload rules | No new nullable representation or weaker constraint. |
| Strong root, embedded slot or constructor receiver | Preserve existing declared access | No ownership conversion, receiver escape or inference of construction completion. |
| Mutable field, property, static slot or collection element | No persistent promotion of repeated reads | Evaluate once into an eligible local if a stable observation is needed. |
| Capture, task or isolate input | Start with the receiving binding's declared contract | Do not import the outer proof. Check capture, message and isolate eligibility separately. |
| Resource owner, weak resource parameter or native view | Existing open, moved, generation and borrowing facts only | No new transfer, escape or suspension rights. Keep dynamic checks for uncertain states. |
| Native pointer, callback, callable or endpoint | Existing representation and validity checks | No lifetime or target-liveness proof from a type or null check. |

A null comparison on a weak handle describes that observation only.
Even an unchanged handle can become empty. A failed `is` can mean null,
expiry or mismatch. It does not prove a different live class.

## Binding and state model

- Resolve each read and write to a declaration identity scoped to a concrete
  function or specialization. Distinguish parameters, local declarations,
  pattern bindings, iteration bindings and captures. A spelling or a temporary
  lowering-time binding pointer cannot identify a declaration across passes.
- Keep the declared type immutable. The effective type at a use combines
  the declared type with proven class, interface and presence facts.
  Use the declared destination for assignments. Keep compatible proofs
  together without adding intersection syntax or changing dispatch priority.
- Distinguish an unreachable path from a reachable path with no known facts.
  At a join ignore unreachable predecessors. Retain only facts guaranteed by
  every remaining input, including common supertypes implied by stronger facts.
  A resource analysis instead unions possible states. Callable analysis unions
  possible targets. Share traversal and exit routing, with separate merge rules.
- On a successful write invalidate the old facts for that binding and derive
  only what the completed operation guarantees. A failing right-hand side
  follows the exceptional edge with effects already performed, before any
  uncommitted store. Include native outputs, aliases and indirect mutations
  where relevant. Unknown writes discard affected facts.
- Pop scoped facts at lexical exit. Keep the cleanup obligations of every
  live slot even when no facts remain. Unreachable code still receives
  structural and declaration checks, including restrictions on finalizer jumps.

## Conditions and control transfers

| Construct | Required analysis |
|---|---|
| `x is T` | On success add the tested view for an eligible local. Keep stronger compatible facts. On failure make no new positive type claim. |
| `x != null`, `null == x` and reversed forms | Split presence for stable nullable values. Preserve weak expiration rules. |
| Boolean inversion | Exchange true and false outcomes for `!condition` and equivalent Boolean comparisons such as `condition == false`. |
| `a && b` | Analyze `b` only from the true output of `a`. Merge the two possible false outputs. |
| `a \|\| b` | Analyze `b` only from the false output of `a`. Merge the two possible true outputs. |
| `??` and `??=` | Evaluate the fallback only on absence. Respect existing revalidation before a conditional write. Do not infer that a nullable fallback is present. |
| `if` and guards | Analyze each arm from its own input. A missing else contributes the false path. Merge only ordinary continuations. |
| Switch statement or expression | Evaluate the subject once. Scope pattern bindings per arm. Refine the original subject only when stable. Include unmatched paths unless exhaustive. Route switch breaks to the switch exit. |
| `while` and `for-in` | Join entry with body fallthrough and targeted continues until the header stops changing. Reapply the test on each iteration. Join false or exhausted paths with targeted breaks. Include zero iterations when possible. |
| Return, throw, rethrow, break and continue | End normal flow. Carry the exit kind, destination and facts through intervening cleanup. A switch does not consume a loop continue. |
| Try, catch and finally | Route possible failures to matching catches and preserve uncaught exits. Apply finally on each incoming exit separately. Resume the original exit only on normal completion of cleanup. Preserve existing failure priority. |
| Suspension and unknown calls | Retain only facts on unchanged storage. Recheck weak liveness on use. Invalidate observations of mutable shared state and respect atomic and resource restrictions. |

Cancellation and fatal unwinding must run applicable cleanup under the
existing runtime guarantees. Neither path establishes reachability after
the construct. Do not turn either into an ordinary catchable exception.
Keep staged results and partially initialized values subject to existing
commit, cleanup and failure-priority rules.

### Prefix Boolean negation (planned for 7.6.3.2)

Recognize standalone `!` while preserving `!=` as one token. Parse it
at unary precedence. Require a non-null `bool` operand and produce a
`bool`. Evaluate the operand once and swap its true and false flow facts.
Preserve short-circuit evaluation, weak expiration checks and cleanup.
No implicit truth conversion or postfix force unwrap is introduced.

Test `!flag`, `!!flag`, `!(w_pet is Dog)`, grouped conditions, calls with
side effects and existing `!=` expressions. Reject non-Boolean operands
and nullable values without a presence proof. Verify that a returning
negated guard preserves the tested type on the continuing path once
guard clauses are implemented in 7.6.5.

### Example targets

```vo4
string describe(Animal w_pet) {
    if ((w_pet is Dog) == false) { return "other"; }
    return w_pet?.name() ?? "expired";
}

int64 increment(int64? v_n) {
    if (v_n == null) { return 0; }
    return v_n + 1;
}
```

In the first example the returning path contributes no facts to the
following statement. The second example proves presence of a local
value. Neither example changes the declared parameter type.

## Implementation boundary

Resolve binding identities before consuming facts. Build reusable control
flow over existing statements and expressions in semantic analysis.
Record facts at each use for type checking, generic discovery and lowering.
When specialization adds a body, analyze it in its own context before
sealing specializations. Never choose a new generic target during C emission.

Use finite fact sets per body and reschedule a loop or dependent block
only when its input changes. Reuse or bound temporary state across
iterations. Do not allocate per runtime iteration or generate repeated
cleanup while computing a fixed point. Report diagnostics against the
converged state. Release compiler analysis storage with its compilation
on success, diagnostics and allocation failure.

Keep C emission responsible for evaluation order, concrete storage,
temporary handles, runtime guards and unwinding. Migrate one analysis
at a time with regression comparisons. Resource release and suspension
effects depend on resolved operations and must remain enforced throughout
the migration. The planned prefix `!` operator leaves the public C ABI and
runtime ownership model unchanged.

## Stable binding identities

Implemented in 7.6.1.3. A [BindingId](../../compiler/src/compiler_internal.h#L251)
identifies one lexical declaration within a single compilation. Compare
identities for equality only. Never serialize them, order them by address,
or emit them into generated C. They are independent of runtime instances,
loop iterations and resource generations.

| Declaration | Identity source |
|---|---|
| Local, owner, observer or first iteration variable | Address of the declaration token in its concrete statement |
| Second iteration variable | Address of the separate iteration-value token |
| Catch or switch pattern variable | Address of its binding token, including nested destructuring |
| Parameter | Concrete function's parameter descriptor |
| Implicit receiver | Concrete function containing the receiver |
| Closure, task or isolate capture | Its own capture descriptor, separate from the source |

[Binding creation](../../compiler/src/sema/sema_lookup.c#L52) uses existing
compiler-owned nodes. No identity table, runtime handle or independent
allocation is needed. Each specialization has its own parsed declarations.
A narrowed lookup copies the ID. Re-emitting a finalizer after leaving
its scope reuses the ID with a fresh lookup binding. A different declaration
with the same spelling still triggers the existing duplicate-name rule.
Discovery and C emission share task capture descriptors when a task result
is known. The [semantic probe](../../tests/fixtures/semantic_expression_probe.c)
checks rebinding, specialization isolation, captures and narrowed views.

## Shared flow state

In 7.6.1.4, [semantic flow state](../../compiler/src/sema/sema_flow.c)
replaces mutable smart-cast pointers on individual bindings. Lexical lookup
resolves names. Both specialization discovery and C lowering use the same
operations on the resulting declaration IDs. They still traverse bodies
separately. No fact contains a runtime reference.

A snapshot shares an immutable chain of changes. The newest entry for an ID
wins. A cleared entry hides an older proof. Taking a snapshot or restoring
one for the other arm requires no allocation. Adding a proof or invalidating
a known one uses compilation storage, released on success or failure.
[Lambda scopes](../../compiler/src/sema/sema_lookup.c#L147) save the outer
state and start empty, including during inference probes.

Each arm starts from the incoming state, with direct positive type tests
applied only to the true arm. On exit, a write on either arm invalidates
an incoming proof. Branch-local proofs expire. An empty snapshot still
describes a possible path. Smart casts still track a single narrowed class
per binding until 7.6.2. Suspension analysis retains its own facts.

## Shared control flow

Steps 7.6.1.5–7.6.1.8 introduce the [path API](../../compiler/src/sema/flow.h)
and [shared traversal](../../compiler/src/sema/sema_paths.c). A null `FlowPath`
means unreachable. A non-null path can carry zero proofs. Only normal paths
reach the next statement. Other compiler passes still validate source code.

Each exit kind joins independently. The first reachable input is copied.
Later inputs use the analysis's monotone merge and report whether facts
changed. A switch consumes break and forwards continue. Loops join normal
and continue paths into the loop head until stable. False conditions,
exhaustion and breaks reach the following statement. Return and throw
propagate outward. Each catch conservatively sees the protected block's
throw state. Uncaught throws propagate unless a catch-all handles them.
A finally block runs separately for each incoming exit kind. Only normal
cleanup resumes that exit. A cleanup throw propagates instead.

The compiler arena owns snapshots. Loop passes reuse temporary slots by
nesting depth and copy surviving results into the enclosing analysis.
No runtime owner or native ABI changes. Resource analysis unions possible
states. The [independent probe](../../tests/fixtures/flow_paths_probe.h)
intersects proofs to test the same traversal with different merge rules.

## Implementation audit

Source audit updated through 7.6.1.9. The findings below distinguish
implemented behavior from the target rules above.

| Area | Source evidence | Gap and next action |
|---|---|---|
| Binding identity | [Bindings](../../compiler/src/compiler_internal.h#L251) carry a declaration ID. [Local lookup](../../compiler/src/sema/sema_lookup.c#L45) searches by spelling. [Narrowed lookup](../../compiler/src/sema/sema_lookup.c#L363) copies a binding. | Resolved in [7.6.1.3](#stable-binding-identities). Copies preserve the origin. |
| Direct tests and joins | [Snapshot, promotion and merge](../../compiler/src/sema/sema_flow.c#L57) accept a direct variable test. The merge can restore the old class or clear it. [If lowering](../../compiler/src/codegen/c/emit_c_statement_control.c#L14) uses branch return flags for receiver liveness but does not pass them to the smart merge. | 7.6.2 and 7.6.5 need separate exit states and compatible facts. A returning else currently loses a valid proof. |
| Conditions | [Discovery](../../compiler/src/sema/sema_specialization.c#L300) visits binary operands without a fact split. [Operators](../../compiler/src/codegen/c/emit_c_operators.c#L63) short-circuit at runtime. | 7.6.3 must supply facts to the right operand during semantic analysis without changing evaluation. The [lexer](../../compiler/src/frontend/lexer.c#L136) supports `!=` but rejects standalone `!`. |
| Nullable reads | [Expression checks](../../compiler/src/codegen/c/emit_c_expressions.c#L25) reject nullable input for a required value. [Field access](../../compiler/src/codegen/c/emit_c_fields.c#L132) uses receiver liveness for a limited presence optimization. | 7.6.4 needs local presence facts separate from receiver liveness, for both semantic typing and storage reads. |
| Mutation and control structures | [Assignment scan](../../compiler/src/sema/sema_flow.c#L43) resolves assignment names and invalidates the corresponding IDs. [Body discovery](../../compiler/src/sema/sema_specialization.c#L326) and [statement emission](../../compiler/src/codegen/c/emit_c_statements.c#L71) repeat invalidation. [Switch and loop lowering](../../compiler/src/codegen/c/emit_c_statement_control.c#L40) clears facts in advance. | 7.6.5–7.6.8 need path-specific writes, pattern scope, loop convergence and exceptional edges. Preserve conservative rejection while proof is missing. |
| Ownership flow | [Resource analysis](../../compiler/src/codegen/c/emit_c_resource_flow.c) uses shared exit routing and convergence. | Resource states, aliases and release checks stay independent of type facts. |
| Suspension and capture | [Capture construction](../../compiler/src/sema/sema_callable.c#L194) clears outer narrowing. [Suspension analysis](../../compiler/src/codegen/c/emit_c_suspension.c#L442) has its own loop, call-target, try and jump logic. [Yield emission](../../compiler/src/codegen/c/emit_c_statements.c#L112) clears receiver liveness. | 7.6.9 needs systematic stability and expiry tests, including await, capture and mutation. Direct yield acceptance alone proves no runtime liveness guarantee. |
| Return and cleanup | [Block lowering](../../compiler/src/codegen/c/emit_c_statements.c#L6) accumulates a return flag. [Jump lowering](../../compiler/src/codegen/c/emit_c_statement_jumps.c#L27) enforces finalizer boundaries. | 7.6.5, 7.6.8 and 7.6.10 should use common reachability facts while retaining runtime jumps, cleanup ordering and forbidden-exit diagnostics. |

### Pre-change verification

The unmodified compiler produced matching results on macOS and Linux WSL.
The existing runtime harness ran these fixtures with runtime validation.
Counts are injected allocation failures exercised by the harness, not
leaked allocations or a compiler memory budget.

| Fixture | Result | Failure sites exercised per host |
|---|---|---:|
| [object_casts](../../tests/fixtures/object_casts.vo4) | Pass | 28 |
| [object_type_tests](../../tests/fixtures/object_type_tests.vo4) | Pass | 16 |
| [object_type_test_noalloc](../../tests/fixtures/object_type_test_noalloc.vo4) | Pass | 0 |
| [smart_casts](../../tests/fixtures/smart_casts.vo4) | Pass | 11 |

All six `reject_smart_*` entries in the [rejection manifest](../../tests/harness/rejection_cases.json)
matched their diagnostics. They cover use outside the branch and writes
in a direct assignment, branch, loop, switch or try. Revisit conservative
expectations individually as the proof rules improve.

Additional temporary compile probes used an `Animal w_pet` parameter,
a derived `Dog` with a Boolean `ok()` method and an `int64? v_n` parameter.
They checked C generation only. No permanent test fixtures were added.

| Probe | Current result | Target |
|---|---|---|
| Direct test followed by `w_pet?.ok()` inside the branch | Accepted | Preserve |
| Same access after `yield()` inside the branch | Accepted | Preserve type and independently test expiry at runtime |
| `w_pet is Dog && (w_pet?.ok() ?? false)` | Rejected on Animal | Accept |
| `if ((w_pet is Dog) == false) { return; }` then access | Rejected on Animal | Accept |
| `if (w_pet is Dog) {} else { return; }` then access | Rejected on Animal | Accept |
| `while (w_pet is Dog)` with access before break | Rejected on Animal | Accept |
| `if (v_n != null) { int64 v_copy = v_n; }` | Rejected as nullable | Accept |

For each implementation step, pair accepted programs with unsafe variants
that reassign, expire or escape the tested value. Check inferred and explicit
generic calls, first and subsequent loop iterations, failed evaluation,
exceptions and finalizer exits. Repeat the baseline on both hosts. Before
closing 7.6, run compiler failure recovery, managed copy and release
accounting, sanitizer and leak checks, and the C interop suite.
