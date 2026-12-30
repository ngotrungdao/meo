# Control flow and smart casts

> **Status:** current · **Authority:** normative language design · **Owner:** control flow

This is the design contract for Phase 7.6. The [audit](#implementation-audit)
describes current behavior. The rules above the audit are the target for
implementation. Track work in the [7.6 checklist](../history/legacy-roadmap.md#phase-76--smart-casts-and-control-flow-analysis).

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
| Stable nullable primitive, enum or flags value | Present payload after a successful null guard or proven present store | Preserve declared storage, numeric width and assignment rules. |
| Stable nullable string | Present payload after a successful null guard or proven present store | Reads, copies, replacements and partial failures use existing managed-value cleanup. |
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

Test `!flag`, `!!flag`, `!(w_pet is Dog)`, grouped conditions, calls with
side effects and existing `!=` expressions. Reject non-Boolean operands
and nullable values without a presence proof. Verify that a returning
negated guard preserves the tested type on the continuing path.

### Example targets

```meo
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
the migration. The prefix `!` operator leaves the public C ABI and
runtime ownership model unchanged.

## Stable binding identities

Implemented in 7.6.1.3. A [BindingId](../../compiler/src/core/compiler_internal.h#L251)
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

[Binding creation](../../compiler/src/symbols/sema_lookup.c#L52) uses existing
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
[Lambda scopes](../../compiler/src/symbols/sema_lookup.c#L147) save the outer
state and start empty, including during inference probes.

Each arm starts with the proofs from its corresponding condition outcome.
Only continuing paths contribute to the join. An empty snapshot still
describes a possible path. Suspension analysis retains its own facts.

## Effective weak references

In 7.6.2, a direct positive `is` test builds an effective read for the
declaration ID. [Lookup](../../compiler/src/symbols/sema_lookup.c) reuses that
read throughout its scope. The declared binding remains the assignment
destination and the source of capture contracts. Clearing a binding hides
all its proven views. A sibling branch starts with the original snapshot.

A more specific class includes its base and implemented interfaces.
Independent views remain available for member lookup and weak conversions.
A proven concrete subtype keeps priority when a later test adds an
interface. Otherwise the direct test supplies the primary read type.
[Generic inference](../../compiler/src/sema/sema_inference.c) collects
distinct matching specializations across those views and applies the
existing ambiguity checks. Nested arguments and collection storage remain
invariant. No fact proves liveness or changes the weak access operator.

The [multi-view regression](../../tests/fixtures/smart_views.meo) covers
inferred and explicit calls, class fields, assignment and expiry after
the owner clears an embedded child. Its rejection cases check reassignment,
scope exit, wrong specialization, ambiguity and unsafe member access.

## Boolean condition outcomes

In 7.6.3, [condition analysis](../../compiler/src/sema/sema_flow.c) splits
a snapshot into true and false outcomes. A direct test contributes a
positive view only on success. Prefix `!` and comparisons to Boolean
literals can exchange the outcomes. Resource analysis shares this
normalization, including for `!s_resource.isOpen()`.

Discovery and lowering temporarily install the true state for the right
operand of `&&` and the false state for `||`. Both restore the incoming
snapshot after that operand. An `if` starts each arm from the corresponding
outcome of the full condition. For alternatives, retain shared supertypes
and interfaces. Ignore impossible paths from Boolean constants and tests
requiring two unrelated concrete classes. Keep checking source expressions
on skipped paths. Never fold a redundant weak test to true.

The compiler arena holds cached prefix results for the same lexical scope
and incoming proof state. Runtime evaluation still proceeds left to right.
Only the selected right operand runs and its temporary cleanup stays
inside that branch.

## Nullable value promotion

7.6.4 records a presence proof against a nullable local or parameter's
declaration ID. The success edge of `!= null` and the failure edge of
`== null` prove presence, including reversed comparisons. A join requires
presence on every reachable incoming edge. Tests of mutable fields,
collection elements and weak handles never supply this proof.

[Semantic reads](../../compiler/src/sema/sema_expressions.c) expose the
payload type to generic inference. [Lowering](../../compiler/src/lowering/emit_c_expressions.c)
keeps the optional representation and the original presence bit for null
comparisons and `??`. Managed reads still use ordinary copy and cleanup.
The declaration,
capture contract and native pointer rules stay unchanged.

A direct store replaces the old proof on successful commit. A proven
present source establishes presence for a stable local or parameter.
An absent or possibly absent source clears the fact. A failed evaluation
does not commit the store. Conditional assignment evaluates its
fallback once on absence and [rechecks the destination](../../compiler/src/lowering/emit_c_assignment.c)
before committing. A non-null fallback proves presence for the remainder
of the block until a write. A possibly absent fallback supplies no proof.
Facts about block-local declarations expire at scope exit. A skipped loop,
switch arm or interrupted try body cannot promote a later read.
[Managed copy tests](../../tests/fixtures/nullable_managed_flow.meo) cover
nested strings, weak handles, interrupted fallback and discarded copies.

## Branch merging and guard clauses

In 7.6.5, [generic discovery](../../compiler/src/sema/sema_specialization.c)
and [C lowering](../../compiler/src/lowering/emit_c_statements.c) use the
same [exit and join rules](../../compiler/src/sema/sema_flow.c). Both check
all source statements, including unreachable ones. Only a normal exit
feeds the following statement. A function that requires a result cannot
finish with a normal exit.

An `if` merges the final snapshots of reachable, continuing arms. An omitted
`else` starts with the false condition outcome. If one arm stops, the other
supplies the continuation. If both stop, subsequent statements cannot
reopen that path. Each changed binding contributes its latest proof only.
Independent proofs retain common base classes, interface views and nullable
presence. A write in a terminating arm cannot erase a continuing proof.

A switch consumes its own breaks. Continue still targets the enclosing
loop. A finalizer that cannot finish normally prevents the pending exit
from resuming. Inlined cleanup starts with the protected region's
conservative facts so a guard at one return site cannot change its generic
specializations. The compiler still checks weak liveness at each use.

## Loop control flow

Since 7.6.6 both typing passes use [shared control planning](../../compiler/src/sema/sema_flow.c)
before checking a loop. The shared walker starts with the entry proofs.
A back edge can remove a proof or weaken a type view. It triggers another
pass only when the incoming path fails to imply a required fact. This
allows one lost proof to expose another write on a later iteration.
The walker tracks declarations by binding ID. Nested switch subjects
use semantic type inference without emitting C. Generic probes use private
expression copies so a provisional type cannot fix the call site's
specialization before the loop header stabilizes.

A `while` condition uses the stable header. The true outcome supplies
body facts and the false outcome joins reachable breaks. A `for` source
uses the original entry state once. Exhaustion includes an empty source.
Iteration bindings exist only in the body and follow ordinary scope cleanup.
[Iteration effects](iteration.md#control-flow-and-effects) distinguish
one-time source evaluation from per-step item acquisition. A failed copy
after `continue` reaches a handler with the merged loop facts.
During discovery, resolve loops in a protected body before planning its
handlers. Restore the entry facts for that analysis so an exception
computing the source sees the state before the loop body runs.
An enclosing loop can reach a nested traversal first. Follow declared
storage through fields and built-in indexes without evaluating expressions
or committing speculative bindings. Follow unambiguous weak return types
and use the same item-copy test as the resolved plan. Keep constructor
failures at entry. A [cursor proof](iteration.md#control-flow-and-effects)
can limit repeated calls to allocation failures. Provisional cursor summaries expire after
specialization discovery. Final flow analysis checks the complete dispatch
set. Unknown steps keep all exception routes.
A return or uncaught throw contributes to neither header nor normal exit.
See [condition tests](../../tests/fixtures/loop_guards.meo),
[exit tests](../../tests/fixtures/loop_exits.meo) and
[dependent invalidations](../../tests/fixtures/reject_loop_cascade.meo).

Before typing the body, the walker allows implicit exceptions around stores. A switch consumes its own
breaks and forwards continues. A finally block runs before an exit resumes.
During convergence, initialization, assignment and `??=` use the same
source presence rule. For a switch expression, join the arms that return
values. A possibly absent arm prevents promotion. Weak type tests never extend the target lifetime.

## Switch and pattern flow

In 7.6.7 [control planning](../../compiler/src/sema/sema_flow.c) computes
each arm from the same input. A successful type pattern refines a direct
weak local or parameter. It gives no guarantee that the target stays live.
A non-null constant match proves a nullable local present.
After a null arm, the default and unmatched paths also know it is present.
A Boolean pattern selects the corresponding condition outcome, including
when a default represents the other outcome.

The [walker](../../compiler/src/sema/sema_paths.c) merges reachable normal
exits and switch breaks. A return, throw or enclosing loop continue cannot
supply a fact to the next statement. An unmatched path participates unless
coverage rules exclude it. A nullable Boolean needs its null case too.
Nested switches use the same subject type and coverage rules as outer
switches. The walker enters a lexical scope for each block. It shares
declaration, pattern, iteration and catch binding rules with discovery,
without evaluating initializers or acquiring runtime ownership. On every
exit it drops proofs for bindings leaving scope before joining outer facts.

The [nested coverage tests](../../tests/fixtures/nested_coverage.meo)
exercise Booleans, local enums, function results and changes
to generic arguments on a back edge. A [nullable function result](../../tests/fixtures/reject_coverage_call.meo)
can still be unmatched after both Boolean cases. A [store](../../tests/fixtures/reject_coverage_reset.meo)
cancels the earlier presence proof.

Expression inference, specialization discovery and [both C switch forms](../../compiler/src/lowering/emit_c_switch.c)
apply the same arm facts. Expression arms contribute a result without
promoting the enclosing scope. Generated code evaluates the subject once.
Each arm owns its pattern copies and weak handles until automatic cleanup.
See [weak expiry](../../tests/fixtures/pattern_flow.meo) and
[nullable exits and managed copies](../../tests/fixtures/pattern_exits.meo).

## Exception and cleanup control flow

In 7.6.8 the [shared walker](../../compiler/src/sema/sema_paths.c)
separates normal completion, failure, return, break and continue. Generic
discovery and [C lowering](../../compiler/src/lowering/emit_c_exceptions.c)
use the same [protected-region plan](../../compiler/src/sema/sema_flow.c).

A local store commits after evaluation. An exception during staging sees
the earlier value. A subsequent failing operation sees the committed
store. A managed copy or weak handle acquisition can fail during staging.
A short-circuit operand contributes a possible failure only on paths that
reach it. An already-present local skips the fallback of `??=`.

Each protected region groups failure paths by exception type. A typed
catch joins only the matching group and any unknown failures. A catch-all
receives the remaining groups. A handler's own throws bypass its siblings.
A rethrow preserves the caught type when known. Unresolved calls retain
an unknown failure path, including one that can escape a typed catch.

The compiler separates argument evaluation from throwing the constructed
exception. Record allocation can raise `OutOfMemoryException` even for an
empty payload. Managed copies and weak acquisitions can also fail this way.
A checked cast can raise `InvalidCastException`. Recognized primitive and
enum conversions contribute their own conversion errors. User methods
with similar names still have unknown effects. See [typed handlers](../../tests/fixtures/typed_handlers.meo).

The walker applies cleanup separately to each exit. Normal cleanup resumes
the pending route with the resulting facts. A throwing finalizer prevents
a pending return or jump from resuming. Existing runtime rules decide
priority when an exception, cancellation or fatal failure is pending.
A pending exception keeps its type when cleanup reports a secondary
exception. Cleanup writes before that second failure still affect the
state observed by the outer handler.

All emitted copies of a finalizer share the intersection of proofs at
region entry and after reachable local stores, including handler writes
and nested cleanup. These points cover changes between runtime checkpoints.
An unreachable write or a skipped `??=` cannot clear a proof. Clearing a
binding and restoring it later still leaves an interruption point between
the two stores. Cancellation and fatal unwinding never feed a catch or
create a normal continuation. See [finalizer entries](../../tests/fixtures/cleanup_entries.meo)
and [interrupted restoration](../../tests/fixtures/reject_typed_handler_restore.meo).

See [failed assignments and guards](../../tests/fixtures/protected_flow.meo),
[nested cleanup and jumps](../../tests/fixtures/protected_exits.meo) and
[managed copy failure](../../tests/fixtures/reject_protected_copy.meo).

## Suspension, captures and mutation

A local proof describes a particular slot. A non-null value stays present
across `yield()` and `await` if the slot is unchanged. A weak local tested
with `is Dog` can still select Dog methods after suspension. The owner may
have destroyed the dog in the meantime. Every weak access still checks
for expiration. Reassigning the local ends the old proof.

| Boundary | What the compiler can rely on |
| --- | --- |
| Yield, await or a call that can run other code | Keep stable local facts. Drop the entry assumption that the method receiver is live. A subsequent `this?.v_number` can be absent. |
| Embedded replacement or destruction | An alias can identify the receiver. Recheck weak targets even when the operation occurs in an atomic block. |
| Field, static or indexed read | A later read can observe different storage. Save a local snapshot to test and use the same value. |
| Closure, task or isolate creation | Apply capture eligibility first. Start each body with independent bindings of their declared types. Repeat any necessary guards inside the body. |
| Resource or native operation | Preserve release contracts, move checks, generation checks and existing suspension restrictions. A type proof grants no ownership or permission to escape. |

The generic discovery scan records possible receiver invalidation even
when it can skip specialization for an entire expression, including a
nested call on the right of an assignment. When discovery is required,
it processes arguments before applying the call effect. Creating a
closure does not execute its body.

Atomic blocks still enforce suspension restrictions. Native calls still
require the existing unsafe context and an explicit `atomic_safe` promise
inside atomic blocks. That promise does not establish receiver liveness.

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
propagate outward. Smart casts use type-specific handler inputs. Resource analysis
conservatively shares the throw state. Uncaught throws propagate outward.
A finally block runs separately for each incoming exit kind. Only normal
cleanup resumes that exit. A cleanup throw propagates instead.

The compiler arena owns snapshots. Loop passes reuse temporary slots by
nesting depth and copy surviving results into the enclosing analysis.
No runtime owner or native ABI changes. Resource analysis unions possible
states. The [independent probe](../../tests/fixtures/flow_paths_probe.h)
intersects proofs to test the same traversal with different merge rules.

## Implementation audit

Source audit updated through 7.6.10. The findings below distinguish
implemented behavior from the target rules above.

| Area | Source evidence | Gap and next action |
|---|---|---|
| Binding identity | [Bindings](../../compiler/src/core/compiler_internal.h#L251) carry a declaration ID. [Local lookup](../../compiler/src/symbols/sema_lookup.c#L45) searches by spelling. [Narrowed lookup](../../compiler/src/symbols/sema_lookup.c#L363) copies a binding. | Resolved in [7.6.1.3](#stable-binding-identities). Copies preserve the origin. |
| Direct tests and joins | [Direct tests](../../compiler/src/sema/sema_flow.c) retain compatible views in nested true branches. | Implemented [continuation joins](#branch-merging-and-guard-clauses). |
| Conditions | [Discovery](../../compiler/src/sema/sema_specialization.c) and [operators](../../compiler/src/lowering/emit_c_operators.c) share [condition outcomes](#boolean-condition-outcomes). | Presence facts reuse these outcomes. |
| Nullable reads | [Presence proofs](#nullable-value-promotion) cover guarded locals, parameters and conditional assignment. | Both arms can establish presence independently. |
| Mutation and control structures | [Control planning](../../compiler/src/sema/sema_flow.c) shares entry, handler and exit proofs across discovery and lowering. | Unknown calls contribute to every possible handler. |
| Ownership flow | [Resource analysis](../../compiler/src/ownership/sema_resource_flow.c) uses shared exit routing and convergence. | Resource states, aliases and release checks stay independent of type facts. |
| Suspension and capture | [Capture construction](../../compiler/src/sema/sema_callable.c) separates slot identities. [Discovery](../../compiler/src/sema/sema_specialization.c) checks skipped expressions for receiver effects. | [Suspension tests](../../tests/fixtures/suspend_proofs.meo) exercise live and expired weak observations. [Capture tests](../../tests/fixtures/capture_proofs.meo) exercise independent invocation slots. |
| Return and cleanup | [Block lowering](../../compiler/src/lowering/emit_c_statements.c) uses shared exit sets. [Jump lowering](../../compiler/src/lowering/emit_c_statement_jumps.c) enforces finalizer boundaries. | 7.6.8 applies cleanup per exit and uses a common input for inlined finalizers. |

### Final consolidation audit

The implementation review found that switch typing, specialization and C
generation each managed arm entry separately. Restoring local facts alone
allowed a call in one arm to invalidate the method receiver in a sibling.
[Shared arm handling](../../compiler/src/sema/sema_flow.c) now restores
the receiver assumption from just after subject evaluation for each arm.
An expression keeps that assumption only if every arm preserves it.
A statement switch preserves the receiver proof only if it was live after
dispatch and every path reaching the next statement preserves it. Normal
arm exits and `break` both count. An unmatched path keeps the dispatch
state. A path ending in `return`, `throw` or an outer loop's `continue` does
not reach the join. A nested switch consumes its own breaks.

A conditional break carries its receiver state independently of the rest of
the arm. A call, suspension or replacement of an embedded receiver before
that break can invalidate the proof even when the rest of the arm is safe.
A break from `try` or `catch` carries the proof through each intervening
`finally`. Normal completion and breaks remain separate until they reach
the switch exit. A finalizer that throws prevents that break from resuming.
Handlers inherit the combined proof of the failures that can reach them.

The [protected switch test](../../tests/fixtures/switch_protected.meo)
shows that local arithmetic and assignments can preserve liveness. Calls,
suspension, indirect stores and operations whose effects are unknown still
discard it. The proof applies at the exit. It does not grant a live receiver
inside a shared cleanup body or extend the receiver's lifetime. See also
the [switch receiver tests](../../tests/fixtures/switch_receiver.meo).

[Generic discovery](../../compiler/src/sema/sema_specialization.c) and
[C generation](../../compiler/src/lowering/emit_c_switch.c) use the same
arm scopes as result type queries. Scopes restore local bindings while
retaining function-wide duplicate declaration checks. The compiler
also shares iteration and catch bindings and the entry rules for loops,
handlers and cleanup. The standalone inference probe uses the same
assignment invalidation as ordinary programs.

C generation still evaluates subjects once, creates and releases pattern
copies, checks weak targets and emits native argument checks. The shared
scope holds compiler references only and creates no runtime owner.

[Independent arms](../../tests/fixtures/flow_consolidation.meo) compare
inferred and explicit calls. [The rejected join](../../tests/fixtures/reject_flow_join.meo)
checks that a potentially suspending arm invalidates the receiver on exit.
[Compiler probes](../../tests/harness/run_probes.py) exercise 70 nested
guard joins and chains of 8, 32 and 64 loop invalidations. These are test
sizes, not language limits.

### Pre-change verification

The unmodified compiler produced matching results on macOS and Linux WSL.
The existing runtime harness ran these fixtures with runtime validation.
Counts are injected allocation failures exercised by the harness, not
leaked allocations or a compiler memory budget.

| Fixture | Result | Failure sites exercised per host |
|---|---|---:|
| [object_casts](../../tests/fixtures/object_casts.meo) | Pass | 28 |
| [object_type_tests](../../tests/fixtures/object_type_tests.meo) | Pass | 16 |
| [object_type_test_noalloc](../../tests/fixtures/object_type_test_noalloc.meo) | Pass | 0 |
| [smart_casts](../../tests/fixtures/smart_casts.meo) | Pass | 11 |

The original six `reject_smart_*` entries in the [rejection manifest](../../tests/harness/rejection_cases.json)
matched their diagnostics. They cover use outside the branch and writes
in a direct assignment, branch, loop, switch or try. Revisit conservative
expectations individually as the proof rules improve.

In the original audit, temporary compile probes used an `Animal w_pet` parameter,
a derived `Dog` with a Boolean `ok()` method and an `int64? v_n` parameter.
They checked C generation only. The table tracks changes since that baseline.

| Probe | Baseline result | Target |
|---|---|---|
| Direct test followed by `w_pet?.ok()` inside the branch | Accepted | Preserve |
| Same access after `yield()` inside the branch | Accepted | Preserve type and independently test expiry at runtime |
| `w_pet is Dog && (w_pet?.ok() ?? false)` | Rejected on Animal | Accepted in [7.6.3](../../tests/fixtures/smart_boolean.meo) |
| `if ((w_pet is Dog) == false) { return; }` then access | Rejected on Animal | Accepted in [7.6.5](../../tests/fixtures/branch_guards.meo) |
| `if (w_pet is Dog) {} else { return; }` then access | Rejected on Animal | Accepted in [7.6.5](../../tests/fixtures/branch_guards.meo) |
| `while (w_pet is Dog)` with access before break | Rejected on Animal | Accepted in [7.6.6](../../tests/fixtures/loop_guards.meo) |
| `if (v_n != null) { int64 v_copy = v_n; }` | Rejected as nullable | Accepted in [7.6.4](../../tests/fixtures/nullable_promotion.meo) |

For future changes, pair accepted programs with unsafe variants that
reassign, expire or escape the tested value. Repeat the baseline on both
hosts with compiler failure recovery, managed copy and release accounting,
sanitizers, leak checks and C interoperability tests.
