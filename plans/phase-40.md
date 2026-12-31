# Phase 40 — Expression semantics and lifetime enforcement

> **Status:** implemented with verification notes · **Authority:** work order · **Owner:** compiler and verification

## Outcome

Reject a provably expired weak return even when a cast intervenes between
a forwarding call and an embedded field. For the same complete program,
compiler settings and package graph, give check-only analysis, editor
analysis, check, build and run the same source-language decisions. Preserve
the behavior and evaluation order of valid programs.

Follow [AGENTS.md](../AGENTS.md), the [V1 rule hierarchy](../docs/language/principles.md#which-rule-governs)
and the [Phase 39 migration record](phase-39.md#implementation-record).
This work enforces existing rules. Preserve public APIs, ABI, explicit
ownership, used-specialization checking, runtime weak expiry and checked
arithmetic. Keep the Clang/LLD pipeline and serialized package publication.
No new syntax, implicit conversion, automatic borrow or generic policy is
authorized. If the handbook, tests and implementation leave a choice open,
record the smallest example and request a decision on that case. Continue
independent work.

## Evidence and order

The initial audit used Windows x64 and temporary projects. These are
starting observations to reproduce on both hosts. The Phase 39 suite
covered its recorded rejection inputs. It did not establish that replacing
an expression with another of the same type preserves the decision.

| ID | Observed case | Current behavior | Required result and owner |
| --- | --- | --- | --- |
| L1 | Forward local owner through identity, cast, then read embedded child | Check and build accept. Returned weak handle is expired. | Reject proven local return in 40.0. Extend provenance tests in 40.5. |
| T1 | `int64 v_n = 1 == 1;`, `string v_s = !false;`, `bool v_b = -1;` | Check accepts, emission rejects | Validate computed results in 40.1–3 |
| T2 | `1 + true`, `1 == true`, `-true`, mixed float widths | Check accepts, emission rejects | Diagnose the invalid operand in 40.2 |
| T3 | Weak local assigned to `int64` or comparison assigned to an integer field | Check accepts, build rejects | Enforce destination category in 40.3 |
| N1 | `int64? v_n = null; bool v_b = v_n ?? 0;` or pass `v_n ?? false` to an integer parameter | Check accepts, emission rejects | Validate fallback and result separately in 40.4 |
| C1 | Read `List<int64>` element into `bool` | Check accepts, build rejects. A wrong insertion is already rejected. | Validate index, stored item and read result independently in 40.3–4 |
| M1 | `float32` or `bool` receiver calls `fake()` | Check accepts, emission reports an object-reference error | Resolve receiver and diagnose the unknown method in 40.6 |
| S1 | `v_number + 2;` as a statement | Check accepts, build rejects | Apply statement rules in 40.6 |
| G1 | `identity<int64>(true == false)` | Check accepts, build rejects | Check substituted argument types in 40.7 |
| A1 | `Task<int64>` or `Isolate<int64>` returns a comparison, or `await` of an integer task initializes `bool` | Check accepts, build rejects | Validate body and consumer separately in 40.7 |
| A2 | `Sender<int64>` sends a comparison, or `Channel<int64>` uses a Boolean capacity | Check accepts, build rejects | Validate payload and constructor slots in 40.7 |

Start with the isolated L1 fix. Build the comparison harness alongside
40.0 and expand it at each step. Land the fact contract before broad
operator and destination changes. Review remaining paths after migration.
Keep each step independently testable and reversible.

## 40.0 — Freeze evidence and repair the ownership regression

- [x] Capture the exact source state, compiler identity, installed stdlib
  revision, Clang and host. Keep a separate Phase 39 installation for
  comparison. Preserve uncommitted work. Run quick and reproduce the table
  before modifying the affected checks. Record status, first diagnostic,
  source range and whether an artifact was produced.
- [x] Add a failing real-project regression and a check-only case for this
  [weak-return rule](../docs/language/classes.md#weak-object-returns).

```meo
class Item {}
class Box { Item e_item; }

weak Box identity(Box w_box) { return w_box; }

weak Item bad() {
    Box s_box = new Box();
    s_box.e_item = new Item();
    Box w_box = s_box;
    return (identity(w_box) as Box)?.e_item;
}

void main() { Item w_item = bad(); }
```

- [x] In [specialization](../compiler/src/sema/sema_specialization.c),
  trace the early return from `CAST` past the old `lifetime_class` write.
  Preserve the resolved cast target before leaving the branch. Remove the
  unreachable write. Keep `TYPE_TEST` Boolean. Preserve operand provenance,
  visibility checks, constructor escape checks and single evaluation.
- [x] Verify [lifetime evaluation](../compiler/src/sema/sema_lifetimes.c)
  sees the embedded field and its origin. Reject the uncast, `as` and
  `as?` variants with the existing expired-owner diagnostic. Check a local
  alias and a forwarded parameter owned by the caller. The caller-owned
  case must build and observe the live child. Check failed optional casts
  and throwing casts retain their distinct runtime behavior.

**Exit** — Both hosts reject L1 before C generation. A legal weak view
still expires normally when its owner releases it. Keep this fix separable
from the rest of Phase 40.

## 40.1 — Define what an analyzed expression guarantees

- [x] Trace `discover`, `hint`, `expression_value_type`,
  `expression_storage_type`, `flow_read_type` and lowering for each
  expression kind. Map each fact to its producer, earliest reliable point,
  consumers and missing-information behavior in the
  [semantic guide](../docs/internals/semantic-analysis.md).
- [x] Define a private query using existing resolved nodes and IDs where
  possible. Separate requested context from actual result. Distinguish
  storage type, current read type, optional presence, value or reference
  category, referent and collection shape, callable signature, lifetime
  origin and resolved operation. Reuse effect summaries by identity.
- [x] Distinguish unresolved inference, incomplete editor input, an invalid
  program, a void result and a resolved value. Speculative queries must
  avoid diagnostics, allocations of new specializations, effect duplication
  and mutation of flow facts. Require a definite answer before committing
  a complete program. Preserve the first real error on recovery.
- [x] Keep invocation state in [CompilerContext](../compiler/src/core/context/compiler_context.h).
  Avoid caching flow-dependent reads across branches, writes, loop visits,
  generic instances or invocations. Preserve single evaluation and restore
  borrowed state on all exits. Measure before adding any persistent fields.

**Exit** — A focused probe can distinguish a nullable slot from its
promoted read, a contextual literal from a typed variable, and a weak
view from its owner without invoking the C writer.

## 40.2 — Validate operators and operands

- [x] Consolidate `discover_binary`, `check_operand` and
  [expression queries](../compiler/src/sema/sema_expressions.c) with the
  rules in [types](../docs/language/types.md). Inventory unary signs,
  logical negation, arithmetic, comparisons, equality, flags, string
  operations, short-circuit logic and type tests.
- [x] Check both inputs against the operator contract. Derive the result
  independently of the receiving slot. Reject T2 even when the destination
  matches the operator's normal result. Pin the offending operand or
  operator span. Avoid a misleading downstream destination error.
- [x] Pair failures with valid signed minima, contextual integer and float
  literals, explicit numeric conversions, same-enum equality, flags and
  nullable comparisons in both orders. Keep constant-expression eligibility
  separate from ordinary expression typing. Preserve short-circuit flow,
  checked runtime overflow, floating-point semantics and evaluation order.

**Exit** — T2 fails during analysis. Positive controls agree in debug and
release, including side-effect counts and runtime arithmetic failures.

## 40.3 — Validate every destination

- [x] Audit all callers of `discover_value` and `discover_destination` in
  [destinations](../compiler/src/sema/sema_destinations.c),
  [arguments](../compiler/src/sema/sema_arguments.c) and
  [collection calls](../compiler/src/sema/sema_collection_calls.c).
  Replace expression-kind exclusions and blanket weak/object skips with
  explicit compatibility decisions. A diagnostic role may improve wording
  without changing the legal set of inputs.
- [x] Use the same relation for locals, fields, static initializers,
  assignments, returns, switch arms, positional and named arguments,
  constructors, methods, callable invocations and collection operations.
  Preserve special rules for final writes, native slots and constructor-only
  positions. Avoid using the intended destination as proof of the result.
- [x] Check reference shape, ownership and nullability separately. Ordinary
  Meo arguments accept values and weak references. Reject direct strong
  and embedded arguments, including nested expressions and generic calls.
  Preserve legal explicit weak observations and receiver syntax.
- [x] Cover list, map and set keys, values, search inputs, indexing and
  nested shapes. Retain literal-null rejection for weak storage and the
  distinct rules for searches and dynamic expiry. Test weak, embedded and
  value slots separately. Preserve record/class separation.

**Exit** — T1, T3 and C1 fail in check-only analysis. Equivalent legal
expressions work across all applicable destinations. Inserting, reading
and returning the same element type use consistent compatibility rules.

## 40.4 — Combine nullable proofs with destination checks

- [x] Review [flow](../compiler/src/sema/sema_flow.c) and
  [nullable rules](../docs/language/nullable.md). For `INDEX`, `AWAIT`
  and `??`, validate the actual base type as well as presence. Check a
  fallback against the left operand and then check the combined result
  against its destination. Preserve lazy evaluation and throwing fallbacks.
- [x] Cover `?.`, `??=`, switch arms, guarded parameters, stored presence,
  field mutation, alias invalidation, loop back edges, exception paths and
  suspension. Preserve nullable storage after promotion and keep weak
  liveness independent of nullable value presence.
- [x] Pair N1 with valid nullable destinations, valid non-null fallbacks,
  incompatible present values, optional results and conditional writes
  where only some normally completing arms guarantee presence.

**Exit** — A proof of presence cannot authorize an incompatible base
type. Previously valid promotion and subsequent assignment of null work.

## 40.5 — Follow ownership through composed expressions

- [x] Extend L1 to inherited and interface views, generic identity,
  bound methods, aliases, embedded grandchildren, collection elements and
  call chains. Test both local and caller-owned origins. Follow known
  forwarding summaries across modules and late dispatch targets.
- [x] Verify casts preserve origin while changing the visible type.
  Embedded children depend on the parent. Weak fields can observe an
  independent owner. A weak collection's lifetime alone cannot establish
  its elements' lifetimes. Include mixed-origin branches and unknown
  targets under the existing proof standard.
- [x] Check constructor `this`, capture eligibility, native borrows,
  explicit transfers, final writes and copyback. Verify cleanup on
  rejection, throw, cancellation, replacement and allocation failure.
  Preserve runtime expiry and evaluate each receiver and key once.

**Exit** — Every proven local escape fails at the source. No legal
caller-owned observation is rejected solely because its wrapper is local.
Tracked allocations return to zero and release counts remain correct.

## 40.6 — Complete method, constructor and statement checks

- [x] Distinguish a recognized primitive operation, an invalid operation on
  a known primitive and an unresolved receiver. Resolve primitive, enum,
  collection, class and native calls before lowering. Validate receiver
  syntax, visibility, arity, labels, conversions and generic arguments.
  For M1 report the actual receiver type and method name at the method.
- [x] Review default, explicit and specialized constructors, `super`,
  built-in factories and task/channel construction. Give each resolved
  operation a single signature owner. Preserve native adapter checks that
  require concrete ABI or target information.
- [x] Move source-level statement eligibility from
  [statement lowering](../compiler/src/lowering/emit_c_statements.c) to
  semantic validation. Reject S1, bare literals and other prohibited
  discarded expressions. Preserve legal discarded call results, yield,
  assignments, existing await forms and temporary cleanup.

**Exit** — Unknown methods and invalid statements fail before lowering.
Valid calls with discarded managed results retain deterministic cleanup.

## 40.7 — Apply the rules to specialization and concurrency

- [x] Check G1 after substitution for explicit and inferred generics,
  imported functions, constructors, generic methods, callable signatures
  and expected-result inference. Cover contextual literals and invariant
  collection shapes. Keep unused generic bodies under the approved policy.
- [x] Validate task and isolate return expressions against their declared
  results on every completing path. Check awaited results independently.
  Compare direct literals, equivalent computations and valid payloads.
- [x] Validate channel constructor arity and each argument type, sender
  payloads, receive results and endpoint permissions. Check scalar and
  record snapshots, top-level record receives and class restrictions.
  Preserve runtime capacity, close, cancellation and transfer behavior.
- [x] Recheck atomic suspension, indirect yielding calls, isolate captures,
  unsafe permissions and native borrows. An unsafe context must not suppress
  ownership, type, lifetime or suspension restrictions. Keep one effects
  graph and avoid duplicate edges during flow revisits.

**Exit** — G1, A1 and A2 fail in analysis. Passing a Boolean literal and
passing an equivalent comparison to the same integer slot agree. Legal
tasks, isolates, channels and generic programs still run.

## 40.8 — Audit analysis modes and remaining late decisions

- [x] Classify every use of `meo_context->report`, `effect_discovery`,
  diagnostic roles and fallback types that can alter a language decision.
  Trace early returns, missing arguments, unresolved operations and
  helper calls in lowering. Record file, symbol, controlling fact, reason
  and test for every retained mode difference.
- [x] Keep reporting, editor recovery, native adapter availability,
  generated symbol collisions, target support and dynamic runtime checks
  explicit. Compare complete inputs separately from incomplete buffers.
  Preserve safe internal consistency checks in release builds.
- [x] Ensure lowering consumes validated decisions and cannot silently
  invent a conversion, grant ownership or select a new specialization.
  Add architecture negative controls where a dependency boundary changes.
  Review each edge in [architecture.edges](../scripts/architecture.edges)
  and register any new units in [compiler_sources.py](../scripts/compiler_sources.py).

**Exit** — Every remaining difference has a documented dependency and
regression. No unexplained check/build discrepancy in the selected matrix.

## 40.9 — Permanent regression matrix and sign-off

### Test design

Use [feature-owned tests](../tests/README.md), the existing
[project rollback helper](../tests/support/rollback.py), the
[check-only probe](../tests/compiler/analysis/frontend_effects.py) and
[semantic projects](../tests/language/semantic_rules.py). Extend
[optional-call lifetime tests](../tests/language/nullable/optional_calls.py)
for L1. Register coverage and prerequisites in the
[test inventory](../tests/test_inventory.json).

- [x] Build a deterministic table of expressions, effective types,
  compatible and incompatible destinations, expected diagnostics and
  applicable contexts. Give each case a stable ID and print the complete
  reproducer on failure. Derive expectations from approved rules.
- [x] Include literals, locals, fields, unary and binary operations,
  type tests, casts, calls, indexing, coalescing, switch and await.
  Cross each family with applicable local, field, return, argument,
  collection and concurrency positions. Pair legal and illegal examples.
  Use focused combinations for ownership chains and flow-sensitive cases.
  Report uncovered combinations and reasons for exclusions.
- [x] Keep small representative pairs in quick. Run the full deterministic
  matrix in a focused group. For each fixed user-visible bug create a real
  project with `meo create cli`, check, build both profiles and exercise
  run or the relevant CLI path. Compare output, side effects, first error,
  status, path and line. Verify API spans separately. Check editor analysis
  with the same complete sources. Never execute a stale binary as success.
- [x] Prove rejection precedes writer entry. Preserve previously published
  release/debug images and libraries after failures. Correct the input and
  rebuild. Exercise compiler reuse after rejection and allocation failure.
  Require zero final tracked allocations. Compare baseline acceptances as
  well as rejections. Review every changed diagnostic individually.
- [x] Record counts of intended corrections, unexpected differences,
  accepted controls, rejected cases and skips by host. Recheck the Phase 39
  generic and nullable measurement inputs plus a composed lifetime case.
  Compare repeated-check time, peak tracked bytes and traversal counts.
  Investigate unexplained growth or duplicate discovery.

### Execution sequence

Use [installation](../docs/getting-started/installation.md) and
[verification](../docs/internals/verification.md) for current prerequisites.
Build matching baseline and candidate installations. Start with quick,
run the nearest focused groups after each change, then repeat the complete
selection on Windows x64 followed by Linux through WSL. Run one group at
a time with the package guard active. Stop on an alarm. Keep the context
probe and its consumers in the same invocation.

```powershell
python -B tests/run.py quick --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id phase30-9 --id phase36 --id phase34 --id phase33 --id phase32 --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id phase30 --id phase30-6 --id phase31 --id async-smoke --id final-values --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id native-resource-flow --id native-lifetimes --id native-reply-lifetime --id native-reply-layout --id native-call-plans --id native-transfers --id native-worker --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id context-leaks --id resolved-program --id effect-diagnostics --id lsp-reuse --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/language/diagnostics/run_rejection_tests.py --compiler dist/meo.exe --reference $baseline --scratch dist/phase40-rejections
python -B tests/compiler/analysis/frontend_diagnostics.py --candidate dist/meo.exe --reference $baseline --save dist/phase40-diagnostics
python -B tests/infrastructure/check_architecture.py
python -B tests/check_inventory.py
python -B scripts/check_docs.py
git diff --check
```

Set `$baseline` to the retained compiler executable. Substitute actual
candidate paths and use Linux-native tools under WSL. Include the new
matrix group, relevant arithmetic, editor, ABI and publication groups
from the inventory, distribution verification and the example checker
for changed handbook examples. Compare unchanged rejection cases against
the baseline. Track newly rejected inputs and deliberate diagnostic
improvements separately without weakening the comparison. Exclude stress,
live TCP and the 10.10 rerun unless explicitly requested. Test macOS-only
changes on the designated host if applicable.

### Completion record

- [x] For each finding record the rule, original behavior, implementation
  owner, regression IDs, before/after outcomes and any retained exception.
  Update the semantic map, roadmap and plan index when verified.
- [x] Record source and installation identities, commands, evidence paths,
  performance and allocation results. Separate passed, failed, skipped,
  unsupported and unrun checks. Keep generated evidence out of tracked files.
- [x] Close only when every confirmed issue has a regression, both required
  hosts pass, no unexplained behavior change remains and all language
  decisions have an approved basis. Document remaining limits explicitly.

## Implementation record

### Baseline and ownership fix

The retained Windows baseline is the revision 70 installation identified
by `dist/p39-install-path.txt`. Its WSL counterpart is `39install2`.
The working-tree snapshot including prior uncommitted work is
`dist/40base.zip` with SHA-256
`78de5533c2479d0e9294f1a640a3e039b800d7937b3e7f39124b1cbe6efaa4b8`.
Generated evidence remains local. The baseline API accepted 37 of the
first 49 negative inputs, including the four L1 cast variants. Adding
controls for Boolean arithmetic, concatenation, literal receivers,
closure ownership and exception locals expanded the corpus to 62.

The cast branch returned before storing the target class. It now records
that class at resolution. The existing lifetime evaluator follows the
operand's origin while field discovery identifies embedded children
through the resolved view. The optional-call project covers forwarding,
both casts, local aliases, legal caller-owned returns, subsequent expiry,
null on mismatch and a caught failed cast. No runtime lifetime rule changed.

### Review of decision owners

| Finding | Implementation and first applicable check | Permanent evidence |
| --- | --- | --- |
| L1 | `discover` records `lifetime_class` before visiting a following field. `evaluate` retains the owner across casts. | `origin-*` cases and `phase30-9` |
| T1, T3, C1 | `value_at_use` contextualizes numeric literal trees. `check_value_at_use` compares the actual base and presence with the destination via `value_relation`. Weak inputs to primitive slots no longer bypass compatibility. | Literal, unary and comparison variants across eight destinations, weak, read, test and return cases |
| T2 | `discover_binary` validates the operator and right input against the left read. Concatenation requires a text operand. `NEGATE` distinguishes flags from arithmetic. | Arithmetic, equality, mixed, negate, bool-add, concat and numeric-text |
| N1 | Check the fallback against left storage and the complete coalescing expression against its consumer. | Fallback and fallback-input, `phase33` |
| M1, S1 | `builtin_arguments` diagnoses a missing method on a known primitive. `require_invocation` governs discarded expressions. | Named and literal receivers, computed numeric receiver, statement and literal-statement |
| G1, A1, A2 | Argument binding, body returns and channel sends use value destinations. `require_channel_limits` checks shape before checking two integer inputs. | Generic, task, isolate, sender, await, capacity and bytes |
| Additional local and callable cases | `require_local_initializer` checks exception binding and callable ownership. `require_closure_context` checks ordinary closure arguments separately from task initialization. | Closure, task, strong-callable and exception-local variants |

Use the [shared inputs](../tests/language/expression_cases.py) with
[project checks](../tests/language/semantic_rules.py),
[optional calls](../tests/language/nullable/optional_calls.py),
[the API probe](../tests/compiler/analysis/frontend_effects.py) and
[editor edits](../tests/tooling/lsp/lsp_reuse_tests.py). The editor
replaces one open buffer repeatedly, checks the first diagnostic and
version, then restores a clean file. The API probe checks the primary
range and live allocations. The project harness compares check and both
build profiles, verifies prior executable bytes and runs the repaired
program. Full coverage is part of the existing groups. Quick CLI runs
select three expression cases and the LSP test uses the whole table.

### Mode and dependency audit

- `sema_destinations.c` has no report-specific or expression-kind allowlist
  for ordinary scalar compatibility. A role supplies diagnostic wording.
  A switch validates each arm under its own bindings. Weak destinations,
  embedded construction, native adapters and contextual callable references
  have dedicated validators. An unavailable inferred type by itself does
  not imply a legal conversion.
- `sema_arguments.c` checks native and callable slots, including missing
  arguments, in both modes. `sema_specialization.c` checks function
  targets, channel inputs and default constructors before lowering.
  The remaining report-sensitive owner exposure uses conservative alias
  information for resource analysis. Readiness factories are resolved
  during discovery and diagnostic revisits. `sema_iteration.c` records
  provisional cursor users for check-only revalidation. Emitting builds
  recheck expanded loops. Effect collection remains single-shot.
- Lowering shares statement, closure and channel guards. It still checks
  actual native storage, generated adapter availability, ABI layout and
  writer failures. Dynamic expiry, bounds, arithmetic, allocation and
  cancellation remain runtime obligations. See the [late-check inventory](phase-39.md#late-check-inventory).
- Reused the invocation's resolved expressions, IDs and flow state.
  No new persistent cache, compiler source unit, graph or API was needed.
  Removed five obsolete context access permissions individually.

### Verification and limits

Ran the execution sequence above on Windows x64, then Linux x64 in WSL.
Repeated it after extending coverage for closures, literal receivers and
exception bindings. Final installations used stdlib revision 70 and the
same Clang/LLD distribution inputs as their respective baselines. The
Windows candidate location is in `dist/p40-install-path.txt`. WSL used
`40work3` and `40install3`. In addition to the named commands, ran
`native-projects`, `native-unit-lifetimes`, `runtime-emissions` and
`tests/language/nullable/optional_calls.py --only allocations` with the
rebuilt compiler. Quick and focused selections overlap.

| Final evidence | Windows x64 | Linux WSL |
| --- | --- | --- |
| Distribution verification | Passed | Passed |
| Quick commands | 43 passed | 43 passed |
| Focused commands including native and runtime checks | 21 + 3 passed | 24 passed |
| Phase 39 API accepts among 62 invalid examples | 50 | 50 |
| Phase 40 API rejects with expected diagnostic | 62 | 62 |
| Editor diagnostic updates followed by clean repair | 62 passed | 62 passed |
| Complete single-file API suite including the new cases | 775 passed | 775 passed |
| Existing baseline emission comparisons | 772 matched | 772 matched |
| Frontend comparison and preserved output | 9 passed | 9 passed |
| Documentation examples skipped for declared prerequisites | 25 | 25 |

All 56 expression cases and six ownership variants ran through projects.
Twelve negative controls already failed correctly in Phase 39. The 50
corrections count input variants, not independent defects. In a separate
Windows API comparison, the final probe retained acceptance of 742
baseline single-file inputs under the probe size limit. The project
groups cover positive, negative, imported, debug/release and recovery
paths. The lifetime project finished with zero tracked bytes after
176 allocation attempts and passed 174 compiler failure injections.

No failed or unsupported groups remained in the selected runs. WSL ASan
warned that support for `makecontext` and `swapcontext` is incomplete.
No macOS-specific code changed. macOS, stress, live TCP and the 10.10
rerun were outside this selection. The matrix samples meaningful
combinations. It does not enumerate all possible nested expressions or
prove equivalence for incomplete editor buffers. Owner-only initializers
and record transfers require their own contexts and stay in feature tests.

### Repeated analysis measurements

An instrumented Linux probe counted nonempty `discover` visits and
measured CPU time over five batches of 150 check-only calls per input
with Clang at O1. Both builds finished each sample with zero tracked
bytes. Peak allocation and visit counts were identical across builds.

| Input | Phase 39 median µs | Phase 40 median µs | Peak bytes | Visits per check |
| --- | ---: | ---: | ---: | ---: |
| Forwarded cast and caller-owned child | 50.773 | 48.453 | 49,152 | 11 |
| Generic identity calls | 26.753 | 25.480 | 32,768 | 4 |
| Nullable loop with conditional assignment | 30.173 | 29.287 | 32,768 | 16 |

These are regression samples, not whole-build speed estimates. Local
evidence under `dist/` includes `40quick3/results.json`,
`40focused3/results.json`, `40extra3/results.json`, `40reject3.log`,
`40alloc3.log`, `40accepted3.log`, `40win-baseline.log`,
`40linux-baseline.log`, `40linux-quick.json`, `40linux-focused.json`,
`40linux-reject.log` and `linux40.log`.
