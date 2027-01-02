# Semantic analysis and flow facts

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Validate guarded consumption and embedded initialization once during analysis. Report the source operand and offer a fallback or initialization hint. Exercise both via real projects and unsaved documents. The earlier examples below describe the Phase 47 baseline.

## Trace a diagnostic

Start with a minimal project and compare `meo check` with `meo build`.
Keep the first diagnostic, input path and source span. Check whether the
same program fails when a generic argument is explicit, a nullable read
follows a guard or a receiver is accessed through a weak view. A difference
between check and build warrants a review of specialization and lowering.

| Symptom | Start in | Regression evidence |
| --- | --- | --- |
| Wrong source or line | [Source locations](../../compiler/src/source) | [Diagnostic probes](../../tests/compiler/analysis/frontend_diagnostics.py) |
| Proof lost after a guard | [Flow traversal](../../compiler/src/sema/sema_paths.c) | [Nullable projects](../../tests/language/nullable/promotion.py) |
| Different overload or storage check | [Semantic checks](../../compiler/src/sema) | [Generic and collection projects](../../tests/language/generics/collection_arguments.py) |
| Unsafe virtual dispatch in a restricted context | [Effect analysis](../../compiler/src/effects) | [Call-site checks](../../tests/language/semantic_rules.py) |
| Incorrect transfer or expired view | [Ownership analysis](../../compiler/src/ownership) | [Lifetime projects](../../tests/memory/ownership/ownership_audit_lifetimes.py) |

## Rule and test map

The [decision registry](../../compiler/rules/owners.json) identifies rule
owners and consumers. Schema 2 maps decisions to implementation contracts.
The [checker](../../tests/infrastructure/check_rule_owners.py) compares
direct nonrecursive callers in scanned C functions against each contract
and checks the grammar generator for vocabulary macros. A call edge alone cannot
prove operand identity, diagnostic order or cleanup.

The [frontend vocabulary](../../compiler/src/frontend/lexer_vocabulary.h)
feeds keyword reservation, operator scanning and generated editor scopes.
The [syntax project](../../tests/language/syntax/syntax_contract.py)
checks reserved names, separator errors, cast spacing, unsupported operators
and publication rollback. The [identifier scanner](../../compiler/src/frontend/source_identifier.h)
is shared with read-only debugger evaluation. Rename also validates the trial
program in its original scope.

- [Lifetimes](../../compiler/src/sema/sema_lifetimes.c) decides which scalar
  adapters can forward borrowed strings. Native argument emission and wrapper
  generation use the same proof.
- [Literal checks](../../compiler/src/types/sema_types.c) return the checked
  magnitude or floating value to both analysis and C emission.
- [Resource checks](../../compiler/src/sema/sema_capabilities.c) distinguish
  header, resolved signature and call-site release requirements.
- [Debugger evaluation](../../driver/debug/debug_evaluate.c) decodes mapped
  receive fields and delivery status for both watches and variable expansion.
  Compiler flow proof remains separate from observed runtime state.


Start with the failing source expression. Compare analysis and lowering
before changing a rule. The following names are search targets.

