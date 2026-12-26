# MEO roadmap

> **Status:** current · **Authority:** phase planning · **Owner:** roadmap and work order

[Phase 11 work order and architecture](records/phase-11/clean_house_1.md) · [Earlier phases and L1–L36 history](history/legacy-roadmap.md) · [Approval gates](history/legacy-roadmap.md#17-open-issues-and-approval-gates)

[Phase 12 — Developer CLI and debugger](#phase-12--developer-cli-and-debugger) · [Phase 13 — Developer tooling](#phase-13--developer-tooling) · [Phase 14 — C interoperability](#phase-14--c-interoperability)

## 11.1 — Pin the baseline

**8 of 8 complete** at `55811e5`. The [host record](records/phase-11/phase-11-baseline.json) identifies each installation separately. The bounded checks establish a comparison point. [L8.8 remains closed](history/legacy-roadmap.md#windows-1010-rerun-and-l88-closure).

- [x] 11.1.1 Pin [tracked inputs and generated data](records/phase-11/phase-11-baseline.md#inputs).
- [x] 11.1.2 Identify [candidate and rollback installations](records/phase-11/phase-11-baseline.md#pairs).
- [x] 11.1.3 Trace [CLI, embedding and linking](records/phase-11/phase-11-baseline.md#build-path).
- [x] 11.1.4 Inventory [state, ownership and teardown](records/phase-11/phase-11-baseline.md#state-and-cleanup).
- [x] 11.1.5 Classify [test cost and effects](records/phase-11/phase-11-baseline.md#test-selection).
- [x] 11.1.6 Build from [clean sources on three hosts](records/phase-11/phase-11-baseline.md#reproduction).
- [x] 11.1.7 Compare [success, rejection, preserved C and memory](records/phase-11/phase-11-baseline.md#observations).
- [x] 11.1.8 Publish [coverage and rollback](records/phase-11/phase-11-baseline.md#rollback).

## 11.2 — Reconcile the language specification

**9 of 9 review steps complete.** [88 observations per host](records/phase-11/phase-11-rules.json)
matched on Windows, WSL and macOS. All 35 runtime cases per host ended with zero
tracked bytes. The [verification record](records/phase-11/phase-11-rules.md#verification)
separates expected faults, source inspection and platform leak checks.

- [x] 11.2.1 Index the [approved rule families and evidence](records/phase-11/phase-11-rules.md#rule-index). Preserve L1–L36.
- [x] 11.2.2 Compare [tokens, identifiers and Unicode paths](records/phase-11/phase-11-rules.md#1122--tokens-and-source-paths).
- [x] 11.2.3 Check [values and conversions](records/phase-11/phase-11-rules.md#1123--values-and-conversions).
- [x] 11.2.4 Check [declarations and initialization](records/phase-11/phase-11-rules.md#1124--declarations-and-initialization).
- [x] 11.2.5 Compare [calls and substitutions](records/phase-11/phase-11-rules.md#1125--calls-and-substitutions).
- [x] 11.2.6 Trace [ownership and cleanup](records/phase-11/phase-11-rules.md#1126--owner-and-cleanup-trace).
- [x] 11.2.7 Check [control flow and failure](records/phase-11/phase-11-rules.md#1127--control-and-failure).
- [x] 11.2.8 Check [suspension and foreign access](records/phase-11/phase-11-rules.md#1128--suspension-and-foreign-access).
- [x] 11.2.9 Classify [findings and decisions](records/phase-11/phase-11-rules.md#findings). No language change approved.

## 11.3 — Enforce architectural boundaries

**6 of 6 complete.** Windows, WSL and macOS produced the same graph and rejected nine negative controls. The [compiler cleanup sequence](records/phase-11/phase-11-boundaries.md#verification-and-next-steps) ended with zero tracked bytes on each host.

- [x] 11.3.1 Assign [rule, data and artifact owners](records/phase-11/phase-11-boundaries.md#1131--owners).
- [x] 11.3.2 Map [dependencies and shared state](records/phase-11/phase-11-boundaries.md#1132--dependency-map).
- [x] 11.3.3 Identify [cycles and crossing data](records/phase-11/phase-11-boundaries.md#1133--cycles-and-crossing-data).
- [x] 11.3.4 Specify [interface lifetimes and failure paths](records/phase-11/phase-11-boundaries.md#1134--interface-contracts).
- [x] 11.3.5 Enforce the [reviewed policy](../scripts/architecture.edges) with [negative controls](../tests/harness/check_architecture.py) on pushes and pull requests.
- [x] 11.3.6 Record [canonical inputs and freshness checks](records/phase-11/phase-11-boundaries.md#1136--canonical-inputs-and-freshness).

## 11.4 — Give each compilation its own context

**9 of 9 complete.** [Windows, WSL and macOS](records/phase-11/phase-11-context.md) matched 88 language cases each. The original closure discrepancy is fixed. The [paired record](records/phase-11/phase-11-context.json) retains hashes, sizes, timings and memory results.

- [x] 11.4.1 Introduce [CompilerContext](../compiler/src/core/context/compiler_context.h) behind the unchanged public API.
- [x] 11.4.2 Scope arena and temporary resources to the [invocation](../compiler/src/core/compiler.c).
- [x] 11.4.3 Isolate source location, diagnostics and recovery.
- [x] 11.4.4 Scope [provider identities, caches and callbacks](../compiler/src/core/compiler_modules.c).
- [x] 11.4.5 Move declarations, type registries, proof state and indexes.
- [x] 11.4.6 Isolate [generic expansion](../compiler/src/frontend/parser_generics.c), iteration and closure numbering.
- [x] 11.4.7 Scope emission scratch and save, clear and restore driver link units.
- [x] 11.4.8 Verify [closure and package identity sequences](../tests/fixtures/compiler_context_probe.c) including nested rejection.
- [x] 11.4.9 Verify [failed initialization, late rejection and cleanup](../tests/harness/phase11_context.py). The compiler exposes no cancellation hook. Runtime cancellation coverage remains separate.

## 11.5 — Unify source management

**6 of 6 complete.** [Position contract and verification](records/phase-11/phase-11-source.md) · [Matched measurements](records/phase-11/phase-11-source.json).
All three hosts passed 88 cases each, the source and lifetime probes and same-path C comparison. The compiler arena grew from 320 to 352 KiB in the repeated-build check and returned to zero.

- [x] 11.5.1 Assign each source a stable identity within its compilation, including unsaved and generated inputs.
- [x] 11.5.2 Record half-open UTF-8 byte ranges on tokens and relevant syntax nodes.
- [x] 11.5.3 Centralize line indexing and conversions to display and editor positions.
- [x] 11.5.4 Preserve spelling and comment ranges without changing token meaning.
- [x] 11.5.5 Retain original locations through interpolation, specialization, synthetic receivers and lowering.
- [x] 11.5.6 Test LF, CRLF, tabs, multiline input, combining marks, supplementary Unicode characters and malformed input.

## 11.6 — Introduce structured diagnostics

**7 of 7 complete.** [Recovery and lifetime contract](records/phase-11/phase-11-diagnostics.md) · [Host results](records/phase-11/phase-11-diagnostics.json).
Each host passed 88 compatibility cases, nine paired CLI rejections, four compiler probes and the architecture checks. Tracked memory returned to zero. The internal collector stops before C generation. Recovery is limited to selected statement errors in one block.

- [x] 11.6.1 Give each diagnostic an identifier, severity, primary range and message.
- [x] 11.6.2 Separate collection from rendering. Define storage lifetime on failure.
- [x] 11.6.3 Preserve the default V1 command-line text and exit status.
- [x] 11.6.4 Add related declaration and origin ranges for detailed views.
- [x] 11.6.5 Keep fatal allocation failures and invalid internal state out of ordinary parser recovery.
- [x] 11.6.6 Recover at known grammar boundaries with guaranteed forward progress and bounded diagnostic storage.
- [x] 11.6.7 Verify multiple independent errors, incomplete files, deterministic ordering and cleanup.

## 11.7 — Clean up the lexer, parser and AST

**4 of 4 complete.** [Migration and ownership](records/phase-11/phase-11-frontend.md) · [Matched host measurements](records/phase-11/phase-11-frontend.json).
All three hosts passed the 88-case matrix, nine unchanged CLI rejections, four compiler probes and architecture controls. The approved exception rejects leading Unicode decimal digits. All other V1 spellings retain their behavior. Tracked memory returned to zero.

- [x] 11.7.1 Apply approved identifier and reserved-word decisions consistently to source and package names. Preserve contextual readiness clauses.
- [x] 11.7.2 Consolidate literal and operator parsing. Test precedence, interpolation, escapes and malformed delimiters.
- [x] 11.7.3 Document syntax-tree ownership and distinguish written syntax from synthesized nodes.
- [x] 11.7.4 Separate generic declaration parsing from specialization bookkeeping without changing expansion limits or diagnostic chains.

## 11.8 — Consolidate symbols and type capabilities

**4 of 4 complete.** [Identity and operation checks](records/phase-11/phase-11-capabilities.md) · [Host measurements](records/phase-11/phase-11-capabilities.json).
Windows, WSL and macOS passed the 88-case matrix, nine paired CLI comparisons, four compiler probes, five call paths and three additional generic programs. Tracked memory returned to zero. The V1 storage representation and public ABI are unchanged.

- [x] 11.8.1 Give declarations a consistent identity across aliases, imports, nested scopes and package boundaries.
- [x] 11.8.2 Centralize decisions about copying, assigning, embedding, borrowing, capturing, returning and crossing isolate or ABI boundaries.
- [x] 11.8.3 Isolate nullable and collection encodings behind tested helpers. Preserve layout and representation until a change is justified.
- [x] 11.8.4 Compare generic inference, explicit specialization, interface dispatch and ordinary calls using the same [capability tables](language/type-capabilities.md).

## 11.9 — Extract user-facing checks from C generation

**5 of 5 complete.** [Validation and host evidence](records/phase-11/phase-11-validation.md) · [Failure inventory](records/phase-11/phase-11-failure-sites.tsv) · [Measurements](records/phase-11/phase-11-validation.json).
Windows, WSL and macOS passed 35 paired checks and 88 compatibility cases each. Shared semantic checks replace 34 direct language failure sites. The inventory assigns the remaining 207 to 11.10–11.13.

- [x] 11.9.1 Classify each code generation failure site as language validation, lowering invariant, target or ABI requirement, or operational failure.
- [x] 11.9.2 For each family, identify the facts currently discovered while emitting C. Record those facts independently first.
- [x] 11.9.3 Start with one assignment rule. Compare both implementations on accepted and rejected cases before removing the old decision.
- [x] 11.9.4 Repeat for expression types, conversions, constructors, fields, calls, parameters and collection operations.
- [x] 11.9.5 Keep genuine backend failures in place. Check diagnostic order, original locations and accepted output after every extraction.

## 11.10 — Consolidate ownership and lifetime analysis

**4 of 4 complete.** [Release paths and verification](records/phase-11/phase-11-ownership.md) · [Host measurements](records/phase-11/phase-11-ownership.json).
Windows, WSL and macOS passed 15 ownership programs, 89 resource diagnostics, 46 accepted resource cases and cross-module release protection. All tracked bytes returned to zero. Dispatch enumeration still precedes resource analysis.

- [x] 11.10.1 Trace each acquisition to its release obligation, including partially built objects, failed arguments and temporaries.
- [x] 11.10.2 Centralize weak revalidation across aliases, calls, mutations, iteration and suspension.
- [x] 11.10.3 Preserve lexical and isolate ownership, embedded identities and cleanup order through exceptional exits.
- [x] 11.10.4 Extract native resource flow decisions from C lowering into [semantic analysis](../compiler/src/ownership/sema_resource_flow.c). Cover conditional transfers, borrowed storage and duplicate release controls.

## 11.11 — Separate effects, suspension and initialization checks

**11.11 complete.** [Semantic effects, suspension and initialization](records/phase-11/phase-11-effects.md) · [Measurements](records/phase-11/phase-11-effects.json).
Windows, WSL and macOS each passed 79 check-only effect and static-cycle checks with no output from the checker. The old initialization check was removed from codegen; resource flow remains after lowering pending the typed-program cleanup.

- [x] 11.11.1 Build call and dispatch information before C emission.
- [x] 11.11.2 Extract suspension analysis and keep unknown targets conservative.
- [x] 11.11.3 Extract static-cycle detection and preserve initialization order.
- [x] 11.11.4 Verify atomic restrictions, cancellation, native disarm and final access.

## Next decision

## 11.12 — Define the typed program and cleanup representation

**11.12 complete.** [Resolved program and cleanup trace](records/phase-11/phase-11-program.md) · [Measurements](records/phase-11/phase-11-program.json).
Windows, WSL and macOS each produced four byte-identical resolved-program dumps covering calls, conversions, temporaries, effects, cleanup paths and source origins. The projection is read-only and the C writer is not invoked. Architecture passed 252 inputs, 5,139 dependencies and 661 policy entries.

- [x] 11.12.1 Consolidate the resolved facts introduced in 11.8–11.11.
- [x] 11.12.2 Express evaluation order, resolved calls, conversions, temporaries and source origins explicitly.
- [x] 11.12.3 Record cleanup obligations on ordinary, exceptional and suspension paths and preserve final-access requirements.
- [x] 11.12.4 Add consistency checks and deterministic dumps for representative programs.

## Next decision

## 11.13 — Simplify the C backend

**11.13 complete.** [C backend simplification and comparison](records/phase-11/phase-11-backend.md) · [Measurements](records/phase-11/phase-11-backend.json).
The export ABI adapters moved to `emit_c_library.c`; declarations, function bodies and runtime selection keep separate owners. The duplicate C-written suspension legality checker was removed. Four baseline programs produced byte-identical C, and the linked executable matched size and behavior. No public symbol changed. Architecture passed 254 inputs, 5,150 dependencies and 662 policy entries.

- [x] 11.13.1 Consume resolved semantic facts and remove superseded language decisions from lowering.
- [x] 11.13.2 Separate function bodies, declarations, exported ABI adapters and runtime selection.
- [x] 11.13.3 Consolidate C naming, escaping and source-origin helpers while preserving public symbols.
- [x] 11.13.4 Compare emitted C, reachable helpers, executable behavior, output size and native linking with the baseline.

## Next decision

## 11.14 — Make runtime sources readable

**11.14 complete.** [Readable runtime fragments and generator](records/phase-11/phase-11-runtime.md) · [Measurements](records/phase-11/phase-11-runtime.json).
All 22 embedded arrays across 15 runtime headers now generate from readable ordered `.inc` fragments with deterministic freshness checks. The process startup fragment was the pilot; all decoded bytes matched before expansion. The compiler was regrouped into `core/source/frontend/symbols/types/sema/ownership/effects/lowering/codegen/c`. The 11.14.7 follow-up promoted `driver/` and `runtime/` to top-level components (including runtime headers, `socket_pilot.h` and `string_sink_runtime.h`), moved context to `core/context`, and added both trees to architecture enforcement. Source lists, probes and architecture ownership were updated without renaming public symbols. Four representative emitted C outputs remained byte-identical to 11.13, and Windows, WSL and macOS builds passed with clean context/runtime probes.

- [x] 11.14.1 Inventory embedded strings, guards, substitutions, includes and ordering.
- [x] 11.14.2 Pilot a small readable fragment and compare generated bytes.
- [x] 11.14.3 Migrate memory, exception and collection support.
- [x] 11.14.4 Migrate concurrency, async and platform support independently.
- [x] 11.14.5 Add regeneration checks, compilation checks and documented rollback.
- [x] 11.14.6 Restructure the code base similar to the proposed responsibility layout.
- [x] 11.14.7 Complete the structural follow-up with top-level `driver/` and `runtime/` ownership, context grouping and rechecked cleanup.

## 11.15 — Simplify driver and package infrastructure

**11.15 complete.** [Shared CLI definitions and package plans](records/phase-11/phase-11-driver.md) Â· [Measurements](records/phase-11/phase-11-driver.json).
The driver now has one shared option-spelling table and one host-independent package build plan. Linux, macOS and Windows still own their path, target, process, lock and temporary-file rules. Provider identity, lockfiles, native input ordering, target validation, staged publication and failed-build cleanup are unchanged.

- [x] 11.15.1 Compare CLI option behavior across hosts. Share definitions where semantics agree.
- [x] 11.15.2 Separate build plans from host path, process and temporary file operations.
- [x] 11.15.3 Preserve provider identity, lockfiles, native input ordering, target validation and rejection of incompatible artifacts.
- [x] 11.15.4 Verify atomic output publication, cleanup after failed linking and compiler/library revision checks.

## 11.16 — Expose reusable analysis

**11.16 complete.** [Reusable analysis API](records/phase-11/phase-11-analysis.md) Â· [Measurements](records/phase-11/phase-11-analysis.json).
The compiler exposes an opaque analysis context with reset/destroy lifecycle, exact-path in-memory source overrides, copied structured diagnostics and resolved symbol/type records with explicit result ownership. Each query uses the existing check-only front end and cannot emit C, invoke native tools, mutate packages or execute programs. Native target/header and linking checks remain outside this API and require the ordinary driver path; no `meo check` subcommand was added.

- [x] 11.16.1 Define creation, reset and destruction for analysis contexts behind a narrow API.
- [x] 11.16.2 Support in-memory source overrides while retaining project and package identity.
- [x] 11.16.3 Return structured diagnostics, resolved symbols and types with explicit result lifetimes.
- [x] 11.16.4 Verify analysis without C output, native compilation, linking, package mutation or program execution.
- [x] 11.16.5 Compare language diagnostics with ordinary builds. Clearly identify checks that still require target headers or linking.
- [x] 11.16.6 Review a possible `meo check` interface separately. Exercise repeated analysis, cancelled queries and project closure.

## 11.17 — Make distribution reproducible

**11.17 complete.** [Distribution manifest and inventory](records/phase-11/phase-11-distribution.md) Â· [Measurements](records/phase-11/phase-11-distribution.json).
`scripts/distribution.py` writes a versioned install manifest with compiler, runtime snapshot, provider catalog, default bindings and installed-library hashes plus a combined set digest. The compiler build publishes it atomically with the stdlib. A clean source-only build into a separate installation compiled and ran a console program outside the repository; Windows, WSL and macOS installations verified. Dependencies/licenses and installed versus compressed sizes are recorded.

- [x] 11.17.1 Document and provision pinned build prerequisites for clean local and CI environments. Fix immediate blockers uncovered in 11.1 earlier.
- [x] 11.17.2 Build from a clean checkout and run from a separate installation without repository-relative dependencies.
- [x] 11.17.3 Verify compiler, runtime, provider catalog, bindings, embedded snapshot and installed library as a versioned set.
- [x] 11.17.4 Inventory dependencies and licenses. Measure installed and compressed sizes separately. Test proposed removals against ordinary and native package clients.

## 11.18 — Consolidate verification

**11.18 complete.** [Test inventory and quick suite](guides/verification.md) · [Measurements](records/phase-11/phase-11-verification.json).
The test inventory records subsystem, rules, targets, prerequisites, cost, tier and expected result. The lightweight runner runs only the quick tier, stops on the first failure and retains its full evidence log. Fault sweeps, scale matrices and platform/toolchain audits remain separate tiers. Negative controls cover dependency boundaries, intentional leak detection and failed-build output preservation.

- [x] 11.18.1 Publish a test inventory by subsystem, rule, target, prerequisites, cost and expected result.
- [x] 11.18.2 Define a lightweight development suite. Keep fault sweeps, scale tests and resource-intensive audits explicitly separate.
- [x] 11.18.3 Consolidate duplicated helpers only after comparing their platform and failure behavior.
- [x] 11.18.4 Add negative controls for dependency checks, leak detection and output preservation. Retain the first failure and cleanup evidence.

## 11.19 — Consolidate documentation

**11.19 complete.** [Documentation consolidation record](records/phase-11/phase-11-documentation.md) Â· [Measurements](records/phase-11/phase-11-documentation.json).
[Installation](guides/installation.md) is the single current build/install guide; [status](guides/status.md), [compiler architecture](architecture/compiler.md), the [platform matrix](architecture/platform-support.md#current-platform-matrix), the V1 index and docs index now point to it and agree on current limits. Historical phase records are labeled, superseded layout notes moved to history, and `AGENTS.md` is limited to active instructions plus verification links. A local-link checker covers current docs.

- [x] 11.19.1 Establish one current installation guide and point older revision records to it.
- [x] 11.19.2 Update the V1 index, compiler architecture, implementation status and platform matrix together.
- [x] 11.19.3 Preserve decision history, evidence and limitation IDs. Label superseded instructions as historical.
- [x] 11.19.4 Keep [AGENTS.md](../AGENTS.md) focused on active instructions and link to detailed verification records.

## 11.20 — Verify the stabilization candidate

**11.20 complete within recorded scope.** [Stabilization verification](guides/stabilization.md) · [Measurements](records/phase-11/phase-11-stabilization.json).
The actual current WSL candidate was compared with retained 11.1: accepted output, first diagnostics, executable sizes and allocation counts/peaks matched, while generated C bytes differed. Windows quick/context/analysis/cleanup checks passed, and the clean separate installation and rollback evidence is recorded. Windows/macOS fresh 11.1 comparisons, the full three-host matrix after every late change, stress/live TCP/10.10, Android/iOS and a committed release artifact remain explicitly unverified.

- [x] 11.20.1 Compare accepted programs, rejected programs, diagnostic locations, generated output and runtime results against 11.1.
- [x] 11.20.2 Review ownership, allocation accounting, failure cleanup, native resources, ABI compatibility and standard library independence.
- [x] 11.20.3 Compare phase timings, memory peaks and artifact sizes on matched hosts and toolchains.
- [x] 11.20.4 Verify clean installation and rollback. Publish exact revisions, commands, results, exclusions and unresolved risks.

## Phase 12 — Developer CLI and debugger

**In progress — CLI slice and debugger engine spike complete.** [CLI and project workflow design](architecture/cli-and-project-workflow.md)
· [Debugger roadmap](architecture/debugger-roadmap.md)
· [Quick command test inventory](../tests/test_inventory.json).

- [x] 12.0 Validate the native debugger engine on generated C and decide LLDB
  provisioning. [Milestone 0 results](architecture/debugger-roadmap.md#milestone-0--retire-the-engine-and-packaging-risks-complete).
- [x] 12.1 Classify the new developer commands through the shared CLI option and
  command layer while preserving raw compilation and existing package commands.
- [x] 12.2 Add `meo create cli <name>` with a safe, no-overwrite project
  template and atomic failure cleanup.
- [x] 12.3 Add `meo run [--] [program arguments...]` with nearest-manifest
  discovery, direct process launch, argument forwarding, working-directory
  preservation and exit-status propagation over the existing package pipeline.
- [x] 12.4 Add explicit normal/debug build profiles, `-g -O0` debug flags,
  separate `build/debug` artifacts and created-project regression coverage.
- [x] 12.5 Define and validate the versioned compiler-owned debug-map contract,
  deterministic writer and validated reader (Milestone 2).
- [x] 12.5.1 Emit compiler-owned function/statement/local records and native
  `#line` mappings into debug builds and validate LLDB source breakpoints,
  including the control-flow/closure/generic matrix (Milestone 3).
- [x] 12.6 Add `meo debug --dap` through the provisioned LLDB DAP path on
  Windows, WSL/Linux and experimental macOS arm64, including headless
  breakpoint/exit and error paths.
- [x] 12.6.1 Present sidecar-backed Meo frame names, synthetic helper filtering,
  scalars, booleans, enum/flags, nullable primitives, encoding-safe strings
  and simple struct fields through the DAP response view; the raw-C switch
  bypasses presentation. Validated on all three hosts (Milestone 5).
- [x] 12.6.2 Define and enforce source-visible `next`/`stepIn`/`stepOut`
  through the DAP view, skipping generated validation/cleanup stops and
  checking method, generic, closure, switch, try/finally, loop, short-circuit,
  for-in, interface dispatch and catch-handler cleanup paths. Passes on
  Windows, WSL/Linux and macOS arm64; direct and same-source cross-function
  throw/rethrow stepping uses published catch/finally handler metadata and
  restores user breakpoints. Constructor and runtime-fault cleanup paths are
  covered. See 13.9 for cross-source handlers, loop exits and V1 switch arms.
- [x] 12.6.3 Emit throw/rethrow statement site metadata for exception
  debugging; emitted and tested on Windows and WSL.
- [x] 12.6.4 Add exception stop filters and trace presentation. The advertised
  `meo-throw` filter now stops at sidecar throw sites and matches the runtime
  uncaught trace origin with exception reason and readable type;
  `meo-uncaught` stops uncaught throws and suppresses caught throws. Exception
  type/origin and a readable frame chain are exposed through `exceptionInfo`;
  a pause lifetime probe verifies exactly-once catch/finally cleanup
  (Milestone 7 complete for synchronous ordinary exceptions). Throw-site
  records include payload field metadata. Literal `v_message` payloads
  are surfaced through `exceptionInfo`. Dynamic `v_message` values are
  captured by the throw helper and surfaced through `exceptionInfo` by a
  runtime exception-record hook; awaited task delivery stops include logical
  await-origin frames; debug builds enable runtime allocation validation for
  pause lifetime checks; runtime throw-trace frames are exposed separately
  from the native stack.
- [x] 12.6.5 Add the first read-only debugger evaluate slice: scalar locals,
  parameters, enum/flags, strong `this` fields and one primitive value/strong
  field path; reject calls, assignments and unsupported expressions without
  changing target state. Verified on Windows, WSL and the real Windows VS Code
  extension-host evaluate path. See 13.10 for strings, aggregates and nested
  paths, and 13.11 for weak references.
- [x] 12.7 Add `meo check [path]` over the reusable analysis API and shared
  project/source loader, with project/source acceptance, diagnostic parity,
  no build artifacts and in-memory override sharing.
- [x] 12.8.0 Validate the editor/CLI contract with VS Code-shaped DAP traffic,
  root/source working directories, launch overrides, hidden internal responses
  and clean termination (Milestone 8 Phase 0 complete).
- [x] 12.8.1 Add the minimal VS Code extension, `.meo` language configuration
  and lexer-generated TextMate grammar (Milestone 8 Phase 1).
- [x] 12.8.2 Add VS Code create/build/run/debug commands through the `meo` CLI
  (Milestone 8 Phase 2).
- [x] 12.8.3 Add the `meo` debug configuration provider through
  `meo debug --dap` (Milestone 8 Phase 3).
- [x] 12.8.4 Add the status/error surface for missing compiler, LLDB and
  unsupported targets (Milestone 8 Phase 4).
- [x] 12.8.5 Package, install and validate the extension end to end
  (Milestone 8 Phase 5).
- [x] 12.8.6 Add GitHub Actions CI and tag-driven GitHub release assets for
  quick/analysis checks and packaged host archives plus the VSIX.
  See [CI/CD and releases](guides/ci-cd.md).
- [x] 12.9.1 Add the first `meo test` slice: `src/*_test/` discovery,
  bool-returning test functions, a generated runner, separate test artifacts
  and a real-project quick regression. See [Testing Meo projects](guides/testing.md).
- [ ] 12.9 Finish the remaining CLI work. [LSP L0–L6](architecture/lsp-roadmap.md)
  and the first `meo test` slice have shipped. Formatting shipped in 13.12 and
  Test Explorer in 13.13. A standalone `meo doctor` remains open here.

## Phase 13 — Developer tooling

**Complete for the verified scope.** See [13.15](#1315--verify-the-shipped-developer-workflow)
for installed results and the Mac Undo exclusion. The original review at
`716bb22` reproduced four defects on
Windows x64 and WSL/Linux x64 even though the existing focused suites passed.
The first goal was for the editor, CLI and debugger to agree on the same program.
The [current status](guides/status.md) records shipped capabilities.

| Work | Milestones | Prerequisites |
| --- | --- | --- |
| Correctness and lifecycle | 13.1–13.3 | Fix the four examples before caching analysis. |
| Editor and installation | 13.4–13.5 | Use the existing CLI, LSP, DAP and package workflows. |
| Navigation and editing | 13.6–13.8A, 13.12 | Use 13.3 snapshots. Rename requires 13.6 references. |
| Debugging | 13.9–13.11B, 13.14–13.14B | Build on 13.1 stepping. Establish safe inspection before live task views. |
| Tests and release | 13.13, 13.15 | Reuse 13.2 test analysis and 13.4 commands. Verify the actual release artifacts last. |

### Acceptance rules for every milestone

- Follow the [V1 rule hierarchy](language/specification.md#which-rule-governs),
  [ownership and lifetime](language/ownership.md), [class copying](language/class-copy-and-field-prefixes.md)
  and [concurrency rules](language/concurrency.md). Preserve explicit ownership,
  visibility, conversions, checked operations and debug/release semantics.
  Resolve any required syntax, semantic, public compiler API or ABI change
  through a separate design decision before implementation.
- Keep semantic decisions in the compiler, project analysis in
  [driver/analysis](../driver/analysis), protocol handling in
  [driver/lsp](../driver/lsp) and [driver/debug](../driver/debug), and editor
  presentation in [editors/vscode](../editors/vscode). Reuse the shared
  [project pipeline](architecture/cli-and-project-workflow.md), package lock,
  single Windows guard and atomic publication. Stop on an alarm.
- **Memory safety blocks completion.** For each new lifetime, identify its owner
  and release point. Exercise success, rejection, allocation failure, exception,
  cancellation and disconnect where applicable. Require zero live tracked
  allocations after teardown and exactly one release of each acquired native
  resource. Check that long-lived services return to their expected baseline
  after closing projects. Record child processes, handles, listeners and timers
  separately from managed allocations. Missing cleanup evidence keeps the task open.
- Preserve the first diagnostic with source and span, cleanup evidence and the
  previous executable or library on failure. A debugger read must leave target
  memory, ownership, weak expiry, allocation counts and destruction order unchanged.
- Add a real `meo create cli <name>` regression for each user-visible change.
  Build and exercise the relevant CLI or editor workflow, checking outputs,
  locations, arguments, working directory and exit status as applicable.
  Keep focused compiler, runtime and protocol tests alongside it.
- Follow the [verification guide](guides/verification.md). Run Windows x64 then
  WSL/Linux x64 sequentially. Record [experimental macOS arm64](architecture/platform-support.md#current-platform-matrix)
  separately and test macOS-specific changes there when available. Distinguish
  headless DAP, real editor hosts and archive checks. Report failures, skips and
  unsupported paths. Stress tests, live TCP and 10.10 require an explicit request.

### 13.1 — Fix the four reproduced defects

**Baseline at `716bb22` on Windows and WSL.** Editing the helper published
only its empty diagnostic list. The caller showed the error and later cleared
it only on save. A new sibling had no symbols and caused an unknown call
despite a successful `meo check`. A test calling `missing()` returned empty
diagnostics and symbols while `meo test` failed on line 3. Adding a comment
changed the final stop from 49 to 53 after 46 → 47 → 48.

**13.1 complete.** Windows x64 and WSL/Linux x64 passed the quick tier,
LSP protocol and navigation, test command, DAP client contract, stepping,
exception, evaluate and variable presentation suites. The repaired caller
updates at the same version. New files resolve on open and test buffers use
the CLI's analysis entry. All three false-positive variants reach lines 49
and 53, then the restored user breakpoint at 93. The exception probe checks
exactly-once catch and finally cleanup. See 13.2 for file watching and broader context refresh.

- [x] 13.1.1 Turn the four cases below into failing regressions in the
  [LSP navigation](../tests/harness/lsp_feature_tests.py) and
  [stepping](../tests/harness/debug_stepping_tests.py) harnesses. Record the
  initial protocol messages and line sequences on both hosts.
- [x] 13.1.2 Rename `add` to `sub` in an unsaved helper, then restore it.
  Partition one analysis result by URI and publish changed diagnostics for
  every affected open file. The untouched caller must show and clear its
  error without a save or version bump.
- [x] 13.1.3 Create and open a sibling source after initialization. Refresh
  module membership while preserving unsaved overrides. Require its symbol,
  a working definition jump and the same successful result as `meo check`.
- [x] 13.1.4 Open a `src/*_test` module calling `missing()`. Select its test
  entry for analysis. Match the first `meo test` diagnostic and span, then
  repair the buffer and recover its symbols without running a test.
- [x] 13.1.5 Replace the [source substring check](../driver/debug/debug_view.c)
  with compiled throw/rethrow site metadata. In the [stepping fixture](../tests/fixtures/debugger/m6_remaining_matrix.meo),
  break at 92 and step into `catches`. Require stops 46 → 47 → 48 → 49
  with and without `// might throw` on line 48. Cover strings and identifiers too.
- [x] 13.1.6 Rerun the original suites and the four regressions. Verify
  unchanged user breakpoints, exactly-once cleanup and no stale diagnostics
  after restoring the program.

### 13.2 — Refresh projects and share test analysis

**13.2 complete.** Windows x64 and WSL/Linux x64 passed the quick tier.
The [project regressions](../tests/harness/lsp_feature_tests.py) cover
two test modules, imports from the application, independent sources, disk
changes, discard, manifest repair and switching between library and application
checks. The Linux LSP protocol, navigation and test-command suites passed
under LeakSanitizer. The [installed VSIX check](../tests/harness/check_meo_lsp_extension_host.py)
passed on Windows with same-named roots in a Unicode path, a changed import,
an external sibling dependency, test diagnostics without build artifacts
and compiler-path restart. Linux and macOS editor hosts remain unverified.
Each update still checks every open module. Track reuse and cancellation in 13.3.

- [x] 13.2.1 Factor the [test command's module selection and entry preparation](../driver/test/test_command.c)
  into shared analysis code. Keep generated runners out of navigation and
  keep compilation, linking and execution out of editor analysis.
- [x] 13.2.2 Select the correct application, library or test context for each
  open document. Test two independent test modules, an unimported source,
  imports back into the application and an unrelated broken entry.
- [x] 13.2.3 Handle create, rename, move, delete, external edits and manifest
  or dependency changes. Refresh the package graph through the existing
  loader, reapply unsaved text and release superseded graph storage.
- [x] 13.2.4 Reanalyze dependents after save, discard and close. Clear obsolete
  URIs, preserve related locations and report truncated diagnostics. Surface
  analysis or manifest failure explicitly and recover after correction.
- [x] 13.2.5 Verify two roots with matching names, non-ASCII paths and changed
  imports in the installed editor. Compare results with fresh CLI analysis
  of equivalent source and verify opening tests creates no build artifacts.

### 13.3 — Reuse analysis safely and handle cancellation

**13.3 complete.** Windows x64 and WSL/Linux x64 passed the quick tier.
The installed Windows VSIX passed definition, hover, real cancellation tokens,
multi-root diagnostics and restart recovery. The Linux LeakSanitizer build
passed protocol, navigation and [reuse tests](../tests/harness/lsp_reuse_tests.py),
including forced cache-key allocation failure, edit during hover and close
during analysis. Experimental macOS arm64 passed the three focused server
suites. Linux and macOS editor hosts were not tested.

The [measurements and cache policy](architecture/lsp.md#snapshot-reuse-and-cancellation-133)
support keeping full-text sync for now. One open, four edits and twenty
navigation requests went from 25 compiler calls to five on both primary
hosts. Cancellation discards obsolete results at dispatch boundaries.
A compiler invocation already in progress still runs its cleanup.

- [x] 13.3.1 Measure analysis calls, diagnostics latency, hover latency and
  retained memory for a bounded edit and navigation sequence. Record the
  project, tools and host for comparison.
- [x] 13.3.2 Key immutable [analysis snapshots](architecture/lsp.md) by root,
  analysis context and project revision. Track document versions separately.
  Reject stale changes and results, including results from earlier sessions.
- [x] 13.3.3 Reuse a snapshot for unchanged queries. Bound cache size and
  release invalidated snapshots after their last reader. Never cache compiler
  arena pointers, callbacks or borrowed package data across compilations.
- [x] 13.3.4 Coalesce edits, forward editor cancellation tokens and implement
  `$/cancelRequest`. Keep analysis serialized, cancel queued work and
  discard superseded results safely. Settle each request exactly once.
- [x] 13.3.5 Exercise edit during hover, close during analysis, cancellation,
  failed allocation and restart. Compare with 13.3.1, verify no stale reply
  or retained project state and decide from measurements whether full-text
  sync needs further work.

### 13.4 — Complete everyday VS Code workflows

**13.4 complete.** Windows x64 and WSL/Linux x64 passed the quick tier
and [command-provider regressions](../tests/vscode/commands_test.js) using
created projects. These cover project-scoped save, refusal and save failure,
live cancellation, stdin and argument boundaries. The [extension guide](../editors/vscode/README.md)
documents commands, launch arguments and environment inheritance.

The installed Windows VSIX selected a local after an unsaved Unicode edit,
ran Check, Build and Tests, linked a CLI error in Problems and read terminal
input. Run and [Debug](../tests/vscode/extension_host_test.js) both received
spaces, Unicode and an empty argument. Debug stopped at the guarded source
breakpoint and continued to termination. Two-root tests covered one automatic
retry, manual restart, failed startup, compiler changes, cached closed tabs
and shutdown with no pending requests. Linux and macOS desktop extension
hosts remain unverified. No macOS-specific code changed.

- [x] 13.4.1 Register a document-symbol provider in the [VS Code client](../editors/vscode/src/lsp/client.js).
  Map server kinds, owners and ranges to Outline and Go to Symbol in File.
  Verify selection after an unsaved Unicode edit.
- [x] 13.4.2 Add Check Project and Run Tests over `meo check` and `meo test`.
  Resolve the active root, link diagnostics to source spans and report CLI
  output, cancellation and status accurately.
- [x] 13.4.3 Offer save or cancel for dirty project files before disk-based
  check, build, run, test and debug commands. Cancel before launching if
  saving fails. Keep unrelated workspace roots untouched.
- [x] 13.4.4 Support interactive Run in the terminal and program arguments
  through the existing CLI separator. Forward debug arguments to
  `meo debug --dap -- …`. Document project-root selection, working directory
  and environment inheritance. Test spaces, Unicode, empty arguments and stdin.
- [x] 13.4.5 Add server status, Show Language Server Log and Restart Language
  Server. On unexpected exit, retire the client, settle requests, clear stale
  diagnostics and bound automatic retries. Replay buffers only for that root.
- [x] 13.4.6 Exercise compiler-path changes, failed start, last-file close and
  extension disposal in the [extension host](../tests/harness/check_meo_lsp_extension_host.py).
  Verify no orphan servers, duplicate handlers, timers or cross-root messages.

### 13.5 — Make the debugger available after installation

- [x] 13.5.1 Compare clean archive contents with the [LLDB provisioning decision](architecture/debugger-roadmap.md#provisioning-decision).
  Record prerequisites and baseline sizes for each host. Keep the Windows
  full/debug distribution distinct from a compiler-only package.
- [x] 13.5.2 Pin a compatible Windows LLDB package in CI and release jobs.
  Stage `lldb-dap.exe`, its runtime dependencies and notices through the
  [toolchain packager](../scripts/package_windows_toolchain.py). Verify the
  manifest, licenses, compressed size and installed size.
- [x] 13.5.3 Align CLI and extension lookup for `MEO_LLDB_DAP`, bundled
  Windows tools, Linux host tools and macOS Xcode discovery. Expose the
  selected paths and actionable errors for missing or incompatible tools.
- [x] 13.5.4 Extract the Windows archive without ambient LLVM on PATH.
  Create, build and debug a project, hit a breakpoint, inspect a value,
  continue and exit. Check clean failure and rollback with LLDB missing.
- [x] 13.5.5 Build a fresh VSIX and verify every client module against the
  source revision. Record compiler and extension versions and artifact hashes.
  Reject a stale VSIX lacking the LSP client before publication.

**Local verification for Meo and VSIX 0.1.0, stdlib revision 49.** These
are working-tree builds. The release job records the source commit in
`artifacts.json`. No artifacts were published.

| Package | Compressed bytes | Installed file bytes |
| --- | ---: | ---: |
| Windows x64 prior staging replay | 110,150,144 | 534,673,528 |
| Windows x64 compiler only | 108,959,642 | 530,861,347 |
| Windows x64 full | 121,559,355 | 562,101,205 |
| Linux x64 | 94,287,852 | 325,001,130 |
| macOS arm64 (experimental) | 206,725,871 | 1,139,210,616 |

Windows measurements use the same compiler and MSYS2 prefix. Full adds
12,599,713 compressed bytes over compiler only and includes LLDB 23.1.8-2.
A clean extraction with only System32 on PATH passed project creation,
build, breakpoint, inspection, continue, exit and missing-adapter rollback.
Linux uses host LLDB DAP (tested with LLVM 21 under WSL). Experimental macOS
uses Xcode's adapter. `meo debug --adapter-path` reports the selection used
by the editor. Both POSIX archives exclude LLDB.

Windows and WSL passed the quick tier. Linux DAP and evaluation tests also
passed with LeakSanitizer on the driver. Mac archive tests covered adapter
discovery, debugging, evaluation and symlink source paths. The VSIX check
compares client files with source and rejects missing or stale modules.

<details>
<summary>Local SHA-256 digests</summary>

```text
VSIX  6e6aee9d9b3918ec569be9c981d17d3aba0d2b7d25e92dfdfeef8f5d2362b5c3
meo-0.1.0-windows-x64.zip  1cc2d9d0baaebeade8400300264e0e73ca8b7af4e380080d4049531b0cfab42a
  compiler  870cb4f0e24a6161031ac5df49206157e19525fa53010a4200db7e2b7244bd0e
meo-0.1.0-linux-x64.tar.gz  c704876a7df8ff7daefdfe71ad5dc0638f8f037bccb031c6bb56e03ba76e24d0
  compiler  9d7b2f02445d5f99ed0b9dc8e9e70bb94786115c451731c457caa83844970ff9
meo-0.1.0-macos-arm64.tar.gz  a128aef85aa55a01c6e92df023ce453196cf74c38cbff6f5475f86b5d8462467
  compiler  8f565b9a383af02fe289bf2fbadafef5ccd4620b20bd77a69352d17f0c3d77ba
```

</details>

### 13.6 — Find references, highlights and workspace symbols

- [x] 13.6.1 Audit [resolved occurrences](architecture/lsp.md#semantic-snapshot)
  for declarations, locals, parameters, fields, methods, imports and generic
  uses. Document synthetic and source-free cases. Identify symbols across
  snapshots by validated declaration identity, never by spelling alone.
- [x] 13.6.2 Implement document highlights and Find All References with the
  declaration option, deduplicated locations and deterministic UTF-16 ranges.
- [x] 13.6.3 Index workspace declarations by root and revision. Refresh moved
  or closed files, bound index memory and surface partial or truncated results.
- [x] 13.6.4 Register all three providers. Verify same-named members, private
  declarations, aliases, generics, shadowing allowed by V1 and multi-root
  isolation. Check cancellation and release the index on workspace removal.

**Verified locally.** The [search index](architecture/lsp.md#references-highlights-and-workspace-symbols-136)
uses resolved declaration paths and spans within one root and revision.
It covers closed project modules and tests, with bounded storage, deterministic
results and partial-result warnings. Windows x64 and WSL Linux x64 passed the
quick tier. The Windows installed VSIX exercised two roots, references,
highlights, workspace symbols and shutdown after simulated folder removal.
Linux LeakSanitizer passed the real-project navigation and reuse tests,
including cancellation, injected cache failure and shutdown. No macOS-specific
code changed. The 13.5 archive hashes above describe the earlier builds.

### 13.7 — Add completion and signature help

- [x] 13.7.1 Define a compiler-backed cursor query for incomplete calls,
  member paths, imports and broken surrounding code. Keep recovery local to
  editor queries and verify normal compiler rejection and locations stay intact.
- [x] 13.7.2 Return visible locals, accessible members, constructors, modules
  and standard bindings. Respect receiver type, nullability, generic arguments,
  ownership and visibility. Never insert an implicit copy or conversion.
- [x] 13.7.3 Compute applicable signatures and the active parameter for
  nested calls, overloads, named arguments and incomplete argument lists.
- [x] 13.7.4 Connect completion and signature help in VS Code. Check insertion
  ranges, cancellation, mid-edit errors and edits that invalidate suggestions.
  Build accepted examples and confirm rejected examples retain their errors.

**13.7 complete.** [Cursor probes](architecture/lsp.md#completion-and-signature-help-137)
use the compiler's active scope with disposable source overrides. The
[project regression](../tests/harness/lsp_cursor_tests.py) covers imports,
private and weak access, nested receivers, generic constructors, overloads,
reordered named arguments, UTF-16 replacement ranges, stale edits and
rejection with the prior executable preserved. Unrecoverable source prefixes
can yield no hints. Final type and constraint checking remains with the build.

Windows x64 and WSL Linux x64 passed the quick tier. The installed Windows
VSIX exercised both providers and cancellation. Linux AddressSanitizer with
leak detection passed cursor, navigation and reuse tests, including
cancellation before reply, superseded completion and injected cache and
symbol-capture failures. Partial captures release each symbol's fields
before freeing the array once. The cursor adds no child process, native
handle, timer or listener per request. VS Code disposes the two provider
registrations with the extension. Experimental macOS and release archives
were not tested in this milestone.

### 13.8 — Rename symbols safely

- [x] 13.8.1 Use 13.6 references for prepare-rename. Require a complete,
  current set of editable locations. Decline ambiguous, synthetic, external
  or truncated targets with a reason.
- [x] 13.8.2 Validate new names with the compiler's identifier rules and
  [ownership and visibility prefixes](language/syntax.md#ownership-and-visibility-prefixes).
  Reject collisions, capture and changes to ownership or access.
- [x] 13.8.3 Build nonoverlapping versioned edits in memory. Reanalyze the
  affected contexts to verify bindings and preview the changes before applying.
  Abort on stale files, cancellation or analysis failure without writing files.
- [x] 13.8.4 Test multi-file rename, aliases, non-ASCII names, same-spelling
  unrelated symbols, comments and strings. Verify undo and rebuild the project.

**13.8 complete.** [Safe rename](architecture/lsp.md#safe-rename-138)
checks all project bindings in isolated analysis before returning versioned
edits. The compiler records selective imports and named argument labels.
Calls through aliases are editable. Ambiguous overload selectors and
incomplete indexes are declined. The editor owns the
preview and undo. The server never writes source files.

Windows x64 and WSL Linux x64 passed the quick tier and tracked compiler
probes with zero final tracked bytes in semantic analysis. The
[project test](../tests/harness/lsp_rename_tests.py) rebuilt and ran both
the edited and restored project. The installed Windows VSIX previewed a
two-file rename in one root and applied and undid a Unicode local rename.
Linux AddressSanitizer with leak detection passed rename, cursor, navigation
and lifecycle checks, including truncated-index, allocation and in-flight
cancellation cases. Temporary graphs, indexes and buffers are request-owned.
No additional server process, native handle or timer is retained. Extension
disposal releases the provider registration. Experimental macOS and release
archives were not tested for this milestone.

### 13.8A — Rename explicit module aliases

- [x] 13.8A.1 Give each explicit `as` binding its own file-local identity.
  Record its declaration, qualified types, calls and deferred generic uses.
- [x] 13.8A.2 Use the same binding for definition, references, highlights
  and rename from either the import or a use. Keep member rename separate.
- [x] 13.8A.3 Limit edits to the declaring file. Reject duplicate bindings,
  invalid names and stale snapshots through the existing validation path.
- [x] 13.8A.4 Verify Unicode edits, other aliases, implicit imports, template
  expressions, rebuilds, VS Code undo and allocation cleanup.

**13.8A complete.** [F2 on an explicit alias](architecture/lsp.md#safe-rename-138)
changes the import and its uses in one file. F2 on the member still follows
its project declaration. The [project regression](../tests/harness/lsp_rename_tests.py)
builds and runs the renamed and restored project, including a file with
two aliases for the same module and an unused generic body.

Windows x64 and WSL Linux x64 passed the quick tier and eight compiler
probes with zero final tracked bytes in semantic analysis. The installed
Windows VSIX applied and undid an alias rename. WSL AddressSanitizer with
leak detection passed rename, cursor, navigation, allocation failure and
cancellation checks. Experimental macOS was not tested.

### 13.9 — Finish synchronous source stepping

- [x] 13.9.1 Map handlers using compiled spans and the selected stack frame
  across source files. Maintain and restore temporary breakpoint sets per
  source on catch, finally, rethrow, interruption, error and disconnect.
- [x] 13.9.2 Test nested and labeled loop exits, `break`, `continue` and
  cleanup through `finally`. Verify [V1 switch arms](language/functions-and-closures.md)
  never fall through and a loop continue targets the enclosing loop.
- [x] 13.9.3 Verify constructor, destructor, overloaded operator, callback,
  closure and specialized generic frames. Check source origin, concrete
  type arguments and captured values while hiding synthetic cleanup frames.
- [x] 13.9.4 Handle multiple statements per line and source changes after
  compilation. Detect mismatched maps and report unavailable locations
  instead of silently assigning a stop to the wrong statement.
- [x] 13.9.5 Audit conditional breakpoints, hit counts and logpoints through
  the Meo adapter. Advertise only verified behavior. Restrict any user
  expressions to safe reads and reject unsupported conditions explicitly.
- [x] 13.9.6 Compare Step In, Over and Out against expected source stops,
  runtime traces and uninterrupted output. Check user breakpoint restoration,
  exactly-once cleanup and unchanged checked arithmetic and fault behavior.

**13.9 verification.** The [adapter](architecture/debugger-roadmap.md#synchronous-stepping-139)
uses per-file handler sets, checks source fingerprints and reports ambiguous
line locations as unavailable. It rejects source conditions, hit counts
and logpoints before sending any expression to LLDB.

The [stepping regression](../tests/harness/debug_stepping_tests.py) follows
a throw, catch, rethrow and outer cleanup across three source files. It
compares the trace with `meo run` and reads the callback capture and result.
The [handler probe](../tests/fixtures/debug_handlers_probe.c) injects an
unverified breakpoint, pause, user breakpoint, failed resume, disconnect
and two handler allocation failures. The view owns temporary sets and
the held event until restoration or teardown. The map owns source stamps.
These changes introduce no new child process, native handle, timer or listener.

Windows x64 and WSL Linux x64 passed the quick tier, headless stepping,
DAP session and error paths, and read-only evaluation. All seven handler
probe cases ended with zero live tracked allocations on both hosts. WSL
AddressSanitizer with leak detection and UndefinedBehaviorSanitizer passed
the map and handler probes. Windows used bundled LLDB and WSL used a
temporary Ubuntu LLDB 21 installation. Experimental macOS, editor UI,
archives, stress tests and live TCP were outside this run.

**Language boundaries.** [V1 control flow](language/functions-and-closures.md)
includes labeled loops. Their compiler implementation is tracked below.
13.9A.7 verifies positive labeled stepping and closes 13.9.2.
[Ownership](language/ownership.md)
forbids user destructors and [iteration](language/iteration.md) defers general
operator overloading. For 13.9.3 the tests verify rejection and keep generated
destruction hidden. No new syntax or ownership rules were introduced.

### 13.9A — Labeled loop exits

- [x] 13.9A.1 Specify [named loop targets](language/syntax.md), scope,
  visibility, lifetime and finalizer boundaries.
- [x] 13.9A.2 Resolve `label: while` and `label: for`, `break label;` and
  `continue label;`. Reject unknown, duplicate active and non-loop labels.
- [x] 13.9A.3 Track each destination independently through nested loops,
  switches, nullable proofs, resource analysis and callable effects.
- [x] 13.9A.4 Emit unique C destinations. Unwind exited scopes, retain the
  target iterator on continue and close it on break.
- [x] 13.9A.5 Run intervening finalizers in order, including exits from
  catch bodies. A throwing finalizer supersedes a pending jump.
- [x] 13.9A.6 Exercise weak expiration, collection and custom cursor
  cleanup, invalid jumps, prior output preservation and allocation failures.
- [x] 13.9A.7 Verify positive debugger stops for 13.9.2 and add label
  navigation, rename, diagnostics and highlighting in LSP and VS Code.
- [x] 13.9A.8 Verify the combined compiler and tooling on supported hosts,
  record allocation and process cleanup, and publish platform limits.

**13.9A.1–A.6 verification.** Windows x64 and WSL Linux x64 passed the
quick tier and [labeled-loop project](../tests/harness/labeled_loop_tests.py).
The project runs through `meo create cli` and `meo run`. Nine invalid programs
failed both `check` and `build` with source locations and preserved the prior
binary. The [runtime fixture](../tests/fixtures/labeled_loops.meo) checks
weak expiration inside and after nested finalizers, a throwing finalizer,
switch routing, nullable proofs, a generic function and collection iteration.
The normal run and all 77 injected runtime allocation failures per host ended
with zero live tracked bytes. [Native resource analysis](../tests/fixtures/native_resource_flow_tests.py)
passed 91 rejected and 47 accepted cases on each host. A WSL compiler
built with AddressSanitizer and leak detection passed the focused suite too.

The compiler arena owns label identities. Analysis copies escaping jump
facts into the parent scratch pool before reusing loop storage. No label
requires a new runtime allocation, handle or background process. Experimental
macOS and the combined editor and debugger workflow were outside this run.

**13.9A.7 verification.** The compiler reports each label and the jumps
that resolve to it. [LSP navigation and rename](architecture/lsp.md#safe-rename-138)
distinguish sibling loops, variables, comments and literals. The
[project regression](../tests/harness/lsp_rename_tests.py) checks diagnostics,
Unicode edits, collisions, rebuild and undo. The TextMate grammar highlights
same-line declarations and jump targets even without a language server.
Semantic operations require a parsed body. Deferred generic bodies have
no label identity until the compiler parses them.

The [stepping test](../tests/harness/debug_stepping_tests.py) follows named
break and continue through switch arms and nested `finally` cleanup in
`while` and `for-in` loops. Debug output matches uninterrupted execution.
The installed Windows VSIX passed definition, highlights, Unicode rename,
undo and stepping from an inner break to the statement after the outer loop.

**13.9A.8 complete.** Windows x64 and WSL Linux x64 passed the quick tier,
headless stepping and eight compiler probes. Both semantic probes finished
with zero tracked bytes. All 77 runtime failure injections per host ended
with zero live bytes, and seven handler cleanup cases ended with zero live
allocations. WSL AddressSanitizer with leak detection passed navigation,
rename failure injection, truncated indexes and cancellation. Debug-map
and handler probes also passed UndefinedBehaviorSanitizer.

The existing analysis snapshot owns copied label locations. The feature
adds no child process, native handle, timer or listener. Tests waited for
LSP exit and DAP disconnect, and post-run checks found no remaining test
compiler or adapter processes. Windows used bundled LLDB and both installed
VS Code hosts. WSL used temporary LLDB 21 and headless tests. Linux editor
UI, experimental macOS, release archives, stress tests and live TCP were
outside this verification.

### 13.10 — Expand read-only Watch and paused hover

- [x] 13.10.1 Validate the selected frame, pause generation and lexical scope
  before reading a value. Discard references on resume, frame invalidation
  or disconnect. Reject out-of-scope and stale requests.
- [x] 13.10.2 Share bounded Unicode string reads and aggregate rendering
  between Variables and [evaluate](../driver/debug/debug_evaluate.c).
  Test empty, long, nullable and non-ASCII values with explicit truncation.
- [x] 13.10.3 Resolve nested value, strong and embedded paths using debug
  metadata. Validate each hop. Distinguish null, expired, unavailable and
  out-of-scope where the runtime provides evidence. Defer weak traversal to 13.11.
- [x] 13.10.4 Add bounded, checked index reads for supported layouts.
  Limit depth, bytes and child count. Reject invalid indices, unknown layouts,
  arbitrary pointer reads, calls, getters, assignments and user operators.
- [x] 13.10.5 Compare Variables, Watch and hover at the same stop in DAP
  and VS Code. Check rejected reads, interrupted reads and unchanged target
  counters, allocation ledger and cleanup after continuing.

**13.10 complete.** [Paused inspection](architecture/debugger-roadmap.md#read-only-debugger-hover-and-watch)
binds each handle to a stop and frame. Variables and evaluation exclude a
local during its initializer and after block exit. The reader follows up
to six mapped fields, checks pointer parents before dereferencing them,
and limits previews to 4,096 UTF-8 bytes and 128 children. Checked indexing
covers strong local `List<int64>` values with a decimal index below both
4,096 and the current count. Unknown layouts stay unavailable. See 13.11 for opt-in
weak traversal. A failed read alone cannot establish expiration.

Windows x64 and WSL Linux x64 passed the quick tier, DAP session, stepping,
[Variables](../tests/harness/debug_view_tests.py), [Watch and hover](../tests/harness/debug_evaluate_tests.py)
and eight compiler probes. Both debugger runs preserved `COUNTER=11`,
recorded no allocator activity across three pauses and exited with zero
outstanding tracked allocations. The [adapter probe](../tests/fixtures/debug_handlers_probe.c)
finished with zero live allocations on success, invalidation, disconnect,
short reads and forced preview allocation failure. WSL also passed the
debug-map and adapter probes under AddressSanitizer with leak detection
and UndefinedBehaviorSanitizer. The installed Windows VS Code extension
compared Variables with concurrent Watch and hover at a real breakpoint.
Linux editor UI, experimental macOS, stress tests and live TCP were outside
this verification.

### 13.11 — Show ownership and weak-reference state

- [x] 13.11.1 Present `v_` value, `s_` strong, `w_` weak and `e_` embedded
  roles from compiler metadata. Display native resources separately. Test
  embedded parent relationships and independent identities after explicit class copy.
- [x] 13.11.2 Define a bounded, opt-in [ownership inspection](architecture/debugger-roadmap.md#ownership-aware-inspection)
  contract for a paused target. Use validated runtime metadata for validity
  and owner relationships. Expose only information available safely at that stop.
- [x] 13.11.3 Add weak `this` and optional paths after validating weak state.
  Never promote, retain, release or resurrect a target. Treat moved, expired,
  stale and cross-isolate references as inaccessible.
- [x] 13.11.4 Show bounded owner summaries and available per-isolate allocation
  counts or peaks. Detect cycles, cap traversal and invalidate handles on resume.
- [x] 13.11.5 Compare observed and unobserved runs through parent destruction,
  weak expiry, explicit copying and exceptional exits. Require identical
  invalidation, destructor order, release counts and final allocation ledgers.

**13.11 complete.** Set `MEO_DEBUG_OWNERSHIP=1` before launching the
debugger for [ownership inspection](architecture/debugger-roadmap.md#ownership-aware-inspection).
Variables shows live object and weak counts, registration IDs, immediate
parents and opaque native resources. Watch and hover support checked
`this?.v_x` and `w_leaf?.v_x` paths. The validation runtime exports a fixed
1,568-byte export per isolate. The original 32-row limit and missing
exception-frame locals are addressed in 13.11A below. No weak reference
is promoted. Missing rows cannot prove expiry.

Windows x64 and WSL Linux x64 passed the quick tier, DAP, stepping,
Variables, evaluate and [paired ownership runs](../tests/harness/debug_ownership_tests.py).
Both hosts recorded 74 allocator events with inspection off and on,
no allocator activity across four inspected stops and zero outstanding
tracked allocations at shutdown. The copy and its child had independent
identities. Clearing the original child expired only its weak reference.
Exception cleanup then expired the copy's weak reference. Meo has
[no user-defined destructors](language/ownership.md), so the test used two
native release callbacks. Each ran once, in reverse order, in both runs.

The [adapter probes](../tests/fixtures/debug_handlers_probe.c) rejected
cyclic parents, foreign targets and inconsistent expiry, and checked
count-only overflow. WSL passed AddressSanitizer with leak detection and
UndefinedBehaviorSanitizer on the map and adapter probes. The installed
Windows VS Code extension displayed the isolate summary and live weak
state and returned `42` for `w_badge?.v_number` in both Watch and hover.
Linux editor UI, experimental macOS, stress tests and live TCP were outside
this verification.

### 13.11A — Complete ownership debugging

- [x] 13.11A.1 Keep the inline fast path and read larger validation registries
  into adapter-owned storage without extra target allocations.
- [x] 13.11A.2 Resolve ownership and weak paths on demand against the
  validated pause table. Reject incomplete lists, duplicate identities,
  cycles, inconsistent links and stale handles.
- [x] 13.11A.3 Record lowered exception-frame members for parameters and
  locals and expose scoped values in Variables, Watch and hover.
- [x] 13.11A.4 Compare inspection on and off with 34 additional live weak
  controls. Check cleanup, expiry, allocator events and failed reads.
- [x] 13.11A.5 Exercise the installed VSIX on Windows, Linux and macOS.

See [ownership inspection](architecture/debugger-roadmap.md#ownership-aware-inspection)
and the [paired project regression](../tests/harness/debug_ownership_tests.py).
The original implementation used one LLDB read per record on the first
stack request. See 13.11B for the revised inspection policy.

**13.11A complete.** Windows x64, WSL/Linux x64 and experimental macOS
arm64 passed the ownership, Variables, evaluate, exception, stepping,
DAP and [installed VSIX](../tests/harness/check_meo_extension_host.py)
checks. The Linux editor ran natively under WSLg. Each paired run recorded
142 allocator events with inspection off and on, release order 2 then 1
and zero outstanding tracked allocations. The exception-frame balance
stayed at 42 after the throw. Windows and Linux passed the quick tier.
WSL also passed the debug map and adapter probes under ASan with leak
detection and UBSan. No stress or live TCP tests were run.

### 13.11B — Defer detailed ownership inspection and cache registry reads

- [x] 13.11B.1 Profile the original reader on the same
  [five-stop CLI project](../tests/harness/debug_ownership_tests.py).
  Separate stack and inspection latency, LLDB requests, bytes and allocations.
- [x] 13.11B.2 Retain counts and a descriptor for large registries. Verify
  that a summary and scalar-only stop reads no registry records.
- [x] 13.11B.3 Defer the walk until a managed Variables, Watch or hover
  request needs it. Validate the full table before traversing weak paths.
- [x] 13.11B.4 Reuse bounded, debugger-owned memory windows during each
  walk. Fall back to exact reads for unsupported windows.
- [x] 13.11B.5 Exercise cancellation, invalidation, disconnect, malformed
  responses, cache eviction and allocation failures with the
  [tracked adapter probe](../tests/fixtures/debug_handlers_probe.c).
- [x] 13.11B.6 Compare the new reader with the baseline and verify cleanup.
- [x] 13.11B.7 Install the VSIX in native Windows, Linux and macOS hosts.
  Check counts, early Watch, Variables, hover, stepping and exit.

See the [inspection design](architecture/debugger-roadmap.md#ownership-aware-inspection)
and [profiling procedure](guides/verification.md#ownership-debugger-profile).

**13.11B complete.** The instrumented 13.11A reader and the new reader
ran the same five-stop project once per host for this comparison. Each
stack request now makes one export read. Four stops also requested managed
values. The fifth used counts and an integer alone. Times in milliseconds
exclude build and launch. These samples describe this fixture only.

| Host | Ownership reads | Requested bytes | Median stack | Total stack | Total inspection |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 376 → 113 | 37,728 → 99,488 | 11.64 → 4.65 | 79.38 → 48.21 | 166.59 → 232.94 |
| WSL/Linux x64 | 376 → 95 | 37,728 → 74,688 | 18.25 → 2.39 | 104.72 → 27.37 | 135.93 → 153.91 |
| Experimental macOS arm64 | 376 → 78 | 37,728 → 64,832 | 3.54 → 0.83 | 22.40 → 10.32 | 263.84 → 269.67 |

The large-registry summary retains 120 bytes of descriptor data. Each
active walk adds a temporary 4,136-byte cache to the existing adapter
table and validation scratch. No target storage was added. Fewer round
trips cost more bytes. Detailed inspection now includes the deferred
walk. Combined stack and inspection time rose on Windows and fell on
Linux and macOS. An open Variables pane can still trigger a full walk.

All three hosts passed the [installed VSIX](../tests/vscode/extension_host_test.js),
debugger ownership, evaluate, Variables, DAP, stepping, exception and
tracked adapter tests. Inspection off and on produced 142 allocator
events, release order 2 then 1 and zero outstanding tracked allocations.
Windows and Linux passed the quick tier. WSL also passed the map and
adapter probes with ASan, leak detection and UBSan. No stress or live
TCP tests were run.

#### 13.11B follow-up — Windows Variables latency

The original one-run comparison rose from 245.97 to 281.15 ms on Windows
(+14.3% for stack and inspection combined). The new comparison uses
three runs of each build. In the [five-stop project](../tests/harness/debug_ownership_tests.py),
a Variables request remained expensive even after a hover had already
validated the registry. LLDB enumerated hundreds of generated C locals
before the adapter filtered them.

- [x] Time each client request and alternate the build order across three
  pairs per host. Compare 13.11B with the revised build
  using the [same LLDB and project](guides/verification.md#ownership-debugger-profile).
- [x] Omit compiler-only cleanup marks, owner records, weak cleanup entries
  and expression temporaries from [source-mode debug information](architecture/debugger-roadmap.md#milestone-5--make-frames-and-locals-readable-complete).
  Keep raw C inspection, source locals, cleanup and the ownership reader intact.
- [x] Check all 34 strong/weak pairs, bound excess native locals, verify raw
  cleanup marks and repeat the installed extension and memory checks.

The table gives medians in milliseconds. Variables is part of inspection.
Combined time is the median of the per-run sums. Build and launch are excluded.

| Host | Variables | Stack | Inspection | Combined |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 129.885 → 45.827 | 40.961 → 39.368 | 195.414 → 107.647 | 239.354 → 147.015 |
| WSL/Linux x64 | 83.405 → 40.987 | 28.244 → 27.690 | 165.275 → 108.260 | 193.518 → 135.950 |
| Experimental macOS arm64 | 238.933 → 211.793 | 10.313 → 9.993 | 269.021 → 239.675 | 279.333 → 249.687 |

Windows combined time fell 38.6%. At the live stop raw C exposed 307
locals in both builds. Meo mode now enumerates 88, of which 75 map
directly to source bindings. Both versions used 112 ownership reads
in this Windows comparison. The results describe this fixture. The first
managed lookup in a large registry can still require a full walk.

All three hosts passed ownership, raw C and Meo Variables, evaluate,
stepping, DAP, exception, tracked adapter and installed VSIX tests. The
project recorded 142 allocator events, release order 2 then 1 and zero
outstanding tracked allocations with inspection off and on. Windows and
WSL passed the quick tier. WSL also passed the map and adapter probes
under ASan, leak detection and UBSan. macOS ran the focused checks.
No stress or live TCP tests ran.

### 13.12 — Add semantic highlighting, fixes and formatting

- [x] 13.12.1 Derive semantic tokens and optional type or parameter hints
  from resolved occurrences. Keep lexer-generated TextMate highlighting
  available while analysis is incomplete. Test UTF-16 offsets and overlapping spans.
- [x] 13.12.2 Map specific diagnostic IDs to previewable code actions.
  Start with unambiguous imports. Recheck candidate edits and reject stale
  versions, new ambiguities and implicit ownership or conversion changes.
- [x] 13.12.3 Specify a shared, source-preserving formatter and the
  `meo fmt` CLI contract. Cover comments, interpolation, directives,
  Unicode, line endings and malformed input before enabling file writes.
- [x] 13.12.4 Reuse the formatter for CLI and editor edits. Verify idempotence,
  equivalent parsed programs and unchanged execution. Keep the original file
  intact on rejection, interrupted publication or allocation failure.
- [x] 13.12.5 Exercise tokens, hints, fixes, formatting, cancellation and
  undo in the installed VSIX. Confirm the extension contains no independent
  parser or type checker.

[Implementation](architecture/lsp.md#semantic-highlighting-hints-and-edits-1312)
and [formatter contract](guides/verification.md#source-formatting-contract).
Quick Fix covers missing callable imports from project modules and
`std.console.print` with a first-line module header and at most 32 trials.
`meo fmt` previews one file by default. Use `--write` to publish changes.

Windows x64 and WSL/Linux x64 passed the quick tier and
[project regression](../tests/harness/lsp_presentation_tests.py).
The regression checks UTF-16 positions, overlapping spans, unchanged
resolved symbols and output, stale or ambiguous fixes, idempotence and
failed publication with zero tracked allocations. WSL also passed the
focused ASan, LSan and UBSan run. The installed Windows VSIX passed
provider, cancellation and undo checks. Linux UI and macOS were not run.

### 13.13 — Integrate tests with VS Code Test Explorer

- [x] 13.13.1 Specify machine-readable discovery and results over the
  [existing test workflow](guides/testing.md). Include stable project, module
  and test identities, source ranges and outcomes. Preserve existing human
  output, supported project kinds and exit codes.
- [x] 13.13.2 Add execution-free discovery using 13.2 analysis. Refresh
  Test Explorer on edits, renames and removals. Distinguish discovery errors
  from an empty test suite.
- [x] 13.13.3 Implement module and individual test selection in the shared
  CLI runner. Verify only selected tests run and test artifacts never replace
  the application or its last successful build.
- [x] 13.13.4 Connect run, cancel and rerun to the editor. Report false
  returns, compiler errors, crashes, skipped tests and interrupted runs
  separately. Release runners, pipes, locks and test subscriptions.
- [x] 13.13.5 Debug a selected test via the existing debug profile and DAP
  path. Stop in test and application source, hide generated entry frames
  and verify the application's normal `main` never executes.

**13.13 complete.** The [test command](../driver/test/test_command.c)
uses the 13.2 module analysis for discovery. It validates generated calls
in memory and accepts unsaved source overlays. The
[versioned event stream](guides/testing.md#json-event-stream-version-1)
identifies tests by canonical project path, module and function. It reserves
stdout for events and directs runner output to stderr. The original human
workflow still runs one process per module. Machine runs compile a selected
module once and start a fresh process for each case.

The [Test Explorer controller](../editors/vscode/src/tests.js) groups
projects, modules and cases, converts UTF-8 offsets to editor ranges and
refreshes on changes. It serializes requests and disposes watchers,
streams and debug subscriptions. Cancellation lets a build finish safely
and reaps an active child. Cancelled and skipped cases carry distinct
output messages. Debug builds use the existing package plan, lock, atomic
publication, debug map and LLDB adapter. The generated runner frame is hidden.

Windows x64, WSL/Linux x64 and experimental macOS arm64 passed the
[created-project suite](../tests/harness/debug_test_explorer_tests.py),
original CLI tests, debug map and tracked adapter checks, DAP and exception
tests, and [installed extension](../tests/vscode/extension_host_test.js).
Breakpoints stopped in the selected test and imported application function.
The application did not run during testing. Its release and debug artifacts
and map remained byte-identical. Coverage includes a non-ASCII path with
spaces, unsaved edits, rename, removal, selection, false returns, crashes,
skips, rejection, cancellation during a native wait and immediate rerun.

Windows and Linux passed the quick tier. Linux also passed the CLI and
selected-test suites with an ASan/UBSan-instrumented driver and leak
detection enabled. Tracked adapter checks ended at zero. macOS ran the
focused suites. No stress, live TCP or 10.10 tests ran.

### 13.14 — Inspect live tasks and isolates

- [x] 13.14.1 Define safe observation points and pause/resume behavior with
  the [async runtime](language/async-runtime.md). Separate live task state
  from the existing exception await history. Preserve atomic regions, cleanup
  and scheduler semantics. Do not introduce a language suspension point.
- [x] 13.14.2 Capture bounded, read-only metadata for task and isolate IDs,
  logical parents, suspension locations, waits and cancellation state.
  Preserve isolate boundaries and avoid acquiring managed roots.
- [x] 13.14.3 Present logical task stacks separately from native threads.
  Show supported suspended locals through 13.10–13.11. Indicate unavailable,
  completed or truncated frames explicitly.
- [x] 13.14.4 Invalidate views on resume, completion, cancellation, isolate
  teardown and detach. Reject stale IDs even when storage is reused.
- [x] 13.14.5 Use deterministic local tasks and channels to compare normal,
  paused and disconnected runs. Check progress, cancellation delivery,
  unwind order, released waits and zero live allocations after shutdown.

**13.14 complete.** The initial **Meo tasks** scope exposed logical
stacks separately from native threads. It mapped the scheduler entry back
to Meo `main` and retired references with the pause. Its fixed snapshot
was superseded by 13.14A below.

Windows x64, WSL/Linux x64 and experimental macOS arm64 passed the
[created-project regression](../tests/harness/debug_tasks_tests.py).
Normal, paused, inspection-disabled and detached runs produced the same
cleanup sequence, released the channel wait and reached zero tracked heap
bytes. The tests also checked a truncated recursive stack, stale references,
await targets, cancellation, child isolation, an atomic stop and teardown.

All three hosts passed debug map and [tracked adapter checks](../tests/fixtures/debug_handlers_probe.c),
ownership, evaluation, source presentation, stepping, DAP, exception and
[installed VS Code](../tests/vscode/extension_host_test.js) checks. The
editor expanded a parked scalar. Interrupted, corrupt, short, disconnected
and allocation-failure paths ended with zero live adapter allocations.
Windows and Linux passed the quick tier. Linux repeated the task regression
with an ASan/UBSan driver and ran the instrumented adapter probe with leak
detection enabled. macOS ran focused tests. No stress, live TCP or 10.10
suite ran.

### 13.14A — Page parked tasks and inspect live locals

- [x] 13.14A.1 Specify [observation and storage lifetime](language/async-runtime.md#debugger-observation).
  Record the fixed snapshot size, cleanup evidence and first-inspection cost.
- [x] 13.14A.2 Replace the 16-row table with the [isolate-local task index](../runtime/concurrency/task_runtime/00_meo_task_runtime.inc).
  Update it on scheduler transitions and page the rows without additional roots.
- [x] 13.14A.3 Follow caller links on demand. Validate depth, source stamps
  and statement IDs beyond the former four frames and 32 internal links.
- [x] 13.14A.4 Emit [lexically scoped storage descriptors](../compiler/src/codegen/c/emit_c_debug.c).
  Rebind on loop re-entry and discard uncertain slots before implicit polls.
- [x] 13.14A.5 Read live numeric, boolean, character, nullable, enum, string
  and struct storage using target-computed layouts.
- [x] 13.14A.6 Revalidate strong roots, weak controls and embedded parent
  relationships through 13.11B. Show expiry without promotion.
- [x] 13.14A.7 Expand nested fields and page value, weak and embedded list
  elements in the [adapter](../driver/debug/task_snapshot.h).
- [x] 13.14A.8 Test interrupted requests, stale handles, replacement,
  malformed records, short reads, allocation failure and disconnect.
- [x] 13.14A.9 Profile first inspection. Batch nearby reads, reuse stamped
  source text within the page and remove per-statement task enumeration.
- [x] 13.14A.10 Verify the created-project regressions, tracked cleanup,
  native DAP and installed extension on all three hosts.

**13.14A complete.** The [task view and budgets](architecture/debugger-roadmap.md#async-tasks-and-isolates)
are opt-in through `meo.debugTasks` or `MEO_DEBUG_TASKS=1`. Expand
**[more]** to continue. The 13.14A descriptor used 17 words or 136 bytes
per isolate, down from 2,592 for the original table. 13.14B extends it
with four graph words. The opt-in build adds a 72-byte
link record per task and 32-byte slots per mapped binding on the tested
64-bit hosts. Each exception frame's inspection metadata shrank from 72 to
32 bytes. These sizes describe individual records, not total memory use.

On Windows the [matched probe](../tests/harness/debug_tasks_tests.py)
measured 2.27 ms for 13.14 and 5.52 ms for the expanded view. The initial
paged implementation took 10.48 ms. Batching reduced frame reads from
nine to three. The new request includes deeper frames and live storage.
Timings are individual observations, excluding compilation and launch.

The [page project](../tests/harness/debug_task_pages_tests.py) reached
17 tasks, 36 mapped frames and more than 16 locals. It checked a parked
caller's parameter, nullable structs, strong and embedded fields, weak
expiry across replacement, stale references and lists of integers, structs,
weak entries and embedded children. The two walkthroughs include all
page expansions. First inspection uses the smaller lifecycle project.

| Host | First inspection | Page walkthroughs | Verification |
|---|---:|---:|---|
| Windows x64 | 5.47 ms | 37.07 and 35.82 ms | Focused suites and quick tier |
| WSL/Linux x64 | 6.22 ms | 57.80 and 56.51 ms | Focused suites, quick tier and sanitizers |
| Experimental macOS arm64 | 1.42 ms | 11.38 and 10.76 ms | Focused suites |

All three passed both task projects, ownership, evaluation, source views,
stepping, DAP, exceptions, [tracked adapter failures](../tests/fixtures/debug_handlers_probe.c)
and the [installed VS Code extension](../tests/vscode/extension_host_test.js).
The lifecycle receipt required ordered cleanup and zero tracked heap bytes.
Adapter cancellation, invalidation, disconnect, corrupt links, short reads
and allocation failure ended at zero live allocations.

Linux ASan/UBSan with leak detection passed the adapter probe, both task
projects through an instrumented driver, and direct runs of the three
instrumented debug executables. ASan warned of incomplete support for
`makecontext` and `swapcontext`. The runtime counters and shutdown receipt
provide independent evidence. No stress, live TCP or 10.10 suite ran.

### 13.14B — Inspect nested task values safely

- [x] 13.14B.1 Define a [private, versioned type graph](../compiler/src/debug/task_layout.h).
  Keep source-map identity, language layouts and the public ABI stable.
- [x] 13.14B.2 [Intern storage shapes](../compiler/src/codegen/c/emit_c_task_graph.h)
  before traversing their children. Use target-computed offsets and follow
  recursive references only when the user expands them.
- [x] 13.14B.3 Page fields and nested lists in mapped running and parked
  frames. Verify counts, strides, type tags and weak entry back-links.
- [x] 13.14B.4 Read sets and map pairs in insertion order. Check the entry
  size, index, parent and weak links without invoking hash or equality code.
- [x] 13.14B.5 Resolve closure captures through validated weak controls and
  generated environment tags. Reject expired and unproven targets.
- [x] 13.14B.6 Show native resource state, parent, provider, dependents and
  view epoch. Keep native handles private and never invoke target code.
- [x] 13.14B.7 Continue long strings by byte offset at UTF-8 boundaries.
  Preserve [page read budgets](architecture/debugger-roadmap.md#read-budgets-and-invalidation).
- [x] 13.14B.8 Index [pause-local references](../driver/debug/debug_view.c)
  by identity and bound their storage in bytes. Roll back unpublished
  references on incomplete reads and discard stale IDs on resume.
- [x] 13.14B.9 Exercise [graph corruption and allocation failures](../tests/fixtures/debug_task_graph_probe.c),
  cancellation, disconnect, weak expiry, release order and shutdown.
- [x] 13.14B.10 Verify [created projects](../tests/harness/debug_task_pages_tests.py),
  native DAP and the [installed VSIX](../tests/vscode/extension_host_test.js)
  on all three hosts.

**13.14B complete.** In **Variables → Meo tasks**, a type can refer back
to itself. The regression followed a weak cycle nine times and reached field
131. It also checked a map containing lists of sets, nested lists, weak
key and value removal, closure snapshots, an embedded closure, expired
callables and UTF-8 continuation at bytes 4,095 and 8,190. The version 3
descriptor uses 168 bytes per isolate on these 64-bit hosts. Each mapped
slot still uses 32 bytes. Type tables are emitted once per instrumented
program. [Task inspection](architecture/debugger-roadmap.md#task-type-graph)
leaves ordinary Watch and Locals limits unchanged.

The following are single observations in milliseconds, excluding launch
and compilation. The expanded walkthrough performs more requests than
13.14A. The first inspection uses the same lifecycle project.

| Host | First inspection | Page walkthroughs | Verification |
|---|---:|---:|---|
| Windows x64 | 5.66 | 121.42 and 113.72 | Focused suites and quick tier |
| WSL/Linux x64 | 5.90 | 200.55 and 192.04 | Focused suites, quick tier and sanitizers |
| Experimental macOS arm64 | 1.48 | 34.08 and 31.72 | Focused suites |

All three hosts passed task lifecycle and paging, ownership, evaluation,
source views, stepping, DAP, exceptions, tracked adapter failures and the
installed VS Code extension. The editor expanded a parked map pair.
The project checks that resources linked by `dependsOn` share a parent
and that the dependent names its provider. Releases ran in order 2, 1, 4, 3, with the
dependent released before its provider. Heap bytes stayed unchanged
while paused. Isolate and process counters reached zero at shutdown,
and tracked adapter allocations reached zero on success and failure.

Linux ASan/UBSan with leak detection passed the adapter probe, both
projects through the instrumented driver and the three generated debug
programs. ASan reported limited `makecontext` and `swapcontext` support.
The runtime counters and release checks run independently. No stress,
live TCP or 10.10 tests ran.

### 13.15 — Verify the shipped developer workflow

- [x] 13.15.1 Add the focused LSP, DAP and editor regressions to the
  [test inventory](../tests/test_inventory.json) and appropriate
  [CI jobs](../.github/workflows/ci.yml). Keep prerequisite-dependent engine
  and real extension-host results separate from quick asset checks.
- [x] 13.15.2 Stage the exact [release archives and VSIX](../.github/workflows/release.yml)
  once. Verify versions, hashes, notices, dependency closure, installation
  and rollback in clean locations with no development-tree fallback.
- [x] 13.15.3 Install that VSIX with an isolated editor profile. Create a
  project, add a file and a test, navigate, complete, rename, introduce and
  repair an error, format, check, build, run and test. Verify output and
  artifact preservation across a rejected build.
- [x] 13.15.4 Run both [LSP](../tests/harness/check_meo_lsp_extension_host.py)
  and [debugger](../tests/harness/check_meo_extension_host.py) editor-host
  checks. Break, step, inspect, watch, continue, cancel and restart. Record
  Windows, Linux desktop or Remote WSL and experimental macOS evidence separately.
- [x] 13.15.5 Compare latency, memory, artifact sizes and cleanup with the
  recorded baselines. Check for retained graphs, live allocations, orphan
  processes and native resources after shutdown. Investigate regressions
  before accepting the candidate.
- [x] 13.15.6 Record revisions, commands, prerequisites, results, exclusions
  and remaining limits. Update the [installation guide](guides/installation.md),
  [status](guides/status.md), architecture guides, extension README and
  roadmap. Close only verified work and keep missing platform evidence visible.

**13.15 complete for the verified scope.** The
[installed workflow](../.github/workflows/candidate.yml) verifies the three
archives and one shared VSIX before publication. The quick tier has
20 entries. The [engine and editor tiers](guides/verification.md#published-test-inventory)
have 11 and two respectively. Each host ran against a fresh extraction
and the same installed extension. The [reproduction commands](guides/installation.md#tests)
need a matching checkout, native LLDB DAP, a graphical session and VS Code.
[Staging commands](guides/ci-cd.md#local-checks-before-opening-a-pr)
write an inventory for each archive. This local run used the Phase 13 working
tree on `716bb22`, standard library revision 49 and version 0.1.0.
The revision identifies the base, so use the hashes below to distinguish
these candidates from the older 0.1.0 builds. The local set is in
`dist/phase13.15/release/`. The combined `check_release.py --tag v0.1.0
--assets dist/phase13.15/release` check and `sha256sum -c SHA256SUMS`
passed. No tag was created.

| Artifact | 13.5 → 13.15 compressed bytes | Installed bytes | SHA-256 of tested artifact |
| --- | ---: | ---: | --- |
| Windows x64 | 121,559,355 → 121,629,689 | 562,248,480 | `d266d0efeb5cc2cc7ecd1b9c6517a19de9112961fb775ec1ff710496677e650a` |
| Linux x64 | 94,287,852 → 94,315,097 | 325,507,405 | `d13a5ebf42c2bd76e72e10fa924f69eda10ed78ead9da56aa2e8a8b8e80311de` |
| Experimental macOS arm64 | 206,725,871 → 207,462,302 | 1,139,352,357 | `9a22256738aef82620481a7ee97c126e7ddbaa387fb716876b749a58900b8318` |
| VSIX | 21,640 → 35,664 | — | `68b184c8fc80fb978164f7c25273b0ab48dacf847c3d8859eccdefb06920d74b` |

The 13.14B VSIX was 31,215 bytes. The package now includes the project
license and installation guidance. Archives include Meo and TOML notices
and a payload digest. The Linux bundle retains library loader names and
ships notices from the packaging host. The Mac archive
includes SDK metadata. Public redistribution of Apple tools and SDKs
remains subject to the [release review](guides/ci-cd.md#releases).

| Host | [LSP diagnostics / hover](architecture/lsp.md#snapshot-reuse-and-cancellation-133) | RSS KiB open / shutdown | Ownership | First task | Two page walks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 3.368 / 0.284 | 8,052 / 7,888 | 162.89 | 5.82 | 123.76 / 111.87 |
| WSL/Linux x64 | 2.506 / 0.224 | 5,004 / 5,004 | 141.89 | 6.13 | 187.25 / 178.12 |
| Experimental macOS arm64 | 0.944 / 0.070 | 4,224 / 4,224 | 250.99 | 1.38 | 33.55 / 31.54 |

Times are in milliseconds. The LSP timings are medians for four edits
and repeated hovers. Each server made five analyses and exited. The
13.3 working sets after shutdown were 8,040 and 4,860 KiB on Windows
and Linux. RSS includes allocator pages. The isolated memory checks below
test cleanup independently. Compare single debugger samples with the
[ownership profile](guides/verification.md#ownership-debugger-profile)
and 13.14B above. The initial Windows ownership result exceeded the older
147.02 ms median. Three alternating pairs with the pinned adapter and native
plugin measured 156.43 ms for the pre-change driver and 155.20 ms for
the candidate. The first sample did not establish a repeatable regression.
The Linux and Mac ownership samples compare with earlier medians of
135.95 and 249.69 ms. The inspection probe made 111, 95 and 71
memory reads on Windows, Linux and Mac respectively. It observed the
same 142 allocator events on all three hosts. The Windows quick rerun
measured 2.959 / 0.270 ms for diagnostics and hover. These short runs are useful for spotting changes in work done,
but cannot establish a latency guarantee.

- **Windows x64** passed quick, command provider, installed CLI, engine
  and both desktop checks with VS Code 1.151.1. The first ZIP failed
  detach with exit `0xc0000354` and no cleanup receipt. The replacement
  uses the native Windows plugin by default with pinned MSYS2 LLDB
  23.1.8-2. The [regression](../tests/harness/debug_tasks_tests.py)
  now verifies child exit and ordered cleanup after disconnect.
- **WSL/Linux x64** passed quick, installed CLI, engine and both desktop
  checks with Clang and LLDB 21.1.8 and native Linux VS Code 1.151.1 on
  WSLg. The editor harness now permits the empty POSIX lock inode left
  by `meo update` and still rejects build output from opening a test.
- **Experimental macOS arm64** passed the installed CLI, all 11 engine
  checks, the tracked adapter probe and both editor workflows with Apple
  Clang 21, Xcode LLDB and VS Code 1.113.0. The direct LLDB probe applies
  the debug entitlement to its temporary executable. The desktop was locked.
  `--editor --locked-mac` verified formatting, the import fix and three
  rename edits, then restored and checked the original text. Native Undo
  for these five operations was skipped on this host. Windows and Linux
  passed all five native Undo checks. The full quick tier ran on those
  two hosts.

All hosts checked rejected builds against saved release, debug and source-map
hashes, restored a removed component and ran again. Windows also checked
a missing adapter. The installed profile tests covered multi-root LSP,
edits, repair, terminal arguments and input, breakpoints, stepping, Watch,
task pages, restart and Test Explorer. The probes checked unchanged paused
allocations, resource order, zero outstanding tracked allocations and
absence of surviving candidate processes.

Linux ASan and UBSan with `ASAN_OPTIONS=detect_leaks=1` passed both task
projects through the instrumented driver, the debug-map and allocation
probes, LSP protocol and cache reuse. The separate `-DMEO_LSP_TEST` build
ran `lsp_reuse_tests.py --fail-key` for in-flight cancellation, cache-key
allocation failure and capture failure. Release binaries omit these hooks.

These are local results. No GitHub-hosted run, public release, distribution signing,
Remote WSL, stress, live TCP or 10.10 run was performed.

## Phase 14 — C interoperability

**Planned.** Start with 14.1.1. The [C interoperability review](architecture/c-interop-review.md#evidence-from-real-projects)
records the initial reproductions and their limits. The goal is for an ordinary
Meo package to wrap, test and ship a C library with explicit ownership and
consistent diagnostics from the editor through the installed toolchain.

| Priority | Work | Dependency |
| --- | --- | --- |
| Critical | [14.1 Analysis and installed builds](#141--make-analysis-and-installed-builds-agree) | Reproduce the working and failing cases on the same projects. |
| Critical | [14.2 Declarations and definitions](#142--check-declarations-against-c-definitions) | Reuse the 14.1 fixtures and verify both sides of each source binding. |
| Critical | [14.3 Pointers, buffers and resources](#143--protect-pointer-buffer-and-resource-lifetimes) | Start from the 14.2 binding information and existing lifetime rules. |
| High | [14.4 Package configuration and distribution](#144--make-native-packages-reproducible-and-distributable) | Use the validated inputs from 14.2. Keep ownership policy with the package author. |
| High | [14.5 C types and declarations](#145--extend-the-verified-c-type-subset) | Reuse 14.2 header checks, 14.3 lifetime checks and 14.4 target settings. |
| High | [14.6 Callbacks and release verification](#146--separate-queued-notifications-from-immediate-c-replies) | Exercise approved features together and verify retirement of every callback and worker. |

### Phase 14 acceptance rules

- Follow the [V1 rule hierarchy](language/specification.md#which-rule-governs)
  and [native package contract](language/native-packages.md#phase-10-native-package-contract).
  Preserve `v_`, `s_`, `w_`, `e_`, explicit borrows, copies, conversions and
  `unsafe`. Keep debug and release semantics identical. Record a separate
  [design decision](history/legacy-roadmap.md#17-open-issues-and-approval-gates)
  before changing syntax, language rules, manifest format, ownership, concurrency,
  the public compiler API or ABI. A planned item grants no such approval.
- Keep library policy in ordinary packages behind private `extern "C"` calls.
  Keep semantic checks in the compiler and shared planning in `driver/common`.
  Reuse the [project pipeline](architecture/cli-and-project-workflow.md),
  Clang/LLD, package lock, single Windows guard and atomic publication.
  Serialize builds and stop on an alarm.
- **Memory safety blocks completion.** For each acquisition, record who owns
  it, when ownership transfers, when borrows expire and who releases it on
  each exit. Exercise success, rejection, partial initialization, allocation
  failure, exceptions and cancellation where applicable. Mandatory cleanup
  must work without allocating. Require zero live tracked allocations after
  teardown, one final release per acquired owner and no stale access or
  double release. Count native allocations, handles, registrations, leases
  and workers independently. Record third-party obligations and any limits
  of observation. Missing cleanup evidence keeps the affected item open.
- Keep invocation state in `CompilerContext`. Restore borrowed state before
  freeing scratch storage. Verify that project close returns services to
  baseline. Preserve the first source diagnostic and span, secondary cleanup
  evidence and hashes of previously published outputs on failed builds.
- Add a `meo create cli <name>` project for each user-visible regression.
  Build and exercise `meo run` or the affected command and check the output,
  exit status and locations. Retain low-level fixtures. Follow the
  [verification tiers](guides/verification.md) for quick, architecture,
  distribution, documentation and supported sanitizer checks.
- Run Windows x64, then WSL Linux x64, then experimental macOS arm64
  sequentially. Record passes, failures, skips and unsupported cases by
  host and build mode against the [platform matrix](architecture/platform-support.md#current-platform-matrix).
  Use bounded offline fixtures. Stress, live TCP and the 10.10 rerun remain
  outside this work order.

### 14.1 — Make analysis and installed builds agree

- [ ] 14.1.1 Create offline projects calling `simple_add(4, 5)` through an
  inline fragment, an independent unit, a target-built archive and a mixed
  provider. Repeat through a dependency. Save commands, diagnostics, output
  (`9` on success) and artifact hashes. For each host, record clean build
  time, generated C, executable and distribution sizes, bytes copied and
  handwritten C lines. Mark unavailable measurements with the reason.
- [ ] 14.1.2 Reproduce the false prebuilt rejection in `meo check` and
  `meo lsp --stdio`. Add controls for wrong arity, missing `unsafe`, bad
  ownership, missing providers and conflicting headers. Record which
  failures require the native build.
- [ ] 14.1.3 Distinguish [analysis requests](../compiler/src/core/analysis.c#L785)
  from builds in [generate_source](../compiler/src/core/compiler.c#L305).
  Preserve rejection of actual builds on hosts without native validation.
  Assert that analysis invokes no C tools or package code and writes no files.
- [ ] 14.1.4 Exercise application, library and test documents through the
  [LSP client](../tests/harness/lsp_client.py). Check unsaved edits, repair,
  multi-root isolation, cancellation and close with no stale diagnostics
  or retained source and graph pointers.
- [ ] 14.1.5 Reproduce the Linux `--ld-path` failure with the extracted
  toolchain. Split compile and link flags in the [wrapper](../scripts/package_posix_toolchain.py#L257).
  Keep [strict header validation](../driver/toolchain/clang_linux.c#L88)
  and verify a genuine warning still fails under `-Werror`.
- [ ] 14.1.6 Check object compilation, partial linking, executable and
  shared-library output separately. Report the Meo declaration, C header
  or unit and first Clang failure. Check prior release, debug, map and
  library artifacts after rejection.
- [ ] 14.1.7 Add the prebuilt project to the [extracted candidate checks](../tests/harness/check_release_candidate.py).
  Run with no compiler override, ambient Clang or development-tree fallback.
  Exercise both a valid header and an incompatible replacement.

**Exit test.** The valid package checks cleanly, opens without a false
diagnostic and runs from the extracted distribution. Invalid Meo calls
fail in analysis. A conflicting C prototype fails at build time.

### 14.2 — Check declarations against C definitions

- [ ] 14.2.1 Reproduce the `int unit_value(int)` declaration paired with a
  `double unit_value(double)` definition in a separate unit. Compare with
  and without its header. Record build results without executing the
  incompatible binary.
- [ ] 14.2.2 Trace each reachable import from its Meo span to the package,
  target, C name, header and provider through the [manifest](../driver/common/package_manifest.c),
  [input selection](../driver/common/package_native.c) and [symbol checks](../driver/common/native_symbols.c).
  Use the same selection for build, run, debug, test and library output.
- [ ] 14.2.3 Reproduce the type-header restriction with an opaque tag and
  a complete tagged record in a source package. Review how to supply a
  validation-only header without a dummy library. Preserve [mixed provider](language/native-packages.md#r1-mixed-native-providers)
  and `linked_symbols` semantics. Obtain approval for any manifest change.
- [ ] 14.2.4 Apply the agreed header selection to both the Meo-side
  [C checks](../compiler/src/codegen/c/emit_c.c#L284) and the defining unit.
  Share only the required declarations and target settings. Check the
  definition even when the unit omits the include. Keep private helpers local.
- [ ] 14.2.5 Reject missing, duplicate or incompatible definitions in checked
  units. Cover typedefs, qualifiers, calling conventions, target mismatch
  and name collisions. Point to the conflicting inputs before publication.
- [ ] 14.2.6 For prebuilt providers, verify the target, selected symbols
  and header independently. Document the supplier's responsibility for
  binary compatibility. Never execute a library to discover its contract.
- [ ] 14.2.7 Audit existing `source`, `sources` and `units` packages before
  enforcement. Add migration diagnostics and [package independence tests](../tests/fixtures/package_independence_tests.py).
  Check selection of unused providers and restoration of borrowed link
  inputs on every failed plan, compile or link.
- [ ] 14.2.8 Rebuild ordinary SQLite and zlib packages from an extracted
  candidate without overrides. Check in-memory `SELECT 6*7` → 42, statement
  and connection release, CRC-32 of `abc` → 891568578 and a compression
  round trip. Record actual library versions and host exclusions.

**Review before expanding the language.** The mismatched unit must fail
even without its include. A source package must validate its types without
a dummy dependency. Compare the installed results and costs with 14.1.1.
Use the remaining package workarounds to prioritize proposals in 14.3–14.5.

### 14.3 — Protect pointer, buffer and resource lifetimes

- [ ] 14.3.1 Pin current [opaque pointer](language/syntax.md#native-opaque-pointer-types)
  and [erasure](../compiler/src/lowering/emit_c_construction.c#L522) behavior
  using harmless C stubs. Contrast raw `Db *` passed as `Stmt *` with an
  owned handle mismatch. Record the existing `unsafe` obligations.
- [ ] 14.3.2 Prototype checked package wrappers. Review any stronger typing
  separately. For approved checks, carry pointee, constness and origin
  through aliases, branches and slots in [semantic analysis](../compiler/src/ownership/sema_resource_flow.c).
  Share the checked call information with diagnostics and C emission.
- [ ] 14.3.3 Test mismatched handles, a null slot, a null pointee and an
  expired borrow. Count native entries to prove checked calls reject invalid
  arguments before C runs. Preserve explicit raw `NativePtr` use.
- [ ] 14.3.4 Specify byte or element units, offset, requested length and
  writable capacity in the wrapper. Evaluate arguments once left to right.
  Resolve storage after later arguments can resize it. Check conversions,
  overflow, alias identity and [borrow bounds](language/syntax.md#typed-byte-array-pointers).
- [ ] 14.3.5 Test zlib short output, zero capacity, excessive input and
  incorrect returned lengths with bounded stubs. Validate counts before
  publication. Stage results when failure must preserve the destination.
  Document what C must guarantee during the call.
- [ ] 14.3.6 Exercise SQLite text and blobs. Copy bound data explicitly
  and copy counted column bytes before conversion, step, reset or finalize
  can invalidate them. Check [view expiry](language/syntax.md#bounded-native-views),
  SQL NULL, present-empty data, embedded NUL and failed allocation.
- [ ] 14.3.7 Extend [transfer tests](../tests/fixtures/native_transfer_outputs_tests.py)
  for failed open with a live handle, partial and duplicate outputs, address
  reuse and replacement. Apply transfer predicates to the raw result, disarm
  consumed inputs and secure each eligible unique output before any fallible
  conversion or copyback.
- [ ] 14.3.8 Test multiple statements per connection, including a failed
  finalize. Use [field dependencies](language/syntax.md#resource-dependencies)
  within one owner and a package registry for dynamic children. Verify
  child-before-parent cleanup during throws and partial construction.
- [ ] 14.3.9 Separate a [consuming release](language/syntax.md#status-returning-releases)
  from SQLite close returning busy with a live handle. Test a package
  adapter with explicit retry and guaranteed final disposal. Require a
  design decision before generalizing close or dependency rules.
- [ ] 14.3.10 Capture `errno`, `GetLastError()` or vendor details at the
  failing call before cleanup, conversion or worker handoff. Preserve
  partial progress and secondary close errors under the [native result rules](language/native-results.md).
  Inject failure at each acquisition and publication boundary.

**Exit test.** Checked wrappers reject a wrong handle or count before entry.
Every successful acquisition has one release obligation until consumed,
including failed opens, busy closes and cancelled operations. Native and
Meo counters both return to baseline.

### 14.4 — Make native packages reproducible and distributable

- [ ] 14.4.1 Publish one ordinary package example per provider arrangement.
  Reconcile [native forms](language/io-and-native.md#supported-native-forms)
  and [build inputs](language/syntax.md#native-calls-and-build-inputs) with
  [independent units](language/native-packages.md#independent-c-units-and-embedded-providers)
  and the verified 14.2 behavior. Preserve historical records.
- [ ] 14.4.2 Review package-relative include roots, restricted definitions,
  platform libraries and frameworks. Specify resolution order, conflicting
  inputs and path containment before approving manifest additions. Exclude
  arbitrary flags, build scripts and automatic downloads.
- [ ] 14.4.3 Resolve approved settings once for header checks, units,
  linking and binding generation. Test nested dependencies, duplicate
  basenames, conflicting definitions, path escapes and relocation.
- [ ] 14.4.4 Design and test an opt-in inventory of resolved target,
  toolchain, transitive headers, native inputs and hashes. Detect drift in
  pinned builds. Preserve editable sources under the existing [package lock](../driver/common/package_lock.c#L34)
  and `--locked`.
- [ ] 14.4.5 Record which archive, import-library and shared-library modes
  each host accepts. Test build-time selection separately from runtime
  loading, including deferred macOS library validation.
- [ ] 14.4.6 Stage declared redistributable dependencies atomically. Run
  from a clean directory and test missing or colliding dependencies,
  Windows DLL discovery, Linux shared-object paths and macOS install names.
  Preserve the previous installation on staging failure.
- [ ] 14.4.7 Prototype offline, opt-in generation using the configured
  target Clang. Emit ordinary Meo declarations, original header locations
  and an unsupported-item report. Keep generation out of LSP and normal builds.
- [ ] 14.4.8 Require author review of ownership, retention, release, error
  and blocking behavior. Regenerate twice, compare output, change a header
  and verify the diff. Reject ambiguous mappings and preserve prior files
  on failure. Measure tool and distribution size separately.

**Exit test.** A second created project can consume the reviewed package on
a clean installation. Changing a pinned input or removing a required library
identifies the affected file and stage. Opening a project installs nothing.

### 14.5 — Extend the verified C type subset

- [ ] 14.5.1 Build a target-specific acceptance table for the [external parser](../compiler/src/frontend/parser_external.c),
  [semantic checks](../compiler/src/sema/sema.c), generated declarations and
  Clang layout checks. Include one valid and one rejected case per form.
  Review each extension before enabling it.
- [ ] 14.5.2 Start with named tags, typedef chains and anonymous typedef
  records. Preserve the actual C spelling and identity. Reject ambiguous,
  incomplete by-value or conflicting declarations.
- [ ] 14.5.3 Separate local binding names from C symbol names for approved
  aliases. Check collisions across packages and ensure editor rename keeps
  the external symbol intact.
- [ ] 14.5.4 Extract target-evaluated enum values, flags and simple numeric
  macros. Verify width, signedness and value against the selected headers.
  Retain existing [integer alias bindings](language/syntax.md#c-enum-calls-through-integer-aliases).
- [ ] 14.5.5 Verify fixed arrays in nested records with C assertions for
  size, alignment, offset and stride. Round-trip by-value arguments and
  returns. Reject header drift before running any incompatible code.
- [ ] 14.5.6 Apply 14.3 checks to proposed typed pointer members and output
  slots. Require a known lifetime, mutability and release contract. Keep
  unsupported pointer graphs behind package adapters.
- [ ] 14.5.7 Exercise a synthetic SDL 3 event offline. Decode the active
  union member in C, copy valid data into a tagged record and test teardown.
  Keep packed records, bitfields, flexible arrays and globals behind accessors.
- [ ] 14.5.8 Test fixed-signature adapters for inline APIs, function-like
  macros, variadic calls, alternate conventions and C++. Contain C++
  exceptions inside the adapter. Recheck hand-written packages and frozen
  [ABI v2 clients](language/io-and-native.md#abi-v2-compatibility-baseline).

**Exit test.** Every approved form agrees with the target C compiler.
Unsupported forms produce a precise diagnostic or a documented adapter
example. Existing C and C++ export clients continue to work unchanged.

### 14.6 — Separate queued notifications from immediate C replies

- [ ] 14.6.1 Pin the [retained callback contract](language/syntax.md#retained-native-callbacks)
  with the [provider fixture](../tests/fixtures/callback_int64_provider.c).
  Test the production queue of four `int64` messages. Verify that a successful
  post means admission only and that queue-full behavior is observable.
- [ ] 14.6.2 Use deterministic barriers for a post during start, failed
  start, close during a post, handler throw, cancellation and shutdown.
  Revoke delivery and request stop exactly once where registration succeeded.
- [ ] 14.6.3 Test inline and delayed acknowledgement of final native access.
  Hold storage and charges until the provider is finished. Check pending
  delivery, drain, repeated close and final release with independent counters.
- [ ] 14.6.4 Evaluate bounded copied event payloads separately. Specify
  ownership, size limits, backpressure and failure cleanup before approval.
  Keep foreign threads away from managed state and test rejected posts
  without leaking payload storage.
- [ ] 14.6.5 Build an offline libcurl adapter with fixed-signature option
  calls. Feed its C write callback local chunks and return the accepted
  byte count synchronously. Test short writes, abort and bounded storage
  before handing completed results to Meo.
- [ ] 14.6.6 Exercise blocking and cancellable providers through the
  [worker and readiness contracts](language/native-results.md#36-async-completion).
  Cancel before entry, during work and after completion. Verify leases
  survive until final access and no cancelled operation publishes stale data.
- [ ] 14.6.7 Record whether a real provider still requires an immediate
  Meo decision. Keep [synchronous callbacks deferred](language/io-and-native.md#synchronous-callback-feasibility)
  and their rejection tests passing unless separately approved. Any proposal
  must specify active call, runtime, task and thread checks, no retention,
  reentry or suspension, a stop result and native cleanup before propagating
  errors. No exception may unwind through C.
- [ ] 14.6.8 Register the focused regressions in the [test inventory](../tests/test_inventory.json).
  Verify the [package examples](architecture/c-interop-review.md#packages-that-should-prove-the-design)
  on extracted candidates through check, LSP, run, debug, test and library
  builds as applicable. Report fixture and real-library coverage separately.
- [ ] 14.6.9 Publish the host matrix, cleanup evidence, remaining unsafe
  promises and deferred decisions. Compare clean build time, generated C
  bytes, executable bytes, bytes copied, handwritten C and distribution
  size with 14.1.1. Update the [implementation status](guides/status.md),
  package guidance and this roadmap.

**Phase exit.** The supported package workflows pass the shared acceptance
rules. No callback storage is freed before final access or retained after
teardown. Immediate results are tested independently of queued delivery.
Document exactly which paths still require a C adapter.
