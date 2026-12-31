# Phase 39 — Consolidate compiler rule checking

> **Status:** implemented with verification notes · **Authority:** work order · **Owner:** compiler and verification

## Outcome

For each source-language decision, a maintainer should be able to find one
authoritative implementation, its inputs, its consumers and a regression
that distinguishes a legal use from an illegal one. A source error should
be diagnosable without generating C. Check, build, run and editor analysis
should agree when given the same complete program and settings.

Follow [AGENTS.md](../AGENTS.md), the [V1 hierarchy](../docs/language/principles.md#which-rule-governs),
the [semantic guide](../docs/internals/semantic-analysis.md) and the
[verification guide](../docs/internals/verification.md). This is an internal
refactor. Preserve accepted programs, rejected programs, first diagnostics,
evaluation order, cleanup, ABI, public APIs and build publication.
If the baseline already disagrees across paths, record the smallest
reproducer and governing rule. Track a confirmed bug separately with a
regression. Obtain approval for ambiguous behavior or a V1 change before
changing that case. Continue independent work.

## Starting point and order

Keep the completed split of [call arguments](../compiler/src/sema/sema_arguments.c),
[collection calls](../compiler/src/sema/sema_collection_calls.c) and
[C replies](../compiler/src/sema/sema_replies.c). Use these as clients of
shared decisions. Keep [specialization](../compiler/src/sema/sema_specialization.c)
responsible for discovering concrete bodies and coordinating the walk.

| Step | Depends on | Deliverable |
| --- | --- | --- |
| 39.0 | Current compiler | Rule inventory, baseline projects and diagnostic comparison |
| 39.1 | 39.0 | Private decision interfaces and one end-to-end migration |
| 39.2 | 39.1 | Type compatibility and conversion rules |
| 39.3 | 39.2 | Nullable facts and invalidation |
| 39.4 | 39.2–3 | Ownership, resource flow and escape checks |
| 39.5 | 39.3–4 | Effect, suspension and isolation checks |
| 39.6 | Each preceding migration | Audit and remove remaining late semantic decisions |
| 39.7 | All | Architecture enforcement, handbook and cross-host evidence |

Move each rule through analysis, lowering and tests together. Remove its
old decision as soon as parity is established. Begin the late-check audit
in 39.0 and close it in 39.6. Keep each migration independently reversible.

## Migration ledger

The [semantic guide](../docs/internals/semantic-analysis.md#changing-a-semantic-decision)
links the symbols and tests. The comparison source includes the earlier
argument, collection and C reply split. Baseline and candidate share the
same library revision and test inputs except for new regression cases.

| Rule and required fact | Original sites | Owner and first available decision | Evidence |
| --- | --- | --- | --- |
| [Reference compatibility](../docs/language/type-capabilities.md) after shape resolution | Lookup, static property and collection arguments | `weak_reference_relation` distinguishes wrong view from wrong shape. The caller selects the diagnostic. Nested inference checks slot ownership. | Capability probe, phases 34 and 36 |
| [Typed values](../docs/language/variables.md) after destination inference | Literal lowering, constant evaluation, switch and collection positions | `sema_types.c` for magnitude, precision and presence. `sema_destinations.c` for contextual typing. Constant expressions retain their own legal operations. | Numeric probe and semantic projects 63, 88, 92–93 |
| [Nullable facts](../docs/language/nullable.md) at a use | Local hint, field place, storage read and assignment | `flow_read_type`, `store_presence` and `checked_assignment_target`. Conditional writes keep the skip path. | Phase 33, final values and project 92 |
| [Ownership and lifetime](../docs/memory/ownership.md) at assignment and return | Embedded storage, native moves, closures and lowering | `check_embedded_field`, `require_embedded_member`, `transfer_release`, `check_local_return` and late return summaries. Each body carries its own return contract. | Phase 31, native transfer and resource flow, project 90 |
| [Atomic and dispatch](../docs/concurrency/atomic.md) after sealing | Parallel semantic and C call graphs | `prepare_dispatch_targets` records receiver cases and effect edges. The C writer emits the cases and keeps only C reachability. | Effect diagnostics, project 91, phase 32 |
| [Tasks and channels](../docs/concurrency/async.md) after owner resolution | Task creation, await, yield and channel methods | `require_task_initializer`, `require_await_target`, `builtin_yield`, `channel_blocks` and `require_effect_region`. Existing capture and message gates stay in capabilities. | Phase 31, async smoke and diagnostic probe |
| [Native calls](../docs/interop/native-types.md) once provider and receiver are known | Pointer copies, ready local and native argument lowering | `require_pointer_copy`, `require_bounded_copy`, `discover_ready_factory`. The statement retains its provider operation. | Native worker, call plans, async package and rejection tests |
| Enum instance calls and comparison operands | Expression hints, operators and method emission | `require_enum_intrinsic`, `require_comparison` and `require_arithmetic` consume resolved effective types. | Project 89 and diagnostic probes |

## 39.0 — Establish the baseline

- [x] Record the exact source state, including the previous call refactor,
  compiler build, stdlib revision, host and test selection. Build a baseline
  and candidate in separate temporary installations using the same inputs.
  Keep generated evidence outside tracked sources.
- [x] Trace rule sites in frontend resolution, types, sema, ownership,
  effects, lowering and C emission. Search for diagnostic text, predicates,
  implicit casts, fallback types, dispatch selection and duplicated switch
  branches. Include silent acceptances and early returns. A count of
  `fail` calls alone misses these.
- [x] Keep a working table in this plan during implementation. For each
  rule record the handbook anchor, current sites, required facts, proposed
  owner, earliest sound pass, consumers, diagnostic location, paired tests
  and migration status. Mark deliberate exceptions with a reason.
- [x] Extend existing feature harnesses through [the inventory](../tests/test_inventory.json).
  Use real `meo create cli` projects. For valid cases check, build and run
  in debug and release. For invalid cases compare check and build against
  the baseline for exit status, first error, path and span. Normalize only
  temporary roots and host formatting. Verify failed rebuilds preserve the
  previous executable and a corrected build succeeds.
- [x] Include imported modules, explicit and inferred generics, an unused
  generic body, repeated compiler invocations and editor analysis. Compare
  incomplete editor input separately. Record existing discrepancies before
  changing the compiler.

**Exit** — Every family below has a baseline positive and negative project,
and each candidate late check has a classification or a named investigation.

## 39.1 — Define the internal contract with a small migration

- [x] Start with weak collection argument compatibility. Trace
  `collection_reference`, `weak_source_compatible`, `binding_assignable`
  and generic shape matching. Document where exact collection shape differs
  from ordinary class compatibility. Preserve the separate null and
  direct-owner gates.
- [x] Separate questions about resolved types from checks requiring a
  binding, use site or flow state. Keep pure type relations in
  [types](../compiler/src/types) and contextual checks in
  [sema](../compiler/src/sema). Use small private interfaces per family.
  Avoid a universal validator with flags for every construct.
- [x] Let speculative inference query a decision without emitting an error,
  mutating flow or scheduling cleanup. Let the reporting caller select
  the original token and contextual diagnostic. Distinguish unresolved
  inputs from rejected ones and require resolution before lowering.
- [x] Reuse existing resolved nodes and binding IDs. Store a result only
  when a later pass needs it. Identify the concrete specialization and
  expression use. Never cache a branch proof on a shared declaration.
  Keep storage invocation-local in [CompilerContext](../compiler/src/core/context/compiler_context.h)
  or its arena. Restore borrowed state before freeing scratch memory.
- [x] Compare direct, callable, constructor and generic paths where
  applicable. Verify nested collection mismatches and weak views, including
  an otherwise compatible strong or embedded argument.

**Exit** — One rule has a single decision path, preserved diagnostics and
tests across consumers. Review the interface before extending the pattern.

## 39.2 — Type compatibility and conversions

- [x] Map [storage types](../compiler/src/types/sema_types.c),
  [inference](../compiler/src/sema/sema_inference.c),
  [expression checks](../compiler/src/sema/sema_expressions.c) and
  `discover_destination`. Separate identity, assignability, comparison,
  generic matching, literal fitting and explicit conversion.
- [x] Migrate scalar and literal checks first. Cover signed minima,
  overflow, unsigned negatives, float boundaries, `char4`, enum identity,
  strings and nullable wrapping. Preserve checked conversions and runtime
  traps. Keep constant-only restrictions on module finals.
- [x] Migrate reference, interface, callable, record and nested collection
  relations next. Preserve exact ownership and nullable storage where
  invariance applies. Keep generic bound checks on used specializations.
  Native ABI adapters retain their own representability checks.
- [x] Route initializers, assignments, returns, arguments, collection
  writes and switch results through the appropriate relation. Have lowering
  consume the selected conversion and operand type. Verify side-effecting
  operands execute once and in source order.

**Exit** — Equivalent destinations agree. Intentional differences such as
an unwrapped argument to a nullable parameter versus nullable collection
storage have paired tests. No emitter chooses a new language conversion.

## 39.3 — Nullable proofs and invalidation

- [x] Trace [flow facts](../compiler/src/sema/sema_flow.c),
  [path traversal](../compiler/src/sema/sema_paths.c), final writes and
  use-site type queries. Keep declared nullable storage distinct from
  proven presence, receiver liveness and channel receive success.
- [x] Define which operations create, kill or preserve each fact. Cover
  initialization, assignment, null tests in both orders, short circuiting,
  optional access, coalescing, `??=`, switch arms and early exits.
- [x] Centralize invalidation for writes, aliasing, receiver mutation,
  native copyback, callbacks and suspension according to existing rules.
  Test an unrelated stable local alongside the affected binding. Verify
  shadowed names, weak expiry and skipped optional-call arguments.
- [x] Reuse the existing path traversal for joins, loop back edges,
  break, continue, throw, typed handlers and finally. Intersect guaranteed
  proofs over reachable normal exits. Preserve each analysis's merge
  semantics, including unions of possible resource states.
- [x] Make inference, validation and lowering consume the same use-site
  facts. Keep required runtime presence tests and weak handle checks.

**Exit** — A normally completing nullable fallback blocks promotion when
appropriate. Abrupt exits do not invent a missing path. Repeated analysis
reaches stable results without retaining proofs across bodies.

## 39.4 — Ownership, lifetimes and escapes

- [x] Build an operation matrix from [capabilities](../compiler/src/sema/sema_capabilities.c),
  [return lifetimes](../compiler/src/sema/sema_lifetimes.c),
  [resource flow](../compiler/src/ownership/sema_resource_flow.c) and
  [assignment lowering](../compiler/src/lowering/emit_c_assignment.c).
  Cover bind, pass, return, store, copy, capture, borrow, transfer and release.
- [x] Preserve the value and weak-only Meo argument rule, including
  optional field reads, methods, constructors, custom indexers and
  callables. Preserve fresh construction for embedded destinations and
  native-specific contracts. Check record and class separation recursively.
- [x] Resolve provenance through fields, indexing, aliases, call results,
  closure captures and generic returns. Test local escapes, owner-tied
  views, final receiver mutation, native out parameters and resource
  paths through exceptions. Preserve dynamic weak expiry.
- [x] Move provable self-transfer, release-contract mismatch and invalid
  embedded initialization checks to their semantic owners. Identify any
  missing binding information first. Keep dynamic alias checks and
  execution of cleanup in the appropriate runtime or lowering path.
- [x] Verify replacement commits only after successful construction and
  revalidation. Exercise allocation failure, rejection, early return,
  throw, cancellation and normal destruction. Check release counts,
  absence of double release and zero live tracked allocations.

**Exit** — Each transfer decision has an identified source, destination
and lifetime rule. Generated cleanup follows the validated operation.
No new implicit copy, ownership conversion or lifetime extension exists.

## 39.5 — Effects, async, atomic and isolates

- [x] Trace [effect collection](../compiler/src/effects/sema_effects.c),
  [program analysis](../compiler/src/effects/sema_program.c), initialization,
  task capture and message eligibility. Separate direct effects, propagation
  over reachable targets and restrictions at each use.
- [x] Audit direct calls, constructors, custom indexing, destructors,
  callable values, virtual and interface dispatch, generic implementations,
  built-ins, native calls and callbacks. Reuse `bind_effect_arguments`.
  Verify recursive call groups converge and newly discovered bodies enter
  analysis before specialization is sealed.
- [x] Keep virtual restrictions at call sites. Test the same yielding
  override in unrestricted and atomic contexts, exact and uncertain
  receivers, and transitive calls. Cover suspension in restricted cleanup
  contexts and constructor observation before final initialization.
- [x] Check unsafe permissions independently from ownership and suspension.
  Exercise scoped native borrows, pending operations, cancellation and late
  provider access. Preserve runtime checks for externally timed completion.
- [x] Consolidate isolate capture, task results, record snapshots and
  channel payload eligibility through existing capability checks. Test
  nested collections, prohibited class references, endpoint storage and
  top-level record receive restrictions including status-only reads.

**Exit** — Every restricted operation has a reproducible diagnostic at the
appropriate site. Equivalent dispatch paths agree. Unrestricted legal calls
remain legal. Runtime scheduling, locks and channel representation stay intact.

## 39.6 — Close the lowering and C writer audit

Classify by the information needed to decide a case. A diagnostic in a
writer is a lead for investigation, not proof of a misplaced rule.

| Kind | Example to trace | Disposition |
| --- | --- | --- |
| Source legality | Resource transfer and embedded assignment in `emit_c_assignment.c` | Validate before lowering and consume the result |
| Call shape | Timeout, factory arity and direct initializer in [built-in receivers](../compiler/src/lowering/emit_c_builtin_receiver.c) | Resolve once with the responsible built-in signature |
| Package or target constraint | Readiness provider conflicts in [C emission](../compiler/src/codegen/c/emit_c.c) | Establish when complete module and host facts exist, then place the check there |
| Dynamic safety | Bounds, expiry, overflow and actual native completion | Retain generated guards and cleanup |
| Writer failure | Output, debug location or temporary file failure | Preserve actionable backend diagnostics |
| Internal invariant | Missing resolved target after successful analysis | Verify the producer and fail safely without silently selecting a fallback |

- [x] Review remaining checks, early returns and repeated resolution in
  [lowering](../compiler/src/lowering) and [the C writer](../compiler/src/codegen/c).
  Include calls made through helpers. Record justified exceptions.
- [x] For each migrated check, prove analysis rejects the invalid case
  before writer entry using a focused compiler probe or existing pass
  harness. Run the real project path too. A matching CLI message alone
  does not prove that the check moved.
- [x] Remove redundant decisions only after exercising all entry points,
  including library export, debug information and compiler reuse. Keep
  internal consistency checks safe in release builds. Verify output
  failures still report the first cause and preserve previous artifacts.

**Exit** — The inventory has no unclassified late decisions. No writer
selects a new specialization, changes a proof or grants ownership.

### Late-check inventory

The baseline had 183 direct `fail(` sites in lowering and 53 in the C
writer. The revised tree has 122 and 52 respectively. These counts measure
diagnostic sites only. For example, removal of the second suspension graph
also eliminated an independent dispatch search and mutations of resolved
calls. Those changes matter more than the diagnostic count.

| Files under `compiler/src` | Remaining responsibility and review decision |
| --- | --- |
| `lowering/emit_c_{assignment,collections,map_construction,map_operations,list_stored}.c` | Use shared destination and constructor rules. Retain operation dispatch, argument availability and storage helper checks. Evaluate the receiver and revalidate it at commit. |
| `lowering/emit_c_{operators,fields,expressions,switch}.c` | Verify lowered value representation, presence bits, addressability, and resolved result types. Literal formatting calls the shared range functions. Keep checked runtime arithmetic, null, indexing and native array bounds guards. |
| `lowering/emit_c_{closure,callable,values,methods,strings}.c` | Callable environment layout, placement, optional result representation, implicit receiver and formatter availability. Task ownership, intrinsic syntax and pointer copies consult semantic gates. Constructor escape is checked in shared lookup. Keep unresolved method defenses. |
| `lowering/emit_c_{statement_bindings,statement_jumps,statements,functions,exceptions}.c` | Check actual slots, closure storage, callback adapters, unwind targets, exception frames, return representation and output errors. Analysis handles callback targets, constructor chaining, detached tasks, explicit transfers, writes, yield, return shape and body exits first. |
| `lowering/emit_c_{construction,builtin_receiver}.c` | Check the actual C borrow plan, aliasing, copyback, pointer constness, native extent and adapter contracts. Keep runtime generation and ownership checks. Readiness locals now consume the resolved factory. Generated buffer adapters still require slot checks. |
| `lowering/emit_c_suspension.c` and `codegen/c/emit_c_dispatch.c` | Consume sealed receiver cases. Record C reachability and use the same region check for generated operations. Neither file owns a second call graph. |
| `codegen/c/emit_c.c` and `emit_c_library.c` | Check build mode, native availability, provider identity and collisions involving generated lifecycle names, descriptors and release functions when the complete export set and output mode are known. Preserve native validation and temporary output failures. |
| `codegen/c/emit_c_{debug,names,types}.c` | Preserve source map, formatting, allocation, optional layout and enum default representation failures. |

The remaining guards are not proof that every invalid source in the
language is rejected in the editor. In particular, the concrete native
borrow plan and generated C export namespace are only available on the
corresponding build paths. When investigating a new difference, add a
check-only probe before moving a check. Never delete an emitter guard
solely to lower the count.

## 39.7 — Maintenance and verification

- [x] Update the [rule and test map](../docs/internals/semantic-analysis.md#rule-and-test-map)
  with real symbols, consumers and nearest tests. Explain where to add a
  new conversion, mutation, capture or effect. Keep normative language
  rules in the handbook. Update the roadmap only if a milestone changes.
- [x] Register new sources in [compiler_sources.py](../scripts/compiler_sources.py).
  Review changed dependencies individually in [architecture.edges](../scripts/architecture.edges).
  Extend existing architecture negative controls for newly protected
  boundaries. Avoid brittle bans on diagnostic strings or file sizes.
- [x] Keep tests with their feature owners. Register changed coverage in
  the inventory. Prefer extending paired real projects over duplicating
  fixtures. Retain low-level probes for flow joins and writer entry.

### Test sequence

Build matching installations using the [installation guide](../docs/getting-started/installation.md).
Start with quick, then run affected groups after each step. Run the final
matrix on Windows x64 and Linux through WSL sequentially. Use host-specific
compiler and Clang paths. Keep package locking and the Windows guard active.
Stop on an alarm. Exclude stress, live TCP and the 10.10 rerun unless
explicitly requested.

Windows examples from the repository root follow. Select the rebuilt
installation if it lives outside `dist`.

```powershell
python -B tests/run.py quick --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id phase36 --id phase34 --id phase33 --id phase32 --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id final-values --id native-resource-flow --id native-lifetimes --id native-reply-lifetime --id native-reply-layout --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id phase31 --id context-leaks --id effect-diagnostics --id resolved-program --id async-smoke --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/run.py --id native-worker --id native-call-plans --id native-transfers --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/language/diagnostics/run_rejection_tests.py --compiler dist/meo.exe --scratch dist/phase39-rejections
python -B tests/infrastructure/check_architecture.py
python -B tests/check_inventory.py
python -B scripts/check_docs.py
git diff --check
```

Use the inventory to add affected numeric, channel, editor, compiler reuse,
native ABI and publication tests beyond the named groups. Verify changed
distribution inputs and run the documentation example checker when examples
change. Run applicable macOS checks if a macOS-only path changes.

### Completion record

- [x] For each step record changed owners, removed duplicates, retained
  exceptions, regression IDs and before/after results. Compare compiler
  time and peak allocation on the same representative generic and flow
  projects. Investigate unexplained growth or repeated traversal.
- [x] Record commands, installation identity, host, evidence location,
  passed, failed, skipped and unsupported checks separately. Explain
  unavailable prerequisites. Never count an unrun group as passed.
- [x] Reconcile the 39.0 table against the final tree. Resolve unintended
  diagnostic or behavior differences, verify zero live tracked allocations
  and confirm failed builds preserve prior output. Leave the phase open
  for unresolved required checks or pending design decisions.

## Implementation record

### Source and comparison

The baseline is the working tree after the call, collection and reply
split, including uncommitted work. The archived input is
`dist/39base.zip` (SHA-256
`b1abb8b0d7d6ae5cebd1ce4ce68b3b1fc60ba16cdd3e18fff94948467c71cab2`).
Both builds use stdlib revision 70. The independent Windows roots are
identified by `dist/author-install-path.txt` and `dist/p39-install-path.txt`.
The matching WSL baseline uses `semainstall`. The snapshots and logs
are local evidence, outside the tracked sources.

### Diagnostic differences found during migration

A separate comparison called `compiler_check_sources` on each single-file
rejection using both context probes. The baseline accepted 35 invalid
inputs. The other 676 were already rejected. These are existing rules,
with the individual reproducers and expected messages in the
[rejection inventory](../tests/language/diagnostics/rejection_cases.json).

| Reproducer or project | Rule and correction |
| --- | --- |
| `reject_char4_arithmetic`, `reject_boolean_integer`, `reject_flags_precedence`, `reject_string_repeat_type` | Validate operator inputs and built-in argument types at their destinations. |
| Project 95, generic references, interface variance, casts and type tests | Check the resolved source and requested view. A constructor receiver cannot escape through a weak conversion. |
| Project 96 and `reject_isolate_detach` | Task and isolate bodies require owners. Validate discarded expressions before emission. |
| `reject_callback_stop` and `reject_callback_handler` | Check start, stop and handler signatures before adding native effects. |
| `reject_coalesce_throw_type`, late or missing super calls | Apply exception payload checks to throwing fallbacks and constructor ordering to concrete specializations. |
| Project 97 | A late generic implementation can throw during iteration. Recheck the functions that relied on a superseded cursor proof without collecting effects or editor events twice. |
| Project 94 | A generic substitution moved the diagnostic to the declaration. Restore the assignment location before checking an embedded constructor. This changes one check-only location to match the original emitted diagnostic. |

The [single-source probe](../tests/compiler/analysis/frontend_effects.py)
requires rejection status 1, the expected diagnostic, a valid source
range, no live tracked allocations and no generated files. It additionally
compares CLI effects and checks two unreachable bodies. Multi-source cases
stay with the CLI comparison. Projects 89–97 cover the selected changes
through the package pipeline, including debug and release publication.

### Final verification

Ran the test sequence above on Windows x64 followed by Linux through
WSL. Used the rebuilt installations with the Windows bundled Clang and
`/usr/bin/clang` on Linux. Added `--reference` with the baseline compiler
to the rejection runner and used `tests/compiler/analysis/frontend_diagnostics.py`
with `--candidate`, `--reference` and a separate `--save` directory.
The Windows focused run split the three compiler probes from the other
13 groups. WSL ran all 16 together against `39install2` from `39work2`.

| Final check | Windows x64 | Linux WSL |
| --- | --- | --- |
| Distribution verification, revision 70 | Passed | Passed |
| Quick commands | 43 passed | 43 passed |
| Focused groups, including 97 semantic projects | 16 passed | 16 passed |
| Emitted rejection comparisons with baseline | 772 matched | 772 matched |
| Frontend diagnostic comparison | 9 passed | 9 passed |
| Check-only rejections including two unreachable cases | 713 passed | 713 passed |
| Documentation examples skipped for their declared prerequisites | 25 | 25 |

No failed or unsupported groups in the selected matrix. The Linux
sanitizer warned about limited support for `makecontext` and
`swapcontext`. The affected checks passed. No macOS-only path changed.
macOS, stress, live TCP and the 10.10 rerun were outside the selection.
The allocation and failure probes reported zero final tracked bytes.
Rollback tests checked both saved images after failed builds and ran
the original executables before publishing corrected programs.

Evidence under `dist/` includes Windows `39quick3/results.json`,
`39probe3/results.json`, `39full3/results.json` and `39reject3.log`.
Linux results are in `39linux-quick.json`, `39linux-focused.json`,
`39linux-reject.log` and `linux39.log`. The initial Windows context
setup needed the matching LLVM root. The diagnostic comparisons caught
a generic assignment location mismatch and a shortened Boolean diagnostic.
Both were corrected before the final runs.

### Cost and limits

The Linux context probe measured five batches of 150 check-only calls
per input using Clang at O1. Median CPU microseconds per check changed
from 25.927 to 25.880 for nested generic identity calls and from 29.293
to 29.093 for a nullable loop with conditional assignment. Both peaked
at 32,768 tracked bytes before and after, with zero remaining. Treat
these as small regression samples. They do not measure whole-package
builds or the exceptional path that revisits an invalidated cursor proof.

The comparison establishes agreement on the tested complete inputs.
Incomplete editor buffers lack some facts. Native adapter slots,
provider selection and generated export names still depend on build
context as described in the late-check inventory. No V1 rule, public
API, ABI or ownership prefix changed.