| Rule | Where to start | First check and regression |
| --- | --- | --- |
| [Arguments](../language/type-capabilities.md#parameters-and-results) | [Call arguments](../../compiler/src/sema/sema_arguments.c) `require_explicit_reference` | Inspect the actual binding before conversion in [call projects](../../tests/language/ownership/arguments.py) and [generic calls](../../tests/language/generics/collection_arguments.py). |
| [Final writes](../language/variables.md#final-values) and [C pointers](../interop/native-types.md) | [Validation](../../compiler/src/sema/sema_validation.c) `final_write` and [binding](../../compiler/src/sema/sema.c) `validate_native_local` | Distinguish a field from a writable local in [final tests](../../tests/language/variables/final_tests.py) and [native parity](../../tests/language/ownership/arguments.py). |
| [Copies](../memory/copying.md) and [task capture](../concurrency/tasks.md) | [Capabilities](../../compiler/src/sema/sema_capabilities.c) `class_copy_depth` and `require_capture` | Check the class layout and capture role against [type capabilities](../language/type-capabilities.md) and [projects](../../tests/language/semantic_rules.py). |
| [Collections](../language/collections.md) and [iteration](../language/iteration.md) | [Methods](../../compiler/src/sema/sema_expressions.c) `builtin_method_signature` and [loops](../../compiler/src/sema/sema_iteration.c) `resolve_iteration` | Check receiver and element roles in [collection cases](../../tests/language/generics/collection_arguments.json). |
| [Nullable](../language/nullable.md) and [receive proofs](../concurrency/channels.md) | [Flow](../../compiler/src/sema/sema_flow.c) `require_received` and [paths](../../compiler/src/sema/sema_paths.c) | Compare binding IDs at joins in [nullable](../../tests/language/nullable/promotion.py) and [channel projects](../../tests/concurrency/channels/check_channels.py). |
| [Patterns](../language/interfaces.md) and [virtual effects](../concurrency/atomic.md#virtual-dispatch) | [Switch](../../compiler/src/sema/sema_switch.c) `validate_switch` and [effects](../../compiler/src/effects/sema_effects.c) `prepare_dispatch_targets` | Check compatible types and possible targets in [paired projects](../../tests/language/semantic_rules.json). |
| [Transfer](../interop/native-results.md) | [Native arguments](../../compiler/src/sema/sema.c) `bind_native_arguments` | Compare open-owner and borrower paths in [native lifetime tests](../../tests/interop/providers/native_lifetime_tests.py). |
| [Cancellation](../concurrency/async.md) | [Operation runtime](../../runtime/async/async_operation_runtime/00_meo_async_operation_runtime.inc) `meo_io_cancel` | Separate delivery from final provider access in [async smoke tests](../../tests/concurrency/tasks/async_smoke_tests.py). |
| [Publication](../tooling/cli.md#publication-and-failure) | [Package compiler](../../driver/common/package_compile.c) `package_run_build` | Compare published bytes and child exit status in [command projects](../../tests/tooling/cli/driver_commands_tests.py). |

## Changing a call rule

[Specialization](../../compiler/src/sema/sema_specialization.c) resolves the
target and walks expressions and statements. The walk can visit a call during
discovery, effect collection and diagnostic reporting. Keep these passes in
the same order when adding a rule. The [private discovery header](../../compiler/src/sema/sema_discovery.h)
lists the entry points shared by the walk.

- For a new Meo call form, route resolved arguments through
  [discover_arguments](../../compiler/src/sema/sema_arguments.c). Check the
  original binding with `require_meo_arguments` before converting arguments.
  For effects, use `bind_effect_arguments` to distinguish Meo bodies from
  external adapters. Preserve the receiver and constructor context.
- For a [collection operation](../../compiler/src/sema/sema_collection_calls.c),
  distinguish lookup, insertion and replacement. Both built-in methods and
  indexing use `discover_member`. Compare a weak list replacement with an
  indexed write and a null search. A custom indexer follows method rules.
- For native inputs, check `discover_native_arguments` and the adapter's
  binding rules. For [C reply handlers](../../compiler/src/sema/sema_replies.c),
  check provider arguments in `discover_reply` and reachable handler bodies
  in `verify_replies`. Exercise [reply lifetime tests](../../tests/interop/replies/native_reply_lifetime_tests.py).

## Changing a semantic decision

Start with the fact the rule needs. A type relation can run during a
speculative query. A binding or use-site check must wait for resolution.
In [the compiler pipeline](../../compiler/src/core/compiler.c), both check
and emission run discovery and effect analysis. Only diagnostic requests
have a report. A check guarded solely by `meo_context->report` cannot protect
the emitting path by itself.

| Change | Decision owner | What to exercise |
| --- | --- | --- |
| Weak inputs, casts and type tests | [Destination validation](../../compiler/src/sema/sema_destinations.c) checks operands. [Lookup](../../compiler/src/symbols/sema_lookup.c) owns weak compatibility and constructor escape. | Project 95 and the [single-source diagnostic comparison](../../tests/compiler/analysis/frontend_effects.py). |
| Native callback construction | [Argument validation](../../compiler/src/sema/sema_arguments.c) resolves start, stop and handler in `checked_callback_targets`. Effect collection and adapter emission consume these targets. | Callback signature and atomic cases in the [rejection inventory](../../tests/language/diagnostics/rejection_cases.json). |
| Literal range or value conversion | [Type relations](../../compiler/src/types/sema_types.c) define `integer_literal_fits`, `float_literal_fits` and `value_relation`. [Destinations](../../compiler/src/sema/sema_destinations.c) supply context and [validation](../../compiler/src/sema/sema_validation.c) formats diagnostics. | Signed minimum, unsigned negative, subnormal, nullable and collection inputs in [capability probes](../../tests/compiler/analysis/providers/capabilities_probe.h) and [projects](../../tests/language/semantic_rules.py). |
| Weak view or collection compatibility | [Capabilities](../../compiler/src/sema/sema_capabilities.c) classify `weak_reference_relation`. [Inference](../../compiler/src/sema/sema_inference.c) preserves nested element ownership before a concrete shape exists. | Subclass and interface views versus invariant collections in [generic projects](../../tests/language/generics/collection_arguments.py). |
| Write or nullable read | [checked_assignment_target](../../compiler/src/sema/sema_validation.c) checks the destination. [Flow](../../compiler/src/sema/sema_flow.c) updates presence after the RHS and projects `flow_read_type`. | Write, conditional write, shadowing, loop and exception joins in [promotion tests](../../tests/language/nullable/promotion.py). |
| Transfer or escape | [transfer_release](../../compiler/src/sema/sema_capabilities.c) follows the source contract. [Lifetimes](../../compiler/src/sema/sema_lifetimes.c) check local and summarized returns. [Resource flow](../../compiler/src/ownership/sema_resource_flow.c) tracks possible owner states. | Distinguish local, field and result transfers. Include failures in [resource flow tests](../../tests/interop/resources/native_resource_flow_tests.py). |
| Suspension or virtual call | [Effects](../../compiler/src/effects/sema_effects.c) own `require_effect_region` and `prepare_dispatch_targets`. [Channel validation](../../compiler/src/sema/sema_validation.c) identifies blocking operations. | Compare exact and virtual receivers in [effect probes](../../tests/compiler/analysis/frontend_effects.py) and [offline async tests](../../tests/concurrency/tasks/async_smoke_tests.py). |

Use [diagnostic probes](../../tests/language/diagnostics/providers/diagnostic_probe.h)
to prove a source error is reported without opening a C stream. Pair these
with a project that checks both profiles, rollback and recovery. Keep
representation and runtime safety checks in lowering when the actual
pointer, presence bit, receiver or native storage is needed.

### Following an expression through analysis

Discovery records result ownership on resolved uses. `expression_ownership`
in [capabilities](../../compiler/src/sema/sema_capabilities.c) joins switch
and fallback results without evaluating them or changing inference.
`require_callable_store` rejects fresh environments in handle storage;
`require_argument_ownership` checks resolved argument roles and capturing
literals after argument binding. Early named diagnostics retain their
wording. Scoped native borrows keep their dedicated contracts.

`require_native_constructor` and `require_embedded_callable_create` in
[validation](../../compiler/src/sema/sema_validation.c) own source shapes.
Discovery checks integer inputs and captures before lowering.
`require_native_array` rejects incompatible native storage before header
processing; native ABI layout, staged storage and dynamic bounds remain
at their existing boundaries. The
[ownership projects](../../tests/language/ownership/expressions.py) pair
these decisions with rollback, repair and a real C provider.

| Source decision | Shared owner and retained lowering work |
| --- | --- |
| Constructor identity | `require_constructor_identity` checks class, collection and runtime identities; dedicated factories retain their contracts. |
| Record destinations | `require_struct_place` checks addressability alongside shared write/finality gates. Lowering computes addresses and revalidates optional writes. |
| Runtime methods | `require_runtime_arguments` supplies shape and expected types; discovery uses `discover_value`. Worker, wait and readiness adapters use their dedicated resolvers in every mode. |
| Native inputs | `plan_native_arguments` checks scalar, array, pointer-slot, resource, transfer and output compatibility. Lowering owns staging, dynamic aliases, acquisition and copyback. |
| Templates | `require_template_value` and discovery validate operands and resolve formatters before effect sealing. The writer consumes the resolved formatter. Grammar recovery and generic token scanning stay separate. |
| Resource flow | One pass runs after dispatch/effect sealing, before check completion or emission. Analysis supplies owner/class facts and rechecks cursor proofs after later specializations. |

Native plan records contain semantic sources/types, not C addresses. Rebuild
them for each binding traversal; never cache local bindings on reusable
syntax. The [factoring projects](../../tests/language/ownership/factoring.py)
cover these contracts, callable imports, publication rollback and editor repair.

The [rule ownership guide](rule-ownership.md) records policy owners and their consumers.

1. [Discovery](../../compiler/src/sema/sema_specialization.c) supplies the
   expected type and resolves the operation. Use `hint` or `inference_hint`
   while inferring operands. Keep unresolved input distinct from `VOID`.
   Avoid committing a default literal width before resolving generic calls.
2. [Expression typing](../../compiler/src/sema/sema_expressions.c) provides
   `expression_storage_type` for the slot and `expression_value_type` for
   the current read. [Destination checking](../../compiler/src/sema/sema_destinations.c)
   uses `value_at_use` to contextualize numeric literal trees. A typed
   variable retains its width. Read the left operand before the right
   operand can change flow. Check the fallback of `??` against the slot
   and the resulting expression against its consumer.
3. `check_value_at_use` applies `value_relation` to the base type and
   presence together. The diagnostic role supplies wording. Switch arms
   are checked inside their scopes. Resolved callable references, native
   adapters, embedded construction and weak inputs have their own checks.
   Keep `require_invocation` and `require_channel_limits` in
   [validation](../../compiler/src/sema/sema_validation.c).
   Check local ownership with `require_local_initializer` before entering
   a closure body. `require_closure_context` checks the expected callable
   signature. Task and isolate initializers use `require_task_initializer`.
4. Preserve origin through a cast. Record the destination class on the
   cast before leaving discovery. Field resolution uses that class to
   distinguish an embedded child from an independently owned weak target.
   [Lifetime analysis](../../compiler/src/sema/sema_lifetimes.c) follows
   the original owner through the operand and forwarding summaries.
5. Extend the [expression cases](../../tests/language/expression_cases.py)
   with an equivalent literal and computation. Run `phase32` for projects,
   `phase30-9` for weak returns, `lsp-reuse` for in-memory edits and
   `context-leaks` with `effect-diagnostics` for the check-only API.
   Include a legal program and verify release/debug behavior after repair.

### Sealed dispatch and readiness factories

Resolve generic bodies before computing dispatch cases. Keep one case per
concrete receiver in traversal order, including inherited implementations.
The effect graph may deduplicate identical methods. The [C dispatcher](../../compiler/src/codegen/c/emit_c_dispatch.c)
needs every receiver. It reads `Function.dispatch_cases` and records C
reachability without appending semantic calls. Generated native adapters
still check their direct region restrictions.

[Factory discovery](../../compiler/src/sema/sema_arguments.c) records
`Statement.ready_factory` in the concrete body. Lowering evaluates the
parent, arguments and timeout in source order. Keep both kinds of resolved
state in the invocation arena and out of persistent editor state.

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
is known. The [semantic probe](../../tests/language/expressions/providers/semantic_expression_probe.c)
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

The [multi-view regression](../../tests/language/nullable/runtime/smart_views.meo) covers
inferred and explicit calls, class fields, assignment and expiry after
the owner clears an embedded child. Its rejection cases check reassignment,
scope exit, wrong specialization, ambiguity and unsafe member access.

## Boolean condition outcomes

In 7.6.3, [condition analysis](../../compiler/src/sema/sema_flow.c) splits
a snapshot into true and false outcomes. A direct test contributes a
positive view only on success. Prefix `!` and comparisons to Boolean
literals can exchange the outcomes. Resource analysis shares this
normalization, including for `!resource.isOpen()`.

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

The [Phase 48 contract](../language/nullable.md#phase-48-contract) removed
source-declared nullable values. Earlier versions tracked declaration-level
promotion for nullable locals. Internal optional results still carry a
presence bit. Guarded projections and lookup results must preserve that bit
until the program consumes absence. A weak handle can expire independently
of any previous successful read.

[Assignment admission](../../compiler/src/sema/sema_validation.c) resolves
the destination and checks write permission before source discovery.
Discovery and lowering both consume the binding and source for this write.
The child check resolves construction only after the destination has passed.
A failed replacement must leave the previous child intact.
[Project regressions](../../tests/language/ownership/initialized_children.py)
exercise replacement, weak expiry and guarded collection access.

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
[Iteration effects](../language/iteration.md#control-flow-and-effects) distinguish
one-time source evaluation from per-step item acquisition. A failed copy
after `continue` reaches a handler with the merged loop facts.
During discovery, resolve loops in a protected body before planning its
handlers. Restore the entry facts for that analysis so an exception
computing the source sees the state before the loop body runs.
An enclosing loop can reach a nested traversal first. Follow declared
storage through fields and built-in indexes without evaluating expressions
or committing speculative bindings. Follow unambiguous weak return types
and use the same item-copy test as the resolved plan. Keep constructor
failures at entry. A [cursor proof](../language/iteration.md#control-flow-and-effects)
can limit repeated calls to allocation failures. Provisional cursor summaries expire after
specialization discovery. Final flow analysis checks the complete dispatch
set. During a check-only request, [cursor analysis](../../compiler/src/sema/sema_iteration.c)
records which functions used an optimistic result. [Specialization](../../compiler/src/sema/sema_specialization.c)
revisits affected bodies in `recheck_cursor_proofs` without collecting duplicate
effects or editor events. Unknown steps keep all exception routes. See
[the late implementation regression](../../tests/language/collections/invalid/reject_iteration_flow_late.meo).
A return or uncaught throw contributes to neither header nor normal exit.
See [condition tests](../../tests/language/control/runtime/loop_guards.meo),
[exit tests](../../tests/language/control/runtime/loop_exits.meo) and
[dependent invalidations](../../tests/language/control/invalid/reject_loop_cascade.meo).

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

The [nested coverage tests](../../tests/language/collections/runtime/nested_coverage.meo)
exercise Booleans, local enums, function results and changes
to generic arguments on a back edge. A [nullable function result](../../tests/language/expressions/invalid/reject_coverage_call.meo)
can still be unmatched after both Boolean cases. A [store](../../tests/language/expressions/invalid/reject_coverage_reset.meo)
cancels the earlier presence proof.

Expression inference, specialization discovery and [both C switch forms](../../compiler/src/lowering/emit_c_switch.c)
apply the same arm facts. Expression arms contribute a result without
promoting the enclosing scope. Generated code evaluates the subject once.
Each arm owns its pattern copies and weak handles until automatic cleanup.
See [weak expiry](../../tests/language/control/runtime/pattern_flow.meo) and
[nullable exits and managed copies](../../tests/language/control/runtime/pattern_exits.meo).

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
with similar names still have unknown effects. See [typed handlers](../../tests/language/numbers/runtime/typed_handlers.meo).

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
create a normal continuation. See [finalizer entries](../../tests/memory/allocations/runtime/cleanup_entries.meo)
and [interrupted restoration](../../tests/language/numbers/invalid/reject_typed_handler_restore.meo).

See [failed assignments and guards](../../tests/language/classes/runtime/protected_flow.meo),
[nested cleanup and jumps](../../tests/language/classes/runtime/protected_exits.meo) and
[managed copy failure](../../tests/language/classes/invalid/reject_protected_copy.meo).

## Suspension, captures and mutation

A local proof describes a particular slot. A non-null value stays present
across `yield()` and `await` if the slot is unchanged. A weak local tested
with `is Dog` can still select Dog methods after suspension. The owner may
have destroyed the dog in the meantime. Every weak access still checks
for expiration. Reassigning the local ends the old proof.

| Boundary | What the compiler can rely on |
| --- | --- |
| Yield, await or a call that can run other code | Keep stable local facts. Drop the entry assumption that the method receiver is live. A subsequent `this?.numberValue` can be absent. |
| Embedded replacement or destruction | An alias can identify the receiver. Recheck weak targets even when the operation occurs in an atomic block. |
| Field, static or indexed read | A later read can observe different storage. Save a local snapshot to test and use the same value. |
| Closure, task or isolate creation | Apply capture eligibility first. Start each body with independent bindings of their declared types. Repeat any necessary guards inside the body. |
| Resource or native operation | Preserve release contracts, move checks, generation checks and existing suspension restrictions. A type proof grants no ownership or permission to escape. |

Discovery walks every concrete body. It processes arguments before
applying the receiver invalidation of a call, including a call on the
right of an assignment. The preliminary flow scan only decides whether
to copy an expression for speculative inference. Creating a
closure does not execute its body.

Atomic blocks still enforce suspension restrictions. Native calls still
require the existing unsafe context and an explicit `atomic_safe` promise
inside atomic blocks. That promise does not establish receiver liveness.

## Shared control flow

The compiler uses the [path API](../../compiler/src/sema/flow.h)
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
states. The [independent probe](../../tests/language/control/providers/flow_paths_probe.h)
intersects proofs to test the same traversal with different merge rules.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
