# Phase 42 — Finish compiler rule ownership and editor parity

> **Status:** implemented with verification notes · **Authority:** work order · **Owner:** compiler, LSP, debugger and verification

## Outcome and scope

Give each source rule one semantic owner. Complete-source analysis, LSP,
release builds, debug builds and debugger launch must agree before C
emission. Lowering consumes the decision and retains actual storage,
runtime safety and ABI work. Preserve the approved language, public API,
ownership, runtime layout, package lock and Windows guard.

The work order specifies required results; the implementation record below
tracks what has actually passed. The original audit changed no compiler,
driver, runtime or extension code. Follow [AGENTS.md](../AGENTS.md), the
[rule hierarchy](../docs/language/principles.md#which-rule-governs),
[semantic analysis guide](../docs/internals/semantic-analysis.md), and
[test placement guide](../tests/README.md#where-to-add-a-regression).

The audit covers discovery, destinations, capabilities, arguments,
effects, resource flow, callable/type lookup, parser declaration timing,
all lowering files' direct diagnostics, C writer diagnostics, and the
LSP/DAP/VS Code consumers. It is not a proof over every accepted program.
The [Phase 39 inventory](phase-39.md#late-check-inventory) and
[Phase 41 record](phase-41.md#implementation-record) are starting evidence,
not exemptions from examining the remaining boundaries.

## Audit result

At source commit `3ec2b093`, the scan found 101 direct `fail(` sites in
lowering and 52 in the C writer. Counts locate candidates, not defects.
Twenty-two complete inputs ran through real `meo create cli audit`
projects, `meo check`, `meo build`, and `meo build --debug`, on Windows x64
and then Linux WSL. Fifteen inputs in six families passed check but failed
both builds with a source diagnostic. These are variants, not fifteen
independent defects.

All fifteen also produced **zero LSP diagnostics** during actual document
edits on each host. Actual `meo debug --dap` rejected every one with exit 1
and no protocol output. Published release/debug executables and the debug
map remained byte-identical; a launch marker detected no stale execution.
After repair the same project reached its source breakpoint and exited 0.
The launch/publication path is working in these samples; the confirmed
failure is missing early semantic rejection and editor feedback.

The [case catalogue](phase-42-cases.json) preserves complete sources, the
matching local C header, compiler hashes, statuses, first diagnostics and
editor observations. It is audit evidence, not a new language contract.

| ID | Confirmed source rule and input variants | Current split | Required owner |
| --- | --- | --- | --- |
| F1 | NativeBuffer `resize()` arity, Boolean size, `count(1)`, `readUtf8(0)`, wrong `writeUtf8` text; NativeView `count(1)` | `runtime_method_signature` resolves a result, but shape/type rejection remains in `emit_c_runtime_method` | Semantic runtime-operation validation after receiver resolution; typed arguments through `discover_value` |
| F2 | Same scalar local borrowed as `c_int` and `c_long`; scalar passed to `c_inout c_ptr`; same pointer slot borrowed with incompatible pointees | `discover_native_arguments` validates ordinary local pointers; `emit_c_lowering_native_arguments` adds alias and pointer-slot legality | One resolved native argument plan, independent of C staging |
| F3 | Scalar local passed to `c_owned_out c_int` | `bind_native_arguments` binds roles and detects repeated owner places; actual owner eligibility is checked during C argument lowering | Native ownership-use validation shared with F2, before emitting adapters |
| F4 | Interpolate a weak object, void call or header-backed C record | Discovery visits substitutions; `prepare_template`/`emit_c_append_value` reject their types only while writing C | Semantic interpolation validation and formatter resolution at each substitution |
| F5 | Declare `List<int64>` with `new List<string>()` | Discovery checks class constructors and selected runtime constructors; general collection identity comparison remains in `emit_c_statement_own` | Shared constructor/destination identity validation using resolved collection tags |
| F6 | Write `get().v_n = 2` on a header-backed C record result | `require_mutable_path` checks finality along a path; `emit_c_lowering_struct_place` later requires an addressable mutable destination | Semantic writable-place validation, separate from producing its C address |

The catalogue has three positive controls, each checked, built in both
profiles and exercised through `meo run`: buffer read/write/resize, scalar
interpolation, and distinct native scalar/pointer-slot borrows. Four
negative controls already reject in all three paths: generic buffer
method syntax, list constructor arity, and two removed ordinary-struct
inputs. Those four are not counted as factoring gaps. Initial scratch
probes using `--profile debug` were corrected to the documented `--debug`;
usage failures are not compiler rejection evidence.

## Structural gaps and deliberate late checks

These findings come from source tracing. Unless tied to F1–F6, they do not
claim a newly reproduced acceptance difference.

| Area and search symbols | Finding | Planned disposition |
| --- | --- | --- |
| [Native arguments](../compiler/src/sema/sema_arguments.c) `discover_native_arguments`, [C construction](../compiler/src/lowering/emit_c_construction.c) `emit_c_lowering_native_arguments` | Numeric array alias compatibility is still independently compared in both consumers, despite sharing `require_native_array`. Scalar, pointer-slot, resource pointee, constness and output roles are distributed across separate branches. | Fold static compatibility into F2/F3's single use-site decision; retain staging and dynamic acquisition/alias checks. |
| [Discovery](../compiler/src/sema/sema_specialization.c), [validation](../compiler/src/sema/sema_validation.c) `require_native_constructor`, `checked_callback_targets` | NativeView unsafe permission and NativeCallback unsafe/shape conditions are repeated around shared validators. | Remove redundant policy after shared gates cover all entrances; preserve first diagnostic and span. No new bug is claimed from repetition alone. |
| [Effects](../compiler/src/effects/sema_effects.c) `sema_effects_call`, `sema_effects_builtin_method` | `meo_context->report` selects owned-result legality and fuller resource-wait/buffer-worker adapter resolution. Build paths depend on later lowering gates. | Resolve the same semantic contracts for both modes. Diagnostic collection may differ; legal-source decisions must not depend on the presence of a report. |
| [Compiler entry](../compiler/src/core/compiler.c), [C program emission](../compiler/src/codegen/c/emit_c.c), [resource flow](../compiler/src/ownership/sema_resource_flow.c) | Analysis runs `sema_check_resource_flows` before return. Emission runs `check_resource_flow` after lowering, using facts such as `local_class` and `owner_exposed` that lowering also fills. Analysis sets some facts conservatively only in report mode. | Move source ownership/escape facts to resolved analysis. Run the authoritative flow check on the same sealed semantic bodies before emission; retain any later check as an invariant over the same facts. Establish parity before removing the old path. |
| [Iteration](../compiler/src/sema/sema_iteration.c) `cursor_allocation_only`, `snapshot_cursor` | Cursor proofs have separate error/snapshot modes and report-dependent proof collection. Some distinction is intentional for actual suspension representation. | Inventory required facts and invalidation before merging anything. Preserve final values, exception behavior and used-specialization policy. Add counterexamples for later-specialized cursor targets. |
| [Callable parsing](../compiler/src/frontend/parser_types.c) `parser_current_type`, [declarations](../compiler/src/frontend/parser.c), [binding grammar](../compiler/src/frontend/parser_statements.c) | The Phase 41 imported non-generic alias defect is a declaration-availability/type-classification problem, earlier than ownership validation. | Separate work item 42.6. Do not add an LSP parser or teach the C writer to recognize the missing alias. Root cause remains to be isolated with declaration-order probes. |
| [Library exports](../compiler/src/codegen/c/emit_c_library.c) `emit_c_library_exports`, descriptor/managed-result helpers | Source export policy, generated-name collisions, selected output mode and generated helper namespace checks share writer routines. | Split source export eligibility from a private target-specific namespace plan. Check collisions once the complete generated namespace is known, before writing headers. Generic LSP analysis must not invent a library prefix/output mode. No new collision bug is claimed here. |
| [Strings](../compiler/src/frontend/parser_expressions.c), [generic token scanning](../compiler/src/frontend/parser_generics.c), [C templates](../compiler/src/lowering/emit_c_strings.c) | Interpolation has parser nesting limits, a generic-body token observer and emission traversal. These are different jobs; only the printable-type rule is misplaced. | Preserve grammar recovery and intentionally uninstantiated generic bodies; consolidate source legality without conflating token scanning with typed traversal. |
| [Module finals](../compiler/src/sema/sema_finals.c), [runtime fragments](../runtime) | Compile-time arithmetic evaluation and checked runtime arithmetic are separate implementations at distinct phases. | Keep the phase split. Test equivalent operand/value semantics, signed minima, zero division, remainder, finite floats and conversions. Do not couple runtime execution to compiler diagnostic state. |
| C ABI, writer and runtime guards | Header identity, target layout, pointer/presence representation, output failures, debug-map allocation, evaluated bounds and callback commit/revalidation need later facts. | Keep them at their current boundaries. A raw `fail(` count is not a removal target. |

## 42.0 — Freeze evidence and pin the contracts

- Retain the current source including local changes and separate baseline
  installations. Record compiler, stdlib, Clang, LLDB, target and VSIX
  identities. Confirm source/build identity before interpreting a new run.
- Promote the catalogue into feature-owned permanent regressions. Give
  every source a stable ID and governing handbook rule. Keep the catalogue
  historical after promotion; do not turn observed faulty acceptance into
  an expected language rule.
- Add missing precision to the handbook, particularly printable template
  operands and record destination addressability, by comparing existing
  semantics and tests. Escalate an actual design conflict instead of
  accepting more types or changing copy/ownership behavior silently.
- Add a check-only compiler probe proving each source error occurs without
  a C stream, native header processing, or provider execution.

Exit: each F1–F6 case has a paired valid control, first diagnostic/span,
and a permanent owner. Existing negative controls remain negative.

## 42.1 — Centralize constructors and writable places

Implement F5 and F6 first as small, independent changes.

- Add a private constructor identity gate covering class subtype rules,
  invariant collection/map/nested-list tags, runtime constructor identity,
  copy construction and fallback construction. Reuse existing special
  factory validators; do not flatten their lifetime contracts into one
  generic constructor rule. Run it during discovery before argument effects.
- Extend destination validation with an explicit writable-place query.
  Distinguish a local, static slot, managed field, nested value field,
  indexed slot, temporary result and optional receiver path. Finality,
  readonly borrows, catch values and receiver mutation remain shared rules.
- Have struct-place lowering consume the validated path to produce its
  address. Preserve optional-write skip behavior, receiver/RHS evaluation
  order, static lazy initialization and runtime revalidation at commit.
- Cover nested C records, final/captured destinations, custom indexers,
  method receiver mutation and native copyback as well as ordinary writes.

Exit: check, builds, LSP and DAP agree for F5/F6 and their repairs; final
value and optional-write regressions retain output and cleanup.

## 42.2 — Resolve runtime method contracts once

- Extend the existing `BuiltinMethod`/resolved-operation path with the
  required source facts: operation, receiver capability, argument shape,
  positional policy, expected types, result and suspension classification.
  Prefer a small descriptor plus dedicated native validators to another
  independent table of method names in the writer or editor.
- Validate F1 arguments with `discover_value`, not merely an expected hint
  passed to `discover`. Cover computed inputs, named arguments, generic
  syntax, missing/extra arguments and readonly/scoped receiver restrictions.
- Review NativeResource, NativeCallback, readiness owner and indexed stream
  operations through the same boundary. Their unresolved static checks are
  candidates, not all confirmed defects from the six buffer/view examples.
- Resolve `runAsync`/`waitReady` adapters identically with and without a
  diagnostic report. Store the resolved contract for effects and lowering.
- Lower only evaluated arguments, storage selection, timeout/range guards,
  helper calls, cleanup and dynamic receiver revalidation. Preserve effects
  in atomic, cleanup, throwing, callback and suspending contexts.

Exit: one source contract feeds diagnostics, result typing, effect checks
and lowering. F1 rejects before C emission; valid runtime operations retain
evaluation order, release counts and zero final allocations.

## 42.3 — Share native argument and ownership decisions

- Bind named/positional slots once using the current native grammar.
  Record the resolved source place, parameter role, pointee, constness,
  nullability, direction, element/dimension identity and alias group in a
  private per-use plan. This is semantic data, not `NativeBorrow` C staging.
- Validate F2/F3, transfers, owner eligibility, output replacement,
  release-function self-borrow/acquire restrictions, scalar pointer slots,
  resource fields and simultaneous borrows before adapter generation.
  Reuse `validate_native_local`, `require_native_array` and existing owner
  contracts rather than writing another type relation.
- Use the plan from effects, resource flow and lowering. Only the writer
  chooses exact C temporaries and ABI conversions. Keep actual output
  registration, result-dependent transfer policies, dynamic pointer aliases,
  copyback validation and commit ordering after the provider returns.
- Never evaluate a source twice, read an ineligible output, free a borrowed
  pointer, widen constness, or lose an acquired result on a later error.
- Keep plans in `CompilerContext` invocation storage. Rebuild after
  specialization changes; do not publish arena pointers in LSP snapshots.

Exit: F2/F3 and the existing array-alias rule have one static decision;
both native profiles, failure/retry paths and header-backed controls pass.

## 42.4 — Validate interpolation before choosing C helpers

- Add a typed substitution check in semantic discovery. Resolve existing
  scalar/text/default formatter requirements after contextual typing;
  handle null and nullable values explicitly. Reject F4 at the substitution
  span, including computed, switched and generic-specialized operands.
- Preserve existing legal numeric, Boolean, char4, string, enum/flags and
  null behavior as established by current tests. Do not add arbitrary
  object printing, implicit calls or copies as part of the move.
- Record required default bindings/effects before graph sealing. Keep
  actual sink selection, text chunks, staging, cleanup and allocation in
  template lowering. Preserve evaluation of substitutions before opening a
  sink and exactly-once behavior when one throws or suspends.
- Leave parser nesting recovery and unused-generic token scanning intact.

Exit: F4 has API/LSP ranges at `${...}`, builds agree, and valid templates
have identical output, exception ordering and allocation cleanup.

## 42.5 — Remove mode-dependent ownership facts

- Inventory every `meo_context->report` branch. Parser recovery, diagnostic
  accumulation and editor observation can remain mode-dependent. Source
  legality, adapter selection, owner state and call targets cannot.
- Move `local_class`, owner exposure and resource-argument identities out
  of incidental C lowering into the resolved traversal. Preserve the proof
  distinction between known-local, caller-owned, mixed, unknown and expired.
- Compare resource-flow inputs and sealed dispatch targets before moving
  the final check. Keep summaries sound across aliases, callbacks, weak
  fields, virtual dispatch, recursion and later generic specializations.
- Run one authoritative source flow pass before either check return or
  emission. Replace the old emitter pass only after counterexample tests
  show identical decisions; retain representation invariants as needed.
- Review cursor proofs and export namespace planning separately using the
  structural inventory above. Do not turn them into a broad AST rewrite or
  change unused-generic checking policy.

Exit: pure complete-source acceptance no longer relies on a C writer
recording semantic facts. Repeated API/editor requests leave no stale facts
or tracked allocations; timing, visits and peak bytes are explained.

## 42.6 — Repair imported callable type classification

Carry the [known alias parser defect](phase-41.md#known-pre-existing-parser-follow-up)
as a separate patch within this plan. Reproduce selective/qualified forms,
same-file versus sibling module, declaration order and generic/non-generic
aliases. Trace alias availability before `parser_current_type` chooses the
strong class constructor grammar. Use one import/type identity resolution
path shared by all compiler requests. Do not infer a type from `s_` spelling
or accept arbitrary class initializers as lambdas.

Exit: ordinary imported aliases behave like the equivalent local aliases
in check/build/editor/debug paths. Missing/private/ambiguous aliases still
report the actual source problem. Generic qualified controls stay valid.

## 42.7 — LSP, debugger and VS Code acceptance

The LSP server calls the compiler analysis service; VS Code forwards its
diagnostics. The extension launches `meo debug --dap`, which uses the
existing project build/publication pipeline. Fix these compiler decisions
at their owners rather than adding extension-side language validation.

- Extend the shared feature corpus for check-only API, real projects and
  LSP edits. Assert diagnostic ID/message, source, API span and UTF-16 editor
  range, including Unicode paths, incomplete-buffer recovery, cancellation
  and clean repair. Test hover/signature help/completion against the same
  resolved operation facts; a plausible hover must not mask a source error.
- Extend actual DAP launch rejection tests with all promoted inputs and
  matching native companions. Preserve executables/maps byte-for-byte,
  require the first source diagnostic, no protocol output and no stale-image
  launch marker. Repair the same project, launch and hit a fresh breakpoint.
- Exercise closures, native buffer/view/resource locals, failed replacement,
  exceptions and suspended tasks at live stops. Verify capture/owner roles,
  stale reference invalidation and no inspection calls or target allocations.
- Run `meo-editor-assets` and `debug-client-contract`, then the installed
  `vscode-lsp-host` and `vscode-debug-host` suites with a verified staged
  VSIX and matching compiler. Add cases for invalid unsaved buffer feedback,
  save/build/debug rejection and repair. Include real Problems, hover,
  signature help, breakpoint, Watch and step behavior. Record the actual
  VS Code version and host; protocol tests alone cannot close this item.
- Preserve extension/compiler compatibility. Change JavaScript only when
  protocol evidence identifies an extension-specific failure. Do not
  duplicate arity, ownership, native or printable-type rules in JavaScript.

Exit: editor diagnostics arrive before the user presses Build/Debug, and
the real installed extension shows the same outcomes as API/LSP/DAP tests.

## Verification and sign-off

Start implementation changes with quick using the current
[installation guide](../docs/getting-started/installation.md). Run Windows
and Linux groups sequentially, keep compilation serialized and stop on an
alarm. Register promoted cases in existing feature harnesses and the
[inventory](../tests/test_inventory.json); do not count raw-file checks as
the real-project path.

| Change | Required focused evidence in addition to quick |
| --- | --- |
| Constructors and places | `phase32`, `phase33`, `phase34`, `final-values`, collection argument projects, optional-write/runtime cases |
| Runtime operation contracts | `phase36`, `native-projects`, `native-lifetimes`, `native-worker`, `native-reply-lifetime`, `native-reply-layout`, offline `async-smoke` |
| Native argument plans | `native-call-plans`, `native-transfers`, `native-resource-flow`, `native-unit-lifetimes`, ownership expression projects, local C provider controls |
| Interpolation | Existing string/template/numeric/default-binding tests, `effect-diagnostics`, `resolved-program`, `context-leaks`, exception and allocation-failure cases |
| Shared facts and alias parsing | `context-leaks`, `resolved-program`, `effect-diagnostics`, generic/module/alias and resource-flow suites, `lsp-reuse` |
| Editor and debugging | `debug-ownership-launches`, `debug-closures`, map, stepping, evaluate, ownership, exception, task and DAP groups, plus both installed VS Code host suites |

For each patch record changed decision owners, deleted policy duplicates,
retained invariants, first diagnostics and acceptance differences against
the frozen compiler. Verify rollback and zero final tracked allocations on
success, rejection, throw, cancellation, failed copy/capture and single and
persistent allocation failures. Check no C/native units are staged for an
early source error. Measure representative repeated analysis, generic and
flow visits, peak memory, debugger reads and stop latency against baseline.

Run architecture gates for dependency/boundary changes; review every new
edge individually. Run documentation and example checks for affected pages,
and distribution verification for packaging changes. macOS-specific changes
require that host's applicable tests. Stress, live TCP and the 10.10 rerun
remain excluded unless explicitly requested.

Close the phase only when F1–F6 and the alias item agree across required
consumers, structural work is resolved or explicitly classified with
evidence, memory/publication checks pass, and real VS Code acceptance has
run or the phase clearly remains open for that requirement. Report passed,
failed, skipped, unsupported and unrun checks separately.

## Audit verification record

| Observation performed for this plan | Windows x64 | Linux WSL |
| --- | --- | --- |
| Complete source check/release/debug inputs | 22, including 15 disagreements | Same 22, same 15 disagreements |
| Positive CLI controls through `meo run` | 3 passed | 3 passed |
| Actual LSP edits for confirmed gaps | 15 missing-diagnostic observations | Same 15 |
| Actual DAP invalid launches | 15 rejected safely, artifacts preserved | Same 15 |
| Repair and live source breakpoint | Passed | Passed |

Windows compiler SHA-256:
`4731329f1b4c9e8df4ed615ca3508c62a93c0a06e52c81ff0f27ac5a6906692d`.
Linux compiler SHA-256:
`ba4c32d1b9b1f65989e1559ccdf118e43d85f6a4d70b74bd6c301a543724c75d`.
Both are the retained Phase 41 binaries, stdlib revision 70. Windows
Clang/LLDB is 23.1.5; Linux Clang/LLDB is 21.1.8. The Linux adapter is
`/usr/bin/lldb-dap-21` via `MEO_LLDB_DAP`. No compiler rebuild was needed
for this documentation/audit task.

Local commands are retained in `dist/phase42/audit.py` and
`dist/phase42/editor-audit.py`. Each takes `--compiler <installation>` and
`--out dist/phase42/<host>`. Their per-host `results.json` and
`editor-results.json` retain full diagnostic/protocol observations; the
tracked catalogue carries the inputs and normalized outcomes. Evidence
projects and local C providers remain alongside them. The repaired source
was used for the final live breakpoint, not an intentionally invalid image.

The new gaps are intentionally reproduced failures, not fixed-test passes.
No new memory/fault sweep, complete quick tier, real VS Code extension host,
macOS, stress, live TCP or 10.10 run was performed for this plan. Earlier
Phase 41 passes do not validate future Phase 42 changes. Real VS Code host
acceptance and allocation accounting are explicit implementation gates.

## Implementation record

The user authorized implementation of this work order. Implementation and
the listed Windows/Linux host gates are complete. The original audit
observations remain historical reproductions of the pre-edit compiler.

The pre-edit source snapshot includes the uncommitted audit and plan:
`dist/phase42/baseline-source.zip`, SHA-256
`5d0c035134bb1e7387bae9a53961b2503687b697c4da9304d2f18b1e9fe7b95d`.
The Windows baseline installation is `dist/phase42/baseline-win`, with
compiler SHA-256 `4731329f1b4c9e8df4ed615ca3508c62a93c0a06e52c81ff0f27ac5a6906692d`.
The original 43-command Windows quick selection passed before the new
corpus was added. Candidate builds use `dist/phase42/candidate` and the
existing Clang/LLD toolchain; stdlib remains revision 70.

The implementation shares constructor identity, writable-place,
runtime-operation, native argument and interpolation rules. Resource flow
runs on sealed semantic bodies before either check completion or emission.
Callable categories are predeclared across the loaded source graph; local
declaration parsing then uses the actual callable identity, including
selective and qualified imports. C staging and dynamic safety remain in
lowering. Private native argument records are rebuilt for each traversal
instead of retaining local bindings on reusable syntax nodes.

The first 23 shared source cases covered the original fifteen and
additional native value, readiness-factory and field-place boundaries.
The new project harness checks both profiles, rollback, actual DAP source
rejection, live repaired breakpoints, callable import visibility and source
repair. Its Windows runtime allocation sweep covered 16 attempts, peaked
at 396 bytes and finished at zero; the compiler arena sweep covered 159
allocation failures and finished at zero. Expanded cases and final host
selections are recorded below.

Broader testing exposed a new gate rejecting a legitimate owning
`acceptAsync` initializer. A validated per-expression factory identity now
distinguishes that initializer from an ordinary method invocation. Timeout
type checking also runs in the shared factory validator. The repaired
offline async suite passed without opening a socket. Callback constructor
shape/unsafe checks share one gate while preserving their early diagnostic
order. Template discovery also accounts for literal substitutions and
declared nullable storage before selecting C helpers.

Each new architecture edge was reviewed individually. The gate currently
passes with 383 inputs, 7,295 dependencies and 909 policy entries. Obsolete
report-dependent semantic allowances and writer-side formatter lookup
edges were removed. No public compiler API, runtime layout or source-map
format changed.

The initial serialized host selections are `dist/phase42/windows-verify.ps1`
and `dist/phase42/linux-verify.sh`. Both include the installed VS Code host
suites. Matching native VS Code 1.151.1 is available on Windows and Linux
WSLg; Linux GUI prerequisites were provisioned for those tests. Actual
VS Code acceptance was verified in the receipts below.

The broader Windows run found a diagnostic-order regression in the alias
category prepass: a later lexical error could precede an earlier grammar
error. Header advancement now defers only lexical errors to real parsing;
allocation failures still terminate the invocation. The checkpoint belongs
to the parser copy and is restored on either return path. A cheap alias
presence guard avoids scanning ordinary non-alias sources. Existing context
diagnostic probes and a new real-project case cover the original error
order. A matched native-worker comparison also found that specialized
runtime traversal had omitted ordinary adapter-reference discovery. Both
worker and resource-wait paths now retain it. The focused corpus has grown
to 25 cases; its repaired Windows run passed actual DAP rejection/repair,
the same 16-attempt runtime sweep (396 peak bytes, zero final), and 153
compiler allocation failures with zero final tracked bytes.

The candidate used an LLVM junction to the normal installation. The native
review tool deliberately rejected an include resolved outside that candidate
root, so the remaining Windows selection moved to a normal `dist` rebuild;
the containment policy was not weakened. The rebuilt compiler SHA-256 is
`fa21c25f3f5d1326c906bb0756062ad80d93ecc6f34a37c9cbf7045e9fa5c607`,
distribution set `dec6467cd808f4b0e60689f3596c372d93d62243c82b74c7711099cf114489aa`.
`dist/phase42/windows-tail.ps1` records the installed-path continuation and
`windows-controls.ps1` the cursor/runtime and frozen ABI controls.

### Remaining layer boundaries reviewed

`cursor_allocation_only` and `snapshot_cursor` intentionally retain separate
results. Both use `check_cursor` over the closed helper group, but only the
former proves exception restrictions (`check_errors = 1`). A snapshot may
throw through a lazy static read. Reusing its success as an exception proof
would be unsound. Proof collection now runs during effect discovery for
both analysis and emission. `recheck_cursor_proofs` runs after concrete
dispatch targets are sealed; the function/cursor pairs and caches belong
to the invocation context. No cross-invocation proof cache was introduced.
The factoring harness also promotes `reject_iteration_flow_late` and
`reject_iteration_flow_virtual` into real created projects, all three CLI
analysis/build paths, LSP diagnostics, rejected DAP launches and rollback.
These two structural controls are separate from the 25 shared expression
cases. Snapshot/helper/static-dispatch runtime controls remain selected
separately so a valid snapshot is not confused with an exception proof.

Library checks were classified individually rather than moved wholesale.
Source export eligibility already belongs to `validate_functions`. The
remaining failures in `emit_c_library_exports`, `emit_collection_level`
and managed-result helpers depend on the selected standalone-library mode,
prefix, public ABI descriptors,
release helpers and external C symbols. Generic editor analysis has no
selected header namespace. These checks remain in the target layer; this phase
does not introduce a second namespace planner or alter ABI naming. Header
publication remains transactional. A future backend namespace refactor
must preserve that distinction and validate the complete namespace before
header bytes are published. No new namespace collision defect was found
or claimed by the audit.

Native argument plans contain source identity, element type, nullability
and ownership eligibility. Lowering still stages actual addresses and
copyback, tests dynamic overlap and bounds, registers acquired resources,
and handles allocation/header/provider failures. Those are execution or
target facts. Resource flow instead consumes sealed semantic bodies once,
before the analysis/emission branch. It no longer relies on C emission to
discover an ownership fact.

The final report-branch inventory leaves bounded diagnostic collection and
rendering, statement grammar recovery, analysis capture/return, and the
package host's missing-native-validator capability check. The latter needs
an emitting host capable of providing external definitions; accepting an
extern declaration for analysis does not establish its link availability.
No source-rule branch remains conditional on a report in sema or effects.

### Host verification

The normal Windows installation passed all 43 quick commands, nine focused
native/context/resolved-program/effect groups and all 14 engine groups.
Earlier broader compatibility selections also passed ownership, collection,
nullable, class, lifetime and cleanup controls. The final API comparison
covered 838 check-only diagnostics; all 772 retained CLI rejections and
nine malformed-source diagnostics matched the baseline, preserving prior
output. Template ordering/suspension and iterator snapshot/helper/dispatch
controls passed their single and persistent allocation failures and retry.
Frozen ABI v2 C and C++ clients passed against current library exports.

Both actual Windows VS Code suites passed using the verified VSIX. Receipts
are `dist/phase42/windows-vscode-lsp` and `windows-vscode-debug`; their
identity files pin VS Code 1.151.1, commit
`5333c1dd678257d8b3d71cbd683e0923ad2d3d0d`, x64, the installed compiler and
VSIX SHA-256 `65030ca0b736dca5c004c237085216c257e511e605e61501a72bb67c24d3e9aa`.
The LSP host verified 25 unsaved source contracts, Problems, native Undo,
navigation, hover, multi-root and restart recovery. The debug host verified
two rejected source launches, preserved artifacts, repair and a breakpoint
at `editor_host.touch:87`, Watch/step behavior, suspended task inspection
and Test Explorer discovery/edit/run/cancel/rerun/debug.

The paired Windows debugger profile used three alternating before/current
samples with the same LLDB adapter. Both used 116 reads and 106,528 requested
bytes, with identical native/mapped local counts. Median combined client
inspection was 183.353 ms before and 181.021 ms after; this is a compatibility
observation, not a speed claim. Both finished at zero with 144 allocator
events. The retained summary is `dist/phase42/windows-debug-profile.json`.

Linux verification passed on Ubuntu 26.04.1 through WSL, using Clang
and LLDB 21.1.8. The installed compiler SHA-256 is
`02ace6028e02f272edcc5aa1e3225804ec854748c1a3b0b531c01ecca21df20c`,
distribution set `477024c7d4ee2730652c44dd71d65d66e63b378ffd5d730bd0e135e97b562b31`.
Its initial factoring sweep passed 16 runtime allocation positions (396
peak bytes, zero final) and 154 compiler allocation failures with zero
final bytes. All 43 quick commands and 14 engine groups passed. The broader
compatibility selection covered 22 distinct groups across `linux-focused`
and `linux-focused-tail`; the retained first attempt records the kit
symlink containment failure before the contained copy was installed.
No containment allowance was added. The 838 API diagnostics, 772 matched
CLI rejections, nine malformed-source comparisons, template/iterator fault
controls and frozen C/C++ clients passed on this host too.

Both installed VS Code suites passed natively under WSLg with the same
version, commit and VSIX as Windows. Their receipts and compiler identity
are in `dist/phase42/linux-vscode-lsp` and `linux-vscode-debug`. They verified
the same 25 LSP source cases, two rejected launches, repaired breakpoint at
`editor_host.touch:87`, native Undo, Watch/step, task inspection and Test
Explorer workflow. No sandbox exception or extension-side language rule
was needed. Product extension files remain unchanged.

The paired Linux debugger run used 86 reads and 73,792 requested bytes for
both versions. Native/mapped local counts and 144 allocator events were
unchanged, with zero final bytes. Median combined inspection was 149.528 ms
before and 143.739 ms after. See `dist/phase42/linux-debug-profile.json`.

### Repeated-analysis measurements

The same tracked compiler-context probe was built with Clang `-O1`, one
warm invocation then 150 checks per sample, five alternating pairs per
input. Inputs on native Linux storage remove the large `/mnt/c` input-path
overhead seen in the initial samples. Both versions finish every check
with zero tracked bytes. The source baseline is the frozen pre-edit zip;
the candidate uses the final compiler sources.

| Input | Before µs | After µs | Visits, both | Peak bytes, both |
| --- | ---: | ---: | ---: | ---: |
| Weak origin | 51.987 | 54.180 | 11 | 49,152 |
| Generic | 28.047 | 29.827 | 4 | 32,768 |
| Nullable flow | 31.133 | 32.073 | 16 | 32,768 |
| Capturing closures | 33.447 | 39.360 | 8 | 49,152 |
| Native array | 29.467 | 28.880 | 6 | 32,768 |

The scripts and raw measurements are `dist/phase42/measure.py`,
`measure-paired.py`, `measure-before/results.json`,
`measure-after/results.json` and `measure-paired.json`. Timing results are
bounded observations for these inputs. Visits and peak arena bytes did
not grow. A measurement-only control disabled category predeclaration on a
local-alias input whose alias already precedes its use. Nine alternating
current/control samples measured 39.693/33.527 µs, the same eight visits,
49,152 peak bytes and zero final bytes. This accounts for the approximately
6 µs closure increase: the category pass needed for imported and later
aliases. Ordinary files use the alias-presence fast guard. The control
binary is an attribution experiment, not an implementation alternative;
it cannot establish imported-alias correctness. See
`dist/phase42/measure-prepass.py` and `measure-prepass.json`.

### Completion and exclusions

F1–F6 and imported callable aliases now agree across the required compiler,
LSP and debugger consumers. The structural inventory is resolved by shared
semantic owners or classified above with the facts needed by the retained
layer. In particular, cursor snapshot/error proofs and selected C output
namespaces retain their distinct jobs. Public compiler API, language
ownership, runtime ABI/layout, source-map format, package locking and
serialized publication remain unchanged. The normal Windows `dist/meo.exe`
contains this implementation; the verified Linux installation is
`/home/dngo10/meo-phase42/install/meo`.

Exact source byte spans and UTF-16 editor columns after Unicode text pass
on both hosts, including the final Windows rerun in
`dist/phase42/windows-final-context`. The permanent factoring harness uses
created CLI projects, all profiles, first-error/rollback checks, LSP edits,
rejected DAP launches and a repaired live breakpoint. The final architecture
graph SHA-256 is
`75f394a6bdc4f0b82c2a0295ce16fb3c3bceadcfda1951722d3eac1d15893255`;
seven forbidden-edge, obsolete-exception and stale-artifact controls pass.

| Status | Result |
| --- | --- |
| Passed | Listed Windows x64/Linux WSL selections, real installed VS Code suites, distribution verification, source/ABI/diagnostic comparisons, rollback, allocation cleanup and documented performance controls. |
| Failed attempts, corrected | Implementation testing caught owning readiness-factory rejection, lexical diagnostic reordering and omitted adapter-reference discovery. Kit containment, Windows C-probe sysroot, inventory selection and the host test's save step were repaired; retained failed attempts are followed by passing reruns. No selected gate remains failing. |
| Skipped | 25 documentation examples explicitly marked with missing provider, module, SDK, GUI or network prerequisites; 106 excerpts remain excerpts. All 49 runnable stdout and six error examples passed on each host. |
| Unsupported | No selected host gate reported unsupported. Platform claims remain those in the existing platform matrix. |
| Unrun | macOS, stress selections, live TCP, the 10.10 rerun and other unselected inventory commands. The networking release hold remains unchanged. |

Verification also repaired the string-sink harness to use the existing
Windows Clang/MinGW helper. The installed LSP test observes each dirty-buffer
diagnostic before saving, then exercises ordinary check/build commands.
Product extension code needed no additional validation logic.
