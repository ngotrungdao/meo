# MEO roadmap

> **Status:** current · **Authority:** phase planning · **Owner:** roadmap and work order

[Phase 11 work order and architecture](records/phase-11/clean_house_1.md) · [Earlier phases and L1–L36 history](history/legacy-roadmap.md) · [Approval gates](history/legacy-roadmap.md#17-open-issues-and-approval-gates)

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
  covered; cross-source handlers, switch fallthrough and loop
  `break`/`continue` remain documented unsupported (Milestone 6 complete).
- [x] 12.6.3 Emit throw/rethrow statement site metadata for exception
  debugging; emitted and tested on Windows and WSL.
- [x] 12.6.4 Add exception stop filters and trace presentation. The advertised
  `meo-throw` filter now stops at sidecar throw sites and matches the runtime
  uncaught trace origin with exception reason and readable type;
  `meo-uncaught` stops uncaught throws and suppresses caught throws. Exception
  type/origin and a readable frame chain are exposed through `exceptionInfo`;
  a pause lifetime probe verifies exactly-once catch/finally cleanup
  (Milestone 7 complete for synchronous ordinary exceptions). Throw-site
  payload field metadata is emitted; live payload messages, await/task origin
  and allocation-ledger checks remain pending; literal `v_message` payloads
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
  extension-host evaluate path. String/aggregate values and weak/nested paths
  remain deferred.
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
- [ ] 12.9 Add LSP and later `test` / `fmt` / `doctor` commands. See the
  [language server architecture and implementation plan](architecture/lsp-roadmap.md).
  Phase L0 shared foundation (JSON extraction, analysis service/snapshot and
  declaration occurrences) and Phase L1 semantic occurrence capture (locals,
  parameters, fields, members, types, resolved references and shadowing) are
  complete; Phase L2 (`meo check` and shared analysis service) is complete;
  LSP Phases L0 through L6 are complete, including the VS Code client and the
  hardening/documentation pass. The first `meo test` slice is complete; further
  test features and `fmt` / `doctor` commands remain pending.

Keep builds serialized. Track Windows toolchain provisioning separately.
