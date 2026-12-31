# Phase 43 — One owner for remaining compiler rules

> **Status:** completed · **Authority:** implementation plan · **Owner:** compiler, analysis, LSP, debugger and verification

## Goal and contract

Give every audited rule one authoritative definition and an explicit owner.
Analysis, builds, LSP queries and debugger preparation consume that definition.
A fix to a rule must exercise its consumers together. This phase includes
duplication that currently gives the same answer, as well as reproduced gaps.

One owner does not mean one giant validator or one execution of a check.
A shared predicate can run when a fact first becomes available and again as
an invariant. Consumers may choose a diagnostic or materialize storage;
they must not independently decide the same source policy. Distinct rules
with similar messages, runtime guards and protocol corruption checks retain
their own owners. Source legality and target representation need different facts.

Preserve the [rule hierarchy](../docs/language/principles.md#which-rule-governs),
public compiler API, ownership prefixes, explicit closure owners, runtime ABI,
source-map compatibility, used-specialization checking, package lock, Windows
guard and atomic publication. This work order proposes no new language syntax,
implicit ownership conversion, pointer dereference in Watch or alternative backend.
Follow [AGENTS.md](../AGENTS.md), the [semantic guide](../docs/internals/semantic-analysis.md),
[debugger layout](../docs/internals/debugger.md) and
[test placement guide](../tests/README.md#where-to-add-a-regression).

## Audit baseline and scope

The audit started from clean commit
`21c64fb5366e7640fd74b7e22135ad2ed489f1dd` (`Fix phase 42`). It changed no
compiler, runtime, driver or product extension code. Phase 42's historical
findings remain in its [record](phase-42.md#implementation-record).

The scan indexed all 126 authored C/header files under `compiler/src`.
The other three files are generated embedded/package/identifier tables.
The literal diagnostic inventory contains 1,124 sites and 62 cross-file
repeated formats, including adjacent C string literals. These are locators,
not 62 proved duplicate rules: `%s` forwarding, shared range helpers and
different-stage guards are explicit counterexamples. Every repeated-format
group has sites, symbols and a disposition in the
[ownership catalogue](phase-43-rules.json).

Source tracing covered frontend declaration/generic/constraint paths;
type/storage and symbol lookup; discovery, destinations, inference, flow,
capabilities, lifetimes and iteration; effects/resource analysis; every
lowering/C-writer direct diagnostic; analysis query projections and debug
metadata. Consumer tracing covered `driver/analysis`, LSP candidate binding
and presentation, DAP evaluation/view, the shared debug schema and VS Code's
existing forwarding/launch paths. The inventory is bounded source evidence,
not a proof over every accepted program or every platform.

| Area | Audit disposition |
| --- | --- |
| `frontend`, `types`, `symbols` | O2–O5: separate grammar from semantic eligibility, preserve deferred facts and diagnostic order. Vocabulary and numeric range kernels already have shared owners. |
| `sema`, `effects`, `ownership` | O1–O6/O9: normalize operation, declaration, use-site and effect facts. Preserve distinct flow analyses and proof dependencies. |
| `lowering`, `codegen/c` | Consume validated decisions; distinguish repeated source policy from C storage, helper availability, bounds and output failures. O10 gives selected output namespaces their own plan. |
| `core/analysis`, analysis service, LSP | O7: access and argument applicability are independently projected today. Query results must carry compiler-owned eligibility facts. |
| `debug`, C debug writer, DAP view/evaluate | O8: central type/storage facts, bounded debugger projection and schema validation. Execution-state and corruption checks stay with the debugger. |
| Generated snapshots and runtime fragments | Keep generated files derived from readable sources. Compile-time and runtime arithmetic are separate implementations of one documented contract; compare their behavior rather than linking the runtime to compiler state. |

## Reproduced differences

Twenty complete inputs ran in real `meo create cli audit43` projects on
Windows x64, followed sequentially by Linux WSL. Each used `check`, release
build, debug build and an actual LSP document opening. Thirteen variants in
three families pass check, produce no LSP diagnostic, and fail both builds:

| Finding | Variants | Current policy split | Required owner |
| --- | ---: | --- | --- |
| F1: enum static `count` | Extra positional argument, named argument, explicit generic arguments | `expression_type` reports an integer; the enum-static path in `emit_c_methods.c` rejects shape/generic syntax later. | O1: resolved enum intrinsic contract, including availability, access syntax and argument shape. |
| F2: flags `has` | Boolean, string, different flags type, computed Boolean | `require_enum_intrinsic` checks shape; discovery visits the operand with `INVALID`. Lowering finally requires the receiver's flags type. | O1: typed intrinsic arguments through `discover_value` using the resolved flags identity. |
| F3: indexed stream-map read/write | Boolean key, offset, length or timeout; scalar buffer; write offset | Indexed-stream discovery uses expected hints with `discover`, and checks shape. C staging validates integer inputs and buffer eligibility. | O1: one indexed-stream operation contract including the key, buffer capability, range operands and optional timeout. |

All thirteen actual `meo debug --dap` launches rejected with exit 1 and no
protocol output; the prior release/debug images and map stayed byte-identical,
and the stale-launch marker was absent. This is missing early rejection and
feedback, not evidence that the debugger executed these invalid programs.
The repaired project reached its fresh line-6 source breakpoint and exited 0
on both hosts. An initial audit harness used the wrong `StepSession`
constructor; that harness error was corrected before recording the repair.

Four existing rejection controls agree in all paths. Three positive controls
agree in check and both build profiles. The stream control was compiled only;
no stream-map case opened a socket or executed a network operation. The common
repaired console/filesystem program ran through `meo run` and a live debugger.
The catalogue preserves complete sources, first diagnostics, LSP ranges/codes,
host identities and normalized outcomes. It records the current defects;
it must not become a test expecting faulty acceptance after implementation.

The [type handbook](../docs/language/types.md#enums-and-switch) illustrates
the enum `count` property; the current compiler also accepts `count()`.
Preserve the existing accepted forms while documenting their contract.
Removing the call form would require a separate language decision. Intrinsic
lookup must also retain the precedence of user-declared enum static methods.

One additional debugger observation is confirmed on both hosts. A valid CLI
project declares null `NativePtr` and `NativeConstPtr` locals. The map marks
the former `native` and the latter `value`; ordinary DAP Variables shows
`<unavailable>` versus `NativeConstPtr`. `debug_binding_ownership` explicitly
lists `NATIVE_PTR` but omits `NATIVE_CONST_PTR`. O8 must consume common
nativeness/storage facts and apply one explicit safe presentation policy.
This observation does not authorize native memory inspection or dereferencing.
The existing `is_native_pointer` kernel already recognizes both types;
the debugger projection should consume that fact instead of another list.

## Remaining ownership ledger

Families contain multiple named rules. Implementation must give each rule
its own ledger entry, owner symbol, fact stage, consumers and tests; naming
an entire directory as the owner is insufficient. Existing shared kernels
are the reference pattern, not migrations to redo.

| ID | Concrete remaining sites and facts | Intended ownership and consumer contract |
| --- | --- | --- |
| O1 | `sema_expressions.c`: `expression_type`, enum conversion helpers, builtin descriptors; `sema_specialization.c`: enum/indexed-stream branches; `sema_arguments.c`: builtin argument traversal; `emit_c_methods.c`/`emit_c_builtin_receiver.c`: parallel intrinsic dispatch and static restrictions. | A semantic operation resolver owns operation identity, receiver capability, positional/generic policy, expected operands, result/presence and effect identity. Typed discovery checks those operands; lowering stages the resolved recipe. Extend existing descriptors before adding another method-name table. Includes F1–F3 and ordinary, computed, static, borrowed/scoped and indexed forms. |
| O2 | `parser_statements.c:resolve_loop_names` and `emit_c_statement_jumps.c`: finally boundaries, enclosing targets, rethrow and return restrictions. `sema_specialization.c` and `emit_c_functions.c`/`emit_c_statements.c`: super placement, required super call, total return and resource-return shapes. | The frontend owns resolved jump targets/lexical boundaries. Typed function/return validation owns result shape, ownership and constructor contracts after signatures exist. Publish a private control/return decision for lowering. Unwind routes, copyback and actual cleanup remain representation work. |
| O3 | `parser.c`, `parser_declarations.c`, `parser_generics.c`, `parser_external.c` versus `sema_classes.c:validate_class_members` and `sema_structs.c:validate_structs`: duplicate definitions, member collisions, opaque/exception/record field eligibility, static-owner initialization. | Common declaration/member eligibility predicates use declaration kind and resolved type/layout facts. Parser adapters retain grammar and early symbol registration; concrete and late generic validation call the same policy. Pending layout is not acceptance. Keep class, record, C struct, exception and interface contexts explicit. |
| O4 | `parser_types.c`, `parser_constraints.c:check_bound_arguments`/`validate_bound_patterns`, `parser_generic_validation.c`, `sema_capabilities.c:validate_generic_value_storage`: nullable eligibility, native-pointer-containing generic storage, named bounds and tuple arity. | Type/capability facts own admissibility; normalized constraint validation owns open/concrete tuple policy. Some nullable sites already call `nullable_type`, and pointer leaves versus pointer-containing layouts need different facts. Record these as shared/deferred uses rather than deleting repeated call sites. Preserve source locations and late specialization rechecks. |
| O5 | Parser function/initializer restrictions versus `sema.c:validate_parameters`, `sema_callable.c`, `sema_inference.c:specialize_reference`, `emit_c_closure.c` and resource-return lowering. | Shared signature/use-site contracts own callable compatibility, task/isolate initialization, borrow/resource parameter eligibility and result consumption. Generic inference supplies missing types then uses the same final matcher. Parsing identifies syntax; closure/environment and native owner materialization consume validated facts. Keep ordinary-call ownership and debugger display roles distinct. |
| O6 | `sema_destinations.c`, `sema_flow.c` versus `emit_c_operators.c`, `emit_c_fields.c`, literal/string/switch lowering: coalescing, null comparisons, nullable field access, typed operands and range rejection. | Existing `value_relation`, literal-fit functions and source destination validators remain canonical. Audit copied predicates and diagnostics; attach resolved optional/type/range facts where useful. A lowered `Value.present`, C literal spelling or target-width assertion still needs representation facts. A shared helper called twice is already one owner. |
| O7 | `core/analysis.c:cursor_visible`, `cursor_access`, `cursor_members` versus `symbols/sema_lookup.c` access rules; `driver/lsp/lsp_cursor.c:applicable` versus `sema_inference.c:bind_call_arguments`. | Compiler-owned pure access and argument-slot queries feed both definitive validation and partial editor queries. The LSP layer retains cursor masking, incomplete-text tolerance, ordering and JSON. It does not implement a second named-argument/visibility policy. Distinguish valid, invalid and pending partial candidates. |
| O8 | `emit_c_debug.c:debug_binding_ownership`, `debug_scalar_kind`, `emit_c_task_graph.h:debug_task_type`; `debug_view.c:primitive_local_type` and `debug_evaluate.c` projection. | One compiler type/storage-fact owner supplies native/value/enum/callable/optional/owner capabilities. Debug metadata and view project those facts under debugger-specific support limits. Resolve the NativeConstPtr asymmetry. Preserve bounded field paths, read-only evaluation, unsupported states and target-derived offsets; no source validation based on type-name strings. |
| O9 | `sema_effects.c` native/task/intrinsic classification versus `emit_c_suspension.c` generated direct-operation checks; `sema_iteration.c:check_cursor`, flow exception tests, initializer and read-only-helper summaries. | The effects owner classifies operations once and supplies sealed graph facts and dependency/invalidation rules. Both source and generated adapters use that classification and existing region predicates. Distinct questions—may throw, snapshot-safe, read-only, suspend, initialize—retain distinct proofs. Shared traversal does not make their success interchangeable. |
| O10 | `emit_c_library.c:emit_c_library_exports`, `emit_collection_level`, managed-result helpers; source export eligibility in `sema.c:validate_functions`; repeated native-source load/capability entry points in `compiler.c`/`compiler_modules.c`. | A private selected-target namespace/native-preparation plan owns generated C collisions and target capability validation before output. Source export eligibility remains semantic. Reuse names/layout decisions in header and implementation emission. A module-load helper can share callback/error/cleanup mechanics while preserving discovery versus native-unit stages. |
| O11 | Lexer/vocabulary, generic token observer, parser template recovery, cursor masking and debugger field-path parser have overlapping token/limit concepts. | Preserve separate grammar jobs and explicit per-job budgets. Share actual vocabulary/identifier facts where applicable; validate generated editor assets against the owner. Debugger evaluation remains a restricted read-only grammar, not the full expression parser. Generic diagnostic forwarding and unrelated equal limits are not duplicated rules. |

## 43.0 — Freeze and establish the owner registry

- Pin this commit, installed binaries, stdlib/toolchain/adapter/VSIX identities
  and the catalogue before implementation. Keep historical observations intact.
- Expand the family ledger into rule IDs: current independent predicates,
  proposed owner symbol, earliest required facts, valid/invalid/pending result,
  consumer adapters, diagnostic/span contract and feature-owned regressions.
- Mark each repeated-format group as independent policy, shared kernel,
  grammar-only, deferred check, representation invariant, target/runtime guard
  or generic message forwarding. Explain each classification with symbols.
- Also inspect different-worded predicates and duplicated resolution tables;
  a diagnostic-string inventory cannot detect those. Include O7–O9 projections.

Exit: no audited site is silently waived as “defensive”; every retained check
names its fact stage and owner. Preserve all Phase 42 contracts and tests.

## 43.1 — Complete operation contracts first

- Fix F1–F3 at O1, before emission, with ordinary typed argument discovery.
  Share enum/flags method availability, shape, generic syntax and result facts
  between inference, effects, analysis queries and lowering.
- Treat indexed stream access as a complete operation: map/key identity,
  optional access, receiver/buffer permissions, integer offsets/count/timeout,
  optional result, selected readiness operation and suspension.
- Preserve the absent-entry short circuit, argument evaluation order, entry
  generation/revalidation, cancellation and unpublished-resource cleanup.
- Include existing borrowed/scoped buffer and static-map positive controls;
  do not replace capability checks with guesses from `s_`/`w_` spelling.
- Promote the 20 source inputs into feature-owned API/project/LSP/DAP tests.
  All thirteen gaps must reject early, with the same first real diagnostic
  across profiles. Existing positive and rejection controls must retain behavior.

Exit: one resolved contract supplies each intrinsic rule, all consumers agree,
and lowering has no independent argument-eligibility decision for these paths.

## 43.2 — Declaration, type and signature eligibility

- Implement O3–O5 as focused predicates near their feature owners. Distinguish
  syntax recognition, registration, known signature checks and layout-dependent
  checks. Reuse policy at parse-time and late generic completion.
- Normalize context inputs for fields, locals, parameters, results, generic
  arguments, callable signatures and resource contracts. Incomplete facts
  produce pending obligations owned by the invocation, then mandatory rechecks.
- Unify the ordinary and specialized callable matcher after inference, retaining
  ownership roles, arity, named parameters, receiver visibility and return type.
- Preserve first-error ordering, imported/qualified aliases, forward declarations,
  recursive layouts, native typedefs and used-specialization checking. Do not
  start validating unused generic bodies as an incidental factoring change.

Exit: ordinary/generic/deferred paths use one policy for each named rule;
definition timing and code generation do not create separate eligibility rules.

## 43.3 — Control, operands and effects

- Complete O2's lexical jump resolution and typed function/return decisions
  before lowering. Cover nested loops/switches/finally/catches, closure/task
  boundaries, super calls and every resource return/transfer form.
- Review O6 operand and optional-presence predicates against resolved source
  facts. Keep actual presence expressions, range checks for evaluated native
  inputs, checked arithmetic and C representation assertions at their boundaries.
- Consolidate O9 direct-operation classification and its region policy inputs.
  Generated adapters must declare their effects without extending a sealed
  source call graph. Rechecks consume the same descriptors.
- Record graph revision/dependency invalidation for summaries and cursor proofs.
  Unknown dispatch remains conservative; later specializations cannot preserve
  an obsolete success. Keep error, snapshot and read-only proofs distinct.
- Compare constexpr/runtime signed minima, division/remainder, zero, finite
  floats and conversions through tests. Preserve debug/release semantics.

Exit: one policy per control/operand/effect rule, and code generation consumes
it while retaining cleanup, exception routing and source stepping behavior.

## 43.4 — LSP applicability and debugger facts

- Move O7 access and parameter-slot policy behind compiler-owned query results.
  Partial-source queries need a non-diagnostic pending state; sharing policy
  must not make every unfinished edit a hard compiler failure.
- Keep driver/editor code independent of private AST/binding pointers. Use the
  existing analysis-service boundary and review any required private query
  extension. A public API/ABI change requires a separate explicit decision.
- Implement O8 type/storage projections from the canonical facts. Keep local,
  parameter, field, closure-capture and parked-task views consistent, including
  NativePtr/NativeConstPtr, C strings, resources, optional values and enums.
- Keep safe unavailable/opaque results explicit. No debugger calls, casts that
  change source semantics, ownership upgrades or arbitrary native memory reads.
  Existing schema readers must retain corruption/version/bounds validation.
- Refresh/invalidate facts at the current compilation/stop epochs. Do not retain
  graph, binding, source or callback addresses across compilations or resumes.

Exit: source checks and editor candidate policies have the same owner; debugger
views use the same type facts with an explicitly smaller evaluation capability.

## 43.5 — Give target checks a single planning owner

- Finish O10 with one private namespace/native preparation plan after target,
  entry package, exported signatures, external symbols and generated helper
  requirements are known. Validate the whole planned namespace before writing
  headers or implementations. Emit both from that plan.
- Include lifecycle symbols, typed/nested collection descriptors/releases,
  managed-result names, aliases, duplicate exports and external C collisions.
  Preserve current prefix encoding and ABI layouts exactly.
- When a project analysis request explicitly establishes library/output mode,
  reuse that target plan for applicable diagnostics. Generic source analysis
  must not invent a prefix or library mode. Header identity/layout validation
  and link availability still require their real host/toolchain facts.
- Share module-load/callback failure mechanics where they repeat; preserve
  invocation lifetime, borrowed-state restoration, native-unit ordering,
  serialization and transactional publication on every failure route.

Exit: target-specific rules have one owner too; keeping them out of ordinary
source validation is no longer a reason for separate writer implementations.

## 43.6 — Enforce ownership and close every consumer

- Link rule IDs to owner symbols, fact schemas and consumer tests. Add focused
  architecture/review guards for new source-policy decisions outside owners.
  Include negative controls proving that an independent writer/editor predicate
  or an unclassified semantic failure site is caught. Do not gate solely on
  matching error strings, `fail` counts or an automatically regenerated allowlist.
- Lowering may call the owner again as an invariant. Name it as such; distinguish
  missing resolved facts/internal failures from legitimate target/runtime errors.
  Keep policy helpers small and feature-owned rather than creating a universal
  AST walk or one large switch over every language feature.
- Run shared cases through complete-source API, `meo create cli`, check, both
  build profiles, run/repair, unsaved LSP edits and actual DAP launch rejection.
  Assert diagnostic IDs/messages, byte spans, UTF-16 ranges, Unicode paths,
  incomplete buffers, cancellation, reuse and recovery.
- For debugger changes, verify native/mapped locals, role/type presentation,
  weak expiry, captures, parked tasks, stopped-scope invalidation and no target
  allocation changes from inspection. Preserve previous executables/maps after
  rejected builds and require a fresh repaired source breakpoint.
- Run verified installed VS Code LSP/debugger hosts on both required platforms.
  Extend Problems, completion/signature help, hover, Watch, save/check/build,
  rejected launch, repaired breakpoint, stepping and Test Explorer controls.
  Product JavaScript forwards facts; it does not duplicate the repaired rules.

Exit: each rule row has one owner and all listed consumers pass its shared
regressions; remaining checks have a reviewed, different responsibility.

## Verification and implementation sign-off

Run Windows x64 and Linux WSL sequentially, never simultaneous compilations.
Keep the package guard/locking and stop on an alarm. Begin with the lightweight
tier from the current [installation](../docs/getting-started/installation.md)
and [verification guides](../docs/internals/verification.md).

Feature selections include `factoring-rules`, ownership/nullable/generic/class
and enum/flags suites, the [static stream-map harness](../tests/language/collections/stream_map.py)
in its default offline mode, final values, context reuse,
resolved-program/effect diagnostics, native argument/resource/unit lifetime
and frozen ABI clients. Resolve inventory IDs with `tests/run.py --list`;
do not copy historical commands without checking their current prerequisites.

Run compiler and runtime single/persistent allocation failures, cleanup/retry
and artifact-preservation controls for migrated paths. Every tracked ledger
must finish at zero. Add bounded counterparts for native output, callbacks,
exceptions and suspended tasks. Retain target/provider failure evidence.

Run all applicable debugger groups, editor asset/client-contract checks and
both installed VS Code host suites with pinned compiler/VSIX/adapter identities.
Compare first diagnostics and publication against this baseline. Record
intentional earlier source failures separately from accidental wording/span drift.

Measure repeated analysis, generic/flow visits, peak/final bytes, cursor-query
latency, debugger reads/bytes/local counts and stop latency with matched inputs
and toolchains. Alternate samples and investigate meaningful growth. Reuse the
Phase 42 measurement method; its existing closure prepass cost is baseline.

Run `python -B tests/infrastructure/check_architecture.py` for reviewed edges,
inventory negative controls, `python scripts/check_docs.py` and example checks
when examples change. Update the roadmap and owner/test map as each milestone
ships. A raw-file fixture alone is insufficient for a user-facing correction.

macOS arm64 remains experimental. Test changed macOS-only paths on the available
remote host and report separately. Stress, live TCP and the 10.10 rerun remain
excluded unless explicitly requested. Do not retire the networking release hold.

Close implementation only when F1–F3, O8's observed asymmetry and all ledger
migrations are resolved or explicitly shown already shared/distinct, with
specific evidence. Report passed, failed, skipped, unsupported and unrun gates
separately. A new source-owner claim requires its cross-consumer regressions.

## Audit verification record

| Audit action | Windows x64 | Linux WSL x64 |
| --- | --- | --- |
| Real project check/release/debug corpus | 20 inputs; 13 disagreements | Same inputs/outcomes |
| Actual LSP document diagnostics | All 13 disagreements missing diagnostics | Same |
| Actual DAP rejected launches | 13, exit 1, no protocol/stale launch, artifacts preserved | Same |
| Positive controls | 3 check/build/debug controls | Same |
| Repaired CLI run and live breakpoint | Output `phase43`, line 6, exit 0 | Same |
| Pointer metadata/Variables observation | NativePtr `native`; NativeConstPtr `value`; distinct passive display | Same |

The compiler hashes are Windows
`fa21c25f3f5d1326c906bb0756062ad80d93ecc6f34a37c9cbf7045e9fa5c607`
and Linux
`02ace6028e02f272edcc5aa1e3225804ec854748c1a3b0b531c01ecca21df20c`.
Both use stdlib revision 70. Windows Clang/LLDB is 23.1.5; Linux is 21.1.8
with `/usr/bin/lldb-dap-21`. Local scripts, complete projects and raw observations
are in `dist/phase43`: `inventory.py`, `audit.py`, `debug-facts.py`, per-host
`results.json` and debug-map/Variables evidence. The tracked catalogue carries
the complete source inputs and normalized cross-host results.

Passed: the bounded audit probes and repaired breakpoint controls above.
The thirteen missing early diagnostics are reproduced failures, not fixed
regressions. Pointer metadata asymmetry is observed, not silently changed.
No production implementation was attempted. No new full quick/matrix,
allocation-fault/performance sweep, actual installed VS Code host, macOS,
stress, live TCP or 10.10 run was performed for this planning audit. Phase 42
host passes establish the baseline; they do not validate future Phase 43 edits.

## Implementation record

Completed on Windows x64 and Linux WSL x64, with installed VS Code acceptance
on both hosts.
This record distinguishes the frozen audit above from the implemented result.

The [owner registry](../compiler/rules/owners.json) assigns concrete symbols and
fact-stage contracts to all 62 repeated-format groups and 11 additional groups,
covering 124 stage-specific decisions.
The current [ownership guide](../docs/internals/rule-ownership.md) explains the
consumer boundaries. No public compiler API, language syntax or runtime ABI
changed.

| Work | Implemented result |
| --- | --- |
| 43.0 | Frozen Phase 42 source/compiler identities, bounded audit catalogue and a private registry with owner, fact stage, consumers and regressions. |
| 43.1 | Shared enum operation/generic eligibility, exact flags operands and stream-map operand contracts. Insertion selects its listener-factory contract before ordinary-call admission. Discovery validates key, range and timeout types; lowering stages the operation. |
| 43.2 | Shared declaration, field, signature, generic-pointer and feature eligibility. Grammar and completed-layout checks remain separate stages of the documented policy. Callable shape precedes generic inference; resolved identity follows specialization. |
| 43.3 | Shared jump, return, constructor/super and exception contracts. Typed closures, tasks and isolates require total returns during analysis. Resource-result use and exact transfer admission run before lowering; native take, resource construction, assignment and return select the allowed node. |
| 43.4 | Compiler-owned member visibility, protected receiver eligibility, constructor receiver capability and base-method scope feed source checks and cursor queries. Complete calls and partial LSP suggestions share the AST-free argument-slot and type-arity kernels. NativePtr and NativeConstPtr share native debug roles; canonical scalar facts feed metadata and DAP presentation. Native pointer inspection remains unavailable. |
| 43.5 | A pure selected-C-library namespace planner runs before analysis returns or output begins. Header and image emission share naming/ABI-shape helpers. Project analysis explicitly selects library mode. Native-source loading shares callback failure handling without merging its scheduling stages. |
| 43.6 | The ownership guard checks concrete owners, required adapters and selected consumer boundaries. Negative controls catch an independent writer predicate, an editor filter and an unclassified semantic failure. Real-project cases are shared across CLI, complete-source API, LSP and debugger launch checks; installed VS Code hosts exercise the same facts. |

Cursor error, snapshot and read-only proofs retain distinct owners and contracts.
Error-proof dependencies are rechecked after specialization/dispatch closure;
snapshot proofs are first requested after sealing. No new graph cache or AST
retention across compilations was introduced. Runtime checks, C materialization,
output failures and debugger protocol validation retain their proper owners.

The 58-case factoring corpus includes the original 13 early-diagnostic gaps, six typed
closure/task/isolate fallthrough variants, three ordinary resource-result uses,
stream insertion operands and ordinary-expression transfer controls. Protected
receiver completion/signature tests also cover refined receivers, super calls,
abstract base methods and constructor receivers. The offline stream-map fixture
uses a comparison to reach its reference-exposure rule rather than failing at
the statement grammar first.

The 13 added counterexamples all passed Phase 42 `check` and all reject with
Phase 43 on both hosts: six fallthrough cases, two insertion operand cases,
two ordinary-expression transfers and three untransferred resource results.
Together with F1–F3, these establish 26 repaired early-validation variants.

Windows x64 acceptance is complete. The final lightweight tier passed all
44 groups. Focused coverage includes ownership/flow/generic/class suites,
the 58 shared project/LSP/DAP cases, 871 check-only effect diagnostics,
native packages/call plans/transfers/resource flows/unit lifetimes, frozen
C/C++ clients and standalone-library allocation sweeps. All 13 debugger groups
passed; pointer presentation additionally passed with ownership inspection on
and off. Both installed VS Code LSP and debugger hosts passed, including
receiver eligibility, Problems, native Undo, six launch-rejection controls,
repaired breakpoints, suspended tasks and Test Explorer.

All 772 existing rejection cases matched the Phase 42 compiler's complete
diagnostics and publication behavior; nine frontend first-error controls also
matched. Ten cursor/runtime fault-and-retry groups passed. Runtime/compiler
allocation checks finished at zero, including the 155-point compiler sweep.
Full documentation verification passed 49 stdout examples and six rejection
examples; 25 prerequisite-dependent examples were reported separately.

The installed host found and closed an ownership-inspection presentation gap:
native pointers were incorrectly labeled as resources when inspection was on.
The baseline comparison also caught and closed a parser diagnostic-context
side effect on valid returns. The external-library harness needed its repository
root corrected; external Windows C/C++ clients used explicit installed Clang/GCC
runtime flags because the vendor wrapper defaults did not match this kit.
The cursor host test waits for an asynchronous completion response before
asserting its exact member set; signature checks await the corresponding
source diagnostics. No product editor policy filter was added.

Windows matched analysis probes retain peak bytes and discovery visits for all
five inputs (origin, generic, flow, closure, native), with zero final bytes.
Analysis median differences are zero or one 6.7 μs timer increment. Alternating
debugger measurements retain 120 reads, 107,888 requested bytes and identical
native/mapped local counts; median combined time is 138.391 → 138.331 ms.
Matched cursor medians are completion 0.211 → 0.245 ms and signature help
0.199 → 0.199 ms over 100 measured requests per version and query kind.

Final Windows compiler SHA-256:
`2a54671229d074d952c42d9308b6fe9ffef24d2e27b9f2c0237826c944d53619`.
Verified VSIX SHA-256:
`a8e3d1591520c168c41897291a833a36a309d89321f33e4be35f76e68a437244`.
VS Code is 1.151.1, commit `5333c1dd678257d8b3d71cbd683e0923ad2d3d0d`.
Clang/LLDB remains 23.1.5 and stdlib remains revision 70.
Receipts, identities, raw logs and matched measurements are under
`dist/phase43`, including `windows-quick-final`, `windows-remaining-transfer`,
`windows-engine`, `windows-debug-final`, `windows-vscode-lsp`,
`windows-vscode-debug`, `measure-windows` and `cursor-measure-windows`.

Linux WSL acceptance passed the same 44-group lightweight tier, full focused
suites, all 13 debugger groups, standalone C/C++ consumers and sanitizer-backed
shared-library checks. The 58-case factoring corpus passed every CLI/LSP/DAP
consumer; its compiler cleanup sweep passed 156 failure points. All 772 existing
rejections and nine frontend controls matched the Linux Phase 42 baseline.
Both installed VS Code hosts passed with the same verified VSIX and VS Code
version recorded above. Full documentation checks passed the same 49 stdout
and six rejection examples, with 25 prerequisite-dependent skips.

Linux matched analysis peaks and discovery visits are unchanged across all
five inputs, with zero final bytes. Median analysis changes range from −0.9%
to +1.4%. Completion is 0.235 → 0.238 ms and signature help is
0.230 → 0.229 ms. Debugger profiles retain 86 reads, 73,792 requested bytes and
the same native/mapped local counts; combined median is 133.863 → 132.111 ms.
No additional discovery pass, target allocation or debugger read was introduced
in these matched controls.

Final Linux compiler SHA-256:
`0171c8eb5d0d1bda28dc915abf5e6bf2e25517c8ede83122efcfc1e218f9b536`.
Linux uses Clang/LLDB 21.1.8 and stdlib revision 70. Evidence is under
`dist/phase43/linux-verification.log`, `linux-quick`, `linux-focused`,
`linux-engine`, `linux-vscode-lsp`, `linux-vscode-debug`, `measure-linux` and
`cursor-measure-linux`. Windows and Linux compilation/test groups ran
sequentially. The architecture guard passes 387 inputs, 7,509 dependencies and
932 reviewed policy entries; the graph digest is
`c42804e49a703869688343dac62ff7f3958a0eae00be31ba1c2fc13a61b1c254`.
The registry's negative controls and all nine inventory controls pass.

Final failures: none. Earlier diagnostic-context, native-pointer presentation
and harness failures are described above and were repaired and rerun.
ASan reports its existing makecontext/swapcontext support warning in coroutine
fixtures; those suites pass their explicit allocation and cleanup checks.
Unsupported: debug profiles for library packages retain their existing
application-only rejection. Skipped: prerequisite-dependent handbook examples.
Unrun: experimental macOS, stress, live TCP and the 10.10 rerun. No macOS-only
path changed and the networking release hold remains in place.
