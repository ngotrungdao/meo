# Clean House 1 — Phase 11 VO4 stabilization strategy

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Status** — [11.1](phase-11-baseline.md), [11.2](phase-11-rules.md), [11.3](phase-11-boundaries.md), [11.4](phase-11-context.md), [11.5](phase-11-source.md), [11.6](phase-11-diagnostics.md), [11.7](phase-11-frontend.md), [11.8](phase-11-capabilities.md), [11.9](phase-11-validation.md), [11.10](phase-11-ownership.md), [11.11](phase-11-effects.md), [11.12](phase-11-program.md), [11.13](phase-11-backend.md) and [11.14](phase-11-runtime.md) complete. Track accepted milestones in the [roadmap](../../roadmap.md).

Jump to [3. Proposed architecture after cleanup](#3-proposed-architecture-after-cleanup).

The goal is to make each language rule easy to locate, change and test.
A normal build and an editor checking the same project should agree on
the meaning of the program. A failed compilation should leave the next
compilation unaffected. A clean checkout should produce a usable installation
without depending on files left behind by a previous build.

## Scope and decision rules

- Follow the [V1 specification hierarchy](../../language/specification.md#which-rule-governs)
  and [foundational decisions](../../language/master-specification.md). Preserve Clang/LLVM
  and the C backend for both development and release.
- Preserve [single ownership](../../language/ownership.md), weak expiry, embedded
  lifetimes, isolate separation, evaluation order and deterministic cleanup.
  Preserve [cancellation and final access](../../language/async-runtime.md) and
  [native package contracts](../../language/native-packages.md).
- Preserve V1 callers, diagnostic compatibility, package identity, legacy
  imports, locked builds and the public C ABI. Keep standard library algorithms
  in their packages and language guarantees in the compiler and runtime.
- Record disagreements between the approved design and current behavior.
  A compatibility fixture documents an observation. Changing syntax, ownership
  or another language mechanism requires a decision under
  [roadmap section 17](../../history/legacy-roadmap.md#17-open-issues-and-approval-gates).
- Keep [L8.8 closed](../../history/legacy-roadmap.md#windows-1010-rerun-and-l88-closure). Preserve
  its evidence and safeguards. This plan authorizes no stress runs or repeat
  of 10.10. Record unverified coverage explicitly.
- Make one independently reversible change at a time. Separate file moves,
  behavior corrections and performance changes so reviewers can see which
  change affected a result.

## Evidence behind the priorities

The initial review was a source inventory and inspection of representative
paths. Reproduce these observations against the pinned 11.1 candidate.

| Observation | Consequence for the work order |
| --- | --- |
| The [Windows 10.10 rerun](../../history/legacy-roadmap.md#windows-1010-rerun-and-l88-closure) passed against retained revisions 45 and 49. Subsequent working-tree runtime and TCP changes have separate evidence. | Identify the exact candidate before assigning any passing result to it. |
| The [Windows workflow](../../../.github/workflows/driver-regression.yml) invokes [build.py](../../../scripts/build.py), which expects LLVM and MinGW under the output directory by default. [Git excludes dist](../../../.gitignore). | Verify how a clean runner obtains the bundle. Treat the apparent provisioning gap as a hypothesis until reproduced. |
| [Compiler state](../../../compiler/src/core/compiler.c), [module resolution](../../../compiler/src/core/compiler_modules.c) and [generic specialization](../../../compiler/src/frontend/parser_generics.c) depend on mutable globals and explicit resets. | Inventory owners, borrowed references and reset order before introducing long-lived compiler sessions. |
| [Tokens](../../../compiler/src/core/compiler_internal.h) record file and line. The [lexer](../../../compiler/src/frontend/lexer.c) skips comments, and the compiler reports the first failure through stderr and longjmp. | Add source ranges and diagnostic storage before parser recovery or editor queries. |
| [Identifier rules](../../language/syntax.md#identifier-rules) discuss Unicode letters and digits. The lexer and [module validator](../../../compiler/src/frontend/parser_names.c) previously accepted every valid non-ASCII scalar at the start of a name. | Test the complete path for non-ASCII digits, symbols and combining marks. See the [11.7 decision](phase-11-frontend.md) for the approved leading-digit correction. |
| The review counted 311 calls matching `fail(...)` under C code generation. [Assignment](../../../compiler/src/lowering/emit_c_assignment.c) and [expression](../../../compiler/src/lowering/emit_c_expressions.c) checks include user-facing language decisions. | Classify each site. Keep backend invariants and target ABI diagnostics with their owners. The count is an inventory, not a defect total. |
| [emit_program](../../../compiler/src/codegen/c/emit_c.c) discovers dispatch and effects during lowering, then checks resource flow, suspension and static cycles. | Extract the information those analyses consume before moving them. Stopping immediately before C emission would miss real errors. |
| [Runtime fragments](../../../runtime/async/async_operation_runtime.h) are maintained as escaped C strings. [Standard library embedding](../../../scripts/embed_basic.py) already has a generator. | Pilot ordinary C as the editable source of one runtime fragment while preserving selection and emitted bytes. |

The initial count covered about 52,927 physical C and header lines under
`compiler/`, excluding `embedded_basic.h`. The driver accounted for 17,945
lines and code generation for 13,144. Use these figures to locate areas for
review. Reducing line counts is not an acceptance criterion.

## 3. Proposed architecture after cleanup

This proposed directory tree shows where each responsibility could live.
Use the dependency audit in 11.3 to decide which physical moves are worthwhile.

```text
newlang/
├── compiler/
│   ├── include/
│   └── src/
│       ├── core/
│       │   ├── context/
│       │   ├── memory/
│       │   └── diagnostics/
│       ├── source/
│       ├── frontend/
│       ├── ast/
│       ├── symbols/
│       ├── types/
│       ├── sema/
│       ├── ownership/
│       ├── effects/
│       ├── lowering/
│       └── codegen/
│           └── c/
├── runtime/
│   ├── memory/
│   ├── exceptions/
│   ├── collections/
│   ├── concurrency/
│   ├── async/
│   └── platform/
├── driver/
│   ├── cli/
│   ├── packages/
│   ├── native/
│   ├── toolchain/
│   └── platform/
├── stdlib/
│   ├── console/
│   ├── filesystem/
│   ├── native/
│   ├── net/
│   ├── process/
│   └── text/
├── tools/
├── scripts/
├── tests/
├── examples/
└── docs/
```

### Responsibility boundaries

| Component | Owns | Boundary |
| --- | --- | --- |
| Compiler context | Build lifetime, arena, diagnostics, project state | No mutable per-build state shared by independent contexts |
| Source manager and frontend | Source identities, text, ranges, tokens, syntax trees | No native toolchain invocation or C emission |
| Symbols and types | Declaration identity, lookup, inference, substitution, capabilities | Same decisions for direct, aliased and inferred uses |
| Semantic analysis | Type legality, ownership, effects, initialization, required cleanup | Can run without producing C |
| Lowering | Evaluation order, explicit temporaries and cleanup paths | Consumes resolved decisions and preserves source origins |
| C backend | C representation, declarations, ABI details and selective emission | No independent reimplementation of language legality |
| Driver | CLI, package loading, target selection, toolchains and file publication | Supplies inputs through explicit interfaces |
| Runtime | Storage, destruction, weak identity, scheduling, async completion | No compiler AST or editor dependencies |
| Standard library | Public APIs, algorithms and package-owned native adapters | Uses ordinary package contracts |
| Future tools | Editor protocols, presentation and user interaction | Query the compiler without duplicating its type system |

These are logical boundaries. Decide physical directories after measuring
dependencies. Introduce the smallest resolved records needed by each migration.
An optimizing IR, new backend or wholesale compiler rewrite is outside scope.

## A. Establish the foundation

### 11.1 — Pin the baseline

[Reproduction, results and rollback](phase-11-baseline.md) · [Host measurements](phase-11-baseline.json)

- [x] 11.1.1 Record the source commit, local changes, generated inputs and retained installations. Preserve unrelated work.
- [x] 11.1.2 Identify the candidate and rollback pairs by compiler hash, standard library manifest, target and toolchain version. Record revision numbers separately from hashes.
- [x] 11.1.3 Map the build path from CLI and in-memory entry points through resolution, validation, lowering, emission and native linking.
- [x] 11.1.4 Inventory mutable globals, allocation owners, borrowed pointers, temporary files, release paths and reset functions.
- [x] 11.1.5 Classify test commands by host, prerequisites, resources and side effects. Identify which suites include stress cases.
- [x] 11.1.6 Reproduce clean builds on Windows x64, Linux x64 under WSL and Apple Silicon macOS. Record missing prerequisites and any local-only dependencies.
- [x] 11.1.7 Capture representative accepted and rejected programs, emitted C, output preservation, execution results, timings and memory measurements where permitted.
- [x] 11.1.8 Publish the evidence, missing coverage and exact rollback procedure. Keep candidate outputs separate from retained installations.

**Exit condition.** A second developer can reproduce the identified build,
distinguish historical evidence from fresh results and restore the previous
compiler and library together. Resolve any build blocker before relying on
that host for comparisons.

### 11.2 — Reconcile the language specification

[Rule index and decisions](phase-11-rules.md) · [Three-host results](phase-11-rules.json)

- [x] 11.2.1 Index each approved rule against its implementation and positive and negative fixtures. Preserve the [L1–L36 register](../../history/urgent-refactor-limitations.md#limitations-after-8610).
- [x] 11.2.2 Compare lexical rules for identifiers, reserved and contextual words, literal escapes, interpolation, comments and operators. Include Unicode paths and identifiers as separate cases.
- [x] 11.2.3 Check value types, nullability, numeric promotion, overflow, narrowing, division and explicit conversions.
- [x] 11.2.4 Check classes, structs, interfaces, constructors, visibility, overrides and static initialization.
- [x] 11.2.5 Compare direct, inferred and explicitly specialized calls. Include generic constraints, aliases and collection elements.
- [x] 11.2.6 Trace strong roots, embedded children, weak revalidation, captures, partial construction and destruction order.
- [x] 11.2.7 Check expression order and cleanup on return, break, continue, throw, catch, rethrow and finally.
- [x] 11.2.8 Check atomic restrictions, suspension, isolate boundaries, native borrows, transfer conditions and final acknowledgement.
- [x] 11.2.9 Classify each discrepancy as an implementation defect, documentation drift, intentional limitation or open design question. Record approvals before changing behavior.

**Exit condition.** Each finding has a rule citation, smallest reproducer,
expected and observed outcomes, affected hosts, responsible subsystem and
decision. Unresolved design changes remain visible and separate from cleanup.

### 11.3 — Enforce architectural boundaries

[Dependency review and extraction order](phase-11-boundaries.md) · [Exact policy](../../../scripts/architecture.edges) · [Failing controls](../../../tests/harness/check_architecture.py)

- [x] 11.3.1 Assign each rule, data structure and generated artifact an owner.
- [x] 11.3.2 Map header includes, function calls, shared state and generated dependencies.
- [x] 11.3.3 Identify cycles and record the specific data crossing each boundary.
- [x] 11.3.4 Define narrow interfaces and document who owns their inputs and results.
- [x] 11.3.5 Add dependency checks with a failing control. Record existing exceptions individually and prevent new ones.
- [x] 11.3.6 Define canonical sources, regeneration commands and freshness checks.

**Exit condition.** The dependency review identifies a safe extraction order.
New violations fail automatically. Reassess the remaining schedule at this point.

## B. Isolate compiler infrastructure

### 11.4 — Give each compilation its own context

[Context lifetime, verification and rollback](phase-11-context.md) · [Paired measurements](phase-11-context.json)

- [x] 11.4.1 Introduce an internal context behind the [existing compiler API](../../../compiler/include/compiler.h). Keep legacy entry points working.
- [x] 11.4.2 Move arena and temporary resource ownership into the context.
- [x] 11.4.3 Move diagnostics, recovery state and current source position.
- [x] 11.4.4 Move module registries, provider identities, loader callbacks and package caches.
- [x] 11.4.5 Move functions, types, layouts, local bindings and lookup indexes.
- [x] 11.4.6 Move generic registries, specialization counters and active expansion state.
- [x] 11.4.7 Isolate remaining emission state, temporary streams and driver handoffs.
- [x] 11.4.8 Recheck the [closure counter reproducer](phase-11-baseline.md#closure-reproducer). Alternate two unrelated projects in one process, including identical names with different package identities.
- [x] 11.4.9 Check success, rejection, cancellation where supported and failed initialization. Detach borrowed inputs before freeing the arena.

**Exit condition.** An A → failing B → A sequence produces identical A results
with no stale callbacks, retained project state, live arena allocations or
temporary files. Keep compilation serialized until isolation is proven.

### 11.5 — Unify source management

See the [position contract and three-host checks](phase-11-source.md).

- [x] 11.5.1 Assign each source a stable identity within its compilation, including unsaved and generated inputs.
- [x] 11.5.2 Record half-open UTF-8 byte ranges on tokens and relevant syntax nodes.
- [x] 11.5.3 Centralize line indexing and conversions to display and editor positions.
- [x] 11.5.4 Preserve spelling and comment ranges without changing token meaning.
- [x] 11.5.5 Retain original locations through interpolation, specialization, synthetic receivers and lowering.
- [x] 11.5.6 Test LF, CRLF, tabs, multiline input, combining marks, supplementary Unicode characters and malformed input.

**Exit condition.** Source ranges select the intended text and round-trip
through supported position encodings. Existing file and line reports remain stable.

### 11.6 — Introduce structured diagnostics

See the [diagnostic contract, recovery limits and verification](phase-11-diagnostics.md).

- [x] 11.6.1 Give each diagnostic an identifier, severity, primary range and message.
- [x] 11.6.2 Separate collection from rendering. Define storage lifetime on failure.
- [x] 11.6.3 Preserve the default V1 command-line text and exit status.
- [x] 11.6.4 Add related declaration and origin ranges for detailed views.
- [x] 11.6.5 Keep fatal allocation failures and invalid internal state out of ordinary parser recovery.
- [x] 11.6.6 Recover at known grammar boundaries with guaranteed forward progress and bounded diagnostic storage.
- [x] 11.6.7 Verify multiple independent errors, incomplete files, deterministic ordering and cleanup.

**Exit condition.** The first diagnostic remains compatible. Additional
diagnostics never permit emission of a failed program or replacement of
previously valid output.

## C. Make language decisions authoritative

### 11.7 — Clean up the lexer, parser and AST

See the [approved migration, tree ownership and host results](phase-11-frontend.md).

- [x] 11.7.1 Apply approved identifier and reserved-word decisions consistently to source and package names. Preserve contextual readiness clauses.
- [x] 11.7.2 Consolidate literal and operator parsing. Test precedence, interpolation, escapes and malformed delimiters.
- [x] 11.7.3 Document syntax-tree ownership and distinguish written syntax from synthesized nodes.
- [x] 11.7.4 Separate generic declaration parsing from specialization bookkeeping without changing expansion limits or diagnostic chains.

**Exit condition.** The approved syntax matrix passes. Every intentional
acceptance change has an explicit decision and migration note.

### 11.8 — Consolidate symbols and type capabilities

See the [identity and capability decisions, measurements and rollback](phase-11-capabilities.md).

- [x] 11.8.1 Give declarations a consistent identity across aliases, imports, nested scopes and package boundaries.
- [x] 11.8.2 Centralize decisions about copying, assigning, embedding, borrowing, capturing, returning and crossing isolate or ABI boundaries.
- [x] 11.8.3 Isolate nullable and collection encodings behind tested helpers. Preserve layout and representation until a change is justified.
- [x] 11.8.4 Compare generic inference, explicit specialization, interface dispatch and ordinary calls using the same [capability tables](../../language/type-capabilities.md).

**Exit condition.** Equivalent type questions produce equivalent decisions
across direct and generic paths. Preserve intentional differences with fixtures.

### 11.9 — Extract user-facing checks from C generation

**5 of 5 complete.** [Validation and host evidence](phase-11-validation.md) · [Failure inventory](phase-11-failure-sites.tsv) · [Measurements](phase-11-validation.json).
Windows, WSL and macOS passed 35 paired checks and 88 compatibility cases each. Shared semantic checks replace 34 direct language failure sites. The inventory assigns the remaining 207 to 11.10–11.13.

- [x] 11.9.1 Classify each code generation failure site as language validation, lowering invariant, target or ABI requirement, or operational failure.
- [x] 11.9.2 For each family, identify the facts currently discovered while emitting C. Record those facts independently first.
- [x] 11.9.3 Start with one assignment rule. Compare both implementations on accepted and rejected cases before removing the old decision.
- [x] 11.9.4 Repeat for expression types, conversions, constructors, fields, calls, parameters and collection operations.
- [x] 11.9.5 Keep genuine backend failures in place. Check diagnostic order, original locations and accepted output after every extraction.

**Exit condition.** Each migrated rule has one authoritative check. Its
language diagnostic can be produced without writing C. Track any remaining
dependencies explicitly through 11.10–11.13.

### 11.10 — Consolidate ownership and lifetime analysis

**4 of 4 complete.** [Release paths and verification](phase-11-ownership.md) · [Host measurements](phase-11-ownership.json).
Windows, WSL and macOS passed 15 ownership programs, 89 resource diagnostics, 46 accepted resource cases and cross-module release protection. All tracked bytes returned to zero. Dispatch enumeration still precedes resource analysis.

- [x] 11.10.1 Trace each acquisition to its release obligation, including partially built objects, failed arguments and temporaries.
- [x] 11.10.2 Centralize weak revalidation across aliases, calls, mutations, iteration and suspension.
- [x] 11.10.3 Preserve lexical and isolate ownership, embedded identities and cleanup order through exceptional exits.
- [x] 11.10.4 Extract native resource flow decisions from C lowering into [semantic analysis](../../../compiler/src/ownership/sema_resource_flow.c). Cover conditional transfers, borrowed storage and duplicate release controls.

**Exit condition.** For each covered path, exactly one owner releases each
acquired resource. Expired weak references stay expired and no borrow outlives
its permitted scope.

### 11.11 — Separate effects, suspension and initialization checks

- [x] 11.11.1 Build call and dispatch information before C emission. Include closures, generic methods, external calls and unreachable declarations that still require checking.
- [x] 11.11.2 Extract suspension analysis into [semantic effects](../../../compiler/src/effects/sema_effects.c) and preserve conservative handling of unknown targets.
- [x] 11.11.3 Extract [static cycle detection](../../../compiler/src/effects/sema_initialization.c) and preserve initialization order and failure cleanup.
- [x] 11.11.4 Verify atomic restrictions, cancellation, native disarm and final-access acknowledgement. Never free storage solely because a timeout expired.

**Exit condition.** Semantic analysis detects restricted suspension and static
cycles without running the C writer. Reachability optimizations do not silence
required diagnostics.

## D. Simplify lowering and runtime maintenance

### 11.12 — Define the typed program and cleanup representation

- [x] 11.12.1 Consolidate the resolved facts introduced in 11.8–11.11. Reuse existing structures where their lifetime and invariants are clear.
- [x] 11.12.2 Express evaluation order, resolved calls, conversions, temporaries and source origins explicitly.
- [x] 11.12.3 Record cleanup obligations on ordinary, exceptional and suspension paths. Preserve final-access requirements.
- [x] 11.12.4 Add consistency checks and deterministic dumps for representative programs.

**Exit condition.** Reviewers can trace a source operation through type,
effects, lifetime and cleanup decisions before inspecting generated C.

### 11.13 — Simplify the C backend

- [x] 11.13.1 Consume the resolved program and remove superseded language decisions.
- [x] 11.13.2 Separate function bodies, declarations, exported ABI adapters and runtime selection.
- [x] 11.13.3 Consolidate C naming, escaping and source-origin handling. Preserve public symbols.
- [x] 11.13.4 Compare emitted C, reachable helpers, executable behavior, output size and native linking against the baseline.

**Exit condition.** Every intentional output difference is explained.
Unused helpers stay excluded and frozen C/C++ clients remain compatible.

### 11.14 — Make runtime sources readable

- [x] 11.14.1 Inventory embedded strings, feature guards, substitutions, includes and ordering constraints.
- [x] 11.14.2 Pilot one small fragment as readable C with a deterministic generator. Compare generated bytes before expanding the migration.
- [x] 11.14.3 Migrate memory, exception and collection support in independent changes.
- [x] 11.14.4 Migrate concurrency, asynchronous and platform support separately. Preserve selective inclusion and native package ownership.
- [x] 11.14.5 Add regeneration checks, compilation checks and a documented rollback for each family.
- [x] 11.14.6 Restructure the code base similar to the proposed file structure: compiler `core/source/frontend/symbols/types/sema/ownership/effects/lowering/codegen/c` and runtime `memory/exceptions/collections/concurrency/async/platform`.
- [x] 11.14.7 Follow up the structural review: promote `driver/` and `runtime/` to top-level components, place context under `core/context`, include them in architecture enforcement, and rerun build, probe and leak checks.

**Exit condition.** Each migrated fragment has one editable source. Clean
regeneration is deterministic and does not silently enlarge minimal programs.

## E. Build, distribution and reuse

### 11.15 — Simplify driver and package infrastructure

- [x] 11.15.1 Compare CLI option behavior across hosts. Share definitions where semantics agree.
- [x] 11.15.2 Separate build plans from host path, process and temporary file operations.
- [x] 11.15.3 Preserve provider identity, lockfiles, native input ordering, target validation and rejection of incompatible artifacts.
- [x] 11.15.4 Verify atomic output publication, cleanup after failed linking and compiler/library revision checks.

**Exit condition.** Ordinary source, package, locked and library builds retain
their contracts on each supported host. A failed build preserves prior output.

### 11.16 — Expose reusable analysis

- [x] 11.16.1 Define creation, reset and destruction for analysis contexts behind a narrow API.
- [x] 11.16.2 Support in-memory source overrides while retaining project and package identity.
- [x] 11.16.3 Return structured diagnostics, resolved symbols and types with explicit result lifetimes.
- [x] 11.16.4 Verify analysis without C output, native compilation, linking, package mutation or program execution.
- [x] 11.16.5 Compare language diagnostics with ordinary builds. Clearly identify checks that still require target headers or linking.
- [x] 11.16.6 Review a possible `vo4c check` interface separately. Exercise repeated analysis, cancelled queries and project closure.

**Exit condition.** Analysis and compilation agree on language legality for
the conformance corpus. Query results cannot silently survive invalidation.

### 11.17 — Make distribution reproducible

- [x] 11.17.1 Document and provision pinned build prerequisites for clean local and CI environments. Fix immediate blockers uncovered in 11.1 earlier.
- [x] 11.17.2 Build from a clean checkout and run from a separate installation without repository-relative dependencies.
- [x] 11.17.3 Verify compiler, runtime, provider catalog, bindings, embedded snapshot and installed library as a versioned set.
- [x] 11.17.4 Inventory dependencies and licenses. Measure installed and compressed sizes separately. Test proposed removals against ordinary and native package clients.

**Exit condition.** Documented steps reproduce the distribution contents
and explain platform differences. No default toolchain change is implied.

## F. Consolidate evidence and close

### 11.18 — Consolidate verification

- [x] 11.18.1 Publish a test inventory by subsystem, rule, target, prerequisites, cost and expected result.
- [x] 11.18.2 Define a lightweight development suite. Keep fault sweeps, scale tests and resource-intensive audits explicitly separate.
- [x] 11.18.3 Consolidate duplicated helpers only after comparing their platform and failure behavior.
- [x] 11.18.4 Add negative controls for dependency checks, leak detection and output preservation. Retain the first failure and cleanup evidence.

**Exit condition.** A contributor can find the tests for a rule, run the
appropriate subset and identify missing or unsupported coverage.

### 11.19 — Consolidate documentation

- [x] 11.19.1 Establish one current installation guide and point older revision records to it.
- [x] 11.19.2 Update the V1 index, compiler architecture, implementation status and platform matrix together.
- [x] 11.19.3 Preserve decision history, evidence and limitation IDs. Label superseded instructions as historical.
- [x] 11.19.4 Keep [AGENTS.md](../../../AGENTS.md) focused on active instructions and link to detailed verification records.

**Exit condition.** The README, design index, roadmap and work instructions
agree on supported behavior, current installation and remaining gaps.

### 11.20 — Verify the stabilization candidate

- [x] 11.20.1 Compare accepted programs, rejected programs, diagnostic locations, generated output and runtime results against 11.1.
- [x] 11.20.2 Review ownership, allocation accounting, failure cleanup, native resources, ABI compatibility and standard library independence.
- [x] 11.20.3 Compare phase timings, memory peaks and artifact sizes on matched hosts and toolchains.
- [x] 11.20.4 Verify clean installation and rollback. Publish exact revisions, commands, results, exclusions and unresolved risks.

**Exit condition.** Each stabilization claim is tied to evidence for the
actual candidate. Unrun checks remain unverified. Any unresolved safety
failure blocks the affected release claim.

## Verification and rollback for every milestone

Use the smallest representative cases first. The links below identify
existing evidence and possible checks. Review their workload before running
them. No aggregate suite is implied by inclusion here.

| Area | Evidence to retain |
| --- | --- |
| V1 compatibility | [Paired rejection harness](../../../tests/harness/run_rejection_tests.py), [generic matrix](../../../tests/harness/generic_matrix.py), accepted examples, exact output and unchanged artifacts after failure |
| Compiler lifetime | [Compiler allocation probe](../../../tests/harness/run_phase9_compiler_probe.py), repeated build sequences, arena ownership, temporary streams and failure cleanup |
| Package separation | [Provider catalog](../../../tests/harness/check_provider_catalog.py), [text boundary](../../../tests/harness/check_text_boundary.py), [native contracts](../../language/native-packages.md), installed and embedded paths |
| Runtime and ABI | [Ownership](../../language/ownership.md), [async runtime](../../language/async-runtime.md), [Phase 10 evidence](../phase-10/phase-10-verification.md), matched allocation and handle counts, platform leak checks where supported |
| Performance | Parsing, analysis, lowering, C emission, native compile/link and execution times separately. Record compiler and application memory peaks, C bytes, executable bytes and distribution size. |

1. Record the baseline and candidate hashes, host, toolchain, inputs and
   command. Use separate scratch directories and matched installations.
2. Run authorized checks sequentially on Windows, Linux WSL and macOS as
   applicable. Keep sanitizer and timing runs separate. Preserve existing
   guards and stop on a trip. Never automatically retry.
3. Investigate unexpected output, diagnostic or performance changes. Stop
   on leaks, duplicate release, escaped borrows, stale state, unreturned
   charges or premature release before native acknowledgement.
4. Keep the previous implementation available until equivalence is
   demonstrated. Restore the complete previous compiler and library pair
   if a migration fails. Retain the failing input and logs.
5. Update the roadmap and active work instructions when a milestone closes.
   Distinguish passed, failed, skipped and unsupported results.

## Deferred work

The following sequence is provisional. Reassess it after stabilization.

| Phase | Possible focus |
| --- | --- |
| 12 | VS Code integration, language server and formatter |
| 13 | VO4 source debugging and ownership-aware inspection |
| 14 | Standard library expansion driven by real applications |
| 15 | Networking and concurrency scalability |
| 16 | Smaller distributions and alternative backend evaluation |
| 17 | Self-hosting feasibility and bootstrapping |

Basic syntax highlighting can proceed independently if prioritized.
TinyCC, GCC, a custom native backend, a VM, new syntax and changes to
ownership semantics require separate evaluation and approval. Keep these
decisions outside the stabilization work.

Current pointer: the approved first Phase 12 developer-command slice
(`create`, `run` and shared command classification) is tracked in the
[roadmap](../../roadmap.md#phase-12--developer-cli-and-debugger) and the
[CLI design](../../architecture/cli-and-project-workflow.md). This historical
phase record remains closed; debugger and source-location work are not yet
approved by this pointer.
