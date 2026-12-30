# MEO roadmap

> **Status:** current · **Authority:** phase planning · **Owner:** roadmap and work order

[Phase 11 work order and architecture](records/phase-11/clean_house_1.md) · [Earlier phases and L1–L36 history](history/legacy-roadmap.md) · [Approval gates](history/legacy-roadmap.md#17-open-issues-and-approval-gates)

[Phase 12 — Developer CLI and debugger](#phase-12--developer-cli-and-debugger) · [Phase 13 — Developer tooling](#phase-13--developer-tooling) · [Phase 14 — C interoperability](#phase-14--c-interoperability)
· [Phase 15 — Generating C bindings for third-party packages](#phase-15--generating-c-bindings-for-third-party-packages)
· [Phase 16 — Expanding C interoperability for package authors](#phase-16--expanding-c-interoperability-for-package-authors)
· [Phase 17 — Synchronous C callbacks](#phase-17--synchronous-c-callbacks)
· [Phase 18 — Advanced C callback interoperability](#phase-18--advanced-c-callback-interoperability)
· [Phase 19 — Practical C interoperability](#phase-19--practical-c-interoperability)
· [Phase 19A — Final declarations and single assignment](#phase-19a--final-declarations-and-single-assignment)
· [Phase 20 — Standard library foundations for meo-bind](#phase-20--standard-library-foundations-for-meo-bind)
· [Phase 21 — Rewrite meo-bind in Meo](#phase-21--rewrite-meo-bind-in-meo)
· [Phase 25A — Regular expressions in Meo](#phase-25a--regular-expressions-in-meo)
· [Phase 25B — Mobile portability and Meo libraries](#phase-25b--mobile-portability-and-meo-libraries)
· [Phase 25C — SDL3 external package](#phase-25c--sdl3-external-package)
· [Phase 25D — Independent Nuklear package](#phase-25d--independent-nuklear-package)
· [Phase 25E — Nuklear and SDL3 integration](#phase-25e--nuklear-and-sdl3-integration)
· [Phase 25F — Complete the Nuklear application API](#phase-25f--complete-the-nuklear-application-api)
· [Phase 25G — Nuklear application readiness](#phase-25g--nuklear-application-readiness)
· [Phase 26 — Real-world application validation](#phase-26--real-world-application-validation)
· [Phase 27 — Public release preparation](#phase-27--public-release-preparation)
· [Phase 28 — Concurrency and asynchronous programming](#phase-28--concurrency-and-asynchronous-programming)
· [Phase 28B — Concurrency hardening](#phase-28b--concurrency-hardening)
· [Phase 28C — Unsafe resource transfers](#phase-28c--unsafe-resource-transfers)
· [Phase 28D — Permanent native resource ownership](#phase-28d--permanent-native-resource-ownership)
· [Phase 29 — Classes, abstract classes and inheritance](#phase-29--classes-abstract-classes-and-inheritance)
· [Phase 30 — Language consistency and correctness](#phase-30--language-consistency-and-correctness)
· [Phase 31 — Ownership and memory safety hardening](#phase-31--ownership-and-memory-safety-hardening)
· [Phase 32 — Language rule consistency and semantic enforcement](#phase-32--language-rule-consistency-and-semantic-enforcement)
· [Phase 33 — Nullable semantics and presence analysis](#phase-33--nullable-semantics-and-presence-analysis)
· [Phase 34 — Generics, static members and collections](#phase-34--generics-static-members-and-collections)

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

**Phase 14 complete through [14.6](#146--separate-queued-notifications-from-immediate-c-replies).**
The [C interoperability review](architecture/c-interop-review.md#evidence-from-real-projects)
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

- [x] 14.1.1 Create offline projects calling `simple_add(4, 5)` through an
  inline fragment, an independent unit, a target-built archive and a mixed
  provider. Repeat through a dependency. Save commands, diagnostics, output
  (`9` on success) and artifact hashes. For each host, record clean build
  time, generated C, executable and distribution sizes, bytes copied and
  handwritten C lines. Mark unavailable measurements with the reason.
- [x] 14.1.2 Reproduce the false prebuilt rejection in `meo check` and
  `meo lsp --stdio`. Add controls for wrong arity, missing `unsafe`, bad
  ownership, missing providers and conflicting headers. Record which
  failures require the native build.
- [x] 14.1.3 Distinguish [analysis requests](../compiler/src/core/analysis.c#L785)
  from builds in [generate_source](../compiler/src/core/compiler.c#L305).
  Preserve rejection of actual builds on hosts without native validation.
  Assert that analysis invokes no C tools or package code and writes no files.
- [x] 14.1.4 Exercise application, library and test documents through the
  [LSP client](../tests/harness/lsp_client.py). Check unsaved edits, repair,
  multi-root isolation, cancellation and close with no stale diagnostics
  or retained source and graph pointers.
- [x] 14.1.5 Reproduce the Linux `--ld-path` failure with the extracted
  toolchain. Split compile and link flags in the [wrapper](../scripts/package_posix_toolchain.py#L257).
  Keep [strict header validation](../driver/toolchain/clang_linux.c#L88)
  and verify a genuine warning still fails under `-Werror`.
- [x] 14.1.6 Check object compilation, partial linking, executable and
  shared-library output separately. Report the Meo declaration, C header
  or unit and first Clang failure. Check prior release, debug, map and
  library artifacts after rejection.
- [x] 14.1.7 Add the prebuilt project to the [extracted candidate checks](../tests/harness/check_release_candidate.py).
  Run with no compiler override, ambient Clang or development-tree fallback.
  Exercise both a valid header and an incompatible replacement.

**14.1 results.** The [project matrix](../tests/harness/native_project_tests.py)
uses `meo create cli addapp` with four providers, directly and through
`adder`. The [measurements](records/phase-14/native-projects.json) identify
each compiler, archive, command sequence, diagnostic, executable hash,
size and single clean build time. All eight programs print `9` on each
candidate. The call passes two integers and copies no buffer payload.
The driver removes its private generated C on exit, so that size is
unavailable. Timing is a single observation per case.

- **Analysis.** The 13.15 candidates rejected the prebuilt and mixed
  declarations in `check` and LSP. A diagnostic request now ends after
  semantic analysis. Actual builds still require a capable host. The
  [editor tests](../tests/harness/native_analysis_tests.py) run with
  just the compiler and standard packages. They cover application,
  library and test edits, two simultaneous project roots, cancellation,
  repair, close and reopen. Project contents and modification times stay
  unchanged. Bad arity, wrong scalar types, missing `unsafe`, discarded
  owners and closed resources fail without invoking Clang.
- **Ownership.** Analysis reuses native argument binding, dispatch and
  resource flow. The effect graph lives in `CompilerContext`. The
  [resource cases](../tests/fixtures/native_resource_flow_tests.py) passed
  through a created project with 91 expected diagnostics and 47 valid
  bodies. The [allocation probe](../tests/fixtures/native_analysis_probe.c)
  rejected an emitting host without validation, exercised valid, invalid
  and recovered dependency queries, injected four allocation failures
  and finished with zero live tracked bytes on each host.
- **Builds.** The old Linux archive passed `--ld-path` to strict compile-only
  validation. The [wrapper checks](../tests/harness/linux_toolchain_tests.py)
  cover warnings with and without `-Werror`, object generation, partial
  linking, a shared object and an executable. Windows dependency scans now
  treat temporary source files as C. A conflicting header reports the
  original Clang error at `add.h:1:8` and refers back to `main.meo:3:18`.
  An independent unit error retains its own C location. Missing libraries
  and invalid inputs leave release, debug, map and library outputs intact.
- **Installation.** [Candidate verification](../tests/harness/check_release_candidate.py)
  builds a target provider with the extracted Clang and checks a good
  header, rejection, rollback and repair without host tools on `PATH`.
  The [platform matrix](architecture/platform-support.md#current-platform-matrix)
  still applies.

| Host | Prebuilt input | Release projects | Resource checks | Tracked bytes at teardown | Quick tier and extracted candidate |
| --- | --- | --- | --- | --- | --- |
| Windows x64 | COFF archive | 8/8 | 138/138 | 0 | Passed |
| WSL Linux x64 | ELF archive | 8/8 | 138/138 | 0 | Passed |
| Experimental macOS arm64 | Deferred dylib | 8/8 | 138/138 | 0 | Passed |

The release and debug rollback checks cover a bad unit, a conflicting
prototype and a missing library. The library bundle has its own rejection
check. The Linux compiler also passed the project suite under ASan and
the allocation probe under ASan and UBSan with leak detection enabled.
Windows used tracked allocation checks. Apple’s `leaks` reported zero
leaked bytes but warned of restricted visibility. The Mac result above
comes from the independent allocation probe. The test provider acquires
no native handles or heap storage.

The macOS build used in this phase rejected static archives. See [15.2A](#152a--macos-static-archive-support).
The test dylib uses an absolute install name inside the temporary project.
Relocatable deployment remains in [14.4](#144--make-native-packages-reproducible-and-distributable).
These were local candidate checks. No stress, live TCP, 10.10 or public
release run was performed. The separate C definition mismatch and the
SQLite and zlib results are in [14.2](#142--check-declarations-against-c-definitions).

### 14.2 — Check declarations against C definitions

- [x] 14.2.1 Reproduce the `int unit_value(int)` declaration paired with a
  `double unit_value(double)` definition in a separate unit. Compare with
  and without its header. Record build results without executing the
  incompatible binary.
- [x] 14.2.2 Trace each reachable import from its Meo span to the package,
  target, C name, header and provider through the [manifest](../driver/common/package_manifest.c),
  [input selection](../driver/common/package_native.c) and [symbol checks](../driver/common/native_symbols.c).
  Use the same selection for build, run, debug, test and library output.
- [x] 14.2.3 Reproduce the type-header restriction with an opaque tag and
  a complete tagged record in a source package. Review how to supply a
  validation-only header without a dummy library. Preserve [mixed provider](language/native-packages.md#r1-mixed-native-providers)
  and `linked_symbols` semantics. Obtain approval for any manifest change.
- [x] 14.2.4 Apply the agreed header selection to both the Meo-side
  [C checks](../compiler/src/codegen/c/emit_c.c#L284) and the defining unit.
  Share only the required declarations and target settings. Check the
  definition even when the unit omits the include. Keep private helpers local.
- [x] 14.2.5 Reject missing, duplicate or incompatible definitions in checked
  units. Cover typedefs, qualifiers, calling conventions, target mismatch
  and name collisions. Point to the conflicting inputs before publication.
- [x] 14.2.6 For prebuilt providers, verify the target, selected symbols
  and header independently. Document the supplier's responsibility for
  binary compatibility. Never execute a library to discover its contract.
- [x] 14.2.7 Audit existing `source`, `sources` and `units` packages before
  enforcement. Add migration diagnostics and [package independence tests](../tests/fixtures/package_independence_tests.py).
  Check selection of unused providers and restoration of borrowed link
  inputs on every failed plan, compile or link.
- [x] 14.2.8 Rebuild ordinary SQLite and zlib packages from an extracted
  candidate without overrides. Check in-memory `SELECT 6*7` → 42, statement
  and connection release, CRC-32 of `abc` → 891568578 and a compression
  round trip. Record actual library versions and host exclusions.

**Implementation.** The [created project](../tests/harness/native_unit_tests.py)
builds the two incompatible cases without running them. With 14.1 the
missing include let `double unit_value(double)` satisfy a call expecting
`int unit_value(int)`. The explicit include made Clang reject the definition.

- [Binding selection](../compiler/src/codegen/c/emit_c.c) records the
  package owner, C spelling and Meo declaration location for reachable
  source and linked bindings. The existing planner resolves the target,
  conditional inputs and original paths. On failure the driver prints the
  selected inputs after the tool's diagnostic. The compiler owns the
  temporary prototypes. The driver copies them into private translation
  units before the compiler arena expires.
- [Independent units](language/native-packages.md#independent-c-units-and-embedded-providers)
  now see the package's reachable Meo prototypes even without a manual
  include. The original include directory, file-local helpers and target
  settings are preserved. Existing standard manifests use `source`
  (console, filesystem, native and process) or `sources` (net and text).
  None declares `units`. The [independence suite](../tests/fixtures/package_independence_tests.py)
  covers split units, a mixed adapter, a conditional unit, an unused
  provider, locked builds and a separate C consumer.
- [Provider controls](../tests/harness/native_binding_tests.py) vary the
  binary target, symbol and header separately. A matching symbol cannot
  prove that a supplied binary implements the header. Its supplier remains
  responsible for that match. Before 14.2.5 a Windows build linked an
  incompatible function from a dependency when the application omitted
  `unit_value`. The binary was never run.
- [Definition ownership](../driver/common/unit_check.h) checks the Clang
  module consumed by the linker for each selected unit that could provide
  another package's reachable source binding. The [project regression](../tests/harness/native_unit_tests.py)
  rejects matching and incompatible foreign definitions, a macro-generated
  name and a data symbol. It also runs a dependency with a file-local
  namesake. Original paths and binding locations accompany rejection.
  This covers ordinary C definitions in selected units. Assembly, linker
  aliases and prebuilt implementation details remain outside this check.
- [Cleanup probes](../tests/harness/native_contract_probe.py) cover early
  planning failures, failed stream close, failed compilation, failed link,
  restoration of borrowed link inputs, staged file removal, allocation
  failures and recovery. A simulated removal failure must be reported
  while cleanup continues for the remaining files.

**14.2.3–14.2.4 approved.** [Source-only validation headers](language/native-packages.md#source-only-validation-headers)
reuse `headers` with `source` or `sources`. Omit libraries and `linked_symbols`.
The same guarded declarations reach the inline adapter, Meo layout checks
and the package's selected C units even when a unit omits its include.
Mixed providers retain the existing symbol split. The
[binding projects](../tests/harness/native_binding_tests.py) cover opaque
tags, complete records, explicit and omitted includes, conflicting layouts
and prototypes, and preservation of the previous output.

**14.2.5 verification.** Windows x64, Linux x64 under WSL and experimental
macOS arm64 passed the independent unit, binding, package independence
and quick suites, including output preservation. The cleanup probe
injected failures at all 55 tracked allocation attempts on Windows and 69
allocation attempts on each Unix host. No live tracked allocations or
staged files remained. Linux also passed the unit suite under AddressSanitizer
with leak detection. Linux and macOS exercised both host and bundled Clang.

**Header verification.** Windows x64, Linux x64 under WSL and experimental
macOS arm64 passed the binding projects, package independence checks,
quick tier and native allocation probe. Four injected allocation failures
left zero tracked allocations and no staged files on each host. Linux also
passed the binding projects under AddressSanitizer with leak detection.

**Before header approval.** [Measurements and exit statuses](records/phase-14/native-units.json)
compare the same eight release projects to 14.1. The [real library projects](../tests/harness/native_real_packages.py)
used extracted distributions without a compiler override. All three hosts
passed the quick tier, archive checks, 138 resource cases, project tests
and cleanup probes. On each host the mismatched definition failed with
and without the include. The previous executable, debug map and library
bundle survived the corresponding rejections.

| Host | Projects | Live tracked allocations after cleanup | SQLite | zlib | Archive size change |
| --- | --- | --- | --- | --- | --- |
| Windows x64 | 8/8 | 0 | Skipped, no MinGW SQLite archive | 1.4 | +3,485 bytes |
| WSL Linux x64 | 8/8 | 0 | 3.46.1 | 1.3.1 | +9,740 bytes |
| Experimental macOS arm64 | 8/8 | 0 | Skipped, SDK stub only | Skipped, SDK stub only | +3,536 bytes |

Linux used development packages extracted in a temporary directory. In
release and debug, SQLite returned `42`, finalized the statement, rejected
invalid SQL, closed the connection and reported zero bytes after shutdown.
Both zlib builds returned `891568578`, rejected a short output buffer
and recovered `abc`. macOS used a local target-built dylib for the
provider checks. SQLite and zlib had no physical dylib for inspection.
The Linux unit suite passed under ASan with leak detection. The Linux
cleanup probe also passed UBSan. No sanitizer result is claimed on other
hosts or inside third-party libraries.

Compared to 14.1, the two independent-unit executables gained eight bytes
each on Linux and stayed the same size on Windows and macOS. Each timing
is a single clean build. The scalar payload and amount of handwritten C
stayed unchanged. The package driver still removes private generated C.
No stress, live TCP, 10.10 or public release run was performed.

**Review before expanding the language.** The mismatched unit must fail
even without its include. A source package must validate its types without
a dummy dependency. Compare the installed results and costs with 14.1.1.
Use the remaining package workarounds to prioritize proposals in 14.3–14.5.

### 14.3 — Protect pointer, buffer and resource lifetimes

- [x] 14.3.1 Pin current [opaque pointer](language/syntax.md#native-opaque-pointer-types)
  and [erasure](../compiler/src/lowering/emit_c_construction.c#L522) behavior
  using harmless C stubs. Contrast raw `Db *` passed as `Stmt *` with an
  owned handle mismatch. Record the existing `unsafe` obligations.
- [x] 14.3.2 Prototype checked package wrappers. Review any stronger typing
  separately. For approved checks, carry pointee, constness and origin
  through aliases, branches and slots in [semantic analysis](../compiler/src/ownership/sema_resource_flow.c).
  Share the checked call information with diagnostics and C emission.
- [x] 14.3.3 Test mismatched handles, a null slot, a null pointee and an
  expired borrow. Count native entries to prove checked calls reject invalid
  arguments before C runs. Preserve explicit raw `NativePtr` use.
- [x] 14.3.4 Specify byte or element units, offset, requested length and
  writable capacity in the wrapper. Evaluate arguments once left to right.
  Resolve storage after later arguments can resize it. Check conversions,
  overflow, alias identity and [borrow bounds](language/syntax.md#typed-byte-array-pointers).
- [x] 14.3.5 Test zlib short output, zero capacity, excessive input and
  incorrect returned lengths with bounded stubs. Validate counts before
  publication. Stage results when failure must preserve the destination.
  Document what C must guarantee during the call.
- [x] 14.3.6 Exercise SQLite text and blobs. Copy bound data explicitly
  and copy counted column bytes before conversion, step, reset or finalize
  can invalidate them. Check [view expiry](language/syntax.md#bounded-native-views),
  SQL NULL, present-empty data, embedded NUL and failed allocation.
- [x] 14.3.7 Extend [transfer tests](../tests/fixtures/native_transfer_outputs_tests.py)
  for failed open with a live handle, partial and duplicate outputs, address
  reuse and replacement. Apply transfer predicates to the raw result, disarm
  consumed inputs and secure each eligible unique output before any fallible
  conversion or copyback.
- [x] 14.3.8 Test multiple statements per connection, including a failed
  finalize. Use [field dependencies](language/syntax.md#resource-dependencies)
  within one owner and a package registry for dynamic children. Verify
  child-before-parent cleanup during throws and partial construction.
- [x] 14.3.9 Separate a [consuming release](language/syntax.md#status-returning-releases)
  from SQLite close returning busy with a live handle. Test a package
  adapter with explicit retry and guaranteed final disposal. Require a
  design decision before generalizing close or dependency rules.
- [x] 14.3.10 Capture `errno`, `GetLastError()` or vendor details at the
  failing call before cleanup, conversion or worker handoff. Preserve
  partial progress and secondary close errors under the [native result rules](language/native-results.md).
  Inject failure at each acquisition and publication boundary.

**Exit test.** Checked wrappers reject a wrong handle or count before entry.
Every successful acquisition has one release obligation until consumed,
including failed opens, busy closes and cancelled operations. Native and
Meo counters both return to baseline.

**14.3 results.** The [checked examples](language/native-results.md#checked-package-examples)
use current V1 rules. No new raw-pointer tracking, release policy, syntax
or ABI was approved or introduced. A raw `Db *` passed through `NativePtr`
to a `Stmt *` stub still compiles. The stub only compares addresses.
Ownership mismatches still fail before publication. A future typed raw
pointer would need a separate decision on erasure, alias joins, constness,
slot replacement and lifetime provenance.

- The [created project](../tests/harness/native_lifetime_tests.py) runs
  release and debug builds. Slot checks distinguish null outer and inner
  pointers. Entry counters stay at zero on invalid requests. An expired
  view fails before the vendor marker. The wrapper observes a later
  argument resizing the source, checks repeated pointer identity, stages
  bytes and rejects short output and impossible reported lengths.
- The [SQLite test unit](../tests/fixtures/native_sqlite_lifetime.c) loads
  the system runtime only for this test. It verifies copied text and blobs,
  NULL, present-empty values, embedded zeros, failed publication, invalidating
  conversions, busy close, failed finalize, successful retry and zero bytes
  after shutdown. The [registry](../tests/fixtures/native_lifetime_adapter.h)
  checks partial acquisition, cancellation, progress and paired operation
  and cleanup errors. Field dependencies produce child-first order on
  both partial and complete construction followed by a throw.
- [Transfer checks](../tests/fixtures/native_transfer_outputs_tests.py)
  include a failed call with one live output replacing a previous owner.
  The immediate-reuse and malloc providers check duplicates, raw result
  predicates, failure during conversion and cleanup balance. The embedded
  library fixture no longer imports an unused console module.
- Windows x64, WSL Linux x64 and experimental macOS arm64 passed quick,
  the project, 91 rejected and 47 accepted resource-flow cases, transfer
  checks and [status releases](../tests/fixtures/native_release_status_tests.py)
  including task cancellation, 151 injected allocation failures and seven
  rejections per host. Checked resource ledgers returned to baseline.
  Linux passed ASan on the malloc transfer probe and ASan/UBSan with leak
  detection on the registry and SQLite adapter. No third-party library
  instrumentation is claimed.
- Installed zlib passed on Windows (1.4) and Linux (1.3.1). Installed
  SQLite passed on Linux (3.46.1). Windows lacked a static SQLite archive.
  macOS had SDK stubs only for both provider checks. A separate macOS
  host C zlib test passed short output and recovery. The system SQLite
  project passed on all three hosts. No live TCP or stress run was used.

### 14.4 — Make native packages reproducible and distributable

- [x] 14.4.1 Publish one ordinary package example per provider arrangement.
  Reconcile [native forms](language/io-and-native.md#supported-native-forms)
  and [build inputs](language/syntax.md#native-calls-and-build-inputs) with
  [independent units](language/native-packages.md#independent-c-units-and-embedded-providers)
  and the verified 14.2 behavior. Preserve historical records.
- [x] 14.4.2 Review package-relative include roots, restricted definitions,
  platform libraries and frameworks. Specify resolution order, conflicting
  inputs and path containment before approving manifest additions. Exclude
  arbitrary flags, build scripts and automatic downloads.
- [x] 14.4.3 Resolve approved settings once for header checks, units,
  linking and binding generation. Test nested dependencies, duplicate
  basenames, conflicting definitions, path escapes and relocation.
- [x] 14.4.4 Design and test an opt-in inventory of resolved target,
  toolchain, transitive headers, native inputs and hashes. Detect drift in
  pinned builds. Preserve editable sources under the existing [package lock](../driver/common/package_lock.c#L34)
  and `--locked`.
- [x] 14.4.5 Record which archive, import-library and shared-library modes
  each host accepts. Test build-time selection separately from runtime
  loading, including deferred macOS library validation.
- [x] 14.4.6 Stage declared redistributable dependencies atomically. Run
  from a clean directory and test missing or colliding dependencies,
  Windows DLL discovery, Linux shared-object paths and macOS install names.
  Preserve the previous installation on staging failure.
- [x] 14.4.7 Prototype offline, opt-in generation using the configured
  target Clang. Emit ordinary Meo declarations, original header locations
  and an unsupported-item report. Keep generation out of LSP and normal builds.
- [x] 14.4.8 Require author review of ownership, retention, release, error
  and blocking behavior. Regenerate twice, compare output, change a header
  and verify the diff. Reject ambiguous mappings and preserve prior files
  on failure. Measure tool and distribution size separately.

**Exit test.** A second created project can consume the reviewed package on
a clean installation. Changing a pinned input or removing a required library
identifies the affected file and stage. Opening a project installs nothing.

**14.4 results.** The [offline workflow](language/native-packages.md#offline-package-review-and-delivery)
uses existing package settings. The original 14.4 work used no new keys. The follow-up below adds three
approved settings while preserving lock semantics, ABI and editor startup.

- The [example writer and regression](../tests/harness/native_delivery_tests.py)
  create five provider arrangements. A second CLI consumes reviewed
  declarations. Two dependencies with `add.c` build after relocation.
  A conflicting definition, escaping include and transitive header drift
  fail the corresponding checks. Normal locked builds accept local edits.
- [Native review](../scripts/native_review.py) pins the local graph's
  declared inputs and Clang dependency hashes, delegates to the normal
  locked build, and publishes an explicit shipment through an atomic
  image pointer. This offline prototype covers self-contained files with
  literal or target-expanded paths and conservatively pins conditional inputs.
  It does not reconstruct arbitrary compiler preprocessor state.
- Clang inspection generates a deterministic, source-located scalar
  fragment only after written author review. Unsupported declarations
  are listed. Missing review, changed input and ambiguous redeclarations
  leave the earlier fragment intact. The repository script measured
  12,189 bytes (LF) before the scalar and selection extension. It adds zero installed bytes. No new binary or
  bundled Clang component is required.
- Windows x64, WSL Linux x64 and experimental macOS arm64 passed quick,
  distribution manifest, native bindings, package independence and delivery.
  Release launches returned `9` from clean directories with an adjacent
  DLL, a child-only ELF library path or an `@loader_path` dylib.
  Missing build inputs and staging collisions preserved the previous
  runnable image. Linux and macOS separately rejected a missing runtime
  library. Windows tested successful DLL discovery and a rejected import
  library. The missing-DLL launch was not run. macOS application archives
  were unsupported at this point. No stress, live network or public release run.

### 14.4A — Broader offline binding and inventory support

- [x] Extend [Clang inspection](../scripts/native_review.py) to C integer
  ranks, standard fixed-width and size aliases, booleans, floating-point
  types and void results. Preserve manual review for pointer lifetimes,
  aggregates and variadic calls.
- [x] Record `native.select` rules and all candidates. Pin absence as well
  as file content. Leave reachability and missing active inputs with the
  driver. Document the [conservative inventory](language/native-packages.md#offline-package-review-and-delivery).
- [x] Approve [package C settings](language/native-packages.md#package-c-settings)
  for package-relative `include_dirs`, integer `defines` and the macOS
  `CoreFoundation` framework. Arbitrary flags and build hooks remain excluded.
- [x] Verify settings through offline review and inventory, header checks,
  generated C, independent units and macOS framework linking. Check rejection,
  rollback, package isolation and cleanup on all three hosts.

**Verification.** The [delivery regression](../tests/harness/native_delivery_tests.py)
uses two dependencies with same-named private headers and different integer
definitions. It checks typed calls, conditional candidate drift, invalid
settings and rollback. Independent units get package-local include paths.
Inline fragments and header checks share ordered roots, so use distinct
names for shared includes. The offline review script measured 16,798 bytes
(LF). Pins cover present and absent candidates, including dormant inputs.

Windows x64, Linux x64 through WSL and experimental macOS arm64 passed
quick, binding, independent unit, package independence, delivery and
distribution checks. The native planning probe injected 72 allocation
failures on Windows and 91 on each Unix host with zero tracked allocations
or staged files left. Both Windows header probes passed, including 139
allocation failures. Linux ran the planning probe under ASan and UBSan. Linux also
passed the standalone header checks, 22 native library allocation failures
with the sanitized link probe, and the integer suite after restoring the
console import and measuring 57, 92 and 164 allocation positions. The larger
aggregate header harness was not rerun through unrelated downstream suites.

The first macOS build exposed missing framework directory links in
the packaged SDK. The [packager](../scripts/package_posix_toolchain.py)
now preserves SDK-local relative directory links. A freshly extracted
archive passed release-candidate verification and called
`CFStringGetTypeID` through the approved framework.

### 14.4B — Package isolation, SDK frameworks and Linux coverage

- [x] Preprocess configured validation headers and inline sources with
  package-local search roots and definitions. Remove graph-wide include
  paths from generated C. Exercise two private `config.h` files with the
  same guard, a missing private header and preservation of prior output
  through the [delivery projects](../tests/harness/native_delivery_tests.py).
- [x] Accept multiple distinct public SDK framework names under the existing
  [macOS setting](language/native-packages.md#package-c-settings). Pin SDK
  stubs, link CoreFoundation and CoreGraphics and reject malformed, duplicate
  and missing frameworks. Other targets check syntax without linking them.
- [x] Run the entire [Linux header harness](../tests/harness/run_linux_native_header_tests.py)
  through its downstream ownership and cleanup cases. Measure native C
  integer struct allocations before injection and require the first run
  beyond the measured count to succeed with matching output.

**Verification.** Windows x64, Linux x64 through WSL and experimental
macOS arm64 passed quick, distribution checks, delivery, independent units,
bindings and package independence. The planning probe injected 72 allocation
failures on Windows and 93 on each Unix host with zero live tracked allocations
and no staged files left. Linux ran this probe with ASan, UBSan and leak
detection. The bundled macOS SDK passed both framework calls and rejection
of a missing framework with the previous build preserved.

Linux completed the aggregate header harness, including the local socket-pair
retirement probe, and the sanitized native library check with 22 allocation
failures. Pointer copies, resources and views also use measured allocation
counts. The transfer matrix exceeded five minutes on WSL and now uses the
same 20-minute test timeout as the scalar pointer matrix. Its C consumer
includes the console header from the repository standard library.

Package-local preprocessing isolates configured roots, guards and definitions.
Inline C still shares a translation unit and C symbol namespace. Independent
units remain the option for private implementation symbols. Pointer lifetimes
still require explicit review.

### 14.5 — Extend the verified C type subset

**Design decision.** The project owner approved [explicit `as` bindings](language/syntax.md#explicit-c-binding-names)
for imported functions, C struct tags and typedefs. Fixed-array storage and
pointer graphs stay inside verified package adapters. The [acceptance table](architecture/c-interop-review.md#verified-c-types-in-phase-145)
pairs each supported form with a rejection or containment case on each
desktop target. No public compiler API, export ABI, ownership rule or
manifest key changes.

- [x] 14.5.1 Build a target-specific acceptance table for the [external parser](../compiler/src/frontend/parser_external.c),
  [semantic checks](../compiler/src/sema/sema.c), generated declarations and
  Clang layout checks. Include one valid and one rejected case per form.
  Review each extension before enabling it.
- [x] 14.5.2 Start with named tags, typedef chains and anonymous typedef
  records. Preserve the actual C spelling and identity. Reject ambiguous,
  incomplete by-value or conflicting declarations.
- [x] 14.5.3 Separate local binding names from C symbol names for approved
  aliases. Check collisions across packages and ensure editor rename keeps
  the external symbol intact.
- [x] 14.5.4 Extract target-evaluated enum values, flags and simple numeric
  macros. Verify width, signedness and value against the selected headers.
  Retain existing [integer alias bindings](language/syntax.md#c-enum-calls-through-integer-aliases).
- [x] 14.5.5 Verify fixed arrays in nested records with C assertions for
  size, alignment, offset and stride. Round-trip by-value arguments and
  returns. Reject header drift before running any incompatible code.
- [x] 14.5.6 Apply 14.3 checks to proposed typed pointer members and output
  slots. Require a known lifetime, mutability and release contract. Keep
  unsupported pointer graphs behind package adapters.
- [x] 14.5.7 Exercise a synthetic SDL 3 event offline. Decode the active
  union member in C, copy valid data into a tagged record and test teardown.
  Keep packed records, bitfields, flexible arrays and globals behind accessors.
- [x] 14.5.8 Test fixed-signature adapters for inline APIs, function-like
  macros, variadic calls, alternate conventions and C++. Contain C++
  exceptions inside the adapter. Recheck hand-written packages and frozen
  [ABI v2 clients](language/io-and-native.md#abi-v2-compatibility-baseline).

**Exit test.** Every approved form agrees with the target C compiler.
Unsupported forms produce a precise diagnostic or a documented adapter
example. Existing C and C++ export clients continue to work unchanged.

**Verification.** Windows x64, WSL Linux x64 and experimental macOS arm64
passed the quick tier, distribution checks, source and prebuilt bindings,
independent units, [aliases](../tests/harness/native_alias_tests.py),
[semantic rename](../tests/harness/lsp_rename_tests.py) and the original
[ABI v2 C and C++ clients](../tests/harness/native_frozen_clients.py).
The linked typedef case reports the original Meo declaration when the
vendor prototype changes. A macro that redirects an explicit alias fails
in the actual caller. Failed package builds preserved the previous output.

[Constant review](../tests/harness/native_constants_tests.py) measured
unsigned long as 32 bits on Windows and 64 bits on Linux and macOS.
[Array adapters](../tests/harness/native_arrays_tests.py) rejected six
kinds of layout drift. The C99 Linux system assertion macro discarded
the diagnostic text, so the adapter uses Clang's built-in assertion.
[Pointer and slot checks](../tests/harness/native_lifetime_tests.py)
covered read-only children, matching release, partial initialization,
throw cleanup and stale views in release and debug projects.
[Offline adapters](../tests/harness/native_adapters_tests.py) verified
synthetic event copies after close, balanced teardown, alternate conventions
and C++ exception containment. Opaque typedefs retain a trusted vendor
representation. Their pointer signature is checked without accessing
the hidden layout.

The [analysis probe](../tests/fixtures/native_analysis_probe.c) finished
with zero tracked bytes on every host after four selected failure injections
and context reuse. The [planning probe](../tests/harness/native_contract_probe.py)
injected 72 allocation failures on Windows and 93 on each Unix host with
no tracked allocations or staged files left. Linux ran both probes with
ASan, UBSan and leak detection. Windows and macOS used tracked probes.
Architecture and documentation checks passed. No stress or live TCP tests
ran for this milestone.

### 14.6 — Separate queued notifications from immediate C replies

- [x] 14.6.1 Pin the [retained callback contract](language/syntax.md#retained-native-callbacks)
  with the [provider fixture](../tests/fixtures/callback_int64_provider.c).
  Test the production queue of four `int64` messages. Verify that a successful
  post means admission only and that queue-full behavior is observable.
- [x] 14.6.2 Use deterministic barriers for a post during start, failed
  start, close during a post, handler throw, cancellation and shutdown.
  Revoke delivery and request stop exactly once where registration succeeded.
- [x] 14.6.3 Test inline and delayed acknowledgement of final native access.
  Hold storage and charges until the provider is finished. Check pending
  delivery, drain, repeated close and final release with independent counters.
- [x] 14.6.4 Evaluate bounded copied event payloads separately. Specify
  ownership, size limits, backpressure and failure cleanup before approval.
  Keep foreign threads away from managed state and test rejected posts
  without leaking payload storage.
- [x] 14.6.5 Build an offline libcurl adapter with fixed-signature option
  calls. Feed its C write callback local chunks and return the accepted
  byte count synchronously. Test short writes, abort and bounded storage
  before handing completed results to Meo.
- [x] 14.6.6 Exercise blocking and cancellable providers through the
  [worker and readiness contracts](language/native-results.md#36-async-completion).
  Cancel before entry, during work and after completion. Verify leases
  survive until final access and no cancelled operation publishes stale data.
- [x] 14.6.7 Record whether a real provider still requires an immediate
  Meo decision. Keep [synchronous callbacks deferred](language/io-and-native.md#synchronous-callback-feasibility)
  and their rejection tests passing unless separately approved. Any proposal
  must specify active call, runtime, task and thread checks, no retention,
  reentry or suspension, a stop result and native cleanup before propagating
  errors. No exception may unwind through C.
- [x] 14.6.8 Register the focused regressions in the [test inventory](../tests/test_inventory.json).
  Verify the [package examples](architecture/c-interop-review.md#packages-that-should-prove-the-design)
  on extracted candidates through check, LSP, run, debug, test and library
  builds as applicable. Report fixture and real-library coverage separately.
- [x] 14.6.9 Publish the host matrix, cleanup evidence, remaining unsafe
  promises and deferred decisions. Compare clean build time, generated C
  bytes, executable bytes, bytes copied, handwritten C and distribution
  size with 14.1.1. Update the [implementation status](guides/status.md),
  package guidance and this roadmap.

**Phase exit.** The supported package workflows pass the shared acceptance
rules. No callback storage is freed before final access or retained after
teardown. Immediate results are tested independently of queued delivery.
Document exactly which paths still require a C adapter.

**14.6 results.** The [integer queue probe](../tests/harness/native_retained_tests.py)
separates admission from dispatch. Of five admitted values, one belonged
to a failed start, three reached the handler (including the throw) and one
was discarded on close. With all four slots occupied, the next post
returned full. Each successful registration received one stop and one
final acknowledgement. Three providers acknowledged inline. The fourth
held a post across close. That post returned closed before the provider
acknowledged during shutdown. Its detached quota stayed charged until then.
A targeted allocation failure after reservation refunded both budgets
before recovery. The separate [byte experiment](../tests/fixtures/retained_callback_probe.h)
checked 0 and 256 bytes, embedded NUL, reuse of the source, wraparound,
invalid and full posts, cancellation and pending discard.

The [worker and readiness probe](../tests/harness/native_worker_tests.py)
cancelled a queued job, a running job and a completed but unclaimed result.
Only the control delivered data. All four leases and three synthetic
readiness sources were released once. Late completion and disarm could
neither revive delivery nor outlive the source. No worker, registration,
waiter, reserved byte or tracked allocation remained at teardown.

**Package decision.** The [libcurl adapter](../tests/fixtures/curl146/adapter.c)
answered each write in C. The deterministic chunks exercised overflow and
a short second write. A real five-byte local file exercised success, abort,
partial setup and cancellation before, during and after transfer. A short
write staged three bytes and published none. Each easy handle was cleaned
up before publishing output. None of the reviewed packages needed immediate
Meo reentry. Synchronous callable parameters and returns still fail in
check, LSP, release and debug with earlier outputs preserved. The
[provider obligations and copied-event limits](language/native-packages.md#native-notifications-and-immediate-replies)
remain explicit. Neither public byte callbacks nor synchronous C-to-Meo
calls were added.

**Extracted candidates.** All three passed the quick tier, installed
distribution checks, 91 invalid and 47 valid resource cases, the eight
14.1 projects and the original ABI v2 C and C++ clients. The
[archive](../tests/harness/native_real_packages.py),
[system library](../tests/harness/native_system_libraries.py),
[libcurl](../tests/harness/native_curl_tests.py) and
[synthetic SDL-style event](../tests/harness/native_adapters_tests.py)
projects exercised check, LSP diagnostics, build, run, execution of
the debug binary, test and library publication where the provider was
available. The macOS driver now resets Clang's input language only when
a subsequent native source needs it.

| Host | Real SQLite | Real zlib | Real libcurl | Planning allocation failures checked |
| --- | --- | --- | --- | ---: |
| Windows x64 | System DLL | MinGW 1.4 | Git for Windows DLL | 72 |
| WSL Linux x64 | System and 3.46.1 archive | 1.3.1 archive | System shared library | 93 |
| Experimental macOS arm64 | System library | System library via SDK declarations | System library | 93 |

Windows skipped the missing static SQLite archive. macOS skipped physical
SQLite and zlib dylib validation because only SDK stubs were available.
System adapters still exercised both libraries. The planning probes left
no staged files or tracked allocations. Four analysis failures per host
and context reuse ended with zero tracked bytes. Linux also ran ASan,
UBSan and leak detection on the queue, copied events, worker, readiness,
planning and analysis probes. A separate sanitized C test checked both
chunk and file modes of the libcurl adapter, including unchanged output
on failure.
These checks cannot establish third-party internal allocation behavior
or enforce a provider's final-access promise. SDL events and readiness
watches were synthetic. No stress, live TCP or 10.10 run was performed.

**Cost against 14.1.1.** The [measurements](records/phase-14/native-callbacks.json)
use the same direct and dependency builds as the
[14.1 baseline](records/phase-14/native-projects.json). Each row compares
medians of eight clean builds, one observation per case. Archive and
installed changes are whole-distribution byte deltas.

| Host | Build ms, 14.1 → 14.6 | Executable bytes, 14.1 → 14.6 | Generated C bytes, 14.6 | Archive change | Installed change |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 2,169.650 → 2,273.525 | 89,600 → 89,600 | 232,860 | +12,594 | +22,016 |
| WSL Linux x64 | 334.230 → 333.275 | 45,748 → 45,752 | 232,110 | +26,498 | +24,720 |
| Experimental macOS arm64 | 112.215 → 113.275 | 73,108 → 73,108 | 232,550 | +206,705 | +17,216 |

Each scalar project still copies zero buffer bytes and uses the same
number of handwritten C and header lines as in 14.1. Windows had the
largest timing increase at 4.8%. These single observations cannot isolate
a compiler regression. The original builds did not retain generated C
sizes. For a current measurement, pass `--measure-archive <archive>` and
`--report <file>` to [native_project_tests.py](../tests/harness/native_project_tests.py)
with the extracted `--compiler`. This enables `MEO_TRACE_NATIVE_BYTES=1`
for the clean build only. The driver reports the staged application C
size and removes the private file as usual.

## Phase 15 — Generating C bindings for third-party packages

**15.11 complete. 15.2H.4 remains deferred for focused Mac testing.**
The [release review](records/phase-15/release-review.md) keeps macOS
arm64 experimental. The [Objective-C record](records/phase-15/objc-verification.md)
covers the ordinary selector target, cancellation, hardware and release checks.

Package authors should be able to inspect C headers, review how a library
uses memory and generate the repetitive parts of a binding. They write the
public API in Meo. Consumers should be able to build the published package
offline with the installed Meo toolchain.

**Target.** Require zero handwritten C for the ordinary widget and input
operations agreed in 15.1. Count custom rendering backends, manual adapters
and reusable generator code separately. Publish any remaining gaps.
Keep toolkit configuration, event policies, rendering and package APIs
outside the compiler, runtime and standard library.

| Work | Milestones | Proof |
| --- | --- | --- |
| Establish the baseline and fix linking | [15.1](#151--establish-the-baseline) · [15.2](#152--link-libraries-used-by-c-units) · [15.2A](#152a--macos-static-archive-support) · [15.2B](#152b--macos-sdk-frameworks-with-static-archives) | A C adapter can call a prebuilt library, including an archive that uses public Mac frameworks. |
| Expand native inputs | [15.2C](#152c--broaden-macos-sdk-compatibility) · [15.2D](#152d--resolve-thin-archives-safely) · [15.2E](#152e--prepare-compatible-llvm-bitcode) | Verify more SDK layouts and archive members, and prepare compatible bitcode offline. |
| Share archive handling | [15.2E.1A](#152e1a--share-archive-handling-across-targets) · [15.2E.1B](#152e1b--resolve-thin-archives-on-all-three-hosts) · [15.2E.1C](#152e1c--flatten-nested-archives-safely) | Each host selects the same providers for equivalent ordinary, thin and nested archives. |
| Expand archive formats and verify delivery | [15.2E.1D](#152e1d--stream-archives-with-64-bit-indexes) · [15.2E.1E](#152e1e--expand-offline-bitcode-preparation) · [15.2E.1F](#152e1f--verify-archive-delivery-and-cleanup) | Verify memory bounds, prepared native libraries, rollback and cleanup on each supported host. |
| Establish the Objective-C control | [15.2F](#152f--wrap-objective-c-behind-a-c-interface) | A C client and a Meo package use the same hand-authored library. |
| Generate Objective-C calls | [15.2F.A](#152fa--establish-the-objective-c-runtime-and-abi-baseline) · [15.2F.B](#152fb--implement-typed-objective-c-runtime-calls) · [15.2F.C](#152fc--generate-meo-bindings-from-objective-c-headers) | Generate reviewed, typed calls and account for every requested selector. |
| Manage objects and callbacks | [15.2F.D](#152fd--manage-retains-releases-and-autorelease-pools) · [15.2F.E](#152fe--bind-inheritance-protocols-and-delegates) · [15.2F.F](#152ff--bridge-blocks-and-callbacks) · [15.2F.G](#152fg--enforce-thread-affinity-and-cancellation) | Prove each owner, registration and pending operation retires on the correct thread. |
| Verify generated Apple packages | [15.2F.H](#152fh--exercise-foundation-appkit-and-metal) · [15.2F.I](#152fi--verify-performance-cleanup-and-distribution) | Compare real framework calls, lifetime counts, costs and offline delivery with independent controls. |
| Package a Swift provider | [15.2G](#152g--expose-swift-providers-through-c) | A C client and a Meo package use the same reviewed Swift library. |
| Verify desktop behavior and support | [15.2H](#152h--verify-an-interactive-desktop-window) · [15.2I](#152i--review-macos-release-readiness) | A real window handles input and closes cleanly on the tested Mac configurations. |
| Discover, review and generate | [15.3](#153--discover-the-configured-c-api) · [15.4](#154--review-ownership-and-lifetimes) · [15.5](#155--generate-meo-bindings-and-c-adapters) | A package author can account for every requested declaration. |
| Protect resources and events | [15.6](#156--manage-native-resources-and-buffers) · [15.7](#157--generate-bounded-event-delivery) | The same mechanisms work with both GUI libraries absent. |
| Exercise independent third-party packages | [15.8](#158--verify-an-immediate-mode-package) · [15.9](#159--verify-a-persistent-object-tree) | Nuklear and LVGL exercise different ownership models. SQLite supplies the non-GUI control. |
| Review remaining gaps and ship | [15.10](#1510--decide-whether-synchronous-callbacks-are-needed) · [15.11](#1511--verify-the-published-workflow) | Installed consumers pass safety, compatibility and reproducibility checks. |

### Phase 15 acceptance rules

- Apply the [Phase 14 acceptance rules](#phase-14-acceptance-rules) and
  [V1 rule hierarchy](language/specification.md#which-rule-governs).
  Preserve explicit `v_`, `s_`, `w_`, `e_`, checked conversions and `unsafe`.
  New syntax, manifest semantics, ownership, concurrency, public compiler
  APIs or ABI changes require a separate [decision](history/legacy-roadmap.md#17-open-issues-and-approval-gates).
- Keep discovery and generation in author tooling. Share build planning
  through `driver/common` and use the existing guarded Clang/LLD pipeline.
  Keep vendor names and special cases out of shared implementation code.
  Every reusable feature needs a small independent fixture.
- **Memory safety blocks completion.** Document each acquisition, transfer,
  borrow expiry and final release. Exercise rejection, partial initialization,
  allocation failure, exceptions, cancellation and shutdown. Mandatory cleanup
  must work without allocating or requiring another Meo task to run.
  Require exactly one release per acquisition and zero live tracked allocations
  after teardown. Count native handles, buffers, registrations, workers and
  outstanding operations independently. Identify unobservable vendor behavior
  and leave any unverified cleanup contract open.
- For each user-facing change, create a consumer with `meo create cli`, build
  it and exercise `meo run` or the affected command. Keep `check` and LSP
  read-only, with no generator, C compiler or vendor execution. Preserve the
  first diagnostic, source location, cleanup evidence and previous published
  artifacts on failure.

### 15.1 — Establish the baseline

**4 of 4 complete.** The [three-host baseline](records/phase-15/baseline.md)
includes commands, toolchain hashes and per-host reports. Windows x64,
WSL Linux x64 and experimental macOS arm64 matched all 31
[original signatures](records/phase-15/windows-discovery.json) and 16
additional workflow signatures. Nuklear v4.13.4 exposed 518 prefixed names
and LVGL v9.6.1 exposed 1,979. The unchanged
[inspector](../scripts/native_review.py) offered no candidates from either
entry header. Following includes and omitting documentation nodes in a
separate experiment yielded 61 scalar candidates for LVGL and zero for
Nuklear. No GUI ran. Binding safety remains subject to review.

- [x] 15.1.1 Pin the compiler, Clang, target, public headers, configurations
  and provider versions. Reproduce the 14 Nuklear and 17 LVGL signatures
  on each host. Record differences and keep vendor inputs out of the toolchain.
- [x] 15.1.2 Extend the [created-project matrix](../tests/harness/native_project_tests.py)
  with the three link cases. Save `check`, LSP, build and run results,
  selected inputs, first errors and artifact hashes.
- [x] 15.1.3 Freeze the [required operations](records/phase-15/workflows.json) for a button, counter and text
  edit in Nuklear, a screen, label, click and parent deletion in LVGL, and
  an in-memory SQLite query. Include the calls needed for setup and teardown.
  Distinguish package glue from platform backends before measuring either.
- [x] 15.1.4 Publish a [reproducible baseline](records/phase-15/baseline.md#cost-and-cleanup) for manual C, generated output,
  review effort, build time, copies, peak memory and teardown. Mark unavailable
  measurements with reasons. Register bounded fixtures in the
  [test inventory](../tests/test_inventory.json).

**Verified.** On all three hosts, the [link cases](records/phase-15/baseline.md#what-the-link-cases-isolate)
need neither GUI dependency. A missing extern failed analysis. Declaring
it with only a C caller passed analysis but omitted the library at link
time. Both failures preserved the executable. The direct-call control
printed `9`. The [15.2 fix](#152--link-libraries-used-by-c-units) preserves this baseline for comparison.

The system SQLite query returned `42`. A failed prepare left no statement.
Each database, statement and scratch allocation had a matching release,
with zero SQLite bytes after shutdown. The macOS test explicitly enabled
SQLite accounting before open. Native planning and analysis ended with
zero tracked allocations. The [verification record](records/phase-15/baseline.md#cost-and-cleanup)
separates these measurements from the future GUI package tests.

### 15.2 — Link libraries used by C units

**5 of 5 complete.** The [C-only caller](language/native-packages.md#calling-a-linked-function-from-an-independent-unit)
now prints `9` on Windows x64, WSL Linux x64 and experimental macOS arm64.
The [driver](../driver/common/package_native.c) checks selected units
for references to declared linked functions and reuses the inspected
Clang IR at link time. The private extern remains mandatory. No dummy
Meo call, manifest change, new syntax or public ABI change was needed.

- [x] 15.2.1 Separate the existing [mixed-provider declaration rule](language/native-packages.md#r1-mixed-native-providers)
  from link selection. Keep the missing-extern diagnostic and compare
  both successful callers with the [15.1 baseline](records/phase-15/baseline.md#what-the-link-cases-isolate).
- [x] 15.2.2 Trace [native reachability](../compiler/src/codegen/c/emit_c.c#L198)
  and [package selection](../driver/common/package_build_internal.h#L110).
  Retain the validated provider required by a selected C unit. Preserve
  pruning of unrelated packages and reject missing or ambiguous definitions.
- [x] 15.2.3 Prove the fix with existing declarations first. If expressing a
  C-only dependency requires a manifest change, record the smallest failing
  case and obtain approval before extending the contract. Never emit a
  dummy Meo call to force linking.
- [x] 15.2.4 Exercise independent units, mixed providers, host-supported
  archives and shared libraries. Measure command length for large unit lists
  and address demonstrated host limits inside the existing build pipeline.
- [x] 15.2.5 Test missing, incompatible and duplicate providers in release,
  debug and library builds. Check rollback, temporary file cleanup and repair.

**Verified.** The [three-host results](records/phase-15/unit-linking.md)
cover the C-only caller, direct-call control, missing declaration,
selective shared libraries and standalone installed packages. Each host
rejected six provider faults in each of three output modes, preserved
previous artifacts and rebuilt after repair. Native allocation probes
finished with zero live tracked allocations. Clang parsed 384 unit
arguments on each host. Windows uses a private response file when the
unit list would exceed its command limit.

### 15.2A — macOS static archive support

**8 of 8 complete.** Experimental macOS arm64 now accepts
[indexed C archives](language/native-packages.md#static-archives-on-macos-arm64)
through the existing `headers` and `libraries` settings. Language syntax,
ownership rules, manifest grammar and ABI are unchanged.

- [x] 15.2A.1 Reuse the Mach-O reader to validate the host slice, index,
  object format and unique provider. Keep unsupported archives and
  incompatible targets out of the link.
- [x] 15.2A.2 Capture objects, archives and the compiler runtime. Give
  the linker checked read-only descriptors and a self-contained
  [SDK export list](../driver/host/macos/native_macos_system.h).
  Check for input changes and reject unknown SDK layouts.
- [x] 15.2A.3 Mark declared archive providers with private local symbols.
  Check the selected definition's code address and final imports without
  forcing unused archive members into the image.
- [x] 15.2A.4 Integrate the [archive linker](../driver/host/macos/native_macos_link.c)
  into the shared source and project build path. Preserve locks, signing,
  previous artifacts and atomic publication.
- [x] 15.2A.5 Build and run release and debug applications, create debug
  symbols and call a library export from C. Check library export isolation.
- [x] 15.2A.6 Test archive-to-archive calls, an unused member with an
  unresolved dependency, a system-name collision and mixed static and
  dynamic providers. Verify the selected provider at runtime.
- [x] 15.2A.7 Inject allocation and I/O failures. Check stage cleanup,
  file descriptors, interrupted child reaping, rollback and repair.
- [x] 15.2A.8 Run the [created-project matrix](../tests/harness/native_archive_project_tests.py)
  sequentially on Windows x64, WSL Linux x64 and experimental macOS arm64.
  Record installed toolchain results and the supported input subset.

**Verified.** The [three-host report](records/phase-15/static-archives.md)
records `10` through two static archives and `12` with an additional
dynamic provider. All 45 rejection cases preserved prior artifacts.
On macOS the additional application and library probes covered 132
allocation failures and 70 I/O failures with no live tracked allocations
or leaked descriptors. The archive path requires a compatible embedded
TAPI v4 libSystem SDK stub. Framework combinations were deferred to
[15.2B](#152b--macos-sdk-frameworks-with-static-archives).

### 15.2B — macOS SDK frameworks with static archives

**7 of 7 complete.** Experimental macOS arm64 supports
[public SDK frameworks with indexed C archives](language/native-packages.md#combining-archives-and-sdk-frameworks)
and optional vendor dylibs. The existing manifest, `unsafe` boundary,
language ownership model, compiler API and ABI are unchanged.

- [x] 15.2B.1 Locate each requested public framework in the selected SDK.
  Resolve aliases inside its root, check TAPI v4 metadata and select
  the compatible arm64 exports.
- [x] 15.2B.2 Follow embedded and separate reexports in the
  [SDK reader](../driver/host/macos/native_macos_framework.h). Share common
  dependencies, reject missing edges and cycles, and retain a sorted C
  export list for each requested framework.
- [x] 15.2B.3 Combine verified stubs, archives and deferred dylib imports
  in the [existing link path](../driver/host/macos/native_macos_link.c).
  Check SDK names, versions, actual symbol bindings and provider identity
  in the [finished image](../driver/host/macos/native_macos_image.c).
- [x] 15.2B.4 Exercise public aliases, version directories, conflicting
  roots, mixed architectures and malformed or escaping SDK inputs with
  [synthetic and installed SDKs](../tests/fixtures/macos_framework_projection_probe.c).
- [x] 15.2B.5 Run release and debug applications and an exported library
  through a C client. Preserve prior artifacts when a framework is missing,
  repair the build and keep `check` and LSP independent of Clang.
- [x] 15.2B.6 Inject allocation and I/O failures, interrupt the linker,
  substitute a dependency and redirect an import. Verify child reaping,
  descriptor cleanup, unchanged publication and zero live tracked allocations.
- [x] 15.2B.7 Exercise an [offscreen widget](../tests/harness/native_framework_project_tests.py)
  through a created project on all three hosts. Check pixels, partial
  initialization, native releases and an AppKit-only reexport build.

**Verified.** The [three-host results and cleanup record](records/phase-15/framework-archives.md)
show `5` for the archive and `7` with a shared provider. Windows x64 and
WSL Linux x64 used software rendering. macOS arm64 used CoreGraphics.
The Mac framework builds passed 156 injected allocation and 76 I/O
failures. The SDK probes separately passed 30 allocation failures and
rejected 22 invalid inputs. No interactive GUI or GPU was required.

### Scope and verification for 15.2C through 15.2I

Use independent fixtures for thin archives and bitcode preparation.
Use the completed [Objective-C adapter](#152f--wrap-objective-c-behind-a-c-interface)
as the independent control for 15.2F.A through 15.2F.I. This sequence
covers Objective-C header discovery, reviewed bindings and native support
in author tooling and packages. The window trial can run without Swift.
General C binding discovery and generation stay in
[15.3](#153--discover-the-configured-c-api) through
[15.5](#155--generate-meo-bindings-and-c-adapters).

- Keep package-specific code in packages. Use the existing C ABI, explicit
  ownership, checked conversions and private `unsafe` calls. Consumers
  receive Meo sources, headers and prepared native libraries. Keep Apple
  runtime knowledge out of the compiler, core runtime and standard library.
  This plan grants no new language syntax, Swift ABI access, manifest
  inputs, build hooks, implicit ownership or callback semantics.
- Apply the [Phase 15 acceptance rules](#phase-15-acceptance-rules) to
  **each milestone**. Record acquisition, borrow expiry, transfer and
  final release. Mandatory cleanup must work without allocating. After
  teardown require zero live tracked allocations and no outstanding native
  resources on success, rejection, partial failure, exception, cancellation
  and shutdown. Missing cleanup evidence keeps the affected step open.
- For each user-facing change, create a consumer with `meo create cli <name>`,
  build it and exercise `meo run` or the affected command. Verify rollback
  and repair. Keep `check` and LSP read-only and independent of author tools.
  Run Windows x64, WSL Linux x64 and experimental macOS arm64 sequentially,
  using portable controls where Apple APIs are unavailable. Follow the
  [verification guide](guides/verification.md) and publish a new record
  per milestone under `docs/records/phase-15/` with results by host.

### 15.2C — Broaden macOS SDK compatibility

**6 of 6 complete.** The [SDK compatibility table](records/phase-15/sdk-compatibility.md)
extends the [15.2B results](records/phase-15/framework-archives.md) to
bundled SDK 27.2 and external SDKs 26.5 and 27.2 on one arm64 Mac.
macOS remains experimental through [15.2I](#152i--review-macos-release-readiness).

- [x] 15.2C.1 Inventory the bundled and externally selected SDKs. Record
  OS, Clang, SDK version, target, deployment minimum and stub layout.
  Compare at least one additional real SDK configuration with 15.2B.
  Keep synthetic cases separately identified.
- [x] 15.2C.2 Reduce each difference to a small
  [framework](../tests/fixtures/macos_framework_projection_probe.c) or
  [libSystem](../tests/fixtures/macos_system_projection_probe.c) fixture.
  Specify expected install names, versions, target slices and C exports.
- [x] 15.2C.3 Extend the [SDK reader](../driver/host/macos/native_macos_system.h)
  and [reexport walk](../driver/host/macos/native_macos_framework.h) for
  verified cases. Preserve SDK confinement, canonical aliases, exact slice
  preference and rejection of ambiguous roots, cycles and unknown formats.
- [x] 15.2C.4 Diagnose failures with the requesting manifest or source
  location, selected SDK, offending stub and reexport chain. Test missing
  files, wrong targets and malformed metadata without a toolchain fallback.
- [x] 15.2C.5 Run the [created widget project](../tests/harness/native_framework_project_tests.py)
  on each candidate SDK. Check direct and umbrella-only imports, vendor
  dylibs, debug symbols and C clients against the final image.
- [x] 15.2C.6 Fail reads and allocations during a shared dependency walk.
  Interrupt staging and linking. Verify graph teardown, closed descriptors,
  prior output hashes and a successful rebuild after repair.

**Verified.** The [three-host project reports](records/phase-15/sdk-compatibility.json)
include the actual Mac deployment minimums, direct and umbrella imports,
vendor bindings, matching debug UUIDs and C clients. Accelerate's nested
vector call ran on both SDK versions. Wrong-target and malformed reexports
identify the manifest line, SDK, stub and chain. The Mac framework
application and library passed 154 allocation and 76 I/O failure cases.
The separate SDK graph probe recovered from 27 allocation failures and
32 read failures. The [cleanup record](records/phase-15/sdk-compatibility.md#failure-and-lifetime-checks)
includes an earlier library run that failed once and passed on rerun.

### 15.2D — Resolve thin archives safely

**6 of 6 complete.** Experimental macOS arm64 package builds accept
[indexed GNU thin archives](language/native-packages.md#thin-archives-in-macos-packages).
The [verification record](records/phase-15/thin-archives.md) covers ownership,
supported encodings, failure injection and reproduction.

- [x] 15.2D.1 Add a thin archive fixture with two external Mach-O objects.
  Compare it with a self-contained indexed archive in the
  [archive project](../tests/harness/native_archive_project_tests.py).
  Specify the accepted index, member-name encoding and path rules.
- [x] 15.2D.2 Parse and bounds-check the index, name table and member
  references. Resolve paths relative to the archive within the owning
  package. Reject absolute paths, escapes, nested archives, nonregular
  files, missing members and conflicting identities before linking.
- [x] 15.2D.3 Include the resolved member set and content hashes in
  [offline review](language/native-packages.md#offline-package-review-and-delivery).
  Test relocation, changed objects with unchanged archive bytes, stale
  pins and platform selection. Preserve existing lockfile semantics.
- [x] 15.2D.4 Capture each referenced object once per build, verify its
  target and definitions, and create a private indexed archive from those
  bytes. Reuse [provider verification](../driver/host/macos/native_macos_static.c)
  and lazy member selection. Never give the linker the original thin paths.
- [x] 15.2D.5 Run release, debug and exported-library cases with a second
  archive, an unused member, a framework and a shared provider. Replace a
  member after capture and prove the linked result uses the checked bytes.
- [x] 15.2D.6 Fail each open, read, allocation and staging step. Cancel
  before publication. Check descriptor and buffer counts, unchanged
  products and repair. Document every external file authors must ship.

**Verified.** The [three-host reports](records/phase-15/thin-archives.json)
include ordinary archive controls and the Mac comparison. Thin and ordinary
builds returned `12` with identical import providers across release, debug
and C-client library modes. Replacement after capture kept the checked
bytes. All 41 rejected Mac project builds preserved published files.
[Offline review](../tests/harness/native_thin_review_tests.py) detected a
changed unused member with unchanged archive bytes on every host.

The instrumented Mac application and library passed 178 allocation and
428 I/O failures, including staging and readback. Both recovered after
cancellation with zero live tracked allocations and no leaked descriptors.
The [failure checks](records/phase-15/thin-archives.md#failure-injection-and-recovery)
also exposed and fixed a missed SDK alias lookup error. Windows and WSL
ran the portable reader and their existing native link paths.

### 15.2E — Prepare compatible LLVM bitcode

**6 of 6 complete.** The [offline author command](../scripts/prepare_bitcode.py)
converts a [reviewed scalar C profile](language/native-packages.md#preparing-llvm-bitcode-offline)
into a native macOS arm64 archive, matching header and receipt. No new
consumer build step, manifest input, language syntax or ABI was needed.

- [x] 15.2E.1 Create equivalent native and bitcode fixtures for a single
  C function and an indexed library. Identify the producing Clang version,
  target triple, data layout and required runtime dependencies.
- [x] 15.2E.2 Define a narrow compatibility table for the approved Clang
  toolchain. Diagnose incompatible versions, targets, malformed members,
  unsupported optimization modes and mixed inputs by file and member.
- [x] 15.2E.3 Add an explicit offline author step to compile captured
  compatible bitcode to native objects. Record input, tool, options and
  output hashes. Keep conversion out of analysis, installation and implicit
  consumer builds. Exclude whole-program link-time optimization.
- [x] 15.2E.4 Inspect the resulting [Mach-O objects and archive](../driver/native/macho64/native_macho_archive.c).
  Rebuild the index and repeat target, definition, reference and provider
  checks on the bytes that will actually link. Reject unexpected imports.
- [x] 15.2E.5 Publish the prepared native library and C header together.
  Compare results, exported symbols, checked arithmetic and floating-point
  behavior with the native control in release, debug and a C consumer.
  Rebuild offline from a relocated package without the author tools.
- [x] 15.2E.6 Inject incompatible and truncated input, compiler failure,
  interrupted conversion, short writes and allocation failure. Reap child
  processes, close pipes, discard partial outputs and retain the last
  verified package. Record conversion cost and toolchain size.

**Verified.** The [three-host reports](records/phase-15/bitcode.json)
record tool and input hashes, conversion cost, bundle size and negative
cases. Windows and WSL produced and inspected arm64 Mach-O bytes. The
[Mac project](../tests/harness/native_bitcode_project_tests.py) matched
the native control in release, debug and exported-library modes after
relocation, including checked overflow, floating-point rounding, signed
zero and exported symbols. Six failed consumer builds preserved output.

Each host recovered from 27 allocation failures, four short writes,
one compiler error and one interruption. All tracked children were reaped
with no handle growth or retained invocations. Direct bitcode linking,
ThinLTO and whole-program LTO remain outside the supported profile.
The [compatibility record](records/phase-15/bitcode.md#producer-and-optimization-limits)
explains why some Clang 21 inputs carry no distinguishable full-LTO marker.

### 15.2E.1A — Share archive handling across targets

**7 of 7 complete.** The [reader and baseline record](records/phase-15/archive-expansion.md#152e1a--reader-and-baseline)
compares the ordinary input before and after extraction. Shared range and
index handling lives under `driver/native/archive`. Target readers still
validate machine code and final providers. The [earlier thin archive record](records/phase-15/thin-archives.md)
and [original bitcode record](records/phase-15/bitcode.md) remain historical.
No language syntax, ownership rule, public compiler API or C ABI changed.

- [x] 15.2E.1A.1 Trace the [COFF and ELF reader](../driver/native/archive/native_archive.c),
  [Mach-O reader](../driver/native/macho64/native_macho_archive.c) and
  [offline inventory](../scripts/native_review.py). Record supported
  formats, index widths, object checks and copies made at each stage.
- [x] 15.2E.1A.2 Freeze ordinary, thin and malformed fixtures in the
  [archive matrix](../tests/harness/native_archive_project_tests.py).
  Record member order, selected definitions, imports, diagnostics, output
  hashes, peak memory and temporary storage before refactoring.
- [x] 15.2E.1A.3 Define a private per-invocation archive reader under
  `driver/native/archive`. Give each input, member range, index and
  scratch buffer one owner. Specify when borrowed views expire.
- [x] 15.2E.1A.4 Extract checked header, name, padding and offset handling.
  Keep GNU, BSD and COFF index encodings explicit. Test truncation,
  overlapping ranges, malformed names and integer overflow independently.
- [x] 15.2E.1A.5 Migrate one format at a time. Keep machine, relocation,
  symbol and final provider checks in the target implementations.
  Preserve existing lazy extraction and provider verification.
- [x] 15.2E.1A.6 Keep package selection and policy in `driver/common` and
  filesystem operations in the host layer. Compare the author tool and
  driver on the same fixtures. Review each architecture edge.
- [x] 15.2E.1A.7 Fail each allocation and read during partial initialization.
  Reject malformed inputs, retry in the same process and check teardown
  before removing the old parsing paths.

**Exit.** Existing inputs retain their acceptance, diagnostics and linked
behavior. Explain any differences from the baseline. Require zero live
tracked allocations, no leaked descriptors and no leftover temporary
files after every case.

### 15.2E.1B — Resolve thin archives on all three hosts

**7 of 7 complete.** [Three-host evidence](records/phase-15/archive-expansion.md#152e1b--thin-archives)
covers relocated packages, standalone resolution, preserved C output and
linking with a shared provider on each native target.

- [x] 15.2E.1B.1 Produce equivalent self-contained and GNU thin archives
  for Windows x64 COFF, Linux x64 ELF and macOS arm64 Mach-O. Include
  one unused member, a call into another archive and a shared provider.
- [x] 15.2E.1B.2 Reuse the [package planner](../driver/common/package_native.c)
  to establish the owning package for each selected library. Preserve
  the [existing path rules](language/native-packages.md#portable-archive-inputs)
  for members beneath its canonical archive directory.
- [x] 15.2E.1B.3 Define the explicit directory boundary for standalone
  `--native-lib` and `--emit-c` calls. Test a different working directory
  and reject missing or ambiguous roots. Obtain a design decision
  before changing the shared command grammar.
- [x] 15.2E.1B.4 Open members by checked file identity on each host. Reject
  traversal, symlinks, junctions, reparse points, hard links, nonregular
  files, duplicate identities and changing sizes. Test Unicode and spaces.
- [x] 15.2E.1B.5 Capture each object once and verify target, definitions
  and index ownership. Build a private target-compatible archive from
  captured bytes. Never pass an external member path to the linker.
- [x] 15.2E.1B.6 Extend [review and pin tests](../tests/harness/native_thin_review_tests.py)
  for host selection, relocation and changed unused members. Preserve
  ordinary lockfile behavior and keep analysis independent of capture.
- [x] 15.2E.1B.7 Replace a member after capture, then remove it before the
  next build. Verify the original result, subsequent rejection, unchanged
  products and successful repair. Inject open, read, close and staging failures.

**Exit.** Each host links its own thin fixture with the same selected
providers as the ordinary control. Standalone resolution cannot escape
its declared root. Rejection and cancellation release every captured input.

### 15.2E.1C — Flatten nested archives safely

**7 of 7 complete.** [Nested archive evidence](records/phase-15/archive-expansion.md#152e1c--nested-archives)
covers indexed embedded archives and GNU offset references. The driver
captures external inputs once and preserves lazy extraction.

- [x] 15.2E.1C.1 Collect real and minimal fixtures for GNU thin references
  into another archive and embedded regular archives. Specify supported
  combinations and the expected flat member order for each.
- [x] 15.2E.1C.2 Walk the graph iteratively. Identify external files by
  captured identity and embedded members by parent and checked byte range.
  Distinguish a cycle on the active path from a repeated dependency.
- [x] 15.2E.1C.3 Validate each inner header offset, member extent, index,
  target and owning directory before descent. Report the outer input,
  full member chain and offending byte offset on failure.
- [x] 15.2E.1C.4 Bound depth, member count, expanded bytes and open handles
  with checked accounting. Document and test each boundary using small
  fixtures. Reject cycles, conflicting identities and ambiguous providers.
- [x] 15.2E.1C.5 Flatten only when symbol order and lazy selection can be
  preserved. Rebuild the target index and compare selected members with
  the flat control. Reject a graph whose semantics cannot be preserved.
- [x] 15.2E.1C.6 Pin the ordered transitive member graph and content hashes.
  Test relocation, a stale inner index and a changed leaf with unchanged
  ancestors. Verify that replacement after capture cannot change the link.
- [x] 15.2E.1C.7 Interrupt traversal and fail allocation or I/O at each
  nesting level. Release shared captures once, unwind without recursion
  or fresh allocation and verify a clean retry.

**Exit.** Supported nested inputs match the flat control. A bad inner
member cannot start a link, change the last product or leave graph state
in the next invocation.

### 15.2E.1D — Stream archives with 64-bit indexes

**7 of 7 complete within the bounded profile.** The [index and resource record](records/phase-15/archive-expansion.md#152e1d--index-widths-and-resource-bounds)
covers GNU and BSD 64-bit input indexes, checked 32-bit private indexes
and simulated offsets above 4 GiB. Real multi-gigabyte links remain unverified.

- [x] 15.2E.1D.1 Inventory the 32-bit assumptions in archive parsing,
  rewriting, provider markers, object formats, offline review and linking.
  Separate archive offsets from fixed-width object and ABI fields.
- [x] 15.2E.1D.2 Build small independent fixtures for GNU `/SYM64/` and
  BSD `__.SYMDEF_64` variants. Check byte order, entry width, string
  offsets and alignment against actual archive writers.
- [x] 15.2E.1D.3 Use checked 64-bit ranges for archive positions and
  lengths. Check each conversion to a file offset, buffer size or target
  field. Test values below, at and above `2^32` and arithmetic overflow.
- [x] 15.2E.1D.4 Replace whole-archive copies with bounded reads, incremental
  hashing and private staging. Set and measure budgets for live buffers,
  index storage, handles and temporary disk space before large-file trials.
- [x] 15.2E.1D.5 Write and revalidate the selected index width after
  repacking and provider marking. Retain narrower COFF or object limits
  where required. Diagnose unsupported linker formats before publication.
- [x] 15.2E.1D.6 Compare equivalent 32-bit and 64-bit archives. Exercise
  large logical offsets with a simulated reader or small sparse fixture.
  Record actual bytes read, written and resident separately from file size.
- [x] 15.2E.1D.7 Force short reads, failed seeks, short writes, disk-full
  errors and cancellation during staging. Check prior hashes, unmap or
  close every resource and remove incomplete files before retrying.

**Exit.** Publish a per-format read, write and link matrix. Demonstrate
bounded memory for the verified ranges. Keep untested large-file claims
open. Stress or multi-gigabyte runs require explicit authorization.

### 15.2E.1E — Expand offline bitcode preparation

**8 of 8 complete.** [Preparation evidence](records/phase-15/archive-expansion.md#152e1e--offline-preparation)
covers COFF, ELF and Mach-O consumers. Mixed archives require explicit
native review. Conversion stays in the offline author command.

- [x] 15.2E.1E.1 Extend the [compatibility table](language/native-packages.md#preparing-llvm-bitcode-offline)
  with each producer, target triple, data layout, CPU profile, object
  format and runtime dependency. Start with native controls for all hosts.
- [x] 15.2E.1E.2 Extend the [author input reader](../scripts/bitcode_input.py)
  to handle the verified thin, nested and wide-index forms. Reuse the
  archive fixtures and compare member order, paths and hashes with the driver.
- [x] 15.2E.1E.3 Classify each captured member. Validate native members
  directly and convert only compatible bitcode. Reject foreign objects,
  conflicting signatures, unexpected imports and identifiable LTO inputs.
- [x] 15.2E.1E.4 Add Windows x64 COFF and Linux x64 ELF output alongside
  macOS arm64 Mach-O in the [offline command](../scripts/prepare_bitcode.py).
  Recheck relocations, definitions, imports and rebuilt indexes with the
  corresponding native driver before accepting a target.
- [x] 15.2E.1E.5 Select additional scalar signatures from the existing
  [binding baseline](records/phase-15/baseline.md). Add one reviewed ABI
  case at a time. Verify widths, signedness, calling convention and
  floating-point behavior against independent C callers.
- [x] 15.2E.1E.6 Record original and converted hashes, member provenance,
  exact tool identity, flags, costs and dependencies. Publish the verified
  archive, matching header and receipt together in a fresh directory.
- [x] 15.2E.1E.7 Extend the [fault harness](../tests/harness/native_bitcode_faults.py)
  to interrupt mixed conversions and fail capture, compiler launch,
  conversion, validation and publication. Reap children, close streams,
  discard partial output and verify the prior version remains usable.
- [x] 15.2E.1E.8 Relocate a created consumer with only the prepared native
  inputs. Compare native and prepared release, debug and exported-library
  results, including overflow, rounding, exports and C-client teardown.

**Exit.** Each claimed target builds and runs its own prepared package
offline. Conversion stays out of installation, analysis and consumer
builds. Direct bitcode linking, ThinLTO and whole-program LTO stay deferred.
Retain the [unmarked input limitation](records/phase-15/bitcode.md#producer-and-optimization-limits).

### 15.2E.1F — Verify archive delivery and cleanup

**7 of 7 complete.** The [verification record](records/phase-15/archive-expansion.md#152e1f--delivery-and-cleanup)
and [host evidence](records/phase-15/archive-expansion.json) cover the quick
tier, installed consumers, allocation and I/O failure, cancellation and
repair. macOS arm64 remains experimental.

- [x] 15.2E.1F.1 Register bounded suites in the [test inventory](../tests/test_inventory.json).
  Map each supported host, format and input combination to a positive
  fixture, rejection case, recovery check and expected resource counts.
- [x] 15.2E.1F.2 Verify extracted distributions sequentially on Windows x64,
  WSL Linux x64 and experimental macOS arm64. Run the quick tier, relevant
  archive and author suites, distribution checks and architecture checks.
  Keep package locking and the single Windows guard. Stop on an alarm.
- [x] 15.2E.1F.3 Create projects with `meo create cli <name>` and relocate
  them. Run `check` and LSP without Clang or author tools. Exercise
  offline builds, `meo run`, debug symbols and exported libraries with
  independent C clients.
- [x] 15.2E.1F.4 Compare providers, lazy extraction, review pins, arithmetic,
  diagnostics and artifact hashes with the ordinary controls. Replace
  captured inputs, reject stale dependencies and demonstrate repair.
- [x] 15.2E.1F.5 Audit success, rejection, partial initialization, exception,
  cancellation, shutdown and repeated invocation. Inject faults at each
  acquisition and transfer. Check exactly one release per acquisition
  and allocation-free mandatory cleanup.
- [x] 15.2E.1F.6 Collect sanitizer and allocation results. Count live
  buffers, mappings, handles, children, temporary files and outstanding
  operations independently. Compare peak memory, disk usage, conversion
  and link time with the [baseline](#152e1a--share-archive-handling-across-targets).
- [x] 15.2E.1F.7 Publish the host evidence, reproduction commands and
  rollback instructions. Separate passed, failed, skipped and unsupported
  cases. Update the [package guide](language/native-packages.md),
  [platform matrix](architecture/platform-support.md#current-platform-matrix)
  and [status](guides/status.md) for verified combinations only.

**Exit.** Every supported combination has a native consumer result,
unchanged prior products after failure, successful repair, zero live
tracked allocations and no outstanding native resources. Missing cleanup
evidence blocks completion. Carry the verified Mac cases into
[15.2I](#152i--review-macos-release-readiness).

### 15.2F — Wrap Objective-C behind a C interface

**6 of 6 complete.** The [badge package](language/native-packages.md#objective-c-behind-a-c-interface)
wraps a Foundation implementation in a C dylib. The [three-host record](records/phase-15/objc-adapter.md)
and [test evidence](records/phase-15/objc-adapter.json) cover independent C
and Meo consumers, failed registration, exceptions, thread enforcement,
cancellation and rollback. All 19 tracked runtime allocation sites were
exercised per provider with zero live tracked bytes after teardown.
The clean Mac package ran offline without author sources or test hooks.

- [x] 15.2F.1 Build a small Objective-C adapter on the author's Mac.
  Export a C header and dylib with create, copy, query and close operations.
  Keep Apple declarations, selectors, blocks and framework dependencies
  private to the adapter. Review each ownership and error contract.
- [x] 15.2F.2 Package the header and dylib through existing
  [native settings](language/native-packages.md#objective-c-behind-a-c-interface).
  Validate the exported C names, install name and deployment dependencies.
  Exercise private `extern "C"` calls behind a public Meo wrapper.
- [x] 15.2F.3 Prepare one [NativeResource](language/syntax.md#native-resource-ownership)
  owner per acquired handle. Define the matching retain and release,
  synchronous borrows and view invalidation. Copy data before a pool drains
  or a borrow expires. Keep managed pointers out of native storage.
- [x] 15.2F.4 Check the required thread before acquisition, use and teardown.
  Scope autorelease pools, detach delegates and observers, break block
  capture cycles and finish outstanding native access before final release.
  Prove cleanup can run on the owning thread without posting another task.
- [x] 15.2F.5 Map recoverable native errors to explicit C results. Prevent
  exception unwinding across the ABI. Test null returns, failed registration,
  partial construction, cancellation, duplicate close and a late event.
  Count owners, registrations and native deallocations independently.
- [x] 15.2F.6 Run an independent C client and a created Meo project from
  an extracted installation. Compare output and teardown with a portable
  C control. Test missing and incompatible dylibs and offline relocation.

**Exit.** A consumer can use the packaged Objective-C implementation with
no Objective-C source compilation. All observed objects and registrations
return to baseline, including after failed initialization.

### 15.2F.A — Establish the Objective-C runtime and ABI baseline

**6 of 6 complete.** The [three-host baseline](records/phase-15/objc-baseline.md)
and [measurement evidence](records/phase-15/objc-baseline.json) cover the
original C and Meo badge consumers, 20 Apple Clang call sites, 14 runtime
encodings, cleanup, rejection and performance. The [selector matrix](../tests/fixtures/objc152fa/selectors.tsv)
freezes 24 cases including 11 ordinary operations. Six qualify for the
typed runtime trial. The remaining cases require generated adapters,
manual review or rejection. No new binding is enabled.

**Scope for 15.2F.A through 15.2F.I.** A package author selects
Objective-C declarations, reviews their contracts and generates bindings.
A Meo caller uses ordinary methods through the package. Require zero
handwritten C or Objective-C per operation in the agreed ordinary set.
Report direct runtime calls, generated native adapters, reusable support
code and manual exceptions separately. A generated adapter still counts
as an adapter. Keep the public Meo API under the package author's control.

Apply the [Phase 15 acceptance rules](#phase-15-acceptance-rules) and
[three-host requirements](#scope-and-verification-for-152c-through-152i)
to every step. Start with experimental macOS arm64. Use portable controls
on Windows x64 and WSL Linux x64 and verify that their installations need
no Apple tools. Any missing lifetime evidence blocks the affected binding
and milestone. Keep experimental paths private until their ownership and
thread checks pass.

- [x] 15.2F.A.1 Reproduce the [badge baseline](records/phase-15/objc-adapter.md)
  with the [C client and Meo project](../tests/harness/native_objc_project_tests.py).
  Record compiler, SDK, runtime, deployment target, exports, behavior,
  resource counts and the size of the handwritten adapter.
- [x] 15.2F.A.2 Freeze a selector list and expected results before generating
  anything. Include class and instance calls, arguments, properties, nullable
  results, object creation, copying and release. Name the ordinary subset
  and the separate delegate, block and framework trials.
- [x] 15.2F.A.3 Compile small Objective-C reference calls with target Clang.
  Record selector spelling, receiver, argument and return conventions,
  integer and `BOOL` widths, floating-point values, pointer qualification
  and aggregate layouts. Identify unavailable and unsupported forms.
- [x] 15.2F.A.4 Compare the reference calls with Meo's [native ownership rules](language/native-packages.md#ownership-and-failure-rules).
  Record nullability, ownership of each result, consumed inputs, pool
  scope, error channels, required thread and final native access.
- [x] 15.2F.A.5 Assign each selector a typed runtime call, a generated
  Objective-C adapter, a reviewed manual adapter or rejection. Require a
  reason and source location. Route unresolved ABI or lifetime questions
  to review before enabling a binding.
- [x] 15.2F.A.6 Save positive and negative fixtures, independent expected
  values and reproduction commands. Measure cold and repeated calls,
  compilation, linking, binary size and peak memory on the controls.
  Set sample counts and comparison budgets, including generation cost,
  before implementing the new paths.

**Exit.** Publish the selector matrix and reference results. Every planned
call has a test, an ownership contract and an explicit implementation route
or a recorded blocker. Keep the original badge independently runnable.

### 15.2F.B — Implement typed Objective-C runtime calls

**6 of 6 complete.** The [private author library](../scripts/objc/dispatch.m)
dispatches six reviewed scalar or void signatures on experimental macOS
arm64. The [three-host record](records/phase-15/objc-dispatch.md) and
[test evidence](records/phase-15/objc-dispatch.json) compare the independent
reference, C client and offline Meo project. Windows and WSL ran portable
C controls. Both guarded cases return only values. All ten managed
allocation failure sites ended with zero live tracked bytes and balanced
native resources. Escaping objects remain disabled.

- [x] 15.2F.B.1 Build a small, reusable package library for class lookup,
  selector registration and availability checks. Use the existing
  [native settings](language/native-packages.md#objective-c-behind-a-c-interface)
  and a private C interface. Do not embed framework or badge names in it.
- [x] 15.2F.B.2 Implement one verified receiver and signature at a time.
  Start with scalar queries on a native-owned fixture. Match the target
  calling convention exactly. Reject untyped variadic dispatch, guessed
  return layouts and mismatched method signatures before invocation.
- [x] 15.2F.B.3 Exercise class and instance methods, zero and multiple
  arguments, properties, null receivers and absent selectors. Preserve
  valid zero, false and null results separately from lookup failures.
- [x] 15.2F.B.4 Keep exception containment on the native side of every
  potentially throwing call. Translate recoverable failures into explicit
  statuses. Stage outputs and publish them only on documented success.
  Use generated native code when a direct call cannot meet this rule.
- [x] 15.2F.B.5 Keep lookup state within its documented lifetime. Separate
  runtime-owned identities from package-owned entries. Test a failed
  lookup, allocation failure, retry, repeated initialization and shutdown
  without retaining managed pointers or invocation state.
- [x] 15.2F.B.6 Compare each enabled call with the Clang reference, an
  independent C caller and a created Meo project. Check release and debug
  results, rejection before dispatch and the absence of stray imports.

**Exit.** Demonstrate a typed runtime call with no method-specific
handwritten adapter. Record which calls need generated exception or ABI
handling. Keep escaping object results disabled until 15.2F.D.

### 15.2F.C — Generate Meo bindings from Objective-C headers

**6 of 6 complete.** The [author workflow](language/native-packages.md#generate-reviewed-objective-c-bindings)
inspects Objective-C headers, requires explicit decisions and publishes a
validated package with a source map. The [three-host record](records/phase-15/objc-bindings.md)
and [test evidence](records/phase-15/objc-bindings.json) cover six generated
bindings, ten exclusions, stable regeneration after relocation, rollback
and offline release and debug consumers. The Mac ran generated Objective-C.
Windows and WSL ran portable C controls. All seven managed failure sites
finished with zero live tracked bytes and balanced native resources.

- [x] 15.2F.C.1 Extend the [author inspection workflow](../scripts/native_review.py)
  with a separately selected Objective-C input mode. Pin the header set,
  include order, macros, SDK, target, deployment minimum and Clang version.
  Keep the existing C workflow usable without Apple tools.
- [x] 15.2F.C.2 Collect interfaces, categories, superclass and protocol
  relationships, properties, selectors, types, availability and ownership
  attributes with source spans. Preserve unresolved declarations for review.
- [x] 15.2F.C.3 Define a deterministic mapping from class, receiver kind
  and complete selector to Meo names and native symbols. Test duplicate
  names, keyword collisions, overloaded spellings and conflicting headers.
  Require explicit choices where names would be ambiguous.
- [x] 15.2F.C.4 Store author decisions separately from `meo.toml`. Show
  the expanded per-parameter and result contracts, including adapter
  selection. Block missing reviews, changed ownership annotations and
  stale target or header fingerprints.
- [x] 15.2F.C.5 Emit private `extern "C"` declarations, typed call sites,
  required native source and a mapping back to the original declarations.
  Compile generated Objective-C on the author's Mac. Preserve handwritten
  Meo files and publish a validated set of outputs atomically.
- [x] 15.2F.C.6 Regenerate twice from relocated trees. Compare stable
  sources and inventories. Test cancellation, invalid headers, compiler
  failure and partial writes. Preserve the previous binding, close streams,
  reap children and remove incomplete output before retrying.

**Exit.** A clean consumer runs the approved scalar subset offline without
a generator or Objective-C compiler. Every requested declaration appears
once in the report, including exclusions. `check` and LSP remain read-only.

### 15.2F.D — Manage retains, releases and autorelease pools

**7 of 7 complete.** [Author-reviewed ownership](language/native-packages.md#review-objective-c-object-ownership)
uses typed `NativeResource` handles, explicit retains and transfers,
independent copies and bounded byte snapshots. The
[three-host record](records/phase-15/objc-ownership.md) and
[measured results](records/phase-15/objc-ownership.json) cover 27 native
failure checkpoints and 17 managed allocation failures per host.
Windows and WSL used portable C controls. Experimental macOS arm64 ran
generated Objective-C with the actual runtime. All measured paths ended
with zero live tracked bytes and no outstanding fixture resources.
Classes must meet the reviewed main-thread and nonthrowing release
contract. No language, compiler, runtime or manifest change was required.

- [x] 15.2F.D.1 Classify owned, borrowed, autoreleased and nullable results,
  consumed parameters and initializer behavior using the reviewed headers.
  Check method families and explicit attributes together. Reject conflicts
  and unknown lifetime or release contracts.
- [x] 15.2F.D.2 Map each transferred native ownership obligation to one
  [NativeResource](language/syntax.md#native-resource-ownership) and one
  matching release. Prepare the owner before acquisition. Cover a null
  result, a failed initializer and an initializer returning another object.
- [x] 15.2F.D.3 Expose retain, independent copy and [explicit transfer](language/syntax.md#explicit-resource-transfers)
  as distinct operations. Test alias identity, independent mutation and
  consuming calls on success and failure. Never copy a resource implicitly
  or turn a weak reference into an owner.
- [x] 15.2F.D.4 Bound autorelease pools around native work, including
  failure paths. Copy borrowed bytes or strings before invalidation.
  Require a reviewed, visible acquisition for any object escaping the
  pool. Test empty data, embedded NUL, overflow and a nested pool drain.
- [x] 15.2F.D.5 Enforce [resource dependencies](language/syntax.md#resource-dependencies)
  and test view lifetime. Live views move with the transferred resource.
  Views of a closed or replaced destination expire. Test parent close,
  address reuse and repeated close. Break native strong cycles explicitly.
- [x] 15.2F.D.6 Inject allocation failure at every acquisition and
  ownership handoff. Unwind in reverse dependency order on return, throw,
  cancellation and fatal exit. Preserve [release failure priority](language/ownership.md#release-and-failure-priority)
  and never retry a consumed handle.
- [x] 15.2F.D.7 Compare generated bindings against the original create,
  copy, query and close control. Count bridge retains and releases,
  live owners, pools, buffers and fixture deallocations independently.
  Distinguish shared object lifetime from an individual owner's release.

**Exit.** Every acquired ownership obligation is discharged exactly once.
No borrow survives its valid scope. Tracked allocations and outstanding
native resources return to baseline on every tested exit.

### 15.2F.E — Bind inheritance, protocols and delegates

**6 of 6 complete.** [Reviewed inherited calls and delegates](language/native-packages.md#bind-an-inherited-method-or-native-delegate)
reuse each subclass's existing typed owner. The [verification record](records/phase-15/objc-delegates.md)
and [three-host reports](records/phase-15/objc-delegates.json) cover
weak and retained registrations, missing methods, failed replacement,
callbacks during detach and late calls after slot reuse. Experimental
macOS arm64 ran the Objective-C reference and generated bindings.
Windows x64 and WSL Linux x64 ran C controls. All eight managed
allocation failure sites per host finished with zero live tracked bytes.
No delegate, registration or pending reference survived teardown.
Delivery and immediate replies stay native and synchronous.

- [x] 15.2F.E.1 Create a small native hierarchy with a subclass override,
  an inherited property, a protocol with required and optional methods
  and a delegate that can be replaced. Record native dispatch results.
- [x] 15.2F.E.2 Generate typed receiver checks and inherited method access.
  Verify dynamic dispatch, superclass lookup, incompatible overrides and
  safe rejection of invalid receiver types. Reuse the existing owner.
- [x] 15.2F.E.3 Validate protocol conformance and optional selector
  availability. Reject a missing required method before registration.
  Test an absent optional method without invoking it.
- [x] 15.2F.E.4 Generate a package-private native delegate for reviewed
  signatures. Record who owns it, whether the provider retains it and
  when callbacks can begin. Keep immediate replies in native code.
- [x] 15.2F.E.5 Test weak and retained delegate relationships. Prepare
  replacement before publishing it, detach the previous registration,
  revoke its identity and prevent cycles. Do not expose raw pointers as
  stable object identities.
- [x] 15.2F.E.6 Fail construction and attachment independently. Exercise
  delegate replacement, owner destruction, callbacks during detach and
  late events after identity reuse. Compare active delegates, observers
  and deallocations with the native control.

**Exit.** Inherited and optional calls match the reference. No stale
delegate reaches a replacement owner. No registration or retention cycle
survives teardown. This delegate contract keeps delivery native.

### 15.2F.F — Bridge blocks and callbacks

**7 of 7 complete.** [Reviewed blocks](language/native-packages.md#bridge-a-reviewed-block)
support fixed native replies and one-shot or repeated integer posts.
The [block record](records/phase-15/objc-blocks.md) covers four-slot
ordering, failed starts, early close, copy failure and deferred final use.
All 62 managed failure sites per host ended with zero live tracked bytes.

- [x] 15.2F.F.1 Classify each block by signature, escape behavior,
  invocation count, thread, cancellation and reply deadline. Require an
  explicit last-use guarantee for an escaping block. Reject unknown cases.
- [x] 15.2F.F.2 Generate fixed-signature native blocks for a synchronous
  operation, a one-shot completion and a repeated notification. Use
  package-owned storage for escaping captures. Never capture a Meo
  pointer, a scoped native borrow or a stack address beyond its lifetime.
- [x] 15.2F.F.3 Balance each block copy and release. Account for provider
  copies separately. Break owner-to-block cycles on completion, failed
  registration, replacement and cancellation. Test a block that never runs.
- [x] 15.2F.F.4 Use native polling or the executable-only [integer notification contract](language/syntax.md#retained-native-callbacks).
  Copy only reviewed values. Test all four pending slots, full and closed
  results, ordering, and delivery by the owning task. Never spin or
  overwrite a pending notification.
- [x] 15.2F.F.5 Exercise a post during startup. A failed start must return
  with no remaining native access and no later stop or acknowledgement.
  On success, revoke delivery before nonblocking stop. Call `done` exactly
  once after the final post returns and future posts are impossible.
- [x] 15.2F.F.6 Keep [immediate replies](language/native-packages.md#native-notifications-and-immediate-replies)
  native. Reject unsupported payloads, reentry and signatures requiring
  synchronous Meo execution. Send concrete unmet cases to
  [15.10](#1510--decide-whether-synchronous-callbacks-are-needed).
- [x] 15.2F.F.7 Inject a throwing handler, a failed block copy, late and
  duplicate completions, close during delivery and cancellation with a
  full queue. Reconcile live captures, blocks, context charges and pending
  operations after shutdown.

**Exit.** Only approved copied notifications reach Meo. No foreign
thread directly enters managed code. No exceptions cross the native
boundary and no post touches a context after final acknowledgement.

### 15.2F.G — Enforce thread affinity and cancellation

**6 of 6 complete.** [Thread and shutdown checks](records/phase-15/objc-affinity.md)
cover entry-thread acquisition and transfer, a foreign worker, an isolate,
reentry and cancellation before, during and after native use. Provider
release and final callback acknowledgement are separately accounted for.

- [x] 15.2F.G.1 Record the required thread for each acquire, use, callback,
  detach and release. Verify the [entry thread and isolate worker rules](architecture/runtime.md#pinned-isolate-workers)
  against the actual native thread. Reject unsupported combinations.
- [x] 15.2F.G.2 Check affinity before acquisition and before committing
  a consuming operation. Prevent an owner from escaping to a context
  that cannot run its mandatory release. Test calls from a worker, a
  different isolate and a reentrant native delivery.
- [x] 15.2F.G.3 Define the order of admission, cancellation, final access
  and release for each asynchronous operation. Use native-owned storage
  through [completion or disarm](language/native-results.md#36-async-completion).
  Never extend an ordinary synchronous borrow across suspension.
- [x] 15.2F.G.4 Use deterministic barriers to cancel before submission,
  during native access, after completion and during dispatch. Include a
  delayed acknowledgement. Suppress revoked delivery while preserving
  storage until the last native access ends.
- [x] 15.2F.G.5 Test explicit close, automatic cleanup, failure, fatal
  unwind and process shutdown. Require a valid release path on the owner
  thread without allocation, queue space, a new task or a scheduler
  deadlock. Exclude a provider if this cannot be guaranteed.
- [x] 15.2F.G.6 Verify failure priority, no double close and balanced
  resource counts after repeated open, cancel, close and reopen. Confirm
  no observer, worker, callback context or native operation survives.

**Exit.** Every supported operation has a tested last-use point and
thread-correct release. A wrong-thread rejection cannot consume an owner
or leave a closed Meo wrapper hiding a live native handle.

### 15.2F.H — Exercise Foundation, AppKit and Metal

**6 of 6 complete.** [Framework evidence](records/phase-15/objc-frameworks.md)
covers Foundation, offscreen AppKit and a real Apple M4 Metal copy and
cancellation. Windows x64 and WSL Linux x64 ran portable C controls.
The Mac stayed locked. Visible interaction remains in 15.2H.

- [x] 15.2F.H.1 Select a small public API set per framework and pin its SDK
  and deployment requirements. Use the same inputs in independent native
  programs and generated Meo packages. Record each call's route from 15.2F.A.
- [x] 15.2F.H.2 Exercise Foundation string and data creation, checked byte
  lengths, Unicode, empty input, independent copies, nullable results and
  pool drainage. Compare bytes and errors with the reference.
- [x] 15.2F.H.3 Exercise AppKit on the main thread with an offscreen
  control, a property change and a delegate or action. Check event order,
  detachment and destruction. Reserve visible interaction for
  [15.2H](#152h--verify-an-interactive-desktop-window).
- [x] 15.2F.H.4 Exercise Metal device discovery, a small buffer, a bounded
  copy and completion. Compare exact bytes with a CPU control. Keep the
  buffers alive through final GPU access, including cancellation. Record
  device absence separately and leave the hardware test open if unrun.
- [x] 15.2F.H.5 Remove author tools and sources from the consumer tree.
  Run relocated, locked, offline release and debug projects. Test missing
  frameworks or selectors, incompatible providers, failed initialization,
  unchanged prior outputs and repair.
- [x] 15.2F.H.6 Run portable controls on Windows and WSL with Apple inputs
  excluded. Publish results by framework, host, SDK, actual hardware and
  display state. Count generated, reusable and handwritten code separately.

**Exit.** Real Foundation, AppKit and Metal runs match their controls on
the tested Mac. Every agreed ordinary operation works without per-call
handwritten native code. No simulation substitutes for a required device
or focused desktop result.

### 15.2F.I — Verify performance, cleanup and distribution

**7 of 7 complete.** [Results and rollback](records/phase-15/objc-verification.md)
and [raw measurements](records/phase-15/objc-verification.json) cover
all eleven frozen operations with zero handwritten per-selector Apple
wrappers. Extracted Windows x64, WSL Linux x64 and Mac arm64 installs
passed the quick tier, adapter, generated consumers and cleanup checks.
The separate macOS release review follows in 15.2I.

**Limitations carried into 15.2I**

- The generated Mac getter measured 71.53 ns per call at `-O2`,
  compared with 2.33 ns for direct Objective-C. It stayed below the
  100 ns additional-cost trigger. Revisit lookup and validation costs
  before recommending this path for hot loops.
- The ordinary operations have generated bindings. Multi-step AppKit
  and Metal work still needs package-owned native code. Blocks accept
  reviewed integer events and fixed native replies only.
- The Mac tests use actual Apple frameworks. Windows and WSL run
  portable controls. External framework allocations are not visible
  to the Meo ledger. Windows used counters and the Mac used ASan
  and UBSan with LeakSanitizer disabled.
- Offscreen tests do not establish a focused desktop result. macOS
  arm64 remains experimental until release review enables promotion.

- [x] 15.2F.I.1 Register bounded suites in the [test inventory](../tests/test_inventory.json).
  Map each selector and lifetime case to positive, rejection, recovery
  and cleanup checks. Keep hardware, interactive and stress tiers distinct.
- [x] 15.2F.I.2 Compare generated calls against the frozen native and
  handwritten controls under the same build settings. Report cold lookup,
  repeated dispatch, conversions, copies, allocation counts, peak memory,
  generation, compile and link time, package size and executable size.
- [x] 15.2F.I.3 Investigate regressions against the predeclared budgets.
  Repeat with matched inputs and retain raw samples. Verify overflow
  checks, floating-point behavior, ownership and diagnostics after each
  optimization. Do not bypass validation to meet a timing target.
- [x] 15.2F.I.4 Run the allocation ledger and applicable sanitizers.
  Inject failures through author generation, publication and native use.
  Count handles, native objects, buffers, block copies, registrations,
  worker exits, pending operations, files and child processes separately.
  Record any unobservable framework internals.
- [x] 15.2F.I.5 Inspect exported symbols, dynamic dependencies, install
  names, deployment targets and package contents. Exclude test hooks,
  private SDK paths and author tools. Verify that generation failures
  preserve the last working header, bindings and library together.
- [x] 15.2F.I.6 Test extracted distributions sequentially on the three
  hosts. Run the quick tier, architecture and distribution checks, the
  [original adapter](#152f--wrap-objective-c-behind-a-c-interface) and
  generated consumers. Confirm read-only analysis, offline relocation,
  rollback and clean retry without an Objective-C compiler on the consumer.
- [x] 15.2F.I.7 Publish commands, versions, hashes, coverage, limitations,
  resource evidence and rollback instructions. Separate passed, failed,
  skipped and unsupported cases. Update the package guide, status and
  platform matrix only for verified combinations.

**Exit.** Require the ordinary selector target, documented performance
results, zero live tracked allocations and no outstanding native resources
on every supported exit. Carry the evidence into
[15.2I](#152i--review-macos-release-readiness). Keep macOS experimental.
Continue with [15.2G](#152g--expose-swift-providers-through-c).

### 15.2G — Expose Swift providers through C

**6 of 6 complete.** The [Swift adapter](language/native-packages.md#swift-through-a-c-provider)
exposes four C symbols with a typed Meo owner, a checked transfer and
a caller-owned UTF-8 result. The Mac used Apple Swift 6.4.2. Windows
and WSL used C controls. [Verification](records/phase-15/release-review.md)
covers failed publication, stale views, cancellation, deinitialization
and locked offline projects.

- [x] 15.2G.1 Select a supported author toolchain and document how it
  produces an explicit C export surface. Build a small Swift provider
  with an opaque owner, a fallible operation and a caller-owned buffer.
  Record generated headers, symbols and tool versions.
- [x] 15.2G.2 Check the header with an independent C client. Verify widths,
  nullability, size and capacity, UTF-8 lengths and failure results.
  Exclude Swift-native layouts, mangled entry points, closures and async
  operations from the public boundary.
- [x] 15.2G.3 Pair each retained object with one matching native release
  and a Meo resource owner. Check borrow expiry, copied results, failed
  transfers, reference cycles and final deinitialization. Translate Swift
  errors before returning to C and preserve outputs on failure.
- [x] 15.2G.4 Inventory runtime libraries, deployment minimum, install names
  and loader paths. Test on a clean Mac with the stated prerequisites.
  Report missing dependencies precisely and document what authors ship.
- [x] 15.2G.5 Publish a reviewed header and dylib. Run the same C client
  and Meo package offline in release and debug without a consumer Swift
  compiler. Verify that other hosts exclude Apple-specific providers.
- [x] 15.2G.6 Inject failures before and after acquisition, during copying
  and at cancellation. Exercise stale views, repeated close and shutdown.
  Check retain, release and deinitialization counts against the expected
  lifetime. Verify that a failed update preserves the working package.

**Exit.** State the tested Swift, runtime and macOS versions. Require a
working consumer with balanced ownership and a verified deployment path.
Direct Swift ABI calls remain outside the C interface.

### 15.2H — Verify an interactive desktop window

**5 of 6 complete.** The [window provider](language/native-packages.md#window-provider-lifecycle)
passed the software controls and offscreen AppKit tests. The
[verification record](records/phase-15/release-review.md) distinguishes
injected events from live interaction. The test Mac remained locked,
so the visible, focused release and debug run is outstanding.

- [x] 15.2H.1 Extend the [offscreen widget](../tests/harness/native_framework_project_tests.py)
  with a package-owned window backend using the [verified AppKit bindings](#152fh--exercise-foundation-appkit-and-metal).
  Keep the [handwritten adapter](#152f--wrap-objective-c-behind-a-c-interface)
  as an independent control for ownership and event behavior.
  Define open, draw, poll and close operations. Share the public Meo
  interface and deterministic event sequence with the offscreen control.
- [x] 15.2H.2 Verify the [entry thread](architecture/runtime.md#pinned-isolate-workers)
  is the required UI thread before opening a window. Bound each event
  pump turn, reject reentry and wrong-thread access, and keep immediate
  replies native. Dispatch copied events only after returning to Meo.
- [x] 15.2H.3 Test ordering, queue overflow, stale window identities and
  close during delivery. Use native polling or the existing executable-only
  [notification contract](language/syntax.md#retained-native-callbacks).
  Keep invalidation and teardown independent of queue space.
- [ ] 15.2H.4 Create and run a desktop project in a focused Mac session.
  Verify visible drawing, click-to-increment, keyboard text input, resize,
  redraw, close and reopen. Record observed state and exit status in
  release and debug. Label injected input separately from live interaction.
- [x] 15.2H.5 Fail initialization after each acquisition. Exercise handler
  failure, cancellation and shutdown during drawing. Stop new events,
  detach observers, finish native buffer access, release resources in
  dependency order and verify that no window, callback or worker survives.
- [x] 15.2H.6 Compare results on Windows x64, WSL Linux x64 and Mac arm64.
  Record software, headless, injected and focused desktop results separately.
  A locked session or absent display leaves the affected UI checks open.

**Exit.** A real Mac window responds and closes cleanly in both build modes.
Publish evidence separately from the [Nuklear](#158--verify-an-immediate-mode-package)
and [LVGL](#159--verify-a-persistent-object-tree) package trials.

### 15.2I — Review macOS release readiness

**6 of 6 review steps complete.** [Decision and reproduction](records/phase-15/release-review.md)
and [three-host evidence](records/phase-15/release-review.json) record
the extracted distribution checks and the previous archive hashes.
The support decision is to retain experimental status. Missing focused
desktop evidence blocks promotion.

- [x] 15.2I.1 Define the candidate support matrix by Mac architecture, OS,
  SDK, Clang, deployment target and bundled or external toolchain. List
  required checks, tested input forms and exclusions before evaluating
  results. Keep iOS and other architectures separate.
- [x] 15.2I.2 Test extracted distributions in clean relocated directories.
  Run offline project creation, `check`, LSP, build, run, test, debugging
  and exported-library consumption. Record host debugger prerequisites,
  package size and any tool found outside the installation.
- [x] 15.2I.3 Repeat the SDK, archive, converted bitcode, adapter, window
  and [generated Objective-C package](#152fi--verify-performance-cleanup-and-distribution)
  fixtures for each applicable configuration. Include incompatible inputs,
  missing runtime libraries, cancellation, rollback and successful repair.
  Keep portable controls in the sequential three-host matrix.
- [x] 15.2I.4 Collect sanitizer results and per-resource counts for compiler
  reuse, failed builds, project close and application shutdown. Compare
  staged files, descriptors, child processes, foreign objects and UI
  registrations with their initial counts. Investigate any discrepancy.
- [x] 15.2I.5 Register bounded regression commands in the
  [test inventory](../tests/test_inventory.json). Publish toolchain hashes,
  reproduction steps, timings, pass, failure, skip and unsupported results,
  and the last verified distribution for rollback.
- [x] 15.2I.6 Review the evidence against the declared matrix. Update
  [status](guides/status.md), [platform support](architecture/platform-support.md#current-platform-matrix),
  [installation](guides/installation.md) and package guidance together.
  Keep unverified configurations experimental and name each remaining gap.

**Exit.** Record an explicit support decision for each tested configuration.
Any missing required desktop or cleanup evidence blocks promotion.
[15.3](#153--discover-the-configured-c-api) covers C discovery. The final generated-package
workflow is recorded in [15.11](#1511--verify-the-published-workflow).

### 15.3 — Discover the configured C API

**4 of 4 complete.** The [offline inspector](language/native-packages.md#offline-package-review-and-delivery)
now reports active public declarations and explains requested exclusions.
The [created-project test](../tests/harness/native_configured_tests.py)
covers include selection, target ABI, rejection and rollback. Windows x64,
WSL Linux x64 and experimental macOS arm64 matched all 31 original and
16 additional signatures in the [three-host comparison](records/phase-15/configured-headers.md).
Of the 47 workflow functions, four LVGL functions meet the scalar filter.
The other 43 require further review. The complete public headers yielded
61 scalar candidates for LVGL and zero for Nuklear. No vendor GUI ran.
Ownership decisions are covered in [15.4](#154--review-ownership-and-lifetimes).

- [x] 15.3.1 Extend [header inspection](../scripts/native_discovery.py)
  to traverse approved public include roots using target flags, include order
  and defines. Track private and system dependencies without exporting them.
- [x] 15.3.2 Preserve source spans, macro origins and documentation. Separate
  Clang `FullComment` nodes from parameters. Merge compatible redeclarations
  and diagnose conflicts and unknown ABI attributes.
- [x] 15.3.3 Record typedef chains, tags, enum representation, integer rank,
  constness, pointer depth, array bounds, calling conventions, callback
  signatures and record layouts. Evaluate constants with target Clang.
- [x] 15.3.4 Test conditional declarations, colliding include guards, changed
  packing, aliases and unsupported constructs. Report exact reasons for
  exclusions and compare all selected declarations with 15.1.

**Exit.** Every requested symbol has a source location and classification
or a precise explanation of why the chosen configuration excludes it.

### 15.4 — Review ownership and lifetimes

**4 of 4 complete.** [Schema 1](guides/native-review.md) records a call,
result and ordered parameter decisions or an explicit exclusion for each
selection. The [reviewer](../scripts/native_contracts.py) validates the
expanded promises. [Upgrade checks](../scripts/native_author.py) identify
affected contracts and reject stale generation before publication.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
[created-project tests](../tests/harness/native_author_tests.py) and
the pinned LVGL header comparison. The [verification record](records/phase-15/author-review.md)
separates the executable lifetime control from the vendor declaration checks.
Reinspect old five-answer reviews before regenerating. The original scalar fragment
command remains available alongside
[package generation](#155--generate-meo-bindings-and-c-adapters).

- [x] 15.4.1 Extend the [offline author review](language/native-packages.md#offline-package-review-and-delivery)
  with versioned decisions per function, result and parameter. Allow shared
  rules with visible exceptions and show the expanded result before generation.
- [x] 15.4.2 Describe direction, nullability, units, capacity, copy or retention,
  owner, parent, release, transfer conditions, error results, blocking,
  thread restrictions and callback lifetime. Reject unknown or conflicting
  requirements for a requested binding.
- [x] 15.4.3 Test identical signatures with different lifetimes. For example,
  [LVGL's label setters](https://github.com/lvgl/lvgl/blob/v9.6.1/include/lvgl/widgets/lv_label.h#L85-L132)
  copy or retain text. Permit a temporary string only for the copying case.
  Require explicit stable storage or exclude the retaining case.
- [x] 15.4.4 Tie each review to its provider version, headers, target,
  configuration and tool versions. Show affected contracts on upgrade and
  block stale generation. Keep author metadata separate from `meo.toml`.

**Exit.** The tool explains each unsafe promise and refuses to infer
ownership or retention from a pointer type alone.

### 15.5 — Generate Meo bindings and C adapters

**4 of 4 complete.** [Package generation](guides/native-review.md#generate-a-package)
writes private Meo declarations and narrow C units for reviewed calls.
The [binding planner](../scripts/native_bindings.py) maps each selection
to its source and review decision. The [publisher](../scripts/native_package.py)
builds a validation consumer with references to every generated symbol
before switching the release pointer.

The [clean project](../tests/harness/native_generation_tests.py) ran on
Windows x64, WSL Linux x64 and experimental macOS arm64. SQLite returned
`42` with nine direct bindings and one generated adapter. A failed prepare
left no statement. Each owner released its handle once, even with repeated
close calls. SQLite reported zero live bytes after shutdown. Both generated
Linux consumers passed LeakSanitizer. See the
[comparison record](records/phase-15/generated-packages.md).
The author owns the public wrapper. Generated owner and buffer paths
are covered in [15.6](#156--manage-native-resources-and-buffers).

- [x] 15.5.1 Generate private `extern "C"` declarations for supported
  signatures. Reuse [explicit C names](language/syntax.md#explicit-c-binding-names),
  checked conversions and the existing ownership checks. Keep the public
  Meo API in author-maintained files.
- [x] 15.5.2 Generate a narrow header and [independent C units](language/native-packages.md#independent-c-units-and-embedded-providers)
  for reviewed inline calls, fixed-arity macros, output slots and tagged
  unions. Check evaluation count, tag, size, alignment and field offsets.
  Leave arbitrary variadics and unresolved pointer graphs unsupported.
- [x] 15.5.3 Give every requested declaration one outcome — direct binding,
  generated adapter, explicit manual adapter or rejection. Map diagnostics
  back to the declaration and review decision. Keep generated files separate
  from author code and publish a complete validated set atomically.
- [x] 15.5.4 Generate the [SQLite control](../tests/harness/native_real_packages.py)
  with both GUI libraries absent. Exercise open, prepare, step, read,
  finalize, failed prepare and close. Compare `42`, release counts and
  shutdown memory with [14.6](#146--separate-queued-notifications-from-immediate-c-replies).

**Exit.** A clean consumer uses the generated SQLite binding without
handwritten C for the selected scalar query. Failed regeneration preserves
the last working binding and all author-maintained files.

### 15.6 — Manage native resources and buffers

**4 of 4 complete.** [Offline generation](guides/native-review.md#generate-resource-owners)
now emits private resource groups, typed transfers and checked byte
transforms. The [native support template](../scripts/native_support.h.in)
provides session-scoped child keys and a retained copy store. Package
authors supply the native deletion, installation and detach hooks.
Retained access is synchronous. Asynchronous retention remains deferred.

The [clean consumer](../tests/harness/native_resources_tests.py) passed
release and debug on Windows x64, WSL Linux x64 and experimental macOS
arm64. Both failure modes at all 47 runtime allocation sites left zero
live tracked allocations on each host. See the
[verification record](records/phase-15/generated-resources.md).
See also [bounded event delivery](#157--generate-bounded-event-delivery).

- [x] 15.6.1 Generate acquire, borrow, transfer and release paths using
  [NativeResource](language/syntax.md#native-resource-ownership) and
  [field dependencies](language/syntax.md#resource-dependencies) where
  applicable. Unwind partially acquired resources in reverse dependency order.
- [x] 15.6.2 For dynamic parent-owned objects, generate a package-private
  registry. Validate session, type, slot and generation on every lookup.
  Invalidate children during native deletion before reuse, even if delivery
  is disabled. Retire slots on generation exhaustion.
- [x] 15.6.3 Reuse [synchronous buffer borrows](language/syntax.md#synchronous-native-buffer-arguments).
  Check lengths, overflow, alignment, aliasing and writable capacity before
  entry. Validate returned counts before publishing staged outputs.
- [x] 15.6.4 Allocate retained storage within a native owner. Never retain
  an ordinary Meo borrow. Test replacement, failed allocation, cancellation
  and close during access. Defer asynchronous use until final access and
  allocation-free cleanup can both be demonstrated.

**Exit.** Independent fixtures reject stale, cross-owner and wrong-type
handles, preserve outputs on failure and release each native allocation once.

### 15.7 — Generate bounded event delivery

**4 of 4 complete.** [Event generation](guides/native-review.md#generate-bounded-events)
checks a registration, stop and identity validator together. The
[adapter](../scripts/native_events.c.in) copies reviewed C integer fields
into four private snapshots. The existing callback queue receives only
integer tickets. Polling checks readiness without waiting. The adapter
validates the subscription and object before each named Meo handler runs.
Admission is FIFO with observable rejection and no coalescing.

The [consumer and barrier tests](../tests/harness/native_events_tests.py)
passed on Windows x64, WSL Linux x64 and experimental macOS arm64. Each
binding permits one active entry-thread registration. Stop requires a
final provider acknowledgement after the last native post. See the
[verification record](records/phase-15/generated-events.md).
[15.8](#158--verify-an-immediate-mode-package) applies the package tools
to an immediate-mode library.

- [x] 15.7.1 Generate a native registration and callback for reviewed event
  shapes. Copy approved fields into a bounded package queue. Keep managed
  pointers, borrowed event addresses and Meo closures out of native user data.
- [x] 15.7.2 Provide nonblocking polling after the native call returns.
  Revalidate object and subscription identities before dispatch. Preserve
  [callable lifetimes](language/functions-and-closures.md) and the existing
  [four-slot callback contract](language/syntax.md#retained-native-callbacks).
- [x] 15.7.3 Specify queue capacity, ordering, observable overflow and which
  events may be coalesced. Keep invalidation and mandatory cleanup independent
  of queue capacity. Test full queues, unsubscribe and deletion during dispatch.
- [x] 15.7.4 Use the [entry thread](architecture/runtime.md#pinned-isolate-workers)
  for thread-affine providers. Guard against wrong-thread calls, reentry
  and overlapping task turns. Test stop during a post, failed registration,
  late acknowledgement and shutdown with [deterministic barriers](../tests/harness/native_retained_tests.py).

**Exit.** No stale delivery or callback survives teardown. Storage remains
valid through final native access. Immediate provider replies stay in C.

### 15.8 — Verify an immediate-mode package

[Verification record](records/phase-15/nuklear.md) ·
[Package and consumer](../tests/fixtures/nuklear158/api.meo) ·
[Reproduction](guides/native-review.md#exercise-an-immediate-mode-package)

The independent `canvas` package uses 18 selected operations and a
collapse control. Its Meo consumer counts one click and edits `aé`.
The desktop presenters receive the same RGB frame while the Meo owner
is alive. Input is scripted. No physical keyboard or mouse interaction
was tested. All three hosts passed the release, debug, rollback and
cleanup checks with zero final tracked bytes. The record separates
the manual native backend from generated widget calls.

- [x] 15.8.1 Build an independent [Nuklear](https://github.com/Immediate-Mode-UI/Nuklear/tree/v4.13.4)
  package. Select one implementation unit, check consistent feature flags
  and give the context, font, atlas and backing memory explicit owners.
- [x] 15.8.2 Generate the reviewed input, layout, button, edit and draw
  operations. Pair each valid begin with its end, including collapsed
  windows. Consume draw commands before clearing the frame.
- [x] 15.8.3 Drive the counter and text editor with deterministic input.
  Verify UTF-8 capacity, output commands or pixels and a second frame after
  early return, exception or cancellation.
- [x] 15.8.4 Run a desktop window using the same public package API.
  Report backend code, native font callbacks, input filters and any manual
  binding work separately from ordinary widget calls.

**Exit.** A Meo consumer exercises the selected operations without application
C or unsafe calls. Account for every remaining line of package-specific C.

### 15.9 — Verify a persistent object tree

[Verification record](records/phase-15/lvgl.md) ·
[Meo package](../tests/fixtures/lvgl159/api.meo) ·
[Reproduction](guides/native-review.md#exercise-a-persistent-object-tree)

The LVGL v9.6.1 package owns one entry-thread environment and a
synchronous 320 × 240 software display. Its generated keys and click
queue survive recursive replacement without delivering stale clicks.
Windows, WSL Linux and experimental macOS passed desktop presentation,
rollback, cancellation, in-flush shutdown and the independent SQLite
controls. All tracked allocations returned to zero. The native backend
still handles pointer snapshots and callbacks requiring an immediate
answer. Desktop input was scripted.

- [x] 15.9.1 Build an independent [LVGL](https://github.com/lvgl/lvgl/tree/v9.6.1)
  package with one initial environment owner, a bounded event pump, native
  input snapshots and a synchronous software display backend.
- [x] 15.9.2 Create a screen, button and label. Deliver a click, update text,
  delete the parent and recreate the tree. Reject old tokens and queued
  events even when the provider reuses an address.
- [x] 15.9.3 Test recursive deletion with a full queue, handler failure,
  cancelled initialization and shutdown during display work. Signal flush
  completion only after the final buffer access. Verify resource counts.
- [x] 15.9.4 Compare deterministic framebuffer output with desktop behavior.
  Report renderer-specific work and any unsupported callbacks. Repeat the
  generic suite and SQLite control without either GUI dependency.

**Exit.** The application can repeatedly replace the tree within a bounded
test. Child invalidation and shutdown need no library-specific compiler,
runtime, generator or standard-library branch.

### 15.10 — Decide whether synchronous callbacks are needed

[Decision and evidence](records/phase-15/replies.md) ·
[Author guide](guides/native-review.md#choose-where-a-callback-gets-its-answer) ·
[Offline comparison](../tests/harness/native_reply_tests.py)

**Decision.** Keep synchronous C-to-Meo calls deferred. The reviewed
packages need native answers now or application decisions between
calls. No language, ownership, scheduler or ABI change was approved.

- [x] 15.10.1 [Catalogued the callbacks](records/phase-15/replies.md#what-must-finish-before-return)
  and their deadlines. Compared native snapshots and fixed replies with
  Meo-controlled SQLite iteration and the
  [file-only libcurl writer](../tests/harness/native_curl_tests.py).
- [x] 15.10.2 Evaluated the conditional design review. No selected
  workflow required synchronous Meo entry. Recorded the
  [reproducer and safety requirements](records/phase-15/replies.md#what-would-reopen-the-decision)
  for any future [proposal](language/io-and-native.md#synchronous-callback-feasibility).
- [x] 15.10.3 Verified callable parameter and result rejection through
  check, LSP, release, debug and run, including artifact preservation
  and repair. Kept immediate event delivery and managed block replies
  rejected. Documented unsupported operations and native alternatives.

**Exit.** Windows x64, WSL Linux x64 and experimental macOS arm64
passed the quick tier and focused offline checks. Each SQLite probe
balanced five databases and four statements. Normal execution and
all 148 injected failures per host ended with zero tracked Meo and
SQLite bytes. GUI checks were headless.

### 15.11 — Verify the published workflow

**Complete.** The [publication checks](../tests/harness/native_publication_tests.py)
produced nine [sample ZIPs](guides/native-review.md#build-a-published-sample).
Two clean author directories gave identical ZIPs per sample and host.
Windows x64, WSL Linux x64 and experimental macOS arm64 passed sequentially.
The [verification record](records/phase-15/publication.md) compares 15.1
with the [measured results and archive hashes](records/phase-15/publication.json).
Tracked compiler, project, runtime and native ledgers finished at zero.
Desktop tests used scripted input. Focused Mac interaction remains open.

The SQLite scalar package and all three applications need no handwritten
C. Both GUI packages still use C in their operation recipes. LVGL also
needs native tree and input coordination. Keep rendering and deletion
hooks in packages. Evaluate shared argument projection and constructor
generation with an independent provider before generalizing either.

- [x] 15.11.1 Regenerate twice in relocated clean directories and compare
  outputs for the same target and configuration. Change a header, define,
  provider and tool version separately. Verify review invalidation, useful
  diagnostics, interrupted generation and recovery.
- [x] 15.11.2 Ship the reviewed generated files with each sample package.
  Build offline from extracted installations without Python, build hooks,
  network access or an ambient C toolchain on the consumer path. Verify
  provider deployment and version checks.
- [x] 15.11.3 Run Windows x64, WSL Linux x64 and experimental macOS arm64
  sequentially. Exercise check, LSP, release, run, debug execution, test,
  library publication and [frozen C and C++ clients](../tests/harness/native_frozen_clients.py).
  Separate simulated, headless and desktop results. Report skips and
  unsupported paths on each host.
- [x] 15.11.4 Run the quick tier, architecture, documentation, distribution
  and supported sanitizer checks. Publish allocation and resource counts
  on success and failure, including compiler reuse and project close.
  Keep stress, live TCP and the 10.10 rerun outside this work order.
- [x] 15.11.5 Compare with 15.1 by workflow. Count handwritten C including
  one-off templates and snippets, reusable templates, upstream code, backend
  code, generated bytes, review decisions, rejected operations, copies,
  peak memory, clean build time and distribution size. Record remaining
  unsafe obligations and update the package guide, status and roadmap.

**Phase exit.** The independent tests pass without either GUI library.
All three real packages meet their agreed workflows and cleanup gates.
Any missed zero-handwritten-C target remains visible with the affected
operation, reason and follow-up decision.

## Phase 16 — Expanding C interoperability for package authors

**16.1 through 16.8 complete, including 16.4.3b and 16.6A.**
[Workspace delivery](guides/native-review.md#deliver-a-locked-native-workspace)
now covers a locked application and its transitive native packages.
The [installed author command](guides/native-review.md#installed-c-author-workflow)
regenerates and publishes the three pinned C packages without Python.
[Host measurements and remaining limits](records/phase-16/native-bind.md)
cover the handoff. Focused Mac window input remains in 15.2H.4.

Eight milestones build on the [15.11 verification record](records/phase-15/publication.md)
and its [measurements](records/phase-15/publication.json). The goal is to
let an author wrap more of a C library with reviewed declarations and a
Meo API. A consumer should still be able to unzip the package and build
offline. Count C embedded in generator recipes as handwritten package work.

### Phase 16 implementation audit

| Milestone | Compiler and runtime | Package author, provider and delivery |
| --- | --- | --- |
| [16.1 — Event queues](#161--configure-event-queues-and-payloads) | Existing callback and ownership rules. | Generated native queues and copied payloads. |
| [16.2 — Registrations](#162--support-independent-registrations) | Existing dispatch and cleanup rules. | Independent registrations in generated provider code. |
| [16.3 — Call plans](#163--generate-constructors-and-argument-conversions) | Existing Meo declarations and conversions. | Generated C construction, argument conversion and rollback. |
| [16.4 — C types](#164--verify-direct-c-types-and-expand-binding-generation) | Shared local pointee checks, target layout diagnostics and checked inline array fields. | Six direct imports and four checked adapters in the original sample. A separate packet binding exercises 16.4.3b. |
| [16.5 — Asynchronous buffers](#165--retain-native-buffers-across-asynchronous-work) | Shared worker argument checks and existing runtime leases. | Reviewed staging and final access verified against handwritten C. |
| [16.6 — Synchronous callbacks](#166--investigate-and-gate-synchronous-callbacks) | The compiler verifies the handler graph and supplies the call-scoped ticket. Runtime guards contain failures until native cleanup. | SQLite scalar functions require an answer during step. Existing notifications stay queued. |
| [16.6A — Scalar replies](#166a--support-synchronous-scalar-replies) | Typed handler graphs, checked Unicode and exact C callback signatures. | Reviewed input and output types with a direct binding for each pair. |
| [16.7 — Package delivery](#167--generate-and-deliver-complete-native-packages) | Linux final links retain sealed archives for independent C units. No language or ABI change. | Publish a reviewed target graph, runtime providers, assets, notices, ZIP and receipt. |
| [16.8 — Native author tool](#168--ship-a-native-binding-generator) | No language, ABI or compiler change. | The standalone `meo-bind` command generates C packages offline. Consumer builds use the ordinary package driver. |

[16.1](records/phase-16/event-queues.md), [16.2](records/phase-16/registrations.md)
and [16.3](records/phase-16/call-plans.md) reduced package work using the
existing ABI. For example, [a call plan](../scripts/native_calls.py) can
select an array element in C. Direct indexing in handwritten Meo requires
the separate [compiler change](records/phase-16/fixed-fields.md).

Track each result separately, even when one project exercises several layers.

- **Compiler.** Compare the same handwritten `extern "C"` project before and
  after the change, against the original C declaration without a binding
  generator or adapter. Report newly supported calls, corrected checks
  and clearer diagnostics separately. Compare `meo check` and LSP with
  build diagnostics for shared rules.
  Target header layout, linking and execution need their own evidence.
- **Runtime and provider.** Identify who owns each guarantee. Demonstrate
  the lifetime or scheduling change without the generator. Count private
  provider storage and cleanup separately from shared runtime changes.
- **Generator.** Compare a generated direct declaration with its handwritten
  equivalent. Count generated C adapters, manual decisions and exclusions
  separately. A direct declaration that already compiled increases generator
  coverage only.
- **Driver and distribution.** Test a handwritten package through the same
  plan as a generated package. Separate installed author requirements from
  consumer requirements. Keep [review inputs](guides/native-review.md)
  out of ordinary builds, analysis and the language server.

Use the 16.3 call plans to select the type cases for 16.4. Keep 16.5
and 16.6 independent. Neither requires a foreign thread to execute Meo.
Freeze compatibility fixtures as each milestone finishes for the 16.8 migration.

### Phase 16 acceptance rules

- Apply the [Phase 15 acceptance rules](#phase-15-acceptance-rules) and
  [V1 rule hierarchy](language/specification.md#which-rule-governs).
  Preserve visible `v_`, `s_`, `w_`, `e_` roles, explicit `unsafe`, checked
  arithmetic, conversions, borrows and transfers in both build modes.
  Obtain a separate [design decision](history/legacy-roadmap.md#17-open-issues-and-approval-gates)
  before changing syntax, semantics, ownership, concurrency, manifests,
  public APIs or ABI. Scheduling a proposal grants no approval.
- Keep vendor policy, rendering and native hooks in packages. Prove each
  shared feature with a small independent provider. Keep generation in
  author tools. Reuse shared planning, the package lock, single Windows
  guard, Clang/LLD and atomic publication. Keep analysis read-only.
- **Memory safety blocks completion.** For every owner, record acquisition,
  transfer, borrow expiry, last native access and final release. Inject
  failures once and persistently at each allocation site. Test partial
  initialization, rejection, throws, cancellation and shutdown. Mandatory
  cleanup must work without allocating or waiting on another Meo task.
  Require one release per acquisition, zero live tracked allocations and
  no remaining handles, waiters, registrations, workers or budget charges
  after teardown. Report unobservable vendor allocations separately.
- Preserve the first diagnostic and span, cleanup evidence and previous
  artifacts on failure. Add a real `meo create cli` project for each
  user-facing change. Exercise `meo run` or the affected command alongside
  low-level probes. Register tests in the [inventory](../tests/test_inventory.json).
- Follow the [verification guide](guides/verification.md). Run Windows x64,
  WSL Linux x64 and experimental macOS arm64 sequentially. Separate debug,
  release, supported sanitizers, skips and unsupported paths. Use bounded
  offline fixtures. Stop on an alarm. Stress, live TCP and the 10.10 rerun
  remain outside this work order.

### 16.1 — Configure event queues and payloads

**8 of 8 complete.** [Version 2 author settings](guides/native-review.md#configure-a-larger-queue-or-a-counted-payload)
enable 1 to 1,024 slots under a per-binding byte budget, typed integers,
copied bytes or UTF-8 and optional merging of adjacent replaceable state.
The [generated queue](../scripts/native_event_queue.c.in) signals only
the head. The public four-value runtime contract and version 1 generated
files are unchanged.

The [three-host record](records/phase-16/event-queues.md) and
[measurements](records/phase-16/event-queues.json) cover Windows x64,
WSL Linux x64 and experimental macOS arm64. The headless LVGL consumer
delivered eight queued clicks and rejected the ninth. Allocation and
shutdown probes ended with zero tracked live bytes and no outstanding
registrations. [16.2](#162--support-independent-registrations) adds an opt-in multi-owner profile.

- [x] 16.1.1 Trace admission, readiness, dispatch and refund through the
  [generated adapter](../scripts/native_events.c.in) and
  [runtime queue](../runtime/concurrency/retained_callback_runtime/00_meo_retained_callback_runtime.inc).
  Reproduce both four-slot limits and record current costs and status codes.
- [x] 16.1.2 Specify versioned author settings for capacity, payload layout,
  byte budget and overflow. Preserve the [existing four-slot FIFO](language/syntax.md#retained-native-callbacks)
  and reject-new behavior for existing callers. Test old decisions unchanged.
- [x] 16.1.3 Compare a bounded adapter queue with a runtime wakeup against
  configurable runtime storage. Prove progress with a sleeping consumer,
  a post during dispatch and an empty-to-ready race. Record the decision
  and obtain any required approval before changing the runtime contract.
- [x] 16.1.4 Check slot and byte arithmetic before registration. Reserve
  all storage and charge it once. Reject impossible sizes and exhausted
  budgets before starting the provider. Refund on failed start and close.
- [x] 16.1.5 Extend [field validation](../scripts/native_events.py) from C
  integers to reviewed scalar layouts and bounded byte or UTF-8 snapshots.
  Check lengths and encoding. Copy before return. Exclude borrowed pointers,
  managed addresses and access to native memory after the callback.
- [x] 16.1.6 Preserve FIFO ordering and explicit rejection. Define optional
  coalescing only for replaceable state with the same live object key.
  Keep clicks, deletion and final acknowledgements independent of coalescing.
- [x] 16.1.7 Test capacity one, four, above four, the selected maximum and
  invalid sizes. Exercise wraparound, contending posts, stale tickets,
  invalid payloads, full queues, close and cancellation during dispatch.
- [x] 16.1.8 Extend the [event harness](../tests/harness/native_events_tests.py)
  and a GUI consumer. Record accepted, delivered, merged, discarded and
  rejected counts, peak bytes, copies and admission-to-dispatch time.

**Exit.** A configured queue admits more than four events before polling.
Every accepted event has a recorded outcome. Posting and teardown need
no allocation. Existing callers retain their documented behavior.

### 16.2 — Support independent registrations

**8 of 8 complete.** [Version 3 event decisions](guides/native-review.md#use-independent-registrations)
enable independent owners of one binding. The [generated registry](../scripts/native_event_registry.c.in)
uses bounded per-owner queues, session generations and non-repeating
tickets. Each successful open needs an immediate private `FeedClaim()`.
The runtime callback contract, provider signatures and Meo syntax stay
unchanged. Versions 1 and 2 keep their single-owner behavior.

The [two-owner example](../tests/fixtures/events162/api.meo) and
[registration suite](../tests/harness/native_event_registration_tests.py)
passed in Windows x64, WSL Linux x64 and experimental macOS arm64 runs.
Each stream completed three starts, three stops and three final
acknowledgements. All seven allocated channels, including the rejected
start, were freed. Tracked live bytes and outstanding charges ended at
zero. The [verification record](records/phase-16/registrations.md) and
[host measurements](records/phase-16/registrations.json) cover allocation
failures, competing posts, shutdown, library rejection and byte-identical
single-owner packages.

- [x] 16.2.1 Reproduce a second registration failing on the same generated
  binding. Inventory shared current-owner, reservation, ticket, dispatch
  and overflow state, including the interval awaiting acknowledgement.
- [x] 16.2.2 Design per-registration identity and owner lookup for start,
  pending, take, finish, cancel and stop. Preserve named handlers and
  entry-thread dispatch. Review any new public surface before adoption.
- [x] 16.2.3 Replace singleton routing with bounded per-owner state.
  Validate session, registration generation, object generation and turn
  before access. Reject exhausted identities without wrapping or reuse.
- [x] 16.2.4 Apply independent queue, error and cancellation state under
  the shared request and byte budgets. Failed admission of B must leave A
  usable. Exercise immediate posts during start and failed registration.
- [x] 16.2.5 Revoke delivery before detaching. Keep each context alive
  through its final provider acknowledgement and active dispatch. Test
  immediate and delayed acknowledgements in reverse order.
- [x] 16.2.6 Interleave two registrations with identical object keys.
  Fill A, dispatch B, suspend or throw in A, close A and keep B running.
  Reopen A and replay a stale ticket without touching retired storage.
- [x] 16.2.7 Exercise bounded polling and fairness with two sources, a
  competing producer, shutdown and cancellation. Verify no cross-delivery,
  leaked waiter or duplicate stop using deterministic barriers.
- [x] 16.2.8 Publish a two-owner Meo example and per-owner allocation,
  release and budget counts. Retest single-owner packages and rejection
  of unsupported library exports.

**Exit.** Two live registrations of one binding make independent progress.
Either can close first. Each successful start receives one final acknowledgement.

### 16.3 — Generate constructors and argument conversions

**8 of 8 complete.** The [private call generator](../scripts/native_calls.py)
checks arguments and stages construction using [reviewed author inputs](guides/native-review.md#generate-private-calls-and-child-constructors).
A failed setter releases an independent child or invokes the provider's
rollback hook after adoption. The public language and runtime contracts
are unchanged.

The [independent project](../tests/harness/native_call_plan_tests.py)
matched the handwritten C trace for success and all five rejection
stages on Windows x64, WSL Linux x64 and experimental macOS arm64.
The headless canvas and widgets projects matched their 15.11 RGB frames.
All tracked allocation and resource probes ended at zero. The
[verification record](records/phase-16/call-plans.md) and
[measurements](records/phase-16/call-plans.json) distinguish generated
source growth from handwritten code and list remaining native work.

- [x] 16.3.1 Inventory handwritten argument expressions, widget constructors,
  setters and failure branches in the [Nuklear](../tests/fixtures/nuklear158/generate.py)
  and [LVGL](../tests/fixtures/lvgl159/recipe.py) recipes. Separate rendering,
  fonts, deletion and thread policy from reusable calls.
- [x] 16.3.2 Build an independent C fixture that creates a child, configures
  it in steps, copies a label and can fail at each step. Record the
  handwritten reference trace, ownership transitions and cleanup order.
- [x] 16.3.3 Specify a closed set of reviewed inputs for parameters, checked
  constants, field selection, lengths, omitted outputs and receiver handles.
  Reject arbitrary C expressions, missing dependencies and ambiguous lifetimes.
- [x] 16.3.4 Generate [checked wrappers](../scripts/native_bindings.py) that
  evaluate arguments once in source order, acquire borrows after evaluation
  and validate conversions, units, nullability, aliasing and bounds.
- [x] 16.3.5 Stage construction until required steps succeed. Record when a
  parent acquires a child. Unwind independent owners in dependency order.
  Require a provider rollback hook where parent ownership prevents a direct
  release. Reject a sequence lacking a safe failure path.
- [x] 16.3.6 Test a throwing later argument, overflow, failed constructor,
  failed setter, partial adoption, stale child and repeated close. Compare
  effects, result publication and release order with the reference trace.
- [x] 16.3.7 Replace matching recipe fragments in both GUIs. Keep the
  [canvas](../tests/harness/native_nuklear_tests.py) text and frame checks
  and [widgets](../tests/harness/native_lvgl_tests.py) replacement, stale
  click and in-flush shutdown checks.
- [x] 16.3.8 Recount handwritten C, embedded snippets, shared templates and
  generated bytes against 15.11. List any ordinary widget or input operation
  still needing manual C, its reason and the next decision.

**Exit.** The independent fixture and both GUI workflows use the same
reviewed rules. A failed sequence publishes no partial owner. Application
code remains Meo and shared tools contain no toolkit-specific branches.

### 16.4 — Verify direct C types and expand binding generation

**All 11 applicable steps complete.** The [verification record](records/phase-16/native-types.md)
and [measurements](records/phase-16/native-types.json) cover Windows x64,
WSL Linux x64 and experimental macOS arm64. The [handwritten project](../tests/fixtures/types164/direct.meo)
now rejects a mismatched local record pointer consistently in `meo check`,
LSP and build. Eight target failures identify the correct Meo field or
record. The direct ABI is unchanged.

The [author tool](guides/native-review.md#generate-records-and-checked-accessors)
increased coverage from five plannable symbols to ten tested calls
among twelve requests. Six field helpers cover nested storage, fixed
arrays, unsigned bitfields and tagged unions. The [comparison suite](../tests/harness/native_types_tests.py)
verified rollback and zero final live bytes after 60 handwritten and
14 generated allocation positions per failure mode on each target.

**16.4.3b complete after 16.5.** The [earlier decision](records/phase-16/native-types.md#direct-type-decision)
is superseded only for [one-dimensional `uint8[N]` and `c_int[N]` fields](language/syntax.md#fixed-arrays-in-c-records).
See the [new comparison](records/phase-16/fixed-fields.md). Other array
shapes and pointer graphs remain behind adapters. [Array parameters](language/syntax.md#typed-byte-array-pointers)
still borrow storage for one call.

The [fixed-field suite](../tests/harness/native_fixed_fields_tests.py)
passed on all three hosts. Both direct and generated programs returned
42 in release and debug. Fourteen invalid uses agreed across check,
build and LSP. Six header mismatches preserved the executable. Allocation
failure at 13 handwritten and 10 generated positions passed both failure
modes with zero final tracked bytes.

#### Handwritten imports and compiler diagnostics

- [x] 16.4.1 **Baseline.** Pin a header, provider and target configuration.
  Start with the [alias](../tests/harness/native_alias_tests.py) and
  [array](../tests/harness/native_arrays_tests.py) projects. Exercise a
  nested record by value, a scoped array argument and an unsupported
  inline array field. For each requested declaration record the C result,
  handwritten Meo result, discovery, direct generation, checked adapter,
  manual adapter or exclusion, with reasons and source spans.
- [x] 16.4.1a **Compiler.** Break one member name, type and offset in
  separate builds of plain and aliased records. The [C emitter](../compiler/src/codegen/c/emit_c.c)
  currently sets a source line for an aliased record as a whole. Map each
  failing field check to its Meo declaration and record-wide failures to
  the record. Preserve the first target diagnostic and previous artifact.
  Check an unsupported field in the frontend separately, without Clang.
- [x] 16.4.1b **Compiler.** Check [signature validation](../compiler/src/sema/sema.c)
  and [call lowering](../compiler/src/lowering/emit_c_construction.c) with
  conflicting aliases, wrong pointees, checked narrowing, nested `char4`,
  repeated mutable arguments and later arguments that throw. Fix verified
  V1 discrepancies in the responsible layer. Record already correct cases
  as regression coverage.

#### Target evidence and direct type decision

- [x] 16.4.2 **Generator.** Extend [target inspection](../scripts/native_types.py) for
  typedef chains, qualifiers, enum representations, nested records, fixed
  arrays, unions, packing and bitfields. Retain original and adjusted types.
- [x] 16.4.3 **Reference.** Build a C caller per target. Compare size,
  alignment, legal offsets, signedness, calling convention and by-value
  round trips with handwritten imports wherever supported. Verify bitfields
  through C accessors without taking their address. Record where omitted
  members in padding or flexible tails escape layout checks.
- [x] 16.4.3a **Design decision.** Use the comparison to rank missing direct
  types by affected calls. Evaluate fixed-size arrays of scalars in records
  against the existing adapter decision. Specify bounds, indexing,
  initialization, value copies, aliasing, layout and escape rules before
  proposing any extension. Keep the adapter decision unless explicitly
  superseded.
- [x] 16.4.3b **Compiler.** Implement the approved subset
  in parsing, type and lifetime checks, lowering and target validation.
  Test handwritten use, diagnostics, failure cleanup and ABI round trips
  before allowing direct generation. Keep all other forms rejected.

#### Generated bindings and comparison

- [x] 16.4.4 **Generator.** Generate direct bindings for proven compatible
  forms. Add checked accessors for fixed arrays, nested records, reviewed
  tagged unions and representable bitfields. Reject unknown tags, inactive
  reads, out-of-range writes and unverified layouts before publication.
- [x] 16.4.5 **Generator.** Cover qualified handles, explicit nullable inputs
  and [typed output slots](language/syntax.md#owned-native-output-slots)
  with declared ownership, parent, status and release rules. Require a
  bounded shape and cleanup path for each pointer level.
- [x] 16.4.6 **Adapters.** Generate fixed-signature shims for reviewed macros,
  inline functions and specific variadic call shapes. Check promotions
  and format agreement. Keep arbitrary variadics and unresolved pointer
  graphs excluded.
- [x] 16.4.7 **Comparison.** Compare C, handwritten Meo and generated calls
  on Windows, Linux and macOS. Mutate a header, packing option,
  discriminator and array bound. Separate compiler diagnostics from stale
  review rejection. Retain the prior package and executable.
- [x] 16.4.8 **Evidence.** Rerun the direct projects, [configured headers](../tests/harness/native_configured_tests.py)
  and [generation tests](../tests/harness/native_generation_tests.py).
  Publish before-and-after counts by outcome for the same pinned symbols.
  Distinguish discovered declarations from verified callable bindings.

**Compiler exit.** Show the changed diagnostics on handwritten imports.
Report the approved direct calls separately from the original adapter results.

**Generator exit.** Every requested symbol has a verified binding or an
actionable manual decision. No inferred pointer ownership, unchecked
layout or implicit narrowing enters generated code.

### 16.5 — Retain native buffers across asynchronous work

**Complete on Windows x64, WSL Linux x64 and experimental macOS arm64.**
The [lifetime review and measurements](records/phase-16/deferred-buffers.md)
cover [handwritten and generated workers](../tests/harness/native_deferred_tests.py).
The compiler shares worker checks across diagnostics and lowering. Native
storage stays leased through drain. Existing staged delivery covers the
managed destination. Only provider-owned storage with no Meo alias qualifies
for the no-copy path. All 21 allocation positions passed both failure modes
on each host with zero final live bytes.

- [x] 16.5.1 **Provider.** Trace [asynchronous completion](language/native-packages.md#races-and-shutdown).
  Use a handwritten Meo client and a deterministic provider. Have C read
  or write its own staging storage after submission returns and signal
  final access independently of result delivery.
- [x] 16.5.2 **Lifetime review.** Specify states for admission, submission,
  completion, revocation, final acknowledgement and retirement. Assign
  ownership of storage, handles, result and cancellation context at every
  transition. Review the lifetime and concurrency contracts before enabling
  retained access.
- [x] 16.5.2a **Compiler audit.** Test the existing scope, escape and
  transfer checks with handwritten legal and rejected uses. Identify
  which obligations the compiler can enforce and which depend on C.
  A provider retaining a borrowed address violates V1 even when invisible
  to analysis. Reject designs that depend on such retention.
- [x] 16.5.2b **Decision.** Compare a package-owned copy and completion
  protocol with the shared runtime. Document a missing guarantee before
  extending either runtime or compiler. For an approved language change,
  implement and test the ownership checks and lowering with handwritten
  calls first. Otherwise retain the synchronous extern contract.
- [x] 16.5.3 **Provider.** Start with native-owned staging. Reserve bounded
  capacity before submission. Validate length, direction, alignment,
  overlap and arithmetic. A rejected submission must leave no native access.
- [x] 16.5.4 **Delivery.** Keep scoped pointers, temporary strings, list
  storage and managed addresses out of retained contexts. After final access,
  recheck weak identity, isolate, resize epoch, full requested range and
  returned prefix. Commit successful output without allocation or suspension.
  Leave bytes and count unchanged on rejection or revoked delivery.
- [x] 16.5.5 **Retirement.** Make close revoke delivery and request
  cancellation at most once. Keep storage and dependent handles until the
  last access is acknowledged. Dispose of unclaimed results and refund
  charges exactly once, even if acknowledgement occurs inside cancellation.
- [x] 16.5.6 **Lifecycle tests.** Test completion before parking,
  cancellation before and after handoff, late results, duplicate completion
  IDs, owner unwind, allocation failure and shutdown. Test malformed
  lifecycle contracts without freeing live storage or hanging a host.
- [x] 16.5.6a **Generator, if needed.** Wrap only the verified protocol.
  Compare the handwritten and generated traces, including cancellation,
  partial submission and refund. Reject a missing final-access guarantee
  before submission. Keep provider-specific hooks in the package.
- [x] 16.5.7 **Separate decision.** Evaluate zero-copy using stable native-owned
  storage. Require exclusive access, enforced mutation and resize rules,
  proven final access and explicit approval for changed ownership rules.
  Keep unsupported cases rejected and document when a copy is required.
- [x] 16.5.8 **Evidence.** Compare staged and eligible zero-copy paths with
  the synchronous reference. Measure bytes copied, peak retained bytes,
  outstanding operations, deferred releases and final live counts. Recheck
  existing borrowed calls.

**Exit.** Name the provider, runtime and compiler responsibilities.
Require the handwritten client and any generated equivalent to complete
and cancel work without a dangling borrow, stale write or leaked lease.
Neither a timeout nor a callback return proves final access.

### 16.6 — Investigate and gate synchronous callbacks

[NativeCallback](language/syntax.md#retained-native-callbacks) posts a
copied notification. The [runtime](../runtime/concurrency/retained_callback_runtime.h)
queues it for later dispatch. A queue admission result cannot answer
an immediate application question from C. An author recipe cannot
authorize entry into Meo.

**16.6 complete, including 16.6.7a and 16.6.7b.** The [decision and reproducer](records/phase-16/synchronous-replies.md)
established the original `int64 (int64, c_reply_int64)` form. [16.6A](#166a--support-synchronous-scalar-replies)
adds typed replies. The compiler checks
all reachable scalar helpers and rejects indirect entry from `finally`.
The [runtime guard](../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc)
keeps managed failures local until native cleanup. Only the reviewed
[exact ABI](guides/native-review.md#generate-a-synchronous-integer-reply)
can generate this private declaration. Arbitrary callable parameters,
foreign-thread execution and retained synchronous callbacks remain excluded.

[Three-host results](records/phase-16/synchronous-replies.md#verification)
cover Windows x64, WSL Linux x64 and experimental macOS arm64, run in order.
The handwritten project and generated package returned 42 with identical
SQLite traces. Thirty rejection cases agreed across check, build and LSP.
The task-free, task and cursor programs finished with zero live tracked
bytes across one-time and persistent failures at 14, 18 and 74 allocation
positions respectively. The file-only libcurl result is from 16.6.1.

- [x] 16.6.1 **Provider.** Preserve the [15.10 decision](#1510--decide-whether-synchronous-callbacks-are-needed).
  Recheck the [SQLite](../tests/harness/native_reply_tests.py) and
  [file-only libcurl](../tests/harness/native_curl_tests.py) alternatives.
  Find a real provider requiring a caller-defined answer before C returns.
- [x] 16.6.2 **Decision.** Publish the smallest reproducer, callback
  signature, deadline, defined stop result and native cleanup counters.
  Demonstrate why a native rule, bounded snapshot, queued event or pull API
  changes the required behavior. If none qualifies, record deferral and keep
  the rejection tests.

#### Feasibility only if a provider qualifies

- [x] 16.6.3 **Runtime.** Use isolated feasibility probes to
  validate the active native call, runtime, original thread, task and
  nonescaping context before managed access. Reject stale, nested,
  foreign-thread and cleanup entry, including owner or borrow invalidation.
- [x] 16.6.4 **Compiler and runtime.** Prove suspension is prevented through
  direct and indirect calls before linking waiters, publishing work or
  switching stacks. Exclude blocking the native caller on a queued Meo task.
- [x] 16.6.5 **Unwind.** Demonstrate local containment of exceptions,
  cancellation, allocation failure and fatal unwind. Save the first failure,
  suppress further calls and return the documented stop result. Finish native
  cleanup and ownership transfers before propagating failure back into Meo.
- [x] 16.6.6 **Design decision.** Review the [safety evidence](records/phase-15/replies.md#what-would-reopen-the-decision)
  against the [language rules](language/io-and-native.md#synchronous-callback-feasibility).
  Obtain explicit approval for the exact signature, effect restrictions,
  diagnostics and ABI before implementing any public callback path.

#### Implementation only after explicit approval

- [x] 16.6.7 **Compiler.** Implement only the approved call-scoped form.
  Check signature, effects and escape in [analysis](../compiler/src/sema/sema.c).
  Test handwritten direct and indirect calls and rejected declarations.
  Implement [callback lowering](../compiler/src/lowering/emit_c_statement_bindings.c)
  for argument order, context expiry and cleanup on every exit.
- [x] 16.6.7a **Runtime.** Guard entry and exit, enforce the stop result
  and propagate a saved failure only after native cleanup. Verify with a
  handwritten caller and independent provider before adding generation.
- [x] 16.6.7b **Generator.** Emit adapters only for the approved subset.
  Compare them with the handwritten trace. Preserve the queued path and
  all unsupported-signature diagnostics.
- [x] 16.6.8 **Evidence.** Exercise repeated invocations, indirect waits,
  nested entry, wrong-thread calls, throws, cancellation, allocation failure
  and shutdown. Verify C cleanup precedes propagation and no continuation or
  waiter escapes.

**Exit met.** The [handwritten project](../tests/fixtures/sync166/direct.meo)
and [generated consumer](../tests/harness/native_sync_tests.py) use the
approved ABI. No Meo unwind may cross a C frame. No default reply may
change semantics.

### 16.6A — Support synchronous scalar replies

The approved [`c_reply<Input, Output>` syntax](language/syntax.md#synchronous-scalar-replies)
keeps one named, noncapturing handler and one live ticket on the calling
thread. Both types are non-null scalars. The previous `c_reply_int64`
spelling and existing queued notifications retain their contracts.

- [x] 16.6A.1 **Compiler.** Parse the contextual marker and check the
  provider, positional handler and direct helper graph. Reject unsupported
  types, implicit signature changes and indirect or suspending handlers.
- [x] 16.6A.2 **C emission.** Preserve C integer ranks, `_Bool` and float
  widths. Emit a typed bridge once per reachable pair. Keep the status
  separate from the output slot.
- [x] 16.6A.3 **Runtime.** Enforce ticket, thread, shape and task checks.
  Validate `char4` on entry and exit. On failure leave the slot untouched
  and propagate only after native cleanup.
- [x] 16.6A.4 **Generator.** Require [paired review settings](guides/native-review.md#generate-a-synchronous-scalar-reply)
  and matching prototypes. Preserve integer-only reviews, distinguish
  `char4` from `uint32` explicitly and verify publication rollback.
- [x] 16.6A.5 **Evidence.** Exercise [handwritten and generated projects](../tests/harness/native_scalar_reply_tests.py),
  all 144 pairs, compiler diagnostics, cancellation, allocation failures
  and cleanup on the three desktop hosts.

**5 of 5 complete.** [Three-host verification](records/phase-16/scalar-replies.md#verification)
passed on Windows x64, WSL Linux x64 and experimental macOS arm64.
All 144 pairs ran in release and debug. The tests covered 21 Meo
rejections, two C header mismatches and four invalid Unicode cases.
One-time and persistent failures at 11 mixed-scalar allocation sites and
14 and 18 legacy SQLite sites left zero live tracked bytes.

### 16.7 — Generate and deliver complete native packages

**8 of 8 complete.** The [author publisher](../scripts/native_package.py)
can deliver a [locked workspace](guides/native-review.md#deliver-a-locked-native-workspace)
through the existing package plan. The [inventory and baseline](records/phase-16/native-delivery.md#inventory-and-baseline)
separate the original template restrictions from a [Linux link correction](records/phase-16/native-delivery.md#linux-link-correction).
No change to Meo syntax, native ABI, ownership, manifests or lock semantics.

- [x] 16.7.1 **Inventory.** Compare the [generator template](guides/native-review.md#generate-a-package)
  with the [driver and delivery tools](language/native-packages.md#offline-package-review-and-delivery).
  Map support for native units, ordinary and thin archives, dynamic libraries,
  dependencies, platform selection, frameworks and runtime assets by host.
- [x] 16.7.2 **Driver baseline.** Handwrite a two-package fixture with a
  transitive provider, private headers and a data asset. Resolve the locked
  graph, active target, include order and native inputs through the existing
  plan. Record the first failing layer per host. Fix shared planning or host
  loading only where the handwritten fixture demonstrates a gap. Review new
  manifest or lock semantics separately.
- [x] 16.7.3 **Generator.** Generate the same graph for supported dynamic
  libraries. Compare the selected inputs with the handwritten plan. Validate
  target, symbols and transitive dependencies. Test provider discovery
  after relocation using the existing host loader rules and a clean path.
- [x] 16.7.4 **Packaging.** Reuse [archive preparation](language/native-packages.md#portable-archive-inputs)
  for supported thin and nested inputs. Pin referenced members and publish
  a self-contained result. Keep unsupported bitcode and LTO diagnostics.
- [x] 16.7.5 **Delivery.** Stage approved assets and notices with stable
  relative paths. Reject escaping links, path collisions, conflicting
  providers, missing files and incompatible targets. Ensure no author paths
  enter the bundle.
- [x] 16.7.6 **Author tool.** Record target, tool, configuration, version and
  file digests in a separate release receipt. Verify against a trusted
  expected digest. Distinguish graph locking, content checks and publisher
  authentication.
- [x] 16.7.7 **Publication.** Extend [publication tests](../tests/harness/native_publication_tests.py)
  with changed archive members, swapped libraries, missing assets, failed
  writes and interrupted publication. Preserve the previous complete image
  and verify recovery, cleanup and reproducible regeneration after relocation.
- [x] 16.7.8 **Consumer.** Build from fresh extracted installations offline
  without author tools or ambient compilers. Check LSP, release, run, debug,
  test, library publication and [frozen C and C++ clients](../tests/harness/native_frozen_clients.py).
  Report unsupported combinations, copied bytes and per-target bundle sizes.

**Exit met.** [Windows x64, WSL Linux x64 and experimental macOS arm64](records/phase-16/native-delivery.md#results)
passed the [offline consumer workflow](../tests/harness/native_bundle_tests.py).
Handwritten and generated builds selected the same eight native inputs.
All three hosts ran the app and library client, reproduced the ZIP after
relocation and preserved the prior image through 16 rejection and
interruption cases. Compiler probes ended at zero tracked bytes. See the
[measurements](records/phase-16/native-delivery.json) and
[limits](records/phase-16/native-delivery.md#limits).

### 16.8 — Ship a native binding generator

**Complete on Windows x64, WSL Linux x64 and experimental macOS arm64.**
The approved standalone [`meo-bind`](../tools/bind/main.cpp) program
is packaged beside `meo`. The [repository build](../scripts/build_bind.py)
compiles the shared rules and embeds the sample recipes. Author and
consumer tests use separate projects. Generation never runs implicitly.
The compiler's accepted imports, ownership and runtime ABI are unchanged.

The [installed comparison](../tests/harness/native_bind_tests.py) covered
41 decisions across SQLite, Nuklear and LVGL. The
[compatibility matrix](../tests/harness/native_bind_matrix.py) and
[results](records/phase-16/native-bind.md) record host requirements,
lifetime checks, rejected inputs, rollback and unchanged manual provider
work. Reinspect and review when the tool identity changes. The
[Python reference](../scripts/native_review.py), custom Python recipes,
Objective-C generation and bitcode preparation remain separate.

- [x] 16.8.1 **Author tool.** Inventory [author commands](../scripts/native_review.py),
  templates, vendor recipes, external tools and Python dependencies.
  Include inspection, constants, review, diff, generation, support helpers,
  pinning, verification, staging and the separate Objective-C workflow.
- [x] 16.8.2 **Compatibility.** Capture success and rejection fixtures before
  migration. Freeze normalized target facts, versioned decisions, diagnostic
  spans, generated bytes, review invalidation, exit codes and rollback
  behavior.
- [x] 16.8.3 **Distribution decision.** Compare a standalone executable with
  integration into the existing driver. Choose the smallest maintainable
  distribution using the approved Clang/LLD tools and shared planning. Record
  the CLI, dependencies and migration decision. Obtain approval for new
  public commands. Reuse the [build plan](../driver/common/package_plan.c)
  for verification. Never run generation implicitly during a consumer build.
- [x] 16.8.4 **Inspection.** Port target inspection, header traversal,
  constant verification and layout extraction. Bound temporary data and child
  output. Release process handles, pipes, temporary files and per-run state
  on all exits.
- [x] 16.8.5 **Generation.** Port contract validation, review comparison,
  generators and source mapping. Reuse one implementation per operation.
  Reject unknown versions and stale inputs. Provide explicit re-review when
  the tool identity changes, preserving previously published packages.
- [x] 16.8.6 **Publication.** Port release preparation, receipt checks and
  publication. Replace required Python recipe steps for the three sample
  packages. Compare native and reference outputs in relocated roots,
  including unsupported operations and interrupted writes. Explain every
  difference.
- [x] 16.8.7 **Installation.** Install the tool and required data in an
  extracted distribution. Run the entire author workflow without Python on
  the search path or a source checkout. Test consumers separately. Record any
  remaining platform SDK requirements and keep Python available for
  repository tests.
- [x] 16.8.8 **Evidence.** Repeat successful and rejected runs, close
  analysis projects, inject failures and verify zero live resources. Run the
  full Phase 16 compatibility matrix. Switch the documented default only
  after parity and rollback checks pass. Identify any commands still
  requiring Python.

**Exit.** A package author can regenerate all three reviewed C samples
and publish them offline from an installed toolchain without Python.
Document any separate platform-specific author workflows explicitly.

### Phase 16 verification and handoff

**Recorded.** See the [16.8 measurements](records/phase-16/native-bind.json)
and [comparison with 15.11](records/phase-16/native-bind.md#results).
The earlier milestone records above retain their handwritten compiler
controls, diagnostics and provider-specific counters. The installed
C author workflow covers headless samples. It does not establish focused
editor or desktop input, new target support or general vendor leak freedom.

Publish a per-host table for each pinned case. Record the previous and
current handwritten import outcome, compiler diagnostic and span, runtime
or provider lifetime evidence, generated direct or adapter outcome and
installed package result. Mark unchanged, deferred, unsupported and
untested work explicitly. A passing generated sample cannot close an
open compiler or runtime task.

Compare the same pinned workflows with 15.11 by host. Report generated
coverage, remaining manual operations and exclusions, handwritten C
including one-off templates, copies, peak and final allocations, build
and generation times, executable and distribution sizes. Separate
headless, scripted desktop and focused interaction evidence. Keep
[15.2H.4](#152h--verify-an-interactive-desktop-window) open pending its
own focused Mac test.

Publish reproducible commands and rollback instructions. Update the
[author guide](guides/native-review.md), [status](guides/status.md),
[platform matrix](architecture/platform-support.md#current-platform-matrix)
and this roadmap with measured results. Identify unsupported cases and
unapproved proposals explicitly. Any missing cleanup evidence keeps the
affected milestone open.

## Phase 17 — Synchronous C callbacks

**17.1 through 17.5 complete.** The approved
[ordered reply form](language/syntax.md#ordered-synchronous-replies)
supports one to four handler inputs and zero to four provider arguments.
The provider can return its own scalar result. The
[original scalar forms](language/syntax.md#synchronous-scalar-replies)
retain their rules. See the [ABI and cleanup contract](language/io-and-native.md#ordered-reply-abi),
[author workflow](guides/native-review.md#generate-an-ordered-synchronous-reply)
and [three-host results](records/phase-17/ordered-replies.md).

| Milestone | First useful case | Boundary to prove |
| --- | --- | --- |
| [17.1 Multiple parameters](#171--multiple-callback-parameters) | Compare two values supplied by C | Exact argument order, types and one answer |
| [17.2 Unmanaged structs](#172--unmanaged-structs-by-value) | Transform a point or test a rectangle | Verified C layout and independent value copies |
| [17.3 Strings](#173--explicit-string-copies) | Filter a UTF-8 label or supply replacement text | Explicit copies and a known owner on both sides |
| [17.4 Collections](#174--bounded-collection-snapshots) | Inspect a list, map or set during a call | Bounded independent storage with deterministic cleanup |
| [17.5 Classes](#175--opaque-handles-for-class-instances) | Consult an existing instance during a native decision | Call-scoped identity without a second owner |

The [handwritten program](../tests/fixtures/reply17/main.meo) and
[generated package](../tests/harness/native_ordered_reply_tests.py)
use the same independent C provider. Verified records are limited to
4 KiB each. Copied UTF-8 has a combined 1 MiB budget per callback.
List, map and set inputs contain only int64 elements or pairs, up to
1,024 entries each. Class inputs use read-only weak IDs. Both snapshots
and IDs require scalar answers. Capturing, retained and foreign-thread
synchronous handlers remain unsupported.

### Phase 17 design and acceptance rules

- Follow the [V1 rule hierarchy](language/specification.md#which-rule-governs),
  [ownership rules](language/ownership.md) and
  [Phase 16 acceptance rules](#phase-16-acceptance-rules). Each design step
  must compare the documented rule, implementation and a reproducer.
  Obtain [explicit approval](history/legacy-roadmap.md#17-open-issues-and-approval-gates)
  before adopting new syntax, ABI, review schema, handler effects, ownership
  or lifetime rules. The five subsets below were explicitly approved.
  Additional forms require their own decisions.
- Preserve `c_reply_int64`, all 144 existing `c_reply<Input, Output>` pairs,
  ordinary imports, queued notifications and worker callbacks. Keep explicit
  `unsafe` at the call site and visible `v_`, `s_`, `w_` and `e_` roles.
  Continue to require a named, noncapturing, non-generic top-level handler
  and verify its entire direct helper graph. Allow only reviewed operations.
  Keep suspension, recursion, indirect dispatch, mutable shared state,
  re-entry, retention and calls from `finally` outside this work.
- Preserve the [runtime protocol](language/io-and-native.md#synchronous-callback-feasibility).
  One live ticket permits repeated sequential calls on the original thread
  and task. Reject stale, foreign, mismatched and nested entry before
  accessing payloads or managed state. Preserve the exception boundary,
  cancellation checkpoints and protection against task switches. No
  exception or fatal unwind may jump across a native frame.
- Keep callback status separate from the answer. Stage a complete answer
  in private storage. Commit once after validation and the exit checkpoint.
  Status 0 includes valid zero, false and empty answers. Status 1 leaves
  the destination unchanged. A stopped or failed active call cannot enter
  the handler again. Require provider cleanup before return, expire the
  ticket and propagate the first pending failure. Reclaim scratch storage
  between invocations, including when the provider requests several answers.
- **Memory safety blocks completion.** For every temporary, owner, weak
  control, handle, native allocation and output buffer, record acquisition,
  permitted access, last use, expiry and release responsibility. Inject
  one-time and persistent failures at each allocation site. Exercise partial
  construction, rejection, early stop, throw, cancellation and shutdown.
  Require exactly one release per acquisition and zero live tracked bytes,
  pending tickets, handles and registrations after teardown. Mandatory
  cleanup must require neither allocation nor another task. Report provider
  promises that cannot be measured. Missing cleanup evidence keeps the
  affected step open.
- Keep compiler state in [CompilerContext](../compiler/src/core/context/compiler_context.h).
  Leave eligibility and ownership checks in analysis. Edit readable runtime
  fragments and regenerate snapshots. Test repeated compilation and LSP
  document close. Keep `check` and LSP read-only. Verify the first diagnostic
  and source span at the appropriate layer. Preserve existing executables,
  libraries, reviews and published packages after failed changes.
- **Apply to every milestone.** Register tests in the
  [inventory](../tests/test_inventory.json). Start with the
  [quick tier](guides/verification.md). Create real projects with
  `meo create cli`, build and run them, then compare release and debug
  results with direct C probes. Test Windows x64, WSL Linux x64 and
  experimental macOS arm64 sequentially. Keep package locks and the single
  Windows guard. Stop on an alarm. Run supported sanitizers and report
  passes, failures, skips and unsupported paths separately. Exclude stress,
  live TCP, the 10.10 rerun and focused desktop input.

### 17.1 — Multiple callback parameters

- [x] 17.1.1 **Freeze the baseline.** Run the [SQLite reply tests](../tests/harness/native_sync_tests.py)
  and [scalar matrix](../tests/harness/native_scalar_reply_tests.py).
  Save current signatures, emitted bridges, diagnostic spans, output
  sentinels and allocation counts. Reproduce rejection of a two-input
  comparator in a created project.
- [x] 17.1.2 **Decide the call shape.** Compare provider arguments with
  callback arguments using a comparator and a provider that computes a
  second input internally. Decide how to describe their relationship,
  whether the answer and provider result must match, permitted arities,
  argument order and limits. Propose fixed positional inputs and one
  answer. Submit the Meo spelling, exact C prototypes and review format
  for approval. Exclude variadic calls.
- [x] 17.1.3 **Represent signatures.** Trace the [parser](../compiler/src/frontend/parser_external.c)
  and [binding representation](../compiler/src/core/compiler_internal.h).
  Replace assumptions about a single input with an invocation-owned
  ordered signature. Preserve each parameter's span and the legacy
  spellings. Diagnose empty, malformed, excessive and nullable arguments.
- [x] 17.1.4 **Verify calls and effects.** Update [declaration checks](../compiler/src/sema/sema.c)
  and [handler verification](../compiler/src/sema/sema_specialization.c).
  Check exact arity, positions, result and direct helpers. Reject implicit
  conversions, wrong signedness, named handler parameters, captures and
  prohibited effects hidden behind helpers.
- [x] 17.1.5 **Lower and validate.** Evaluate provider arguments once,
  left to right, in [call lowering](../compiler/src/lowering/emit_c_statement_bindings.c).
  Clean earlier values if a later argument throws. Check the complete
  provider and callback prototypes against the header. Emit one typed
  [bridge](../compiler/src/codegen/c/emit_c.c) per reachable signature.
  Keep order and logical type identity even for identical C layouts.
- [x] 17.1.6 **Guard dispatch.** Extend the [reply runtime](../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc)
  to validate the full signature before interpreting slots. Check every
  `char4` position. Exercise stale tickets, wrong dispatch, recursive entry,
  null output, repeated answers and failure on a later invocation.
- [x] 17.1.7 **Generate bindings.** Extend the [review rules](../scripts/native_contracts.py)
  and [binding generator](../scripts/native_bindings.py). Preserve old
  reviews under their original rules. Verify ordered C arguments, reject
  ambiguous prototypes and require re-review after signature drift.
  Compare the Python reference with installed `meo-bind`.
- [x] 17.1.8 **Prove compatibility.** Test two equal-typed operands, mixed
  integer, Boolean, float and Unicode operands, the approved arity limits
  and one beyond them. Make swapped operands observable. Check signed zero,
  infinities, NaN, checked arithmetic, invalid scalars and a throwing last
  argument. Rerun all 144 pairs and the legacy SQLite control.

**Exit.** Handwritten and generated comparators agree with the C reference
on every host. Failed argument evaluation prevents provider entry. A
failure during the callback leaves its answer slot unchanged and allows
the provider to finish cleanup. Existing scalar clients build unchanged.

### 17.2 — Unmanaged structs by value

- [x] 17.2.1 **Classify records.** Compare [ordinary C records](language/syntax.md#scoped-pointers-to-c-structs),
  [fixed fields](language/syntax.md#fixed-arrays-in-c-records) and ordinary
  Meo structs. Capture direct import and callback outcomes for a point,
  nested rectangle, fixed array and a record containing a borrowed pointer.
- [x] 17.2.2 **Decide eligibility.** Propose starting with verified,
  pointer-free `extern "C" struct` values. Decide input and answer layouts,
  eligible fields, nested records, fixed arrays and copy limits. Require
  an explicit layout mapping or adapter for ordinary Meo structs. Submit
  separate C signatures for by-value inputs and the answer slot.
- [x] 17.2.3 **Check fields recursively.** Reuse [record checks](../tests/harness/native_types_tests.py)
  and [fixed-field tests](../tests/harness/native_fixed_fields_tests.py).
  Report the first ineligible field path. Reject managed fields, pointers,
  resources, unions, bitfields, flexible arrays, packed layouts and cycles
  outside the approved subset, including inside an otherwise valid record.
- [x] 17.2.4 **Verify the target ABI.** Compare tag or typedef identity,
  field order, exact member types, array extents, offsets, size and alignment
  with Clang. Probe small and large records with a separate C translation
  unit. Reject same-size substitutions and stale headers before linking.
- [x] 17.2.5 **Verify handler operations.** Define the permitted field reads,
  local construction, updates and direct helper calls. Apply checked field
  conversions, Unicode validation and bounds checks. Reject escaping field
  addresses and any helper that reaches unsupported state.
- [x] 17.2.6 **Copy and commit.** Use typed local storage for input and
  result. Initialize every exposed field, copy approved arrays independently
  and validate the complete result before publication. Never use padding
  bytes for equality or expose uninitialized storage.
- [x] 17.2.7 **Review and generate.** Pin nested record dependencies and
  type aliases in the review. Map errors to the original C field and Meo
  declaration. Compare native and reference output. Require an explicit
  adapter decision when direct layout proof is missing.
- [x] 17.2.8 **Verify independence.** Exercise a point transform, rectangle
  predicate and mixed scalar/record call. Change the original after copying,
  return the input unchanged, fail on the last field and alter a nested
  header. Check untouched sentinel outputs and preserved prior builds.

**Exit.** Every admitted record crosses the boundary as an independent
value verified on the target. Unsupported layouts fail with a field path.

### 17.3 — Explicit string copies

- [x] 17.3.1 **Trace both directions.** Compare [Meo string values](language/collections.md#strings),
  [borrowed UTF-8 inputs](language/syntax.md#synchronous-utf-8-inputs-and-managed-string-results)
  and the [string sink](../compiler/include/meo_string_sink.h). Diagram
  separately the provider input, C-to-handler text, handler answer and
  provider result. Record when each source ceases to be readable.
- [x] 17.3.2 **Decide the copy contract.** Propose a length-delimited input
  copied into an owned Meo string and a separately staged answer copied
  into caller-owned storage. Compare a bounded output buffer with a
  transactional sink. Specify explicit copy intent, byte limits, capacity,
  required-length reporting, empty versus absent values and failure status.
  Obtain approval before adding managed handler operations or ABI forms.
- [x] 17.3.3 **Constrain handlers.** Allow only the approved string
  parameters, local values, operations, returns and direct helpers. Check
  them transitively. Reject retained views, implicit C-string conversions,
  borrowed results, forced unwraps and escapes through another call.
- [x] 17.3.4 **Validate and copy input.** Check length, conversion to host
  size, allocation arithmetic, null with nonzero length and complete UTF-8.
  Preserve embedded NUL and exact spelling. Track ownership immediately
  and unwind earlier copies if a later input fails. Require the provider
  to guarantee a readable range until copying finishes.
- [x] 17.3.5 **Publish an answer.** Finish validation, capacity checks and
  cancellation checks before exposing bytes or length. Avoid partial
  writes, truncation, pointer escape and implicit handler retries. Exercise
  aliased input and output. Separate callback storage from any
  [managed provider result](language/native-packages.md#managed-string-results).
- [x] 17.3.6 **Close every lifetime.** Register scratch and result owners
  with the existing unwind machinery. Release exactly once after copy,
  refusal, throw, invalid UTF-8, cancellation and native abort. Verify a
  later call cannot read an earlier invocation's bytes.
- [x] 17.3.7 **Review and generate.** Require explicit encoding, byte units,
  capacity source, owner, retention and release decisions. Validate each
  pointer and length pair against the header. Reject ambiguous `char *`
  or ownership changes. Generate only the selected copy path.
- [x] 17.3.8 **Verify text behavior.** Test a label predicate and replacement
  text with empty, embedded NUL, multibyte, supplementary, malformed and
  truncated input. Check exact fit, one byte short, overflow and denial
  at every copy. Report copied bytes, peaks and final live storage.

**Exit.** The recipient can use its copy after the source is destroyed.
An unsuccessful callback leaves the original output bytes and length intact.

### 17.4 — Bounded collection snapshots

- [x] 17.4.1 **Identify usable cases.** Build independent C controls for
  a list of samples, an ordered key/value table and a set of selected IDs.
  Compare current byte views and [collection semantics](language/collections.md#collections).
  Record the minimum handler operations each example needs.
- [x] 17.4.2 **Decide snapshot scope.** Propose flat, non-null, approved
  value elements first. Specify separate list, map and set representations,
  element counts, aggregate byte budgets, key eligibility, duplicate
  handling and lifetime. Decide input and output separately. Evaluate
  caller-owned destinations for results without permitting strong returns.
  Obtain approval for any new handler operations or storage convention.
- [x] 17.4.3 **Enforce element policy.** Reuse existing hashability and
  equality rules. Reject unsupported float keys, arbitrary hash callbacks,
  mutable aliases, managed identities, weak or embedded elements, nested
  graphs and native resources. Keep string elements gated on 17.3 and a
  reviewed cumulative copy bound.
- [x] 17.4.4 **Check sizes before allocation.** Validate counts, strides,
  alignment, readable ranges, count × width, offsets and total scratch
  plus payload bytes. Reject inconsistent key/value lengths and excess
  capacity before reading elements. Never expose spare capacity, hash
  buckets or a live backing-store pointer.
- [x] 17.4.5 **Build independent inputs.** Track initialized elements and
  key/value pairs separately. Preserve list order and map/set insertion
  order. Check duplicate and missing-key behavior against Meo. Prove a
  failed value copy also retires its already-copied key.
- [x] 17.4.6 **Bound access and output.** Verify permitted reads, checked
  indexing and lookups in the helper graph. Keep arbitrary loops and
  mutation outside the initial handler subset. For approved output forms
  stage complete contents before a single commit. Test overlapping ranges,
  unchanged destinations on failure and teardown of partially built snapshots.
- [x] 17.4.7 **Review and generate.** Require the element schema, ordering,
  size sources, budgets, duplicate policy, copy direction and release
  points. Validate C declarations and reject ambiguous container pointers.
  Emit equivalent checked adapters from the reference and installed tools.
- [x] 17.4.8 **Verify bounds and isolation.** Exercise all three containers
  with zero, one, exact-limit and over-limit inputs. Use small fixtures
  and synthetic overflow counts. Mutate the original after snapshotting,
  test duplicate keys and failed last-element copies, and reconcile native
  frees, Meo owners and copied bytes after repeated callbacks.

**Exit.** List, map and set examples use independent, explicitly bounded
snapshots. Publish the supported element and direction matrix. No live
collection storage or ownership crosses into C.

### 17.5 — Opaque handles for class instances

- [x] 17.5.1 **Model identity.** Trace a local owner, an embedded child
  and a weak observer through [destruction and revalidation](language/ownership.md#32-weak-access-and-revalidation).
  Contrast a managed object with a [native resource](language/syntax.md#native-resource-ownership).
  Document why a managed address, strong pointer or retained callback
  context cannot serve as the C identity.
- [x] 17.5.2 **Decide the handle contract.** Propose a call-local opaque
  identifier for a pre-existing Meo target. Keep one owner and a weak
  observation. Decide allowed targets, null and expiry behavior, type
  matching, lookup authority and whether C may echo an existing ID.
  Scope the first case to read-only access and a value answer. Require
  separate approval for mutation, retention or object-valued results.
- [x] 17.5.3 **Check capabilities.** Define the exact weak reads permitted
  in named handlers and direct helpers. Preserve `w_` and `?.` behavior.
  Require explicit handling of an expired read before producing a non-null
  answer. Reject strong promotion, ownership transfer, escape through
  returns or fields, exposure of partially constructed targets, arbitrary
  methods and hidden captures. Do not add a general integer-to-object
  conversion.
- [x] 17.5.4 **Bind identity to the call.** Keep a bounded table in the
  active call scope. Distinguish the callback ticket from each object
  identity. Check runtime, task, thread, ticket, type, slot and generation
  before resolving a weak observation. Prevent reuse after wrap or expiry.
  Expose no managed address or control block to C.
- [x] 17.5.5 **Revalidate access.** Resolve only after the entry guards
  succeed. Recheck immediately before final access and after any potentially
  invalidating operation. Preserve expired weak reads and skipped work.
  Never cache a raw target across a call. Test destruction through an
  owning parent and replacement at the same logical position.
- [x] 17.5.6 **Retire observations.** Invalidate IDs before releasing weak
  metadata on success, partial registration, provider stop, failed answer,
  cancellation and unwind. Test multiple aliases to one target, arbitrary
  release order and late native use. Reconcile control blocks separately
  from the objects they observe. An ID must never delay destruction.
- [x] 17.5.7 **Review and generate.** Require explicit target type,
  permitted access, original owner, call lifetime and expiry action.
  Reject providers that store or forward IDs beyond the call. Keep
  vendor user-data conventions in an adapter. Verify the same decision
  and rejection location in the reference and installed generator.
- [x] 17.5.8 **Verify misuse and recovery.** Build a class-backed decision
  example and a plain-value control. Exercise expired, unknown, reused,
  wrong-type, cross-call and foreign-thread IDs without dereferencing
  invalid storage. Use fixed call-frame slots to eliminate table
  growth. Deny weak registration allocations and all further allocations
  while retiring entries. Demonstrate ordinary owner destruction and a
  clean subsequent call.

**Exit.** A native decision can consult an eligible existing instance
through a checked, expiring identity. No second owner, retained managed
address, leaked weak metadata or surviving lookup entry is permitted.

### Phase 17 verification and handoff

The [verification record](records/phase-17/ordered-replies.md) covers the
approved design, acquisition and cleanup paths, reproducible commands
and [measurements](records/phase-17/ordered-replies.json). Windows x64,
WSL Linux x64 and experimental macOS arm64 passed the quick tier, the
handwritten and generated CLI projects, and the 15 installed compatibility
groups. All 144 scalar pairs and the SQLite control passed. The ordered
suite matched 21 diagnostic cases across check, build and LSP. Each host
balanced 38 provider scopes and ended with zero live tracked bytes after
153 allocation attempts denied individually and persistently. The
cancellation probe preserved the uncommitted answer and retired its ticket.

The [installed workflow](../tests/harness/native_bind_tests.py) covered
pinned SQLite, Nuklear and LVGL, interrupted publication and offline
consumers. The [compatibility matrix](../tests/harness/native_bind_matrix.py)
skipped its optional archived LVGL repeat. The installed workflow checked
the same burst on a fresh package. Linux ran ASan, UBSan and leak detection.
macOS ran ASan and UBSan with leak detection disabled. Windows used
allocation and resource counters. No stress, live TCP, 10.10 rerun or
focused desktop input was included. Native memory extents and absence of
retention still require provider review.

## Phase 18 — Advanced C callback interoperability

**Complete. All 95 steps verified within the approved scope.** The [verification record](records/phase-18/advanced-replies.md)
covers design decisions, memory ownership, test commands and target
measurements. See the [Meo example](../tests/fixtures/reply18/main.meo),
[C header](../tests/fixtures/reply18/provider.h) and
[author reviews](../tests/harness/native_advanced_reply_tests.py).

The approved scope extends ordered `c_reply` with bounded positions,
record payloads, explicit copy budgets, typed collections and call-only
weak observations. Collection answers use a Boolean handler and a final
private output parameter. Scalar method edits and answers commit after
validation. Scoped closures stay under an enclosing Meo owner, including
queued delivery through `NativeCallback`. The [old forms](language/syntax.md#ordered-synchronous-replies)
and [registration rules](language/syntax.md#retained-native-callbacks)
remain compatible. Foreign threads may post copies. Blocking callbacks
lack an independent progress guarantee and remain disabled.

[18.4C](#184c--lists-of-strings-and-managed-structs) supports
[plain records of non-null strings](../tests/fixtures/reply18_text/main.meo)
through a flat UTF-8 view array. Reviews pin field names and order.
The bridge owns and drops each partial row. Optional and nested managed
fields, mixed ownership graphs and implicit class copies remain excluded.

**Verification**

Windows x64, Linux x64 through WSL and experimental macOS arm64 passed
the quick tier, installed author cases and focused projects in stages.
The advanced probe paired all 41 provider acquisitions and releases and
tested 259 allocation sites in both failure modes. The separate
[text-record probe](records/phase-18/advanced-replies.md#text-only-record-verification)
tested another 31 sites, including failure between two field copies.
Both ended with zero tracked bytes and zero pending entries. See the
[resource counts](records/phase-18/advanced-replies.md#copied-payloads-and-cleanup)
and [stack measurements](records/phase-18/advanced-replies.md#target-layouts-and-receiver-lifetime)
for the scope and limits of those checks.

| Milestone | First useful case | Required proof |
| --- | --- | --- |
| [18.1 Fixed arity](#181--generalize-fixed-arity) | Five or more callback arguments | Exact order and a bounded call frame |
| [18.2 Large records](#182--handle-large-records) | A record larger than 4 KiB | Verified layout and safe stack use |
| [18.3 Copy budgets](#183--configure-copy-budgets-and-stream-text) | A label or document larger than 1 MiB | Enforced limits and complete publication |
| [18.4 Collections](#184--generalize-collection-snapshots-and-results) | Typed lists, maps, sets and caller-owned results | Independent values or explicit weak observations |
| [18.5 Class access](#185--verify-class-methods-and-controlled-mutation) | Update a counter during a native decision | Verified effects and target revalidation |
| [18.6 Scoped closures](#186--support-scoped-capturing-closures) | Compare against a captured threshold | One environment owner and no escape |
| [18.7 Registrations](#187--own-retained-callback-registrations) | A widget subscription with application state | Stop, final acknowledgement and release |
| [18.8 Foreign threads](#188--deliver-foreign-thread-events-and-requests) | Receive work from a native worker | Isolate safety and a demonstrated path to progress |
| [18.9 Tooling](#189--integrate-generation-diagnostics-and-tooling) | Generate and diagnose a package end to end | Compiler, LSP and both author tools agree |
| [18.10 Verification](#1810--verify-real-packages-and-audit-cleanup) | Ship an offline consumer | Reproducible three-host evidence and rollback |

Build the common limits in 18.1–18.3 before expanding collections. Start
the 18.4H fault tests with 18.4A. Complete the observation rules in 18.4D–E
before permitting mutation. Prove scoped capture before retention, and
retirement before cross-thread delivery. Apply 18.9 to each feature as it
lands. Reserve 18.10 for integrated verification.

### Phase 18 design and acceptance rules

- Follow the [V1 rule hierarchy](language/specification.md#which-rule-governs).
  For each extension, reproduce the current result, compare the documented
  rule with the code and tests, then record the proposed behavior, rejected
  alternatives and compatibility impact. Obtain [explicit approval](history/legacy-roadmap.md#17-open-issues-and-approval-gates)
  before changing syntax, ABI, limits exposed to users, author review fields,
  ownership, handler effects or concurrency. Keep unresolved steps open.
- Preserve explicit `unsafe` calls and the `v_`, `s_`, `w_` and `e_` roles.
  Keep existing imports, scalar replies, ordered replies, queued callbacks,
  C exports and reviews compatible. Keep target-specific protocols in
  packages. No GC, implicit strong transfer, managed address passed to C,
  unbounded input allocation or exception unwinding across a C frame.
- **Memory safety blocks every milestone.** Name the owner, acquisition,
  last permitted access and release for each temporary, partial element,
  weak control, ID, registration, native handle, queue entry and result.
  Inject one-time and persistent failure at every allocation attempt.
  Exercise rejection, early stop, throw, cancellation, late completion
  and shutdown. Require exactly one release per acquisition, zero live
  tracked bytes and zero pending work after teardown. Mandatory cleanup
  must work with further allocation denied. Missing evidence blocks closure.
- Preserve status separately from the answer. Stage and validate outputs
  before a single commit after the final cancellation check. On failure
  preserve caller storage, lengths and the first failure. Stop further
  handler entry, allow native cleanup, expire the ticket and only then
  propagate. Record any native obligations that tests cannot enforce.
- Keep eligibility and effects in analysis, invocation data in
  [CompilerContext](../compiler/src/core/context/compiler_context.h) and
  typed emission in the [C writer](../compiler/src/codegen/c/emit_c_reply.c).
  Edit [readable runtime fragments](../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc)
  and regenerate snapshots. Exercise repeated compilation and LSP close.
  Require both a handwritten import with an independent C control and a
  generated package for every supported shape.
- Register cases in the [inventory](../tests/test_inventory.json). Start
  with the [quick tier](guides/verification.md). Create real projects with
  `meo create cli`, check, build, run and compare debug and release. Test
  Windows x64, WSL Linux x64 and experimental macOS arm64 sequentially.
  Keep package locks and the Windows guard. Stop on an alarm. Use supported
  sanitizers and separate skips from passes. No stress, live TCP or 10.10
  rerun without explicit authorization.

### 18.1 — Generalize fixed arity

- [x] 18.1.1 **Pin the baseline.** Repeat the [ordered tests](../tests/harness/native_ordered_reply_tests.py),
  [scalar matrix](../tests/harness/native_scalar_reply_tests.py) and
  [SQLite control](../tests/harness/native_sync_tests.py). Record a fifth
  provider argument and a fifth handler input failing independently.
  Save diagnostics, emitted C, timings and allocation counts.
- [x] 18.1.2 **Approve a resource policy.** Propose replacing the
  four-slot ceiling with checked limits on expanded C arguments, per-call
  storage, stack use and target feasibility. Distinguish logical slots
  from pointer/count groups, ticket and answer. Keep variadic calls out.
- [x] 18.1.3 **Represent the signature.** Trace the [parser](../compiler/src/frontend/parser_external.c),
  [declaration checks](../compiler/src/sema/sema.c) and [handler checks](../compiler/src/sema/sema_specialization.c).
  Preserve per-slot spans, exact order, arity, signedness and logical
  identity even when two C layouts coincide.
- [x] 18.1.4 **Lower and dispatch.** Stage [provider expressions](../compiler/src/lowering/emit_c_statement_bindings.c)
  once left to right. Size ID storage before native entry. Unwind earlier
  values on a late failure. Emit one checked bridge per reachable shape.
- [x] 18.1.5 **Match the header.** Verify the complete expanded prototype
  in Clang and both review paths. Reject ambiguous types, reordered
  mixed arguments and stale reviews. Preserve legacy spellings.
- [x] 18.1.6 **Verify the boundary.** Cover zero provider arguments, one
  handler input, four, five, the approved maximum and one beyond. Use
  synthetic oversized counts. Exercise a bad last Unicode scalar, a
  throwing final expression, repeated calls and wrong dispatch.

**Exit.** A provider can compute more than four ordered inputs. Both
the compiler and author tool explain any remaining resource limit.

### 18.2 — Handle large records

- [x] 18.2.1 **Measure copies.** Probe small, exactly 4 KiB and larger
  nested records on every ABI. Count by-value argument copies, return
  slots, local temporaries and aggregate stack cost in both build modes.
- [x] 18.2.2 **Choose the ABI explicitly.** Compare direct values with
  reviewed copy-in, copy-out and read-only pointer adapters. Heap scratch
  cannot eliminate copies required by a by-value C prototype. Keep the
  original signature intact and reject unsafe direct layouts.
- [x] 18.2.3 **Validate layout.** Extend [record checks](../tests/harness/native_types_tests.py)
  and [fixed-field tests](../tests/harness/native_fixed_fields_tests.py).
  Check tags, typedefs, offsets, alignment, extents, size arithmetic,
  nested fields and Unicode. Diagnose the first unsupported field path.
- [x] 18.2.4 **Bound staging.** Allocate aligned, tracked scratch before
  use. Initialize fields independently of padding. Reject null, short,
  misaligned and overflowing ranges before copying. Require stable
  provider storage and forbid escape of a borrowed view.
- [x] 18.2.5 **Publish safely.** Validate the full result and handle
  input/output overlap before writing. Release partial scratch on a late
  bad field, provider abort, cancellation and allocation failure.
- [x] 18.2.6 **Compare paths.** Link a separate C translation unit.
  Check an unchanged record, an edited nested array, concurrent storage
  demands within one signature, header drift and unchanged sentinels.

**Exit.** Publish a per-target table of direct, adapter-only and rejected
layouts, including peak temporary bytes and stack measurements.

### 18.3 — Configure copy budgets and stream text

- [x] 18.3.1 **Separate costs.** Replay the [Phase 17 measurements](records/phase-17/ordered-replies.md).
  Distinguish logical UTF-8 bytes, actual scratch and capacity, element
  counts, nesting depth, ID slots and outstanding queue storage.
- [x] 18.3.2 **Approve configuration.** Specify how authors request bounded
  increases and how compiler, target and application limits interact.
  Preserve existing defaults and reviewed packages. Reject contradictory,
  unrepresentable or unbounded requests before publication.
- [x] 18.3.3 **Share checked accounting.** Validate additions, products,
  alignment and cumulative charges before allocation or access. Account
  for simultaneous inputs, answers and partial copies. Return each charge
  on rollback, expiry or release. Test repeated calls for budget drift.
- [x] 18.3.4 **Extend whole-string copies.** Check null versus empty,
  embedded NUL, exact UTF-8 spelling and output capacity. Preserve the
  existing no-truncation, no-retry and unchanged-length failure contract.
- [x] 18.3.5 **Design streaming separately.** Compare pull-based chunks
  with a transactional sink. Define chunk ownership, progress, backpressure,
  split Unicode sequences, finalization and abort. Require a commit or
  rollback protocol for all-or-nothing delivery. Reject implicit re-entry.
- [x] 18.3.6 **Test limits.** Cover small configured budgets, exact fit,
  one byte over, an approved larger document, malformed final bytes and
  cancellation at each chunk boundary. Simulate extreme sizes without
  large allocations. Measure peak memory and verify cleanup after reuse.

**Exit.** Existing calls retain their limits. Larger copies and chunked
delivery expose their distinct lifetime, capacity and failure behavior.

### 18.4 — Generalize collection snapshots and results

Use the existing [list](language/syntax.md#lists), [map](language/syntax.md#maps),
[set](language/syntax.md#sets) and [collection ownership](language/collections.md)
rules. Track each element type separately for input, output, native layout,
hashability, ownership, expiry and release. An ordinary Meo list, an
[imported array](language/syntax.md#typed-byte-array-pointers) and a copied
callback snapshot have different lifetimes. Approval for one never implies
approval for the others.

| Work item | Proposed boundary |
| --- | --- |
| [18.4A](#184a--primitive-lists) | Copy typed scalar arrays |
| [18.4B](#184b--lists-of-unmanaged-structs) | Verify each record and preserve value semantics |
| [18.4C](#184c--lists-of-strings-and-managed-structs) | Copy managed fields explicitly |
| [18.4D](#184d--lists-of-weak-class-references) | Resolve scoped identities to weak observations |
| [18.4E](#184e--observe-embedded-class-lists) | Observe objects owned by the original list |
| [18.4F](#184f--nested-lists-maps-and-sets) | Bound recursive copies and preserve key semantics |
| [18.4G](#184g--collection-results-and-transactional-construction) | Commit complete answers to caller-owned destinations |
| [18.4H](#184h--collection-failure-and-lifetime-tests) | Prove cleanup and recovery at every partial state |

#### 18.4A — Primitive lists

- [x] 18.4A.1 Compare the current copied int64 list with typed native
  arrays. Record strides, alignment and conversion rules for all signed
  and unsigned widths, `bool`, `float32`, `float64` and `char4`.
- [x] 18.4A.2 Approve exact array/count groups, null and empty behavior,
  configurable count and byte budgets and read-only handler operations.
  Distinguish logical types such as `char4` and `uint32`.
- [x] 18.4A.3 Validate count × stride, range, alignment and scalar
  representation before publication. Track the private list before
  appending. Reject an invalid final element and retire the prefix.
- [x] 18.4A.4 Verify checked indexing, count and permitted searches in
  direct helpers. Reject mutation, escaping storage and hidden conversions.
  Preserve floating-point semantics across debug and release.
- [x] 18.4A.5 Compare a C sample processor with generated and handwritten
  handlers. Exercise integer extremes, signed zero, NaN, infinity,
  malformed Unicode, changed source bytes and a reviewed count above 1,024.

#### 18.4B — Lists of unmanaged structs

- [x] 18.4B.1 Build a point list and a list of rectangles containing
  nested records and fixed fields. Compare ordinary value reads, native
  array borrowing and the proposed independent callback copy.
- [x] 18.4B.2 Reuse 18.2 layout checks for the element and the complete
  array stride. Require a verified mapping for ordinary Meo structs.
  Reject hidden pointers, unions, bitfields and flexible tails.
- [x] 18.4B.3 Define the reviewed typed array/count ABI. Check the total
  byte range and every nested field. Preserve element order, value copies
  and target alignment. Never interpret record padding as data.
- [x] 18.4B.4 Construct into tracked private storage. Handle partial
  batches without exposing spare capacity. Verify local changes cannot
  update C input or another copy of the record.
- [x] 18.4B.5 Compare geometry results with an independent C program.
  Change a nested type or extent without changing overall size, corrupt
  the last field and confirm diagnostic location and package rollback.

#### 18.4C — Lists of strings and managed structs

- [x] 18.4C.1 Classify fields using the [capability tables](language/type-capabilities.md).
  Begin with strings and value records containing strings. Separate
  nullable fields, nested values and weak references from owned resources.
- [x] 18.4C.2 Approve length-delimited UTF-8 views and explicit record
  descriptors. Specify absent versus empty values and field release
  points. Keep raw Meo layouts, opaque resources and unreviewed pointers out.
- [x] 18.4C.3 Charge descriptors, elements and text to one aggregate
  budget. Validate every source range. Deep-copy each managed field,
  tracking both completed elements and the current partial record.
- [x] 18.4C.4 Verify independent reads after source mutation and release.
  Reuse 18.4D only for explicitly authorized weak fields. Reject hidden
  retention, graph cycles and implicit ownership changes.
- [x] 18.4C.5 Test repeated source pointers, embedded NUL, empty strings,
  malformed UTF-8 at the last field and failure between two field copies.
  Reconcile per-field destruction with the native input ledger.

#### 18.4D — Lists of weak class references

- [x] 18.4D.1 Trace `List<weak Person>` through duplicate references,
  automatic removal on expiry and iteration. Keep ambiguous `List<Person>`
  invalid for classes. Record how this differs from a single expired ID.
- [x] 18.4D.2 Approve a call-scoped ID array and explicit rules for order,
  duplicate aliases, expired entries and positional correspondence. Use
  a separate representation if a provider requires stable holes.
- [x] 18.4D.3 Register only existing authorized targets. Bound ID and weak
  metadata storage, disallow serial reuse or wrap and revoke a partially
  built table on failure. Keep native IDs distinct from tickets.
- [x] 18.4D.4 Resolve IDs only after checking call, thread, task, type and
  lifetime. Revalidate on access. Reject forged, stale and wrong-class
  IDs before exposing any collection. Never promote a weak observation.
- [x] 18.4D.5 Exercise repeated aliases, removal during observation,
  expiry before dispatch, cross-call replay and foreign-thread misuse.
  Prove that registrations never postpone destruction of the target.

#### 18.4E — Observe embedded class lists

- [x] 18.4E.1 Build a `List<embed Person>` under one owner. Trace fresh
  construction, replacement, removal, clear and destruction through an
  owning parent. Record when each weak observation becomes invalid.
- [x] 18.4E.2 Approve projecting live children to the weak observations
  from 18.4D. Preserve the original list as sole owner. Forbid extraction,
  insertion of an existing owner and implicit cloning of the subtree.
- [x] 18.4E.3 Bind IDs to object identity, never list positions or
  addresses. Distinguish a replacement at the same index from its
  predecessor. Respect active iteration and structural mutation rules.
- [x] 18.4E.4 Revalidate the parent, list and target after invalidating
  operations. Verify skipped work on expiry and normal bounds errors
  for a live receiver. Discard late observations after teardown.
- [x] 18.4E.5 Test replacement failure preserving the old child, parent
  destruction, aliases and interrupted registration. Count child
  destruction, weak releases and revoked IDs independently.

#### 18.4F — Nested lists, maps and sets

- [x] 18.4F.1 Compare current int64 snapshots with [isolate snapshots](language/concurrency.md#11-isolates-and-communication)
  and collection exports. List eligible map keys, values and set elements.
  Preserve hashability rules, including rejection of float keys.
- [x] 18.4F.2 Specify typed keys and values with matching lengths,
  insertion order, duplicate rejection, missing-key handling and null
  policy. Require explicit ownership at each nesting level.
- [x] 18.4F.3 Define bounded descriptors for nested rows and tables.
  Validate depth, node count, products, offsets and cumulative bytes.
  Reject cycles and unsupported identity graphs before traversal can
  exhaust the stack or repeatedly expand shared data.
- [x] 18.4F.4 Construct children under tracked owners. Preserve list order
  and map/set equality rules. If value construction fails after key
  acquisition, release the key, current child and completed prefix.
- [x] 18.4F.5 Test ragged and empty rows, duplicate keys and set members,
  inconsistent lengths, shared inputs and exact depth boundaries. Verify
  independent results against C and ordinary Meo controls.

#### 18.4G — Collection results and transactional construction

- [x] 18.4G.1 Separate Meo answers copied into C-owned destinations from
  C data used to populate an existing Meo destination. Approve the
  direction, capacity, lengths, release API and failure status for each.
- [x] 18.4G.2 Stage complete value lists, maps and sets privately. Validate
  every field, capacity, alias and overlapping output range. Commit bytes
  and counts together after the exit checkpoint. Never return a strong list.
- [x] 18.4G.3 For object results allow only authorized existing IDs
  within their approved lifetime. Revalidate each before commit. Reject
  invented IDs, escaped call IDs and returned managed addresses.
- [x] 18.4G.4 Design caller-owned embedded construction from validated
  value descriptions. Build fresh children under their final owner using
  unpublished storage. Require a viable atomic replacement operation,
  constructor safety and iteration checks before enabling this path.
- [x] 18.4G.5 Fail the last constructor, last allocation and final
  validation. Preserve the prior destination and its observers on failure.
  On success invalidate displaced observations and destroy old children
  exactly once. Document the boundary of rollback for external effects.

#### 18.4H — Collection failure and lifetime tests

- [x] 18.4H.1 Build a shared case table for 18.4A–G by element, direction,
  owner, host and failure point. Record expected copies and releases.
  Include direct imports, generated consumers and raw ABI controls.
- [x] 18.4H.2 Instrument descriptor storage, payload bytes, initialized
  fields, keys, children, weak controls, IDs and output buffers separately.
  Include a negative control that proves missing cleanup is detected.
- [x] 18.4H.3 Deny each allocation once and persistently. Cover partial
  acquisition of the first, middle and last element, failure during table
  growth and cleanup with all further allocation denied.
- [x] 18.4H.4 Force stop, exception, cancellation before and after commit,
  expiry and shutdown. Check output sentinels, release order, unchanged
  prior builds and a clean subsequent invocation.
- [x] 18.4H.5 Publish the per-host support and rejection matrix, peak
  storage, copied bytes and final counters. Enable a shape only after it passes
  its own lifetime checks.

**18.4 exit.** All eight items have evidence. A value copy, weak
observation and freshly constructed embedded element each retain their
own ownership rules. No collection storage or managed owner escapes.

### 18.5 — Verify class methods and controlled mutation

- [x] 18.5.1 **Pin current behavior.** Compare a read-only scalar field,
  a getter and a counter increment through an expiring ID. Record current
  rejection sites and the [weak revalidation rules](language/ownership.md#32-weak-access-and-revalidation).
- [x] 18.5.2 **Approve effects separately.** Begin with verified read-only
  methods. Specify exactly which receivers, fields and operations may
  later change. Decide whether updates are staged or immediately visible,
  including what a later throw, stop or cancellation can leave observable.
- [x] 18.5.3 **Check the full call graph.** Prove visibility, exact method
  target, argument types and transitive effects. Reject unproven virtual
  calls, suspension, recursion, unsafe re-entry, owner promotion, capture
  and unrelated shared mutation.
- [x] 18.5.4 **Revalidate at use.** Evaluate arguments once, preserve skipped
  evaluation on expiry and resolve the receiver again after invalidating
  work. Never cache a managed address across calls or expose partial objects.
- [x] 18.5.5 **Implement the approved commit rule.** Check arithmetic,
  aliasing and cancellation before committing staged writes. Keep C answer
  publication separate from application-side effects. Reject operations
  whose failure semantics cannot be guaranteed.
- [x] 18.5.6 **Exercise a widget decision.** Test an expired receiver,
  repeated aliases, replacement during argument evaluation, checked
  overflow, a later failed answer and successful recovery.

**Exit.** Authors can identify which methods can run, what state can change
and which side effects survive each failure.

### 18.6 — Support scoped capturing closures

- [x] 18.6.1 **Trace existing closures.** Compare [callable ownership](language/functions-and-closures.md#callable-ownership)
  with the named handler path. Reproduce a threshold comparison using
  copied values and a guarded object observation.
- [x] 18.6.2 **Approve a capture matrix.** Specify explicit creation,
  lifetime and permitted captures for scalars, strings, eligible structs
  and weak references. Preserve bans on strong or embedded captures,
  reference capture of locals, native pointers and returning closure owners.
- [x] 18.6.3 **Prove non-escape.** Verify the closure body and direct
  helpers under the same effect policy as a named handler. Reject storage
  by C, indirect unknown targets and use after the enclosing call.
- [x] 18.6.4 **Stage the environment.** Account for each captured copy or
  weak control. Retain one explicit Meo owner. Give native code only the
  typed entry and ticket. Unwind partial captures if creation fails.
- [x] 18.6.5 **Protect active invocation.** Keep invocation state valid if
  an observation expires. Invalidate dispatch before releasing the final
  environment. Test rejection of recursive entry and stale tickets.
- [x] 18.6.6 **Verify lifetime.** Change the original value after capture,
  destroy an observed parent, throw on a second invocation and cancel with
  an answer staged. Check every capture release and ordinary closure regressions.

**Exit.** A scoped callback can use approved captures without passing a
closure address to C or transferring its owner.

### 18.7 — Own retained callback registrations

- [x] 18.7.1 **Model registration.** Trace [current subscriptions](language/syntax.md#retained-native-callbacks)
  through creation, immediate post, start failure, active dispatch, close,
  stop and final acknowledgement. Identify the owner at each transition.
- [x] 18.7.2 **Approve retention explicitly.** Specify registration-scoped
  weak IDs and any owned closure environment. Separate queued notifications
  from providers that need an immediate answer. Keep Phase 17 tickets
  call-only. Require a proven unregister and final-access protocol.
- [x] 18.7.3 **Acquire safely.** Reserve bounded registration and queue
  capacity before start. Support a post during start and rollback of a
  failed start only after native access has ceased. Prevent ID reuse.
- [x] 18.7.4 **Coordinate close.** Reject new work, request stop once and
  track in-flight posts and dispatches. Handle close from inside a handler,
  cancellation and repeated close without waiting on the current callback.
- [x] 18.7.5 **Retire after final access.** Drain or discard pending work
  by the approved rule. Release native context, weak metadata, payloads
  and captures only when their users have finished. A timeout cannot prove
  native access ended. Exclude providers without a safe completion signal.
- [x] 18.7.6 **Prove independence.** Extend [registration tests](../tests/harness/native_event_registration_tests.py)
  with two subscriptions, owner destruction, delayed acknowledgement,
  competing posts, failed setup and shutdown. Reconcile starts and stops
  separately from successful registrations and acknowledgements.

**Exit.** Closing one subscription leaves the other usable. No handle,
environment, weak registration or queued payload survives acknowledged teardown.

### 18.8 — Deliver foreign-thread events and requests

- [x] 18.8.1 **Classify providers.** Separate same-thread immediate replies,
  queued notifications, asynchronous requests and native callers that must
  block for an answer. Draw the wait dependencies for each example.
- [x] 18.8.2 **Extend copied events.** Review multi-argument payloads,
  admission status, ordering, full and closed behavior. Reserve byte and
  entry capacity before accepting a post. Dispatch only on the owner.
  Validate against the [existing queue tests](../tests/harness/native_event_queue_tests.py).
- [x] 18.8.3 **Design request and reply.** Use an approved copied message,
  request identity and a single completion decision. Specify cancellation,
  timeout, late replies, queue refusal and final release. Never let a late
  result write through a caller buffer that has expired.
- [x] 18.8.4 **Evaluate a dedicated callback isolate.** Compare owner
  dispatch with an independently serviced execution context under the
  [isolation rules](language/concurrency.md#11-isolates-and-communication).
  Permit only eligible copied messages. No shared objects, weak controls,
  live stacks or captured closure environments across isolates.
- [x] 18.8.5 **Gate blocking replies on progress.** Model a blocked
  originating worker, a callback under a provider lock and a worker
  waiting on its own queue. A second isolate may share the same
  worker. Require explicit scheduling approval and a demonstrated way to
  complete or abort independently. Reject unsatisfied cases before entry.
- [x] 18.8.6 **Coordinate shutdown.** Follow [native shutdown rules](language/concurrency.md#native-blocking-and-shutdown).
  Stop admission, wake waiters, cancel pending work and wait for final
  native access before freeing shared request storage. Never hold a
  registry lock while calling provider or handler code.
- [x] 18.8.7 **Test deterministically.** Use bounded local providers and
  barriers for competing completion, cancellation, full queues, late
  posts and shutdown. Model circular waits without hanging the host.
  Verify zero workers, waiters, pending requests and payload bytes.

**Exit.** Publish which callbacks can queue, request a reply or block.
Keep direct foreign-thread entry into an existing Meo task prohibited.
Leave any unproven blocking mode open.

### 18.9 — Integrate generation, diagnostics and tooling

- [x] 18.9.1 **Pin reviewed inputs.** Extend [shared contracts](../scripts/native_contracts.py)
  for approved shapes, budgets, effects, retention, thread and release
  obligations. Preserve old reviews under their original rules. Require
  re-review after relevant header, layout or lifetime changes.
- [x] 18.9.2 **Generate equivalent bindings.** Update the [reference renderer](../scripts/native_bindings.py)
  and rebuild [standalone meo-bind](../scripts/build_bind.py). Compare
  declarations, adapters, source mappings and rejection locations.
  Require author review of ownership and an adapter when direct binding is unsafe.
- [x] 18.9.3 **Keep errors actionable.** Report the offending slot, field
  path, capture, limit or operation at its source span. Compare `check`,
  `build` and LSP with valid, invalid and repaired documents. Preserve
  read-only analysis and the first failure through cleanup.
- [x] 18.9.4 **Check editor and debugger behavior.** Verify highlighting,
  signature help, hover and navigation for approved syntax. Keep generated
  bridge frames mapped to user code. Test pause, resume and invalidation
  without retaining environments or invoking handlers for inspection.
- [x] 18.9.5 **Protect publication.** Fail a changed review, generation,
  compile, link and interrupted publication. Preserve the last executable,
  library, lock, approved review and usable package. Rebuild offline from a
  relocated installation with no author tool in the consumer path.
- [x] 18.9.6 **Document the workflow.** Update the [author guide](guides/native-review.md),
  examples, test inventory and diagnostic controls for each verified case.
  Keep compiler support, generated adapters and manual review distinct.

**Exit.** An author can reproduce a binding, diagnose a rejection and
deliver a package through the existing project pipeline.

### 18.10 — Verify real packages and audit cleanup

- [x] 18.10.1 **Choose pinned workloads.** Reuse SQLite, Nuklear and LVGL
  from the [installed workflow](../tests/harness/native_bind_tests.py).
  Map actual library operations to the new capabilities. Use independent
  C fixtures for gaps and label synthetic cases separately.
- [x] 18.10.2 **Compare results.** Build handwritten and generated packages
  with the same headers and options. Compare rows, geometry, pixels,
  callback order, errors and release traces with direct C on each host.
  Keep vendor-specific code outside the compiler and standard library.
- [x] 18.10.3 **Run compatibility checks.** Repeat the quick tier,
  [installed matrix](../tests/harness/native_bind_matrix.py), all 144
  scalar pairs, Phase 17 controls, queued events and frozen C clients.
  Verify debug and release behavior, interrupted publication and rollback.
- [x] 18.10.4 **Audit memory.** Combine 18.4H with registration, closure,
  request and compiler teardown probes. Require verified failure detection,
  zero final counters, supported sanitizer results and a clean subsequent
  call. Report uninstrumented vendor allocations and unverified promises.
- [x] 18.10.5 **Measure costs.** Compare matched builds with 18.1.1.
  Report generated and handwritten C bytes, executable size, emission
  and compile/link times separately, callback latency, copy volume, peak
  stack and heap use, and queue occupancy. Investigate regressions.
- [x] 18.10.6 **Publish the handoff.** Record commands, host versions,
  decisions, direct and adapter-only support, deferred forms and known
  risks. Run [architecture checks](../tests/harness/check_architecture.py)
  for boundary changes and [documentation checks](../scripts/check_docs.py).
  Update the [specification](language/specification.md), [status](guides/status.md),
  [platform matrix](architecture/platform-support.md#current-platform-matrix)
  and roadmap only for verified behavior.

**Exit.** Every enabled form has an approved contract, a reproducible
consumer, per-host results and complete cleanup evidence. Record skipped,
unsupported and failed checks separately. Headless GUI evidence leaves
the focused Mac window check in [15.2H.4](#152h--verify-an-interactive-desktop-window)
open.

## Phase 19 — Practical C interoperability

See [C interop status](guides/c-interop-status.md) for the post-Phase 19
assessment, remaining limitations and criteria for future work.

**Complete for the approved scope.** The [Phase 19 evidence](records/phase-19/practical-interop.md#implementation-and-verification)
records the baseline, approved contracts and sequential Windows x64,
WSL Linux x64 and experimental Mac arm64 results. Ordered handlers
can iterate direct scalar list snapshots and inspect a sole read-only
`borrow bytes` input. The installed `meo-bind draft` command starts a
review without approving any provider promises. Nested and helper loops,
escaping views and automatic approval carryover remain excluded.
See the [Phase 18 measurements](records/phase-18/advanced-replies.md)
for comparison. Small
package-owned C adapters remain appropriate for toolkit conventions,
threading and native lifetimes. Keep vendor logic out of the compiler
and standard library. Application developers should only need Meo.

| Milestone | Primary work | Acceptance example |
| --- | --- | --- |
| [19.1](#191--bounded-iteration-in-synchronous-replies) | Compiler analysis and cleanup | Sum an arbitrary admitted list in a synchronous handler |
| [19.2](#192--scoped-zero-copy-buffer-access) | Compiler, runtime and native ABI | Inspect a frame without copying its payload |
| [19.3](#193--simpler-binding-review-and-generation) | Author tooling and documentation | Turn a header into a reviewed package with fewer manual edits |

### Phase 19 acceptance rules

- Follow the [V1 hierarchy](language/specification.md#which-rule-governs)
  and [approval gates](history/legacy-roadmap.md#17-open-issues-and-approval-gates).
  The three scoped changes were approved. Obtain further decisions before
  changing handler effects, syntax, lifetime, ABI, limits, review schemas
  or public commands. Preserve existing programs and reviewed packages.
- Keep ownership visible, checked arithmetic and indexing intact, and
  native calls explicitly unsafe. No GC, implicit strong transfer, escaped
  borrows, foreign-thread entry or exception unwinding through C.
- For each milestone identify owners, acquisitions, last use and release.
  Deny each observed allocation once and persistently. Exercise partial
  setup, failure, early exit and shutdown with further allocation denied.
  Require balanced releases, zero live tracked bytes and pending work,
  a negative control that detects missed cleanup and a successful retry.
  Preserve the first diagnostic and all previously published artifacts.
- Register regressions in the [inventory](../tests/test_inventory.json).
  Start with the [quick tier](guides/verification.md). Create real projects
  with `meo create cli`, check, build and run in debug and release. Compare
  direct C controls, handwritten imports and generated packages where
  applicable. Run Windows x64, WSL Linux x64 and experimental macOS arm64
  sequentially with existing locks and guards. Stop on alarms. Report
  sanitizer coverage, unsupported checks and skips separately. No stress,
  live TCP or 10.10 reruns without explicit authorization.
- Before closing each milestone, publish per-host evidence and limitations,
  update the affected language and author guides, status and roadmap, and
  run documentation and applicable architecture and distribution checks.

### 19.1 — Bounded iteration in synchronous replies

- [x] 19.1.1 **Reproduce the restriction.** Extend the
  [callback project controls](../tests/harness/native_practical_tests.py)
  with an ordinary list sum and the same loop in an ordered reply.
  Record current check, build and LSP diagnostics and a direct C result.
- [x] 19.1.2 **Decide eligibility.** Review the existing `for ... in`
  rules against [ordered replies](language/syntax.md#ordered-synchronous-replies).
  Propose read-only scalar list snapshots first. Decide separately on
  records, strings, maps, sets, nested rows and weak observations.
  Keep unsupported sources and open-ended loops rejected.
- [x] 19.1.3 **Bound total work.** Define how admitted counts, repeated
  loops, nesting and direct helpers contribute to a single dispatch.
  Include element copy cost. Prove finite work with checked arithmetic
  or reject the shape. Review any new limit and its failure semantics.
- [x] 19.1.4 **Verify effects.** Extend the
  [handler checker](../compiler/src/sema/sema_specialization.c) to trace
  sources and aliases through helpers. Reject structural mutation,
  escaping elements, recursion, suspension and reentry at the offending
  span. Preserve existing restrictions on staged writes.
- [x] 19.1.5 **Reuse ordinary loop lowering.** Evaluate the source once,
  preserve iteration order and checked operations, and release each
  iteration's local values and iterator guards exactly once. Check
  fallthrough, break, continue, permitted labels, return and throw.
- [x] 19.1.6 **Protect the commit.** Exercise overflow, late failure and
  cancellation with an answer and a scalar edit staged. Preserve caller
  buffers, lengths and receiver state on failure. Confirm that provider
  cleanup finishes before Meo resumes or propagates an error.
- [x] 19.1.7 **Check boundaries and diagnostics.** Test empty, singleton,
  exact limit, first excess, early exit and disguised unbounded helpers.
  Compare check, build and repaired LSP documents. Rerun ordinary
  [labeled loops](../tests/harness/labeled_loop_tests.py) and old replies.
- [x] 19.1.8 **Measure and publish.** Compare the same reduction in C and
  Meo. Report dispatch latency, allocations, copied bytes and peak stack
  separately. Document accepted forms, cost rules and rejection examples.

**Exit.** A synchronous handler can process every element of an admitted
snapshot without unrolling it or weakening the call and cleanup rules.

### 19.2 — Scoped zero-copy buffer access

- [x] 19.2.1 **Identify the missing direction.** Measure existing
  [native views](language/syntax.md#bounded-native-views),
  [outbound buffer arguments](language/syntax.md#synchronous-native-buffer-arguments)
  and copied replies. Trace a C-owned frame that Meo needs to read
  during a callback. Record the current adapter and copy costs.
- [x] 19.2.2 **Approve the borrow contract.** Compare reusing existing
  view operations with a distinct scoped parameter. Start with contiguous,
  read-only bytes valid only for the synchronous dispatch. Specify pointer,
  length, empty ranges, expiry, thread and provider obligations. Preserve
  explicit copy semantics and existing copy limits.
- [x] 19.2.3 **Prove lifetime and alias safety.** Require stable backing
  and exclude writes through other aliases, resize, move, release and
  overlapping writable outputs while borrowed. Separate enforceable Meo
  checks from native promises. Require an explicit copy or adapter when
  the lifetime cannot be guaranteed.
- [x] 19.2.4 **Reject escape in analysis.** Track derived ranges and
  helper parameters. Reject returns, field or collection storage, closure
  capture, suspension, queueing and forwarding to retaining APIs. Verify
  diagnostics for indirect escapes and keep state invocation-local.
- [x] 19.2.5 **Implement checked access.** Validate nullability, length
  conversions, alignment and address arithmetic before access. Check
  subranges by subtraction. Bind access to the active call and invalidate
  every derived view before returning control to C. Never free C-owned bytes.
- [x] 19.2.6 **Exercise teardown.** Extend the
  [view](../tests/fixtures/native_view_tests.py) and
  [buffer](../tests/fixtures/native_buffer_tests.py) probes. Cover empty,
  last-byte, one-past-end, forged sizes, stale tickets, nested entry,
  throw, cancellation and partial setup. Check invalidation before native
  release without dereferencing freed storage.
- [x] 19.2.7 **Verify bindings.** Match C pointer constness and length
  types against the target header. Require explicit review of stability,
  non-retention and release timing. Compare handwritten and generated
  imports, wrong-header rejection, LSP recovery and publication rollback.
- [x] 19.2.8 **Demonstrate zero payload copies.** Compare identical
  frame reads through a copy and a borrow at several bounded sizes.
  Instrument backing identity, bytes copied, descriptor allocations,
  peak storage and latency. Simulate extreme counts without allocating
  large buffers. Publish when copying remains necessary.

**Exit.** An approved native range can be read in place with checked
access, no payload-sized staging allocation and no usable view after exit.

### 19.3 — Simpler binding review and generation

- [x] 19.3.1 **Measure author effort.** Replay the
  [installed workflow](guides/native-review.md#installed-c-author-workflow)
  for a small header and the pinned SQLite, Nuklear and LVGL samples.
  Count manual decisions, edited fields, commands, handwritten C and
  failed iterations separately from generated output.
- [x] 19.3.2 **Classify evidence.** Separate header facts such as target
  layout, scalar widths and pointer depth from author promises about
  ownership, extent, retention, threading, cancellation and final access.
  Include callback protocols and any approved 19.2 borrows.
- [x] 19.3.3 **Decide the workflow.** Prototype a draft from inspection
  using the existing [review process](guides/native-review.md#from-inspection-to-a-scalar-binding).
  Show direct candidates, generated adapters, unresolved decisions and
  exclusions with source locations. Obtain approval for interface changes.
- [x] 19.3.4 **Generate deterministic drafts.** Fill only verifiable facts.
  Keep unresolved promises explicit and block publication until reviewed.
  Never infer ownership from names or constness. Keep approval separate
  from generation and preserve existing review files.
- [x] 19.3.5 **Handle upgrades.** Diff a changed header, provider version,
  target and build configuration. Invalidate affected decisions including
  dependent layouts and callbacks. Preserve unaffected work only when
  its evidence still matches. Never silently approve a changed contract.
- [x] 19.3.6 **Keep one implementation.** Reuse the
  [contract validator](../scripts/native_contracts.py) and
  [renderer](../scripts/native_bindings.py) in the installed author tool.
  Compare normalized decisions, generated files and diagnostics. Keep
  author logic outside compiler analysis and consumer builds.
- [x] 19.3.7 **Test failure and recovery.** Extend the
  [author](../tests/harness/native_author_tests.py) and
  [delivery](../tests/harness/native_delivery_tests.py) suites with
  conflicting decisions, stale inputs, interruption and allocation denial.
  Verify atomic publication, unchanged approvals, no orphaned subprocesses,
  temporary directories or locks, and a successful offline retry.
- [x] 19.3.8 **Repeat the author study.** Build independent CLI consumers
  from relocated packages without an author tool on the consumer path.
  Compare results and cleanup with the baseline. Publish before-and-after
  effort, remaining C responsibilities and a worked header-to-package guide.

**Exit.** Authors can generate a working package with fewer manual edits
while every safety-sensitive promise remains explicit and auditable.

## Phase 19A — Final declarations and single assignment

**Complete for the approved value subset.** Windows x64, WSL Linux x64
and experimental macOS arm64 passed the project, cleanup, editor protocol
and interoperability checks. See the
[decisions and host evidence](records/phase-19a/final-values.md).

### Design direction

Use `final` for single assignment and keep `const` for existing native
read-only contracts. A successful initialization fixes the binding.
Initializing to `null` counts. Preserve ordinary value copying, ownership
roles, weak expiry and deterministic destruction.

```meo
module sizes;
public final int64 v_kib = 1024;
public final int64 v_mib = 1024 * v_kib;
```

```meo
class Player {
    public static final int64 v_maxHealth = 100;
    final int64 v_id;

    constructor(int64 v_id) {
        this.v_id = v_id;
    }
}
```

| Context | Approved rule |
| --- | --- |
| Module | Public or private. Require a compile-time initializer, including for imported dependencies. |
| Local | Permit runtime initialization such as `final string v_name = getUserName();`. Fold eligible expressions without changing observable behavior. |
| Class instance | Initialize at declaration or exactly once on every successful constructor path. |
| Class static | Keep existing isolate-local lazy initialization. |
| Values | Cover primitive values, strings, enums, flags and eligible nullable forms. |
| Struct | Protect the value and nested value fields from mutation. Allow ordinary independent copies. Require recursively constant-compatible fields for compile-time storage. Runtime managed copies keep existing cleanup. |

**Approved scope.** Contextual `final` applies to initialized value locals,
value parameters, module values and fields. Reject `s_`, `w_` and `e_`
modifiers and mutating value receivers. Allow positional constant-compatible
records without arbitrary constructor execution, verified positive named
array bounds and opt-in public constant generation.

**Out of scope.** General-purpose `const`, deep object freezing, immutable
class hierarchies, read-only method qualifiers, arbitrary user code at
compile time, a general interpreter, changes to native resource ownership,
strong transfer or garbage collection.

### Acceptance rules for every milestone

- Compare the [ownership rules](language/ownership.md), [syntax](language/syntax.md),
  compiler and tests before changing semantics. Keep analysis independent of
  C emission. Store per-invocation state in [CompilerContext](../compiler/src/core/context/compiler_context.h).
- Begin with the [quick tier](guides/verification.md). Register tests in
  the [inventory](../tests/test_inventory.json). For each user-visible change,
  create a real project with `meo create cli`, build and run it or exercise
  the affected command. Include low-level probes where appropriate.
- Require zero live tracked allocations after success, rejection, partial
  construction, exception, cancellation and shutdown. Deny each observed
  allocation once and persistently. Verify cleanup can finish without
  further allocation. Include negative controls for missed cleanup.
- Preserve the first diagnostic, source span and previous executable or
  library on failure. Compare check, build and repaired editor documents.
  Debug and release must agree on checked arithmetic and floating point.
- Keep package locks and the Windows guard. Compile serially on Windows
  x64, WSL Linux x64 and experimental macOS arm64. Stop on alarms.
  No stress, live TCP or 10.10 reruns without explicit authorization.
  Record evidence and remaining limitations before checking off work.

### 19A.1 — Design and baseline

- [x] 19A.1.1 Trace declarations, assignment checks and existing initialization analysis.
- [x] 19A.1.2 Trace struct copying, inheritance, constructors and static initialization.
- [x] 19A.1.3 Inventory native `const` uses and record their current diagnostics and ABI.
- [x] 19A.1.4 Search source, package, editor and generated fixtures for identifiers named `final`.
- [x] 19A.1.5 Decide contextual versus reserved wording and document compatibility tests.
- [x] 19A.1.6 Approve the eligibility table, modifier order, delayed locals and initialization rules.
- [x] 19A.1.7 Map ownership, last use and cleanup on every normal and exceptional exit.
- [x] 19A.1.8 Capture per-host compile time, generated C size, runtime and allocation baselines.

### 19A.2 — Frontend representation

- [x] 19A.2.1 Recognize `final` only in approved contexts and preserve existing identifiers as decided.
- [x] 19A.2.2 Parse local declarations with explicit types and existing prefixes.
- [x] 19A.2.3 Parse module declarations with private and public visibility.
- [x] 19A.2.4 Represent struct and class field modifiers separately from binding ownership.
- [x] 19A.2.5 Parse static class properties and verify modifier ordering.
- [x] 19A.2.6 Retain modifier, name and initializer spans for diagnostics and tooling.
- [x] 19A.2.7 Reject duplicate modifiers, invalid combinations and unsupported declaration sites.
- [x] 19A.2.8 Update grammar and add positive, negative and recovery parser fixtures.

### 19A.3 — Single-assignment analysis

- [x] 19A.3.1 Track uninitialized, definitely initialized and possibly initialized states.
- [x] 19A.3.2 Reject direct reassignment, including a second write after null initialization.
- [x] 19A.3.3 Reject compound and increment or decrement writes wherever supported.
- [x] 19A.3.4 Check conditional writes, nested targets and indirect writable aliases.
- [x] 19A.3.5 Merge branch states and diagnose reads before definite initialization.
- [x] 19A.3.6 Check loop back edges, breaks, continues and early returns per binding lifetime.
- [x] 19A.3.7 Model throw, catch and finally paths without treating failed initialization as success.
- [x] 19A.3.8 Verify closure captures, async suspension and cancellation preserve assignment state.
- [x] 19A.3.9 Report the invalid access and original declaration with matching CLI and LSP locations.

### 19A.4 — Compile-time expression evaluation

- [x] 19A.4.1 Inventory existing folding and share checked operations with runtime semantics.
- [x] 19A.4.2 Evaluate typed literals and references to eligible declarations.
- [x] 19A.4.3 Check integer widths, signedness, arithmetic and shifts.
- [x] 19A.4.4 Verify floating-point rounding, exceptional values and target consistency.
- [x] 19A.4.5 Support logical short-circuiting, comparisons and approved conversions.
- [x] 19A.4.6 Evaluate enum and flag expressions under existing type rules.
- [x] 19A.4.7 Diagnose overflow, invalid conversions and division errors at the responsible expression.
- [x] 19A.4.8 Detect cycles with a dependency chain and release evaluator scratch state.
- [x] 19A.4.9 Reject side effects, runtime calls and unsupported operations in required constant contexts.
- [x] 19A.4.10 Compare folded and runtime results in debug and release on all three hosts.

### 19A.5 — Module declarations and imports

- [x] 19A.5.1 Resolve private module values across source files.
- [x] 19A.5.2 Export public values with type and origin information.
- [x] 19A.5.3 Exercise explicit imports, qualified references and aliases.
- [x] 19A.5.4 Check visibility, duplicate names, shadowing and prefix rules.
- [x] 19A.5.5 Resolve dependencies independently of file order across packages.
- [x] 19A.5.6 Report cross-module cycles with actionable source locations.
- [x] 19A.5.7 Verify immutable storage is safe across isolates without shared mutable state.
- [x] 19A.5.8 Check deterministic generated C and elimination of unused declarations.

### 19A.6 — Strings and managed values

- [x] 19A.6.1 Audit literal representation, materialization, copying and destruction.
- [x] 19A.6.2 Emit immutable compile-time strings without dynamic initialization.
- [x] 19A.6.3 Track runtime-initialized final strings using ordinary owners.
- [x] 19A.6.4 Copy into mutable locals and verify independent subsequent changes.
- [x] 19A.6.5 Reject writes and verify static storage is never freed.
- [x] 19A.6.6 Exercise returns, throws, cancellation and partial initialization.
- [x] 19A.6.7 Deny each observed string allocation once and persistently.
- [x] 19A.6.8 Assert balanced releases and zero tracked bytes after shutdown and retry.

### 19A.7 — Structs

- [x] 19A.7.1 Support primitive-only structs and existing value-copy semantics.
- [x] 19A.7.2 Validate nested constant-compatible fields recursively.
- [x] 19A.7.3 Support literal string fields without dynamic ownership in static storage.
- [x] 19A.7.4 Initialize runtime managed structs through existing construction paths.
- [x] 19A.7.5 Reject direct and nested writes into a final value.
- [x] 19A.7.6 Check mutating receivers, indexed writes and writable aliases.
- [x] 19A.7.7 Copy into mutable values and verify the original stays unchanged.
- [x] 19A.7.8 Verify weak expiry, collection behavior and field cleanup without deep freezing.
- [x] 19A.7.9 Inject failures during construction and copying and check partial cleanup.
- [x] 19A.7.10 Verify approved field construction never executes arbitrary constructors at compile time.

### 19A.8 — Class fields and constructors

- [x] 19A.8.1 Support declaration-initialized instance fields.
- [x] 19A.8.2 Recognize direct constructor initialization of the current instance.
- [x] 19A.8.3 Require definite initialization on all successful constructor exits.
- [x] 19A.8.4 Reject premature reads and exposure of partially initialized fields.
- [x] 19A.8.5 Reject repeated initialization including declaration plus constructor writes.
- [x] 19A.8.6 Reject initialization through ordinary methods or unrelated receivers.
- [x] 19A.8.7 Check inherited fields and base constructor responsibilities.
- [x] 19A.8.8 Verify [explicit class copies](language/class-copy-and-field-prefixes.md) preserve final values and create fresh identities.
- [x] 19A.8.9 Test approved static initialization, cycles, failure and isolate-local state.
- [x] 19A.8.10 Verify failed constructors, destruction and static shutdown release each owner once.

### 19A.9 — Ownership decisions and integration

- [x] 19A.9.1 Decide whether redundant `final s_` is rejected given permanent strong bindings.
- [x] 19A.9.2 Decide whether `final w_` can prohibit explicit rebinding.
- [x] 19A.9.3 Preserve automatic weak expiration even when explicit writes are prohibited.
- [x] 19A.9.4 Decide whether `final e_` can prevent replacement while allowing content changes.
- [x] 19A.9.5 Verify embedded destruction and weak observer invalidation.
- [x] 19A.9.6 Specify collection replacement versus element mutation for each admitted form.
- [x] 19A.9.7 Decide value parameter support and reject unapproved parameter modes.
- [x] 19A.9.8 Test generic specializations, callable arguments and captured values.
- [x] 19A.9.9 Check for hidden retention, new ownership cycles and missed releases.
- [x] 19A.9.10 Document single assignment versus object mutability with accepted and rejected examples.

### 19A.10 — Native interoperability

- [x] 19A.10.1 Replay existing native `const` and scoped borrow fixtures unchanged.
- [x] 19A.10.2 Pass eligible final values to by-value and read-only native inputs.
- [x] 19A.10.3 Reject writable outputs and in/out arguments targeting final storage.
- [x] 19A.10.4 Check aliasing and native copyback paths for indirect writes.
- [x] 19A.10.5 Review named compile-time array bounds against current literal-only restrictions.
- [x] 19A.10.6 Evaluate `meo-bind` emission of verified C constants with compatibility fixtures.
- [x] 19A.10.7 Compare native layouts, exported prototypes and frozen clients.
- [x] 19A.10.8 Rerun the [Phase 19 interoperability suites](records/phase-19/practical-interop.md#reproduction).

### 19A.11 — Code generation and performance

- [x] 19A.11.1 Emit verified constants without relying on different C arithmetic semantics.
- [x] 19A.11.2 Eliminate unnecessary runtime setup without reordering observable work.
- [x] 19A.11.3 Check allocation counts for static literals and aggregate values.
- [x] 19A.11.4 Retain cleanup on all runtime initialization and unwind paths.
- [x] 19A.11.5 Preserve source mappings and debugger visibility for folded values.
- [x] 19A.11.6 Compare debug and release outputs, errors and exit status.
- [x] 19A.11.7 Measure compile and link times, emitted bytes, executable size and runtime against 19A.1.
- [x] 19A.11.8 Profile material regressions and record their resolution before closure.

### 19A.12 — Developer tooling

- [x] 19A.12.1 Match LSP assignment and declaration diagnostics to compiler spans.
- [x] 19A.12.2 Show final status and verified constant values in hover where available.
- [x] 19A.12.3 Exercise completion, references, rename and imported symbols.
- [x] 19A.12.4 Update semantic tokens and VS Code highlighting for approved contexts.
- [x] 19A.12.5 Verify formatter round trips and idempotence.
- [x] 19A.12.6 Inspect folded and runtime final values in the debugger.
- [x] 19A.12.7 Prevent writes through supported debugger editing operations.
- [x] 19A.12.8 Test malformed edits, document repair and cross-file navigation.

### 19A.13 — Standard library adoption

- [x] 19A.13.1 Inventory repeated literals and distinguish stable constants from runtime configuration.
- [x] 19A.13.2 Replace selected numeric literals with meaningful named values.
- [x] 19A.13.3 Replace appropriate repeated string literals and compare allocations.
- [x] 19A.13.4 Test private and exported package declarations without accidental API changes.
- [x] 19A.13.5 Build a CLI consumer importing constants from a separate package.
- [x] 19A.13.6 Demonstrate mathematical, configuration and binary-size values.
- [x] 19A.13.7 Verify installed offline builds, package locking and publication rollback.
- [x] 19A.13.8 Record outstanding library needs before Phase 20.

### 19A.14 — Verification and release evidence

- [x] 19A.14.1 Update the specification and language design documents to match approved behavior.
- [x] 19A.14.2 Update compiler architecture and ownership documentation.
- [x] 19A.14.3 Reconcile the test inventory with every admitted and rejected form.
- [x] 19A.14.4 Run compiler and runtime allocation-denial sweeps.
- [x] 19A.14.5 Demonstrate that negative controls detect intentional leaks and missed cleanup.
- [x] 19A.14.6 Verify failed builds preserve executables, libraries and first diagnostics.
- [x] 19A.14.7 Record Windows x64 results with the package guard enabled.
- [x] 19A.14.8 Record WSL Linux x64 results and available sanitizer coverage.
- [x] 19A.14.9 Record experimental macOS arm64 results and unsupported checks separately.
- [x] 19A.14.10 Run architecture, documentation, distribution and quick verification.
- [x] 19A.14.11 Publish per-host measurements, remaining limits, skips and failures.
- [x] 19A.14.12 Update `AGENTS.md` and this roadmap with verified behavior and evidence.

**Exit.** A real installed project imports a compile-time value, initializes
runtime final fields, copies a final struct into a mutable value and rejects
illegal writes consistently across tools. All admitted forms meet the
cleanup, compatibility and three-host verification requirements.


## Phase 20 — Standard library foundations for meo-bind

**Complete. All 82 steps verified for revision 51.** See the
[package guide](guides/standard-foundations.md) and the [measurements and
14-command migration table](records/phase-20/foundations.md). Thirteen installed
projects passed on Windows x64, WSL Linux x64 and experimental macOS arm64.
Five focused probes finished with zero tracked bytes after allocation denial.
The native failure controls include a secondary close failure, provider
failure, nonempty directory and child-tree timeout. The
[final gate verification](records/phase-20/foundations.md#final-gate-verification)
records the approved synchronous launch limit and package-only TOML diagnostics.

Phase 20 delivers reusable libraries and
small Meo projects that prove they can do the work of the current author
tool. Phase 21 replaces the tool after command parity. Keep the installed
C++ executable as the reference until that comparison passes.

### What the current tool needs

| Source | Before revision 51 | Capability under test |
| --- | --- | --- |
| [Command dispatch](../tools/bind/main.cpp) and [host](../tools/bind/host.cpp) | [Process](../stdlib/process/src/process/api.meo) exposes arguments, exit status and child pipes. Console supports separate errors. | Executable discovery, child working directory, controlled environment, bounded capture, interruption and descendant cleanup. |
| [Inventory](../tools/bind/inventory.cpp), [paths](../tools/bind/paths.cpp) and [publication](../tools/bind/publish.cpp) | [Filesystem](../stdlib/filesystem/src/filesystem/api.meo) has offset reads and writes, metadata, directory listing, rename and text saves. | Stable path identities, link policy, bounded tree traversal, exclusive staging and recoverable publication. |
| [Values](../tools/bind/value.hpp), [operations](../tools/bind/value.cpp) and [data](../tools/bind/data.cpp) | Typed collections, checked numbers, [UTF-8](../stdlib/text/src/text/api.meo), string search, case and normalization. | Exact integer handling, deterministic ordering, byte and text builders, structured documents and streaming digests. |
| [Inspection](../tools/bind/inspect.cpp), [providers](../tools/bind/providers.cpp) and [project](../tools/bind/project.cpp) | Existing packages can invoke tools and read text. | Reliable tool execution and bounded scanning of Clang and platform output. |
| [Archive inspection](../tools/bind/archive.cpp) and [release](../tools/bind/release.cpp) | Native buffers and checked indexing. | Endian-aware binary access, archive index validation, CRC and reproducible ZIP output. |
| [Build](../scripts/build_bind.py) and [rule compiler](../tools/bind/compile_rules.py) | The installed tool already runs without Python. | Build-time rules, Unicode tables and sample data still generate C++ includes. Track these separately from runtime dependencies. |

### Scope and acceptance gates

- Follow the [V1 hierarchy](language/specification.md#which-rule-governs),
  [ownership rules](language/ownership.md) and [working guide](../AGENTS.md).
  Use ordinary Meo packages and explicit ownership. Prefer Meo for algorithms
  and package-local native adapters for OS services and established libraries.
  Keep command grammar, binding rules, target policy and review decisions in
  the author tool. Keep the driver responsible for package planning and builds.
- The headings describe capabilities. Public names, signatures, limits,
  dependencies and error contracts need review before adoption. Record any
  missing compiler capability with a minimal reproducer. New syntax, ownership,
  ABI, runtime primitives or manifest keys need a separate approved decision.
- At each milestone register tests in the [inventory](../tests/test_inventory.json).
  Create a CLI project, build and run it from an installed distribution.
  Exercise a non-binding use case for each reusable API. Verify arguments,
  working directory, output, exit code and first diagnostic as applicable.
- For each owner document acquisition, last use, transfer if any and release.
  Inject partial initialization, short I/O, exceptions, cancellation and retry.
  Deny every observed allocation once and persistently. Require zero live
  tracked bytes and balanced native handles, children and temporary paths.
  Include intentional leak and skipped-close controls. Cleanup must work
  after allocation failure and expose secondary errors without hiding the first.
- Start with the [quick tier](guides/verification.md). Compile serially on
  guarded Windows x64, WSL Linux x64 and experimental macOS arm64. Stop on
  alarms. Keep stress, live TCP and 10.10 excluded without explicit approval.
  Run available sanitizers, architecture checks for dependency changes and
  documentation checks. Record skips and platform-specific evidence separately.

### 20.1 — Freeze requirements and establish the baseline

- [x] 20.1.1 Trace all 14 commands from dispatch through inputs, outputs, subprocesses and cleanup. Include repeated options, help, invalid combinations and `verify-constants --finals`.
- [x] 20.1.2 Map each operation to an existing API, missing reusable capability, package-local adapter or tool-specific code. Record the owning source file and test.
- [x] 20.1.3 Capture small valid and failing fixtures from the [installed workflow](../tests/harness/native_bind_tests.py) and [native matrix](../tests/harness/native_bind_matrix.py). Retain the pinned canvas, SQLite and LVGL inputs.
- [x] 20.1.4 Record exact output bytes, diagnostics, status, file lists, hashes, tool versions and unchanged prior artifacts. Identify host-variable fields explicitly.
- [x] 20.1.5 Measure clean build, execution, peak memory, allocation count, installed bytes, open handles and temporary disk use per host. Agree on regression review criteria.
- [x] 20.1.6 Prove the harness detects altered bytes, lost diagnostics, a leaked native handle and a damaged prior publication before using it for acceptance.

### 20.2 — Byte buffers and bounded binary I/O

- [x] 20.2.1 Audit NativeBuffer, existing UTF-8 conversion and filesystem offset operations. List copying, bounds checks and ownership at each boundary.
- [x] 20.2.2 Provide checked append, reserve, reset, range copy and comparison. Define overlapping copies, empty ranges and capacity overflow.
- [x] 20.2.3 Add bounded cursors for little-endian and big-endian unsigned fields. Preserve the cursor on failure. Use approved adapters where Meo lacks operators.
- [x] 20.2.4 Provide chunked reads and complete writes with explicit limits. Distinguish EOF, short progress, truncation, growth and close failure.
- [x] 20.2.5 Compare persistent file handles with repeated offset calls for identity and performance. Require deterministic close on every exit if handles are introduced.
- [x] 20.2.6 Round-trip binary fixtures containing NUL, invalid UTF-8 and unaligned fields. Deny growth and verify the original buffer remains usable.

### 20.3 — Text generation and scanning

- [x] 20.3.1 Profile existing join, formatting and interpolation on representative generated headers and Meo modules. Identify repeated copying.
- [x] 20.3.2 Add bounded incremental text output with append, numeric formatting, reset and explicit snapshot semantics. Verify earlier snapshots survive reuse.
- [x] 20.3.3 Provide line and token scanning with byte offsets, checked UTF-8 boundaries, CRLF handling and diagnostics for malformed sequences crossing chunks.
- [x] 20.3.4 Separate ASCII identifier and decimal scanning from Unicode text operations. Preserve exact spelling and locale-independent generation.
- [x] 20.3.5 Replay directive lines, anonymous declaration locations, device names and provider output. Implement format-specific parsers in fixtures. Require evidence before adding a general regex dependency.
- [x] 20.3.6 Compare generated bytes, peak memory and allocation counts against the baseline. Check failures during append, formatting and final conversion.

### 20.4 — Deterministic collections and exact numbers

- [x] 20.4.1 Inventory ordered tables, sets, duplicate counts, stable sorts and lower-bound searches in the reference tool. Document which order affects output.
- [x] 20.4.2 Exercise typed lists and maps with strings, records and nested data. Add only missing reusable ordering, search and key-enumeration operations.
- [x] 20.4.3 Specify bytewise ordering, equal-key stability, comparator failure and mutation during traversal. Test repeated runs with shuffled insertion order.
- [x] 20.4.4 Trace the C++ `__int128` intermediates and numeric strings through rule evaluation. Separate lossless spelling, signed arithmetic and unsigned C ranges.
- [x] 20.4.5 Test signed minima, unsigned maxima, values beyond 64 bits and invalid conversions. Use checked representations or a reviewed adapter. Never route integer tokens through floating point.
- [x] 20.4.6 Measure sorting and lookup on actual inventories. Verify cleanup on comparator failure, reallocation, replacement and partial collection construction.

### 20.5 — Paths, Unicode and directory inventories

- [x] 20.5.1 Define lexical join, parent, name, extension, absolute and relative operations. Cover POSIX roots, Windows drives, UNC, separators and dot components.
- [x] 20.5.2 Distinguish existing canonical paths from missing output leaves. Compare components for containment and reject ambiguous roots and traversal.
- [x] 20.5.3 Expose link-aware metadata and file identity where supported. Test symbolic links, junctions, hard links, loops and changed entries between inspection and use.
- [x] 20.5.4 Compare existing normalization and casing against [generated path keys](../tools/bind/path_keys.py). Pin Unicode data and check combining order, Hangul and multi-character folds.
- [x] 20.5.5 Preserve the original path bytes for output. Keep portable-name restrictions and collision decisions in the tool. Leave language identifier equality unchanged.
- [x] 20.5.6 Implement deterministic traversal with entry, depth and byte limits. Include empty directories and close enumeration resources on early exit.
- [x] 20.5.7 Compare two independently enumerated fixture trees and reject collisions or inaccessible entries with the original path and operation.

### 20.6 — Temporary workspaces and publication

- [x] 20.6.1 Separate exclusive creation, replacement and no-clobber publication. Compare current save and rename contracts across hosts.
- [x] 20.6.2 Create private sibling workspaces using OS randomness and exclusive creation. Exercise collisions and inaccessible parents. Track exactly which paths the operation owns.
- [x] 20.6.3 Provide checked file copies and explicit file finalization. Verify length and digest before committing. Handle cross-device failures without exposing partial results.
- [x] 20.6.4 Demonstrate immutable image staging followed by a single current-pointer update. Keep receipt layout and release naming in the fixture.
- [x] 20.6.5 Interrupt before and after each commit point. Preserve the previous usable image or the complete new image. Never delete unrelated or linked targets.
- [x] 20.6.6 Verify cleanup and restart after failed close, rename, hard-link creation or directory removal. Distinguish atomic visibility from crash durability.

### 20.7 — Process execution and cancellation

- [x] 20.7.1 Reuse ChildProcess, argument access, exit codes and stream readiness. Document missing executable location, working-directory and environment operations.
- [x] 20.7.2 Launch a specified executable with exact arguments, child-only working directory and explicit environment policy. Avoid shell parsing and global process mutation.
- [x] 20.7.3 Support bounded binary stdin, stdout and stderr. Drain both output streams while writing input or use owned temporary files. Preserve raw bytes until a caller requests text conversion.
- [x] 20.7.4 Exercise the current 96 MiB per-output policy with scaled fixtures around a configurable test boundary. Keep tool policy out of general process defaults.
- [x] 20.7.5 Define interruption checkpoints, monotonic deadlines and child-tree cleanup. Verify Windows job and POSIX process-group behavior, including spawn and cancellation races.
- [x] 20.7.6 Reap every child and close pipes, handles and temporary files on exit, timeout, output overflow, exception and cancellation. Distinguish launch failure from child failure.
- [x] 20.7.7 Probe the installed Clang with Unicode paths, whitespace, quotes, empty arguments and diagnostics on both streams. Verify the parent environment and working directory remain unchanged.

### 20.8 — Streaming digests and checksums

- [x] 20.8.1 Trace file, provider, tool, review, receipt and release hashing. Pin byte inputs and output spelling using the reference fixtures.
- [x] 20.8.2 Wrap established host SHA-256 implementations behind an incremental package API. Audit provider availability, deployment dependencies and native cleanup.
- [x] 20.8.3 Support file and buffer updates, checked finalization and explicit reuse rules. Test empty input, chunk splits, repeated finalization and provider failure.
- [x] 20.8.4 Add CRC-32 for ZIP compatibility with independent known vectors. Keep integrity digests and archive checksums distinct.
- [x] 20.8.5 Compare output with the installed tool and demonstrate bounded working memory for file hashing. Verify failed reads cannot publish a partial digest.

### 20.9 — Structured document ownership and JSON

- [x] 20.9.1 Inventory the JSON consumed by Clang inspection, decisions, reviews, receipts and releases. Pin the current [driver parser](../driver/common/json.c) behavior separately from tool restrictions.
- [x] 20.9.2 Prototype an owning document with checked node identifiers or typed records. Compare with streaming traversal. Reject stale or foreign identifiers and avoid strong parent cycles.
- [x] 20.9.3 Specify null versus missing, duplicate keys, object order, escaped Unicode, exact numeric tokens and source offsets. Test malformed and truncated inputs.
- [x] 20.9.4 Bound input bytes, nesting, node count and output size. Preserve the current writer's depth checks in the reference fixture. Test partial-tree disposal and failed insertion.
- [x] 20.9.5 Provide deterministic compact and pretty emission. Compare escaping, key order, whitespace, trailing newline and digest byte-for-byte with the reference.
- [x] 20.9.6 Stream or selectively read large Clang output. Measure memory against whole-document parsing and verify early termination releases every owner.
- [x] 20.9.7 Decide whether to extract an independent parser or implement a package reader. Prohibit a standard-library dependency on driver internals. Test an unrelated configuration reader.

### 20.10 — TOML and typed configuration

- [x] 20.10.1 Inventory actual manifests and the conversion rules in [data.cpp](../tools/bind/data.cpp). Record supported types, rejected values, nesting and size limits.
- [x] 20.10.2 Compare a package-local [tomlc17](../third_party/tomlc17/tomlc17.c) adapter with a Meo implementation. Review licensing, allocator accounting, source lifetime and diagnostic locations.
- [x] 20.10.3 Provide typed access to tables, arrays and scalar values with explicit missing-key and wrong-type behavior. Preserve integer precision and source spelling where required.
- [x] 20.10.4 Validate quoted keys, dotted paths, duplicate definitions, conflicting tables and malformed UTF-8. Report the first path and position with the offending key.
- [x] 20.10.5 Exercise repeated parse, failure, disposal and reuse. Prove copied values outlive the document and borrowed native data cannot escape.
- [x] 20.10.6 Compare fixture results with the installed author tool. Keep manifest interpretation, platform selection and package locking in the existing pipeline.

### 20.11 — Binary formats and reproducible releases

- [x] 20.11.1 Separate generic binary readers and ZIP writing from C archive policy. Document the exact formats consumed by inspection, samples and distribution.
- [x] 20.11.2 Build a Meo fixture using checked cursors to read supported archive headers, indexes and names. Verify widths, alignment, offsets, member counts and total byte budgets.
- [x] 20.11.3 Replay malformed and missing-member cases from the existing archive tests. Keep target, linker and thin-member eligibility decisions in their current owners.
- [x] 20.11.4 Match the existing ZIP subset with explicit ordering, empty directories, names, timestamps, permissions, CRC and size limits. Reject unsupported sizes before publication.
- [x] 20.11.5 Reproduce a release fixture twice in different roots. Compare ZIP bytes, receipt contents and digest. Check author paths do not leak into shipped files.
- [x] 20.11.6 Inventory external sample extraction tools and their dependencies. Keep reviewed host tools where sufficient. Defer general compression and extraction until justified by a consumer.
- [x] 20.11.7 Inject truncated input, failed final write, close failure and interrupted staging. Require cleanup, prior release preservation and successful retry.

### 20.12 — Prepare the rule and data migration

- [x] 20.12.1 Inventory the rule sources, skipped functions, host calls and supported operations in [compile_rules.py](../tools/bind/compile_rules.py). Map each to typed Meo code, library calls or explicit Phase 21 work.
- [x] 20.12.2 Compare direct Meo implementations with generation of typed Meo sources. Prototype one deterministic rule with nested collections, wide numbers and rejection diagnostics.
- [x] 20.12.3 Reproduce a Unicode table slice and a [sample-data](../tools/bind/sample_data.py) fixture without C++ includes. Check version pinning, licensing and deterministic regeneration.
- [x] 20.12.4 Audit dynamic value sharing, mutation, sorting, substitutions and exception paths. Use typed records and explicit document owners rather than introducing a language-wide dynamic value type.
- [x] 20.12.5 Track development-time Python generation separately from installed runtime requirements. List every remaining C++, Python and native dependency with its removal or retention decision.
- [x] 20.12.6 Confirm the prototype cannot run arbitrary author scripts and needs no interpreter in consumer builds. Keep generated outputs reproducible from reviewed sources.

### 20.13 — Prove the workflow in Meo and hand off to Phase 21

- [x] 20.13.1 Build an installed CLI fixture that finds sibling tools, reads a manifest, walks a header tree and writes a deterministic digest inventory.
- [x] 20.13.2 Run Clang on a pinned header, read its JSON, select a declaration and emit a reviewed constant or wrapper. Compile and run a separate consumer using the existing package pipeline.
- [x] 20.13.3 Build a second fixture that compares reviews, stages an image and verifies receipt and ZIP bytes. Inject malformed input, interrupted tools and failed publication.
- [x] 20.13.4 Compare each slice against the C++ reference on all three hosts. Record command coverage, expected differences, peak bytes, timing, toolchain size and cleanup ledgers.
- [x] 20.13.5 Verify offline installed use without a source checkout or Python on the consumer path. Confirm unrelated programs do not link unused parsers, hash providers or archive helpers.
- [x] 20.13.6 Update package documentation, examples, provider indexes, generated snapshots, standard-library revision and distribution checks as applicable. Run the quick tier, architecture and documentation checks and the [Phase 19 suites](records/phase-19/practical-interop.md#reproduction).
- [x] 20.13.7 Publish a per-command readiness table covering all 14 commands. Link each remaining gap to an owner, failing fixture and Phase 21 migration step. Block the handoff on missing library functionality or unbalanced cleanup.

**Exit.** Installed Meo projects independently demonstrate inspection,
generation, consumer builds and release verification with the measured
library contracts. Every required reusable capability has evidence on
each supported target or an explicit unresolved blocker. The reference
tool remains available for Phase 21 comparison. Replacing it requires
full command parity, a verified build path and a rollback plan.

## Phase 21 — Rewrite meo-bind in Meo

**Complete.** The installed `meo-bind` is written in Meo. All 14 commands
use the same offline author workflow. The C++ reference is available for
explicit comparison and rollback only. Normal execution never falls back
to another executable or a script interpreter.

### Architecture and dependencies

Build one ordinary Meo CLI under `tools/bind/meo/` with modules for command
dispatch, inputs, inspection, rules, emission, inventory and publication.
Keep application policy here. Use [revision 55 packages](guides/standard-foundations.md)
for reusable operations. Keep Clang/LLD and the existing driver responsible
for target measurement and project compilation. The driver must build the
author tool without needing an existing author tool.

Follow the [V1 hierarchy](language/specification.md#which-rule-governs),
[ownership rules](language/ownership.md) and [working guide](../AGENTS.md).
Obtain a separate decision before changing syntax, ABI, ownership, concurrency,
manifest keys, public commands, package APIs or compatibility limits. When a
library gap blocks a command, capture a minimal failing project and fix the
reusable capability in its package. Keep any approved host adapter narrow.
No binding-specific compiler intrinsics or new general dynamic value type.

### Acceptance at every milestone

- Extend the [test inventory](../tests/test_inventory.json). Start with the
  [quick tier](guides/verification.md). Create real projects with
  `meo create cli`, build and exercise installed commands and consumers.
  Run guarded Windows x64, WSL Linux x64 and experimental macOS arm64
  sequentially. Stop on alarms. Stress, live TCP and 10.10 require separate approval.
- Keep command state per invocation. Document every acquisition, last use,
  transfer and release. Keep weak views within owner lifetime, make snapshots
  explicit and unwind partial work on rejection, exception or interruption.
  Deny each observed allocation once and persistently in focused probes.
  Require zero live tracked bytes, balanced native resources, reaped children,
  no abandoned scratch and a successful retry. Confirm deliberate leaks and
  skipped releases fail the harness. Run available sanitizers and record skips.
- Preserve the first diagnostic and report secondary cleanup errors. Compare
  the previous output after every failure. A close error after commit can
  leave a complete new file visible. Reconcile its digest before retrying.
  Never delete an unrelated target or claim power-loss durability.
- Record evidence per host and update the roadmap. Check architecture on
  boundary changes, distribution verification on packaging changes and
  documentation links before closing a milestone.

### Migration evidence

The [development CLI](../tools/bind/meo/README.md) has a separate build
and no runtime fallback. See the [command coverage](#215-through-2110-migration-status) before testing the candidate.
The approved comparison policy checks
the actual executable digest and recomputes the inspection and review IDs
before substituting a comparison identity. Shipped approvals remain bound
to the original binary. Review repeated median increases over 10% on the
same machine. Any mismatched bytes, cleanup imbalance or rollback failure
blocks promotion.

The [comparison runner](../tests/harness/phase21_tests.py) exercises two
explicit binaries in turn at the same path. Full mode compares the C++
reference with the Meo installation. The [candidate runner](../tests/harness/phase21_candidate.py)
uses that comparison for help, arity errors and support generation. It
also runs the [command harness](../tests/harness/phase21_commands.py)
with allocation tracking, builds a C consumer and checks rejected
replacements and allocation denial. Run the command harness separately
against the regular binaries for every decision mutation and staged
library launch.
The [allocation baseline](../tests/harness/phase21_reference.py) counts C++
tables separately from Meo allocation attempts.

Document migration keeps the flat owner. Each JSON entry records its parent
and subtree end so a checked sibling step skips descendants. A missing
member is a nullable node, distinct from a present JSON null. Replace
shared mutable C++ tables with a single owning command or document and
short-lived weak parameters. Represent fixed tuples with named fields,
ordered options with lists, and uniqueness with sets plus explicit sorting
at serialization. Keep numeric source tokens intact until checked conversion.
See the subsequent conversion and report comparisons below.

### Three-host baseline

Each command has a wrong-arity rejection and a cleanup assertion per call.
Positive cases cover the meter project from inspection through stage,
the canvas sample, generated headers and a release with a trusted receipt.
Each C++ build passed 47 calls per host. Five deliberate comparison failures
were detected. The Meo subset passed 20 comparisons per host. This includes
help and rejection cases for commands whose success paths required C++ at baseline.

| Host | Reference bytes | Support median ms | Peak child bytes | Peak retained tree bytes | Meo attempts success / rejection | Meo peak tracked bytes success / rejection |
|---|---:|---:|---:|---:|---:|---:|
| Windows x64 | 6353408 | 19.788 | 16752640 | 1475876 | 314 / 220 | 199047 / 197832 |
| WSL Linux x64 | 5324008 | 3.629 | 104484864 | 1409565 | 303 / 216 | 133113 / 132270 |
| Experimental macOS arm64 | 3566280 | 2.629 | 136691712 | 1475318 | 303 / 216 | 133937 / 132470 |

The first four metrics refer to C++. POSIX child peaks are cumulative
high-water marks. The reference constructed 12 dynamic tables per support
case, all released. Meo counts cover all tracked allocation attempts.
Single and persistent denial at every observed position finished with zero
live bytes and successful retries. Linux and macOS ran ASan and UBSan.
LeakSanitizer was enabled on Linux only. Windows measured 156 harness handles
after warmup and after each full run. All hosts passed the quick tier,
installed document project, locked CLI build and C header consumer.
No release-speed claim follows from instrumented Meo runs.

The comparison checks raw staged bytes against the built executable before
comparing across builds. Only the paired PE timestamps, Linux ELF temporary
C source symbol and GNU build ID get special treatment in consumer images.
Per-host fingerprints and transcripts are local under `dist/phase21` and
are regenerated by the runners above. Preserve the matching binary for
existing approvals. Rebuilding from source can change its identity.

The development tool now resolves sibling and explicit compiler paths.
The current inspection and review coverage is recorded below. The
installed C++ tool stays in place through the release and rollback gates.

### 21.1 — Freeze the reference and build the comparison harness

- [x] 21.1.1 Trace [dispatch](../tools/bind/main.cpp) and the [Phase 20 command table](records/phase-20/foundations.md#command-migration). Assign a positive, rejection and cleanup case to every command.
- [x] 21.1.2 Build and fingerprint the C++ reference, its generated includes, target tools, standard packages and pinned SQLite, Nuklear and LVGL inputs. Preserve a reproducible rollback build.
- [x] 21.1.3 Extend the [baseline](../tests/harness/phase20_baseline.py) to run explicitly selected binaries in equivalent isolated roots. Capture arguments, environment, working directory, status, both streams and file trees.
- [x] 21.1.4 Compare exact bytes and hashes. Identify volatile paths and release names by field, verify their relationships and compare all other fields unchanged. Reject blanket normalization.
- [x] 21.1.5 Demonstrate detection of an altered declaration, missing diagnostic, stale receipt, extra file and unbalanced cleanup. Record timing, allocation, disk and executable baselines and agree on regression thresholds.

### 21.2 — Bootstrap the Meo command and prove a complete first port

- [x] 21.2.1 Create the CLI project and lock its dependencies. Build using the existing package plan and stage the candidate separately from the installed reference.
- [x] 21.2.2 Implement one typed option parser. Match help, aliases, arities, global options, repeated lists, last-value options, missing arguments and incompatible combinations.
- [x] 21.2.3 Resolve the sibling compiler and explicit overrides. Test relocation, Unicode, spaces, exit codes and separate diagnostic streams.
- [x] 21.2.4 Port **generate-support** end to end. Check prefix and slot rules, package containment, generated-header recognition, symlinks and atomic replacement.
- [x] 21.2.5 Compare the pinned 5,530-byte header and compile a consuming project. Reject unported commands explicitly in the development binary.

### 21.3 — Replace the dynamic value and document layer

- [x] 21.3.1 Audit [value.hpp](../tools/bind/value.hpp), [value.cpp](../tools/bind/value.cpp) and [data.cpp](../tools/bind/data.cpp). Map shared tables, absence, null, tuples, sets, mutation and ordering to typed records and explicit owners.
- [x] 21.3.2 Prove enumeration of unknown JSON object keys and linear traversal of large arrays. Use the [checked JSON cursor](../stdlib/json/src/json/api.meo) alongside named and positional lookup. Benchmark repeated indexing against a checked single-pass cursor.
- [x] 21.3.3 Prove bounded serialization of newly constructed reports. Compare compact identity bytes, pretty files, escaping, trailing newline and key order with the reference. Keep the flat parser unless measurements justify a change.
- [x] 21.3.4 Match TOML conversion and JSON rejection rules independently. Test unsupported scalars, duplicates, depth, invalid UTF-8, source positions and expired or foreign handles.
- [x] 21.3.5 Inventory all signed 128-bit intermediates and conversions. Implement only required exact operations and range checks. Cover signed minima, unsigned maxima, invalid shifts and overflow without floating-point conversion.
- [x] 21.3.6 Reproduce an existing report digest from typed Meo data. Reject partial construction and verify cleanup at each insertion and encoding failure.

#### 21.2 and 21.3 verification

The [candidate tests](../tests/harness/phase21_candidate.py) now compare 41
invocations per host, including empty argument lists, ordered option errors,
prefix grammar and the decimal prefix boundary. The real project tests
exercise paths with spaces and Unicode, ordered lists, compiler overrides,
incompatible options, linked outputs, root escape rejection and the C consumer.
Dangling symlink creation was tested on POSIX. Generated hard links are
replaced atomically while their other names keep the previous bytes.

The [document project](../tests/harness/phase21_documents.py) compares a
fresh C++ inspection with Meo output byte for byte, including the pretty
file's final newline. Removing the inspection field and hashing the compact
bytes reproduces the original ID. The [typed receipt](../tools/bind/meo/src/bindtool/documents.meo)
reproduces the Windows 21.1 SHA-256
`42be7ef1a9fe36199dea984525804423ee83050a30114f2af35f03fb0485dd82`.
See the [value mapping and numeric audit](../tools/bind/meo/README.md)
and [checked arithmetic](../tools/bind/meo/src/bindtool/integer.meo).

Depth 100 exposed a Windows crash during recursive JSON processing.
The parser now follows parent indices. The writer and author traversals
use explicit work lists. All hosts accepted depth 100 and rejected depth
101 at the expected offset. Tests cover duplicate keys, invalid UTF-8,
expired and foreign nodes, unsupported TOML scalars and output bounds.

| Host | Index scan ms | Cursor scan ms | Header allocations success / rejection | Receipt allocations | Document allocations |
|---|---:|---:|---:|---:|---:|
| Windows x64 | 339.570 | 27.048 | 325 / 231 | 660 | 823 |
| WSL Linux x64 | 243.490 | 7.506 | 314 / 227 | 660 | 823 |
| Experimental macOS arm64 | 140.354 | 8.237 | 314 / 227 | 660 | 823 |

Times are medians of three launches including startup and parsing 1,024
entries. Each sibling step reads the stored subtree end. Repeated indexing
rescans prior children. Quick checks passed on all three hosts. Single
and persistent allocation denial at every observed position and successful
retries ended with zero tracked live bytes. The receipt peaked at 6,553
tracked bytes on every host. Linux and macOS ran ASan and UBSan probes,
with LeakSanitizer on Linux only. No language, ownership or ABI change.

### 21.4 — Host services, deadlines and temporary resources

- [x] 21.4.1 Map [host.cpp](../tools/bind/host.cpp) to process, filesystem, paths and hash packages. Inventory environment reads, signal handling, child jobs, tool discovery and native dependencies.
- [x] 21.4.2 Preserve exact argument vectors, child-only environment and directory, binary streams and the 96 MiB per-output policy. Test scaled boundaries and simultaneous output.
- [x] 21.4.3 Distinguish user interruption from timeout. Prove SIGINT, SIGTERM and Windows console handling with safe checkpoints and no allocation in signal handlers. Resolve missing host support before relying on cancellation.
- [x] 21.4.4 Respect synchronous launch limits. Exercise interruption before spawn, after launch, during pipe drain and before publication. Terminate the owned group or job and reap it exactly once.
- [x] 21.4.5 Implement private workspace cleanup in reverse ownership order, including nonempty trees. Check collisions, replaced entries, denied access and cleanup after allocation failure.
- [x] 21.4.6 Prove replacement, exclusive publication and file verification using the same bytes. Reject traversal, links, cross-volume failure and source drift. Recheck before commit.

#### 21.4 verification

The [host inventory](../tools/bind/meo/README.md#host-services) maps the
reference services to [Meo policy](../tools/bind/meo/src/bindtool/host.meo)
and [revision 53 packages](guides/standard-foundations.md#files-processes-and-releases).
The CLI owns an interrupt scope. Child launches use the existing synchronous
process pipeline. The 96 MiB limit applies separately to stdout and stderr.
The [project harness](../tests/harness/phase21_host.py) checks both streams
at 128 KiB and one byte over, exact empty and quoted Unicode arguments,
binary input, filtered child environment, working directory and retry.

All hosts passed the quick tier, host, lifetime, deadline and tree
regressions, four interruption points and 41 candidate comparisons.
Windows used Ctrl+Break targeted at the test group. Linux and macOS used
SIGINT and SIGTERM. The launch boundary cannot cancel a synchronous OS
call in progress. The tests counted one drop per acquired child owner and
checked that a descendant released its file lock after interrupted draining.
Timeout and interruption have separate diagnostics.

| Host | Workspace allocation positions | Lifetime positions | Header success / rejection positions |
|---|---:|---:|---:|
| Windows x64 | 108 | 76 | 329 / 235 |
| WSL Linux x64 | 108 | 75 | 318 / 231 |
| Experimental macOS arm64 | 108 | 75 | 318 / 231 |

Single and persistent denial, cleanup and retry passed with zero tracked
bytes remaining. Linux and macOS ran ASan and UBSan probes. LeakSanitizer
ran on Linux only. The [OS fixture](../tests/fixtures/phase21/workspace.c)
injects access denial and cross-volume refusal. Real replacement and
collision cases preserve unowned names. Workspace cleanup uses retained
identities in reverse order and requires a trusted parent. Verified
publication rechecks the source and uses the authenticated buffer for
replacement or exclusive creation. The final checkpoint precedes the
synchronous filesystem call. No change to the language or ownership ABI.

#### 21.5 through 21.10 migration status

This range is **complete through the review and planning stage**. The installed author tool remains the C++
reference. The development executable reports unported commands explicitly.
It never delegates a policy decision to the reference.

- The [inventory](../tools/bind/meo/rules.json) tracks 95 reference entries.
  Run `python -B tools/bind/meo/rules.py --check` to detect drift. Reference
  coverage maps exercised implementations and their test harnesses.
  A missing implementation, test file or mapping fails the audit. The
  inventory also records skipped functions, host mappings, primitives
  and pattern operations. It checks coverage independently of behavior.
- [Pinned inputs](../tools/bind/meo/data.py) reproduce the three sample
  recipes and derive the fold table from licensed Unicode 17 data.
  [Portable names](../tools/bind/meo/src/bindtool/portable.meo) use std.text
  NFD after folding. Comparison covers expansions, combining marks, Hangul
  and reserved filenames.
- [Inspection](../tools/bind/meo/src/bindtool/discovery.meo) uses target
  Clang ASTs, dependency capture, preprocessor output and
  [constant measurements](../tools/bind/meo/src/bindtool/constants.meo).
  [Review](../tools/bind/meo/src/bindtool/review.meo) replays the report,
  requires explicit decisions and recomputes contracts before generation.
  [Contract checks](../tools/bind/meo/src/bindtool/contracts.meo) validate
  parent slots, caller storage, nullability, release signatures and thread
  restrictions, transfer predicates and queued callback cleanup. A decision
  may still need an adapter. Scalar emission refuses the entire selection
  if even one active binding needs an adapter or a renamed declaration.
  [Review comparison](../tools/bind/meo/src/bindtool/changes.meo) grants no
  approval. [Target probes](../tools/bind/meo/src/bindtool/records.meo)
  cover anonymous typedefs, fixed fields, bitfields and enum representation.
  [Declaration grouping](../tools/bind/meo/src/bindtool/sites.meo) preserves
  ordered sites, parameter and field attributes, and incomplete declarations.
  Unreviewed ABI attributes still prevent automatic binding.
- [Inventory](../tools/bind/meo/src/bindtool/inventory.meo) captures native
  dependencies and [archive members](../tools/bind/meo/src/bindtool/archive.meo).
  [Provider inspection](../tools/bind/meo/src/bindtool/providers.meo) uses
  target metadata readers and records their hashes without loading providers.
  [Staging](../tools/bind/meo/src/bindtool/stage.meo) verifies again after a
  locked build and transfers ownership of the image only after replacing
  the pointer. The [workspace contract](guides/standard-foundations.md#files-processes-and-releases)
  requires a trusted parent without competing writers.
- [Command regressions](../tests/harness/phase21_commands.py) compare
  artifacts and errors, exchange pins in both directions, check a changed
  transitive header and retain the previous executable on failure. A locked
  offline consumer compiles generated declarations for signed minimum, unsigned
  maximum and an enum. The [candidate suite](../tests/harness/phase21_candidate.py)
  repeats the command cases with allocation tracking, including reallocations.

The [author lifetime fixture](../tests/harness/native_author_tests.py)
compares a positive review, then mutates 33 decisions individually. The
command harness also rejects duplicate aliases and repeated success codes.
The harness verifies each digest before comparing identities. Foreign
approvals remain invalid. Only a test copy of a verified inspection is
rebound to the receiving executable, rehashed and replayed.

All 95 inventory entries have named Meo paths and regression harnesses.
The special cases are [type probes](../tools/bind/meo/src/bindtool/types.meo),
[layouts](../tools/bind/meo/src/bindtool/records.meo),
[changes](../tools/bind/meo/src/bindtool/changes.meo) and
[signature checks](../tools/bind/meo/src/bindtool/discovery.meo).
[Record paths](../tools/bind/meo/src/bindtool/record_policy.meo) check
layout before field access. [Resource checks](../tools/bind/meo/src/bindtool/resources.meo)
require earlier parents and reviewed releases. [Call plans](../tools/bind/meo/src/bindtool/calls.meo)
check arguments before acquisition and switch cleanup from direct release
to parent rollback only after successful adoption. [Protocol checks](../tools/bind/meo/src/bindtool/protocols.meo)
and [reply checks](../tools/bind/meo/src/bindtool/replies.meo) verify the
provider ABI, callback thread, expiry, failure and cleanup decisions.

The [Meo plan](../tools/bind/meo/src/bindtool/binding_plan.meo)
now lowers reviewed declarations for both the isolated comparison and
`generate-package`. The comparison uses independently rendered reference
files as expected output. It no longer supplies precomputed rows to the
Meo renderer. The [development build](../tools/bind/meo/README.md) is
separate from the installed author tool.

Archive handling follows the reference split. Ordinary pins hash a
self-contained archive. Thin pins also walk external members. Delivery
checks the indexes and nested member bounds and rejects direct bitcode.
Target and linker checks remain with the existing compiler driver.
Repeated references to a regular archive at distinct offsets charge
its size once. Meo rereads the archive and validates size and digest on
each use. No native buffer escapes the invocation or enters a collection.

**Verification on Windows x64, WSL Linux x64 and experimental macOS arm64**
passed sequentially. All three passed quick checks, the Phase 20 package
suite, document and final-value checks, static and shared launches, command
comparisons and 138 workspace allocation denials with retry. Tracked
ownership and discovery cases finished with zero live bytes. Linux used
ASan, UBSan and LeakSanitizer. macOS used ASan and UBSan. Windows used
allocation tracking without sanitizers. Focused checks followed the
archive budget change. The new archive cases ran as regular projects.
No claim of exhaustive allocation coverage applies to these commands.

The expanded command matrix exercises a locked consumer, the reference
and candidate review commands on the same 33 mutations, foreign approval
rejection, hidden and inactive symbols, named rules, success codes and
checked aliases. Both tools reject the mutations during review before
publishing. The comparison checks failure stage and retained bytes.
Diagnostic wording can still differ. The static and shared images run
outside their source tree. Two interruption points, missing and duplicate
shipments and a failed build preserve the previous publication.

The [host regression](../tests/harness/phase21_host.py) swaps the input
with a new file containing the same bytes before the read returns. The
old identity fails, the previous output survives and a fresh capture
succeeds. The allocation sweep covers the workspace, including rollback
after moving a nested directory. It does not sweep every allocation of
every command.

The [rule suite](../tests/harness/phase21_rules.py) creates a real CLI
project, verifies each tool identity and receipt, then compares discovery
and review results. Rejected edits must preserve the previous approval.
It also checks generated constructor rollback, event queue fragments for
versions 1–3, and assembled Meo, header, C and source line mappings.
The allocation probe replays decisions directly, separating the decision
engine from Clang subprocesses. It checks one-time and persistent denial
at a selected allocation and a subsequent successful retry.

Windows x64, Linux x64 through WSL and experimental macOS arm64 passed
the quick tier, the rule suite and the command suite, including all 33
lifetime rejections. Tracked rule probes ended at zero live bytes. Linux
and macOS passed ASan and UBSan, with LeakSanitizer enabled on Linux.
The allocation denial sample is not an exhaustive sweep. These tests
cover the development candidate and do not qualify a production cutover.

The initial subset on Windows x64, Linux x64 through WSL and experimental macOS arm64 passed
the quick tier, command comparisons, document and final-value suites.
Tracked successful and rejected command cases ended at zero live bytes.
Linux and macOS used ASan and UBSan, with LeakSanitizer on Linux only.
Allocation denial covered support, receipt and final-value paths. Exhaustive
denial at every allocation in the new commands remains open.

The instrumented support generation medians in milliseconds were 15.0
reference versus 51.0 candidate on Windows, 3.5 versus 32.0 on Linux and
6.6 versus 11.8 on macOS. These include instrumentation overhead. Review
with matched release builds before applying the 10% threshold. These are
not measurements of inspection or approval.

### 21.5 — Port the closed rule set and generated data

- [x] 21.5.1 Inventory every rule in [compile_rules.py](../tools/bind/compile_rules.py), including skipped functions, host mappings, primitives and pattern operations. Require a named Meo implementation and test for each reachable rule.
- [x] 21.5.2 Port types, discovery and records first. Replace positional lookups, substitutions and pattern matching with bounded typed functions or reviewed package operations.
- [x] 21.5.3 Port contracts, resources, events, workers and calls. Check mutation order, duplicate decisions, ownership, release, failure and callback constraints against reference fixtures.
- [x] 21.5.4 Port bindings, author and review rules. Trace the special handling of probe_types, layouts, changes and signature. Verify no rule silently disappears.
- [x] 21.5.5 Replace [path key](../tools/bind/path_keys.py) and [sample](../tools/bind/sample_data.py) includes with pinned reproducible data or typed Meo. Check Unicode versions, licensing and regeneration from clean inputs.
- [x] 21.5.6 Separate development generators from installed dependencies. Reject arbitrary author scripts. Run rule comparisons without Python or C++ on the execution path.

### 21.6 — Inspect headers and reproduce Clang reports

- [x] 21.6.1 Port **inspect** from [inspect.cpp](../tools/bind/inspect.cpp) and [project.cpp](../tools/bind/project.cpp). Reconstruct target, configuration, flags, selected roots, delivery and provider version inputs.
- [x] 21.6.2 Reproduce header provenance, transitive hashes, source offsets, anonymous declarations, macro filtering and missing-symbol diagnostics.
- [x] 21.6.3 Handle multiple consecutive Clang JSON roots as in `next_node`. Check quoted braces, escapes, truncated objects, extra output and bounded memory. Do not relax ordinary JSON parsing.
- [x] 21.6.4 Reproduce type probes, layouts, enum and function discovery. Reject inconsistent target measurements and changed inputs between probes.
- [x] 21.6.5 Compare complete reports and identifiers on each host. Replay a reference report through Meo and the reverse before accepting inspection parity.

### 21.7 — Verify constants and emit scalar declarations

- [x] 21.7.1 Port **verify-constants**. Recompute target, header, input hashes, macro versus enum origin, width, signedness and exact value.
- [x] 21.7.2 Match assertion-header replacement and exclusive `--finals` creation. Reject both options together, stale reports and existing unrelated files.
- [x] 21.7.3 Compile generated assertions with target Clang. Build and run a locked offline Meo consumer for public final constants and run the final-value regression suite.
- [x] 21.7.4 Port **generate** using validated reviews from reference fixtures. Preserve declaration order, manual and excluded entries, and rejection of adapters or empty scalar output.
- [x] 21.7.5 Test changed headers and failed writes with prior outputs intact. Repeat using Meo-produced reviews after 21.8.

### 21.8 — Draft, review and compare decisions

- [x] 21.8.1 Port **draft** after replaying the report against current inputs. Preserve incomplete choices for author review and create the destination exclusively.
- [x] 21.8.2 Port **review**. Validate decision schema, target, symbols, names, exclusions, ownership, cleanup, callback lifetime, thread and failure rules. Never infer consent from a candidate declaration.
- [x] 21.8.3 Reproduce the review ID, approved file and contracts-only standard output. Test altered reports, changed transitive headers and stale decisions before emission.
- [x] 21.8.4 Port **review-diff**. Compare additions, removals and changed obligations in reference order, including nested contracts and unchanged inputs.
- [x] 21.8.5 Run [author rejection cases](../tests/harness/native_author_tests.py) and cross-feed approvals between implementations. Require identical rejection points and unchanged prior publications.

### 21.9 — Inventory projects and verify native providers

- [x] 21.9.1 Port **pin** from [inventory.cpp](../tools/bind/inventory.cpp). Walk dependencies, manifests, locks, platform selection, headers, sources and libraries using existing project semantics. Reject cycles and unsupported configurations.
- [x] 21.9.2 Reproduce portable names, normalized collision keys, file identities, path containment and link policy. Exercise case folds, combining marks, Hangul, junctions and mid-read replacement.
- [x] 21.9.3 Port [provider metadata](../tools/bind/providers.cpp). Pin reader binaries and compare platform-specific target, dependency and loader information without loading inspected code.
- [x] 21.9.4 Port [archive checks](../tools/bind/archive.cpp) beyond the one-symbol fixture. Validate supported index widths, member bounds, thin references, nested offsets and budgets. Preserve target restrictions and bitcode rejection.
- [x] 21.9.5 Port **verify** by recomputing the inventory. Compare both directions and report the first drift. Exercise missing, extra, changed and relocated inputs.
- [x] 21.9.6 Exchange pins across tools for the same installation. Identify legitimate tool-identity changes explicitly. Never weaken an existing digest check to obtain parity.

### 21.10 — Build and stage application images

- [x] 21.10.1 Port **build**. Verify the pin before invoking the selected compiler's existing `build --locked` path in the project directory. Preserve diagnostics and the previous executable on failure.
- [x] 21.10.2 Port **stage**. Verify again after building. Resolve the executable and each repeated `--ship` entry. Reject undeclared, missing or colliding shipments and preserve static-library rules.
- [x] 21.10.3 Copy and verify each file into an exclusive sibling workspace. Recheck source identities and digests before publishing.
- [x] 21.10.4 Share [image publication](../tools/bind/publish.cpp) with 21.11. Rename a complete image first and replace `current.json` last. Distinguish a failed commit from a reported close failure after commit.
- [x] 21.10.5 Interrupt around both commit points. Verify the previous pointer or a complete new image, clean only owned unpublished files and retry. Launch the staged application outside the author tree.

### 21.11 — Generate complete binding packages

The [candidate publisher](../tools/bind/meo/src/bindtool/publish.meo) uses
the [Meo binding plan](../tools/bind/meo/src/bindtool/binding_plan.meo)
and [driver probes](../tools/bind/meo/src/bindtool/probe.meo).
The [project regression](../tests/harness/phase21_package.py) compares
generated sources and mappings, runs an independent reader and checks
controlled publication failures. The [rule tests](../tests/harness/phase21_rules.py)
compare lowering and tracked cleanup separately. The native matrix covers generated adapters and runtime rejection paths.

- [x] 21.11.1 Port **generate-package** preflight. Validate the approved review again, library name, native settings, entry header, destinations, existing pointer and collisions before writing.
- [x] 21.11.2 Generate Meo modules and package-local C adapters for supported aliases, records, fixed fields, constants, strings, buffers, resources and errors. Preserve manual and excluded decisions.
- [x] 21.11.3 Port synchronous replies, copied and borrowed data, weak IDs, delivery queues, worker lifetimes, unregister and final acknowledgement. Prove cleanup across partial initialization and callback rejection.
- [x] 21.11.4 Reproduce source inventories, transitive inputs, generated files and `bindings.json`. Check independent consumers for conflicting headers and package-local configuration.
- [x] 21.11.5 Run the reference validation probes through the normal driver before publication. Rehash every original input afterwards. Publish the simple package form through 21.10.
- [x] 21.11.6 Stage the delivery-plan form privately until 21.12 verifies its receipt and archive. Reject an interrupted or incomplete delivery without changing the pointer.

### 21.12 — Seal deliveries and verify releases

[Sealing](../tools/bind/meo/src/bindtool/seal.meo) and
[verification](../tools/bind/meo/src/bindtool/release.meo) are available
in the development tool. Windows x64, Linux x64 (WSL) and experimental
macOS arm64 passed the project regression and [receipt tests](../tests/harness/phase21_release.py).
The project test independently encodes the complete expected ZIP, checks
both hashes, extracts and verifies the workspace and runs its locked offline
consumer. Receipt tests compare the two tools on a relocated tree and
check rejection of links without requiring identical link diagnostics.

- [x] 21.12.1 Reproduce [release.cpp](../tools/bind/release.cpp) file lists, empty directories, receipt format, review identity, tool hashes, provider and target configuration.
- [x] 21.12.2 Reject leaked author paths in native, portable and UTF-16 forms. Check portable collisions, unexpected links and changed files in a relocated workspace.
- [x] 21.12.3 Port **verify-release**. Check the trusted receipt digest before trusting its contents. Validate target and platform, then compare files and empty directories in both directions.
- [x] 21.12.4 Reproduce stored ZIP bytes, ordering, timestamps, modes, UTF-8 names and CRCs. Verify the written archive digest separately from the receipt digest.
- [x] 21.12.5 Complete delivery-plan publication with workspace and archive paths and both hashes. Inject receipt, archive and pointer failures. Verify previous releases and retry from another root.

### 21.13 — Reproduce all sample workflows and run differential acceptance

The [sample regression](../tests/harness/phase21_samples.py) exercised the
development executable on Windows x64, Linux x64 through WSL and experimental
macOS arm64. Each host passed all three pinned inputs, independent discovery
and generated-source comparisons, relocation, stale review rejection,
read-only analysis, offline release, run, debug, test and rollback.
The LVGL queue uses the same Meo sources with allocation instrumentation.
Eight events arrived and the ninth was rejected with zero live entries.
Nuklear and LVGL RGB hashes matched across hosts. No interactive window
was tested. SQLite returned 42 and reported zero live SQLite bytes on exit.

| Host | SQLite preparation | Relocated review + generation | Clean consumer build | SQLite peak bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows | 37.451 s | 221.775 s | 3.362 s | 62,128 |
| Linux | 9.607 s | 25.858 s | 0.767 s | 62,104 |
| macOS | 9.373 s | 39.791 s | 0.345 s | 65,408 |

These are individual runs. They cannot establish the 21.1 median performance
gate. The initial Windows SQLite preparation exceeded 420 seconds. Reusing
a byte-offset line index and scanning macro lines once removed repeated
whole-header scans. Comment text is preserved using Clang byte spans.
The Windows sample currently expects the system tar in C:/Windows/System32.
On Linux the extractor explicitly selects /usr/bin/gzip with an isolated PATH.


The [command comparison](../tests/harness/phase21_tests.py) passed 68 calls
per binary and five negative controls on each host. It checks exact diagnostics,
output trees and stream bytes with verified executable-specific identities.
Only validated, existing release directory names are mapped by publication
order. The reference uses two decimal components and the candidate uses
the private workspace's 32 hexadecimal digits. The Windows parent measured
156 handles in the first run and 158 in the final run. Each count stayed
constant after warming both binaries and after each comparison. Runs
warming only the reference had inconsistent parent counts and were rejected.
The candidate's allocation probe reported zero final bytes on each call.
This is finite coverage, not exhaustive allocation-failure evidence.

[Paired timing](../tests/harness/phase21_metrics.py) used a warmup then
three alternating uninstrumented runs with matching output. Each timing
shows reference / Meo milliseconds. The comparison of positive commands
uses a single small header and a generated support file.

| Host | Help | Support | Inspection | Reference / Meo bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows | 9.852 / 25.570 | 13.503 / 48.896 | 423.698 / 460.342 | 6,353,408 / 4,149,248 |
| Linux | 3.027 / 1.272 | 3.248 / 1.925 | 161.519 / 168.957 | 5,324,008 / 3,836,264 |
| macOS | 2.463 / 2.243 | 2.599 / 2.333 | 140.654 / 170.924 | 3,566,280 / 3,196,008 |

Windows support (+262%) and macOS inspection (+21.5%) reproduced above
the 10% threshold in two batches. Windows startup alone accounts for
part of the difference. At this baseline compiler output capture reserved two 96 MiB
buffers even when a command writes a small response. Tracked bytes include
that capacity. These measurements predate the final build. Startup and capture costs
remain profiling targets. See 21.14 for final distribution measurements.

- [x] 21.13.1 Port **sample** from [samples.cpp](../tools/bind/samples.cpp). Verify pinned inputs, reviewed extraction tools, workspace exclusivity, path limits and cleanup. Never execute an input recipe as code.
- [x] 21.13.2 Recreate database, canvas and widgets workspaces with the Meo candidate. Compare generated source, decision counts and remaining author work. Preserve SQLite cleanup, RGB hashes, event delivery and rejection behavior.
- [x] 21.13.3 Run the [native matrix](../tests/harness/native_bind_matrix.py), [installed workflows](../tests/harness/native_bind_tests.py) and [Phase 19 suites](records/phase-19/practical-interop.md#reproduction) against both binaries. Verify each harness actually selected the intended binary.
- [x] 21.13.4 Replay all 14 commands with legacy files and candidate files. Check help, negative cases, first diagnostics, exit codes, standard streams, generated bytes and prior artifacts. Require explicit review of every difference.
- [x] 21.13.5 Exercise read-only, relocated and offline consumers with Python, development sources and the reference absent. Verify run, debug, test, invalidation and rollback. Keep interactive GUI evidence separate.
- [x] 21.13.6 Compare peak tracked bytes, allocations, handle counts, temporary disk, build and execution times, executable and distribution sizes per host. Investigate regressions against 21.1. Publish a pass, fail or unsupported result per case.

### 21.14 — Replace the installed author tool and prove rollback

The [development builder](../scripts/build_bind.py) accepts
`--candidate-compiler` with a separate output. It copies only Meo sources,
manifest and lock into a fresh project. The [bootstrap test](../tests/harness/phase21_bootstrap.py)
passed on all three hosts, including failed compilation, invalid help,
replacement denial, a successful replacement and a separate CLI consumer.
Release checks reject a missing or stale author when an expected digest
is supplied and check the target executable header. The ordinary optional
author path cannot independently establish freshness without a trusted pin.
The default builder and release workflows now build the locked Meo
project offline and pin the staged author's SHA-256 for packaging.
[Reference builds](../scripts/build_bind_reference.py) retain the legacy
development and sanitizer options. The Windows executable measured
4,169,728 bytes. Dependency checks found only Windows system and C runtime
imports, Linux libc, libm and loader, and macOS libSystem respectively.
No author executable or C++ frontend is needed to bootstrap the Meo tool.

The [distribution rehearsal](../tests/harness/phase21_distribution.py)
passed on all three hosts. Sizes are bytes and times are milliseconds.
Windows used the pinned release toolchain in a private staging directory.
These are individual runs, separate from the paired timing medians above.

| Host | Installed | Compressed | SQLite preparation | Relocated review and generation | Consumer build | SQLite peak / final bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 545137186 | 118882178 | 28910 | 92678 | 5824 | 62128 / 0 |
| Linux x64 (WSL) | 329738474 | 95865205 | 9633 | 18839 | 786 | 62104 / 0 |
| macOS arm64 (experimental) | 1142957742 | 209366668 | 9417 | 24429 | 348 | 65408 / 0 |

On each host the native matrix passed 19 groups for each implementation
across the initial runs and focused reruns. The optional prebuilt LVGL
archive was skipped. Fresh packages exercised eight deliveries and a
rejected ninth with zero live allocations. Extracted tools produced SQLite
42 and matching headless Nuklear and LVGL images. No interactive window
claim follows. The Phase 19 regressions included 33 rejected contracts
and 77 injected runtime failures. Linux ran ASan, UBSan and LeakSanitizer,
macOS ran ASan and UBSan, and Windows used allocation tracking.

Persistent allocation denial exposed abandoned staging even when tracked
bytes returned to zero. The [scratch regression](../tests/harness/phase21_scratch.py)
now verifies cleanup and retry. Private temporary trees release descendants
without allocating Meo values. Large samples use selected failure points.
Full allocation sweeps are confined to focused probes.

Final tracked support probes used two slots for success and zero for
rejection. Each finished with zero live bytes. The final 68-call comparison
measured child peak memory separately from tracked allocations.

| Host | Attempts success / rejection | Tracked peak bytes success / rejection | Child peak bytes reference / instrumented Meo |
| --- | ---: | ---: | ---: |
| Windows | 393 / 276 | 198643 / 197843 | 16723968 / 19951616 |
| Linux | 361 / 274 | 133254 / 132597 | 256782336 / 256782336 |
| macOS | 361 / 274 | 132982 / 132325 | 136577024 / 219512832 |

The Windows and macOS child peaks exceed the 10% review threshold.
The instrumented executable includes an allocation ledger and the peak
includes child processes. These measurements cannot isolate release
memory overhead. Keep uninstrumented profiling as a follow-up.

For rollback restore the previous compiler, standard packages, toolchain
and author together, verify the distribution fingerprint, then use the
matching reviews and release pins. The rehearsal rejected a stale review
without changing the published tree, restored the old installation and
verified its review, pin, release and independent consumer. Never reuse an
approval with a different author digest.

- [x] 21.14.1 Update [build_bind.py](../scripts/build_bind.py) and installation scripts to build the locked Meo project with the freshly built driver. Preserve supported development, sanitizer and output options or obtain a separate compatibility decision.
- [x] 21.14.2 Prove a clean bootstrap without the old binary, generated C++ includes, C++ frontend or C++ runtime dependency for the author tool. Audit the new executable's host dependencies and licenses. Verify an ordinary consumer build never invokes it.
- [x] 21.14.3 Stage and smoke-test the candidate beside the selected compiler. Replace the installed binary atomically only after successful checks. Simulate failed build, validation and replacement with the prior binary intact.
- [x] 21.14.4 Check [release packaging](../scripts/release_archive.py) explicitly. Author-enabled distributions must fail verification if the binary is missing, stale or wrong for the target. Extract and rerun all installed workflows from a clean directory.
- [x] 21.14.5 Rehearse rollback to the fingerprinted previous distribution. Verify old reviews, pins, releases and independent consumers remain usable under their matching tools. Keep rollback explicit and outside normal execution.
- [x] 21.14.6 Update installation, authoring, verification, status, platform and architecture documents. Retire superseded C++ sources and generators from the active build only after recording reproducible reference evidence and rollback instructions.

**Exit.** All 14 commands run from the installed Meo implementation.
Each supported host has command-level parity, cleanup and distribution
evidence, with experimental macOS results reported separately. No unresolved
ownership, output compatibility, bootstrap or rollback failure can be waived
by passing sample builds. The C++ reference remains recoverable from the
recorded revision.

### Phase 21 follow-up — Windows command-line performance

The first [Windows process adapter](../stdlib/process/native/process.h) optimization used
thread-safe, retryable initialization. Each successful initialization calls
`CommandLineToArgvW` once, copies the user arguments and immediately releases
the DLL and Windows allocation. The immutable UTF-16 snapshot and offsets
reserve 96 KiB of zero-initialized process storage when argument access is
linked. UTF-8 conversion still happens per read, so an invalid argument
does not invalidate other entries. No caller buffer is retained.

The [project test](../tests/harness/driver_commands_tests.py) checks repeated
reads, empty strings, quoting and Unicode. The [native tests](../tests/fixtures/process_arguments_tests.py)
with `--arguments-only` cover initialization retry, immediate release,
invalid UTF-16 and 21 single plus 21 persistent allocation failures.

[Paired Windows measurements](../tests/harness/phase21_metrics.py) used
three measured runs after warmup. Times are median milliseconds. Each
pair ran separately with the same compiler and verified outputs.

| Operation | Previous Meo | Updated Meo | C++ reference | Updated Meo in C++ comparison |
| --- | ---: | ---: | ---: | ---: |
| Help with compiler path | 25.477 | 12.702 | 9.807 | 12.182 |
| Support generation | 46.215 | 14.533 | 14.451 | 14.183 |
| Inspection | 436.696 | 434.631 | 415.847 | 408.575 |

Help and support generation improved by 50% and 69%. Help still took
2.4 ms longer than C++ in its paired run. Inspection varied enough that
these results do not establish an improvement. The Windows executable
grew by 1,024 bytes. Existing approvals remain tied to the author digest.

### Phase 21 follow-up — Unicode Windows executable entry

The [Windows driver](../driver/toolchain/clang_windows.c) selects the
Unicode CRT for executable links. The [generated entry](../compiler/src/codegen/c/emit_c.c)
disables MinGW wildcard expansion and passes the borrowed UTF-16 vector
to the argument adapter before entering the original main or scheduler.
The adapter copies each requested string to caller-owned storage. Ordinary
driver-built programs avoid both the DLL load and the 96 KiB snapshot.
DLLs, POSIX startup and the public process API retain their previous contracts.

Ambiguous quotes and unusual command lines still use the shell parser
per read. Each call releases its temporary storage immediately. Standalone
emitted C without the Windows driver flags uses the earlier snapshot.
The [Windows tests](../tests/fixtures/process_arguments_tests.py) compare
raw lines with the shell parser, including literal wildcards, and check
ordinary reads with DLL loading denied. They also cover invalid UTF-16,
scheduled execution, retry and 42 injected allocation failures. The
[project regression](../tests/harness/driver_commands_tests.py) exercises
literal wildcards, Unicode, quotes, trailing backslashes and empty values.

Paired release medians in milliseconds used three measured runs after
warmup with output checks. Each cell gives the comparison executable
followed by the new Meo executable.

| Host and comparison | Help with compiler path | Support generation | Inspection |
| --- | ---: | ---: | ---: |
| Windows x64, C++ first batch | 10.805 / 7.946 | 14.929 / 10.204 | 420.749 / 425.221 |
| Windows x64, previous Meo | 12.910 / 7.817 | 14.284 / 10.018 | 421.622 / 400.025 |
| Windows x64, C++ second batch | 10.044 / 8.113 | 14.028 / 9.735 | 434.254 / 427.548 |
| Linux x64 (WSL), C++ | 2.813 / 1.222 | 2.944 / 1.558 | 162.359 / 173.590 |
| macOS arm64 (experimental), C++ | 2.327 / 2.461 | 2.352 / 2.541 | 139.520 / 170.505 |

Windows help took 19–26% less time than C++ and support generation took
31–32% less. Inspection varied by about 1.5% in either direction. The
Windows Meo executable remained 4,170,752 bytes. Reviews must match the
rebuilt tool's digest.

All three hosts passed distribution verification, the quick tier, the
[Phase 20 package suite](../tests/harness/phase20_tests.py) and the
[paired comparison](../tests/harness/phase21_metrics.py). The Windows
toolchain probe also checked executable and DLL flags. POSIX timings
are controls. macOS inspection remained 22.2% slower than C++, above
the review threshold. This Windows change does not address that cost.

### Phase 21 follow-up — Inspection performance and streaming

[Standard library revision 55](guides/standard-foundations.md) keeps the
public compiler ABI, language ownership rules and existing binary capture
contract. The initial macOS profile measured 170.3 ms for Meo versus
140.4 ms for C++. Larger reads and full-capacity buffer reuse together
reduced the experimental build to 145.0 ms. The shipped implementation
also changes file lifetime, capture growth and JSON traversal.

- [x] Increase [file hashing](../stdlib/hash/src/hash/api.meo) to at most
  1 MiB per read. Size small buffers to the file, retain the caller's limit
  and reject growth or truncation.
- [x] Add [FileReader](../stdlib/filesystem/src/filesystem/api.meo) for
  sequential reads from one owned handle. Short reads continue. Explicit
  close reports errors and unwinding drops any remaining resource.
- [x] Reuse [Clang scratch buffers](../tools/bind/meo/src/bindtool/toolchain.meo)
  within the toolchain queries and inspection passes. Each scope owns
  16 KiB for stdout and 4 KiB for stderr. No shared mutable cache.
- [x] Add [bounded text capture](../stdlib/process/src/process/api.meo).
  Keep the separate 96 MiB limits. Probe a full buffer before growing
  private storage, preserve partial UTF-8 sequences and decode only the
  selected stream. Never repeat a command to obtain more output.
- [x] Profile [JSON parsing](../stdlib/json/src/json/api.meo) and
  [Clang location traversal](../tools/bind/meo/src/bindtool/discovery.meo).
  Decode plain strings directly from their input span. Skip the recursive
  source-location walk when a validated subtree has no file member.
  Keep the ordered walk for spelling, expansion and inclusion locations.

The [installed tests](../tests/harness/phase20_tests.py) compare a
multi-chunk digest with Python, check exact limits and overflow on both
streams, and inject allocation failures in the [stream project](../tests/fixtures/phase20/stream.meo).
The [AST profile](../tests/fixtures/phase20/profile.meo) checks both
traversals against an independent count of file keys. Timings for the
profile include startup and allocation tracking.

Revision 55 passed the quick tier, distribution verification and all 14
installed Phase 20 projects on Windows x64, Linux x64 through WSL and
experimental macOS arm64. On each host, the stream probe reported zero
live bytes, passed single and persistent failure at all 243 observed
allocation points and succeeded on retry. The Linux and macOS stream
probes also passed ASan and UBSan, with LeakSanitizer enabled on Linux.
The POSIX probe forwards argc and argv for the process provider.

The [Windows differential run](../tests/harness/phase21_tests.py) with
`--instrumented --observe-warmup` matched all 68 calls per binary and
caught all five negative controls. Two earlier runs rejected a parent
handle count change from 158 to 156. The optional 90-second observation
showed that same drop 60 seconds into an idle interval after warmup,
without a child running. The settled count remained exactly 156 through
both measured runs. The cause of the delayed release is undetermined.

The [paired benchmark](../tests/harness/phase21_metrics.py) measured two
release batches per host. Each cell shows C++ / Meo median milliseconds
after warmup, with three samples per executable per batch, alternating
order and checking output bytes. Inspection used a single declaration.

| Host and batch | Help with compiler path | Support generation | Inspection |
| --- | ---: | ---: | ---: |
| Windows 1 | 11.770 / 9.911 | 16.436 / 12.245 | 490.865 / 484.833 |
| Windows 2 | 12.685 / 9.575 | 16.731 / 11.440 | 479.413 / 472.250 |
| Linux 1 | 3.029 / 1.294 | 3.351 / 1.700 | 164.242 / 181.304 |
| Linux 2 | 2.911 / 1.377 | 3.252 / 1.687 | 163.488 / 175.285 |
| macOS 1 | 2.364 / 2.298 | 2.505 / 2.523 | 139.789 / 126.329 |
| macOS 2 | 2.209 / 2.369 | 2.501 / 2.456 | 140.176 / 125.853 |

macOS inspection took 9.6–10.2% less time than C++. Windows was within
1.5%. Linux remained 7.2–10.4% slower than C++. In separate Windows
comparisons against the previous Meo executable, inspection took 5.8–7.9%
less time. A 12.5% increase in support generation fell to 3% on repeat.
These are small workloads, and differences of a few percent can be noise.

| Host | AST parse ms | Full walk ms / attempts | Pruned walk ms / attempts |
| --- | ---: | ---: | ---: |
| Windows | 28.83 | 31.62 / 7,162 | 34.91 / 5,170 |
| Linux | 19.76 | 23.81 / 7,387 | 21.24 / 5,281 |
| macOS | 80.28 | 97.21 / 71,755 | 78.77 / 36,523 |

These single instrumented runs include parsing in both walks. All three
hosts used fewer allocations. The Windows traversal took longer in this
sample. Keep large-header performance and Linux inspection under review.

### Phase 21 follow-up — Fewer Clang launches during inspection

For the small `inspect meter.h report.json --symbols answer` case the Meo
author now needs four Clang launches instead of seven. The historical C++
reference uses six. The optimization belongs to the author tool and changes
no language rule, compiler ABI or review format.

- [x] Collect the second dependency list during the final type probe using
  [Clang dependency output](../tools/bind/meo/src/bindtool/types.meo).
  Compare both lists and recheck containment, identities and digests before
  publication. Reject additions to the resolved input set. Keep a separate
  scan when there is no probe.
- [x] Read the bundled target from [Clang's version banner](../tools/bind/meo/src/bindtool/toolchain.meo)
  and retain the machine query for unrecognized output.
- [x] Investigate combining preprocessing with AST extraction. Clang's
  preprocessing and AST actions produce different outputs. Keep both and
  obtain the initial dependency list with the [macro pass](../tools/bind/meo/src/bindtool/macros.meo)
  for explicit symbol or constant requests. Mixing dependency text and JSON
  on stdout split a JSON token in a larger probe. Use separate files in a
  scoped temporary tree beside the report and clear it before publication.
  Internal review and sample callers keep independent scans.
- [x] Reuse the resolved include path within one validation and compute
  invariant tool directories outside loops. Preserve the post-hash path
  and identity checks. Never cache digests between invocations.
- [x] Keep [tracked stage timings](../tests/harness/phase21_inspection.py)
  separate from [paired release timings](../tests/harness/phase21_metrics.py).
  Create, build and run a CLI project. Change a transitive header and add
  a dependency during inspection, require rejection with the previous report
  intact, check temporary cleanup and retry. Cover a header without probes.

Each cell below gives the C++ and Meo release medians in milliseconds for
the same inputs. Each run alternated order, discarded one warm-up pair and
measured three pairs. Output and report fingerprints matched.

| Host and run | Help | Generate support | Inspect |
| --- | ---: | ---: | ---: |
| Windows x64 1 | 10.039 / 8.309 | 14.700 / 10.814 | 475.251 / 305.203 |
| Windows x64 2 | 10.800 / 8.843 | 14.988 / 10.298 | 434.017 / 289.827 |
| Linux x64 WSL 1 | 3.027 / 1.331 | 2.865 / 1.773 | 163.432 / 93.082 |
| Linux x64 WSL 2 | 2.814 / 1.444 | 3.015 / 1.962 | 162.247 / 90.353 |
| macOS arm64 1 | 2.480 / 2.375 | 2.319 / 2.420 | 140.037 / 101.729 |
| macOS arm64 2 | 2.422 / 2.397 | 2.509 / 2.539 | 140.418 / 101.786 |

Inspection took 33–36% less time on Windows, 43–44% less on Linux and
27–28% less on experimental macOS. Mac support generation took 1–4%
longer. These figures cover one small header. Larger SDKs, layout probes,
constant measurement and internal review can require additional passes.

All three quick tiers and tracked inspection checks passed with zero live
tracked allocations on success and rejection. Linux and macOS also passed
ASan and UBSan with leak detection enabled on Linux. Use the AST-sized
allocation table for Apple Clang. The Windows 68-command replay passed
five negative controls and exact handle checks after observing the idle
warm-up period. An earlier run saw two parent handles close during the
C++ reference measurement. The handle equality requirement stayed in place.

## Publication strategy — Developer preview through 1.0

See the [pre-release readiness assessment](pre_release_preparing.md) for
the baseline findings, design trade-offs and rationale behind Phases 22–27.

**Planned.** Make everyday applications practical while keeping the language
core small. Start from the [revision 55 standard library](guides/standard-foundations.md),
[implementation status](guides/status.md) and [platform matrix](architecture/platform-support.md#current-platform-matrix).
The milestones below describe work to evaluate and deliver. Listing a syntax,
API, command or ABI proposal does not approve it.

### Release checkpoints

Release checkpoints draw from multiple phases. Bring forward the installation,
documentation and verification work needed for each preview. Collect feedback
from external developers starting with 0.1.

| Target | Minimum evidence |
| --- | --- |
| 0.1 Developer Preview | Essential Phase 22 APIs for a tested CLI utility, numeric literals and ownership diagnostics, working help and version reporting, a clean installation and a beginner tutorial. |
| 0.2 Application Preview | A working HTTPS client, DNS, safe resource composition, package consumption and offline rebuilds. |
| 0.3 Ecosystem Preview | SQLite and GUI packages, an official catalogue and applications that exercise those packages. |
| 0.5 Beta | Stable ownership rules, a documented compatibility policy and broader application validation. |
| 1.0 Stable | Published compatibility commitments, verified release artifacts, resolved release blockers and evidence from sustained external use. |

### Requirements across Phases 22–27

- Follow the [V1 rule hierarchy](language/specification.md#which-rule-governs).
  Review syntax, ownership, concurrency and ABI decisions explicitly before implementation.
  Keep ownership visible and arithmetic consistent across debug and release.
- Keep reusable policy in Meo packages. Use narrow native adapters for host
  services and established providers. Keep GUI, database and AI integrations
  outside the compiler and standard library. Defer compiler self-hosting.
- Specify ownership, limits, aliasing, failure behavior and cancellation for
  each public API. Preserve prior outputs on failed publication. Require zero
  live tracked allocations and balanced native resources on tested success,
  rejection, allocation failure, exception and cancellation paths. Never free
  storage while a native provider can still access it.
- Exercise real projects through the installed CLI. Follow the
  [verification guide](guides/verification.md) and [working guide](../AGENTS.md).
  Run host groups sequentially and record passed, failed, skipped and
  unsupported checks separately. Stress and live TCP tests require explicit
  authorization. Record outstanding limitations before advancing a release.

## Phase 22 — Standard library foundations

Build the reusable pieces needed by ordinary CLI and data-processing programs.
Use [meo-bind](../tools/bind/meo/README.md) to identify duplicated application helpers.

- [x] **22.1 API conventions.** Define errors, size limits, caller-owned destinations, explicit copies, append versus replace behavior and rollback on failure.
- [x] **22.2 Mathematics.** Add integer and floating-point helpers, rounding, powers, logarithms, trigonometry and constants. Specify overflow, domain errors and special values.
- [x] **22.3 Time.** Separate monotonic intervals from UTC timestamps. Add checked durations, calendar operations, ISO 8601 parsing and formatting, and elapsed-time measurement.
- [x] **22.4 Randomness.** Provide seeded generators, bounded sampling and shuffle. Expose secure OS randomness separately and verify deterministic test vectors.
- [x] **22.5 Algorithms.** Extend string ordering to generic value sorting, search, reversal, predicates and transformations. Verify comparator failures and identity preservation before admitting embedded elements.
- [x] **22.6 Text.** Add bounded delimiter, whitespace and line splitting, split-once, token scanning, padding and escaping. Test Unicode and empty fields.
- [x] **22.7 Formatting.** Add precision, rounding, scientific notation, radix, alignment and padding with predictable locale-independent output.
- [x] **22.8 Encoding.** Add hex, Base64, URL-safe Base64 and percent encoding. Check invalid inputs, binary widths, byte order and destination capacity.
- [x] **22.9 Streaming I/O.** Design scoped reader and writer capabilities across files, buffers, pipes and sockets. Implement buffering, exact reads, complete writes, line decoding and bounded copies.
- [x] **22.10 JSON and TOML.** Preserve document-owned nodes. Add typed access, missing-field handling, bounded JSON construction, error paths and streaming. Extend TOML getters and writing.
- [x] **22.11 CLI parsing.** Support subcommands, options, defaults, repeated arguments, help and the `--` terminator. Compare behavior with existing tools.
- [x] **22.12 Testing.** Extend [meo test](guides/testing.md) with informative assertions, expected exceptions, fixtures, temporary storage and cleanup checks.
- [x] **22.13 Logging.** Add levels, timestamps, structured fields and configurable destinations. Specify redaction, flush and write-failure behavior.
- [x] **22.14 Verification.** Exercise the installed APIs in a real utility on each host. Record throughput, peak storage, allocation failures and cleanup. Update package revisions, generated artifacts and API guides together.

### Wave A — Revision 56 verification

Completed 22.1–22.4 and 22.8. The [API guide](guides/wave-a.md) covers
limits, exceptions, ownership, prefix replacement and rollback. The four
packages add no syntax, compiler ABI or ownership changes.

- [std.math](../stdlib/math/src/math/api.meo) uses int64 and float64
  helpers with distinct integer names and a package-local math adapter.
- [std.time](../stdlib/time/src/time/api.meo) keeps monotonic measurements
  separate from Unix milliseconds. Calendar conversion and ISO parsing use
  years 1–9999, UTC and explicit offsets. Named zones remain deferred.
- [std.random](../stdlib/random/src/random/api.meo) separates repeatable
  sampling from OS random bytes. Sampling and shuffle cover int64 lists.
- [std.encoding](../stdlib/encoding/src/encoding/api.meo) covers hex,
  percent escapes, padded Base64 and unpadded Base64url. Reuse the existing
  byte cursor for unsigned widths 1–8 and explicit byte order.

The [Wave A harness](../tests/harness/phase22_tests.py) created a real CLI
project on Windows x64, Linux x64 through WSL and experimental macOS arm64.
Debug and release passed independent binary and Gregorian vectors. Each host
reported a 740-byte tracked peak and zero live allocations in the combined
fixture. Single and repeated allocation denial at all 167 observed attempts
and a clean retry passed. ASan and UBSan ran on Linux and macOS with leak
detection enabled on Linux. The count covers the fixture, not every possible
input, host failure or allocation in a system provider.

All three hosts passed installed distribution verification, the quick tier,
final-value tests, all 14 Phase 20 projects, architecture checks and the
standalone distribution and rollback probe. The latter now uses the bundled
Windows sysroot and the Linux math and threading link flags. No stress or
live TCP tests were run.

### Wave B — Revision 57 verification

Completed 22.6, 22.7 and 22.10–22.13. The [package guide](guides/wave-b.md)
covers limits and ownership. Existing string methods, Boolean test discovery,
language syntax and compiler ABI stay unchanged.

- [std.text](../stdlib/text/src/text/tokens.meo) adds explicit UTF-8 scanning,
  splitting, padding and reversible escaping. [std.format](../stdlib/format/src/format/api.meo)
  adds signed radix conversion, alignment and locale-independent binary64
  formatting with ties to even.
- [std.json](../stdlib/json/src/json/writer.meo) adds typed access with JSON
  Pointer diagnostics, validated construction and bounded JSON Lines input.
  Nodes remain document-owned. [std.toml](../stdlib/toml/src/toml/writer.meo)
  adds calendar and floating reads and validated root scalar writing.
- [std.cli](../stdlib/cli/src/cli/api.meo) handles commands and options.
  The regression compares a shared generate-support invocation with meo-bind,
  which keeps its specialized grammar.
- [std.testing](../stdlib/testing/src/testing/api.meo) adds assertions,
  exception checks and scoped temporary fixtures. [std.log](../stdlib/log/src/log/api.meo)
  emits synchronous UTC JSON lines with explicit sensitive fields. Files
  require a single writer and an interrupted append may be partial.

The [installed project suite](../tests/harness/phase22b_tests.py) exercised
debug and release builds, independent decimal vectors, invalid input,
real command arguments, passing and failing tests, redaction and three
logging destinations. Each fixture denied each observed allocation once
and repeatedly, then ran a clean retry. All probes ended with zero live
tracked bytes. No fixture directory remained after any attempt.

| Host | Combined attempts / peak bytes | Fixture and log attempts / peak bytes |
| --- | ---: | ---: |
| Windows x64 | 1,240 / 4,564 | 307 / 196,978 |
| Linux x64 (WSL) | 1,240 / 4,564 | 306 / 131,491 |
| Experimental macOS arm64 | 1,240 / 4,564 | 305 / 131,543 |

ASan and UBSan ran on Linux and macOS, with leak detection on Linux.
The counts cover exercised paths and tracked allocations. All three hosts
also passed Wave A, the quick tier, final values, Phase 20, architecture,
installation and distribution rollback checks. No stress or live TCP tests
ran. Wave C below covers the remaining Phase 22 work.

The author build emitted unused-expression warnings in generated C on all
hosts. The Mac SDK also flagged the existing process launcher call to
`posix_spawn_file_actions_addchdir_np` as deprecated.

### Wave C — Revision 58 verification

Completed 22.5, 22.9 and 22.14. See the [Wave C guide](guides/wave-c.md)
for the public contracts and [project suite](../tests/harness/phase22c_tests.py)
for reproduction. These were the final three open Phase 22 items.

- [std.order](../stdlib/order/src/order/values.meo) adds stable generic
  sorting, first-match binary search, reversal, predicates and transformation
  with append rollback. Comparator failure leaves the original order intact
  when callbacks honor the no-mutation contract. Only value elements qualify.
  Embedded identity and implicit class copies remain outside the API.
- [std.io](../stdlib/io/src/io/api.meo) owns bounded byte queues, with exact
  reads, complete buffered writes, staged copies, UTF-8 line decoding,
  file transfers and nonblocking child pipes. Socket code uses caller-owned
  local scratch across suspension. The [example](../tests/fixtures/phase22/sock_c.meo)
  passed check and build only. The checker now resolves direct readiness
  factories from their provider signatures. Missing arguments fail at the
  source call and preserve the prior executable.
- The [utility](../tests/fixtures/phase22/utility_c.meo) reads 128 UTF-8
  lines, sorts them and emits JSON. Throughput uses the median of five
  release invocations, including process startup and captured output, for
  1,406 input bytes. These numbers describe this host workload only.
  Tracked bytes are from a separate instrumented run and exclude OS memory.

| Host | KiB/s | Utility peak bytes | Combined fixture denial points |
| --- | ---: | ---: | ---: |
| Windows x64 | 84.4 | 50,668 | 253 |
| Linux x64 through WSL | 330.9 | 50,668 | 252 |
| Experimental macOS arm64 | 243.2 | 50,668 | 251 |

The full utility recorded 17,226 allocation attempts. High allocation
volume and the int64-per-byte queue are performance follow-ups.
Single and repeated allocation denial covered all observed attempts in the
combined fixture and a two-line utility run (185 points), followed by a
clean retry. The full benchmark did not undergo exhaustive denial.
All measured runs ended with zero live tracked bytes. Linux and macOS
used ASan and UBSan for these probes, with leak detection on Linux.

All hosts passed the quick tier, Waves A and B, Phase 20, final-value,
architecture, installed distribution and rollback checks. The socket
example was never executed. No stress or live TCP tests ran.

### Phase 22 follow-up — Allocation profile and buffered I/O, revision 59

Completed before Phase 23. Public signatures, ownership, ABI and byte limits
are unchanged. The [profile](../tests/harness/phase22_profile.py) measures
cumulative utility stages in separate processes and a standalone queue.
The [installed suite](../tests/harness/phase22c_tests.py) checks complete
output, byte values 0–255 across compaction, repeated JSON snapshots,
rejection, retry, allocation counts and peak storage.

| Workload | Rev 58 attempts | Rev 59 attempts | Rev 58 peak bytes | Rev 59 peak bytes |
| --- | ---: | ---: | ---: | ---: |
| 4 KiB queue round trip | 8,210 | 11 | 53,936 | 8,904 |
| Read lines | 5,030 | 1,065 | 30,778 | 9,298 |
| Through sort | 13,193 | 4,460 | 30,778 | 12,584 |
| Through writer construction | 16,541 | 7,039 | 30,778 | 19,239 |
| Full utility including validated snapshot | 17,226 | 7,719 | 50,668 | 38,173 |

The isolated rev 58 stages were measured on Windows. The full rev 58
utility used the Wave C baseline above. Rev 59 counts and peaks matched
on all three hosts. The queue measurement includes a 4 KiB caller buffer.
Thresholds in the harness guard these fixtures only.

- io.Buffer stores uint8 elements and keeps a scoped weak reference for
  each loop. It reserves space by chunk with geometric growth capped at
  the configured limit. JSON Lines uses byte elements too.
- Stable sort snapshots values once, preallocates scratch and swaps index
  lists after each merge pass. Comparators still receive values.
- JSON construction joins fragments at snapshot time. A bounded stack
  tracks container kinds. The same parser checks duplicate keys, depth
  and syntax with preallocated node storage.

| Host | Rev 58 → 59 KiB/s | Combined fixture denial points |
| --- | ---: | ---: |
| Windows x64 | 84.4 → 81.5 | 325 |
| Linux x64 through WSL | 330.9 → 400.9 | 324 |
| Experimental macOS arm64 | 243.2 → 254.9 | 323 |

The five-run median includes startup. Windows was slightly slower.
The measured benefit across hosts is lower allocation volume and peak
tracked storage. The full utility ran normally. Single and repeated
denials covered every observed attempt in the combined fixture and 156
points in the two-line utility, with clean retries and zero tracked bytes
live at exit. Linux and macOS used ASan and UBSan with leak detection on
Linux. All hosts passed the quick tier, final values, Waves A–C, Phase 20,
architecture, installed distribution and rollback checks. No stress or live
TCP tests ran.

## Phase 23 — Language usability and ownership

Use application evidence to decide which changes need compiler support.
Keep existing ownership prefixes and avoid implicit class copies or unrestricted strong returns.

- [x] **23.1 Numeric literals.** Review hexadecimal, binary and digit separator syntax. Cover contextual types, overflow, malformed tokens, formatting and editor support.
- [x] **23.2 Ownership diagnostics.** Explain owner origins, invalid escapes, weak expiry, embedded replacement, captures and safe alternatives with source spans.
- [x] **23.3 Generic diagnostics.** Show inferred types, failed constraints and originating call sites. Test CLI and LSP agreement.
- [x] **23.4 Collection outputs.** Compare caller-owned destinations and constructor results for split, filter and query operations. Test aliasing, partial failure and existing contents before considering new ownership rules.
- [x] **23.5 Native resource composition.** Prototype scoped access, connection ownership, pooling, replacement and cancellation using HTTP and SQLite. Verify final acknowledgement and exactly-once release.
- [x] **23.6 Collection literals.** Evaluate value-only construction first. Specify evaluation order, duplicate keys and partial initialization cleanup.
- [x] **23.7 Local inference.** Evaluate unambiguous initialized locals while retaining ownership prefixes and explicit public signatures.
- [x] **23.8 Numerical constraints.** Test generic reductions and arithmetic against existing constraints. Review any additional capabilities before changing the type system.
- [x] **23.9 Typed buffers.** Prototype contiguous numerical storage in a package. Check dimensions, alignment, indexing, byte-size overflow, views and native borrow lifetimes.
- [x] **23.10 Compatibility audit.** Compare existing projects, diagnostics, editor behavior, debug and release results, memory use and ABI compatibility. Record accepted and deferred decisions.

### Phase 23 verification and decisions

Completed 23.1–23.10. See the [decision guide](guides/phase-23.md) and
[installed project suite](../tests/harness/phase23_tests.py). The approved
syntax change is limited to [numeric literals](language/syntax.md#literals).

- **23.1** Decimal separators, binary and hexadecimal integer magnitudes
  retain original source spelling, existing contextual widths and checked
  conversions. The generated TextMate grammar and formatter cover them.
- **23.2–23.3** Local owner and weak declarations, capture and replacement
  advice, class return diagnostics and generic bound evidence use existing
  source tokens. CLI check, build and stdio LSP tests agree on the primary
  message and line for the regression cases. Failed builds preserve output.
- **23.4** Keep caller-owned append with explicit rollback, and constructor-owned
  results for independent snapshots. Tested split, aliased filter and SQLite
  row output with populated destinations and partial failure.
- **23.5** The [native lab](../tests/fixtures/phase23/lab.meo) exercised
  scoped handles, a one-slot offline HTTP pool, stale leases, double-use
  rejection, cancellation and final acknowledgement. Real SQLite interruption,
  statement finalization, reuse and release ran against system libraries.
  No production HTTP client, network traffic or concurrent pool is implied.
- **23.6–23.7** Evaluation complete. Keep explicit construction and typed
  locals. Left-to-right staging, duplicate-key policy, partial cleanup,
  ambiguous initializers and contextual width loss are documented.
  Collection literal syntax and contextual `var` remain unapproved.
- **23.8–23.9** Existing numeric constraints handle seeded reductions and
  multiplication. A package-local float32 matrix checks dimensions, byte-size
  overflow, alignment, indexing, borrowed access and weak view expiry.
  No public tensor package, additional constraint or ownership change.
- **23.10** Windows x64, WSL Linux x64 and experimental macOS arm64 passed
  debug and release projects, ABI v2 fixture header comparison, native
  lifetime and flow tests, quick tier, final values, Phase 20, all three
  Phase 22 waves, architecture and distribution rollback. The ABI check
  compares headers for equivalent numeric spellings. Editor evidence is
  automated grammar and LSP testing, without interactive UI testing.

| Allocation fixture | Attempts | Peak tracked bytes | Final tracked bytes |
| --- | ---: | ---: | ---: |
| Values, collections and generics | 135 | 2,101 | 0 |
| Offline resources and typed storage | 87 | 1,350 | 0 |

All hosts matched. Both fixtures passed single and repeated allocation
denial at each observed point and a clean retry. ASan and UBSan ran on
Linux and macOS with leak detection on Linux. The ledger covers the probe
and compiled adapter allocations. SQLite also checks its own counters at
shutdown. No stress or live TCP tests ran.

## Phase 24 — Networking and application services

Extend [the TCP contract](language/syntax.md#built-in-tcp) through packages.
Keep deadlines and cancellation meaningful through resolution, connection,
streaming and shutdown.

- [x] **24.1 Addressing and DNS.** Add IP and socket address values, hostname resolution and cancellable lookup without blocking scheduler workers.
- [x] **24.2 TCP streams.** Integrate bounded buffering, delimiter reads, exact transfers, socket options and graceful half-close with existing ownership rules.
- [x] **24.3 URLs.** Parse, construct and resolve URLs. Test IPv6 hosts, relative paths, query parameters and invalid encodings.
- [x] **24.4 TLS.** Select a maintained provider, review packaging and trust-store requirements, and test certificate and hostname verification failures.
- [x] **24.5 HTTP client.** Implement common methods, headers, bodies, redirects, connection reuse, deadlines and explicit response limits.
- [x] **24.6 Streaming HTTP.** Support incremental uploads and downloads, bounded buffering, cancellation, partial transfers and backpressure.
- [x] **24.7 HTTP server.** Exercise concurrent requests, routing, parsing limits, response writing and graceful shutdown.
- [x] **24.8 WebSocket.** Verify handshake, framing, fragmentation, message limits, control frames and closure.
- [x] **24.9 UDP.** Add datagram endpoints with explicit truncation, timeout and cancellation behavior.
- [x] **24.10 Runtime audit.** Measure worker capacity, outstanding operations and retained buffers. Diagnose stalled providers and verify late acknowledgements without premature release.

### Phase 24 verification and limits

Revision 60 adds [address and HTTP packages](guides/phase-24.md), extends
`std.net` and adds delimiter reads to `std.io`. Language syntax, ownership,
compiler ABI and scheduler policy are unchanged. The [project suite](../tests/harness/phase24_tests.py)
creates, builds and runs a CLI against ephemeral loopback services. It
requires explicit loopback authorization. The Windows run used an explicitly
selected trusted libcurl DLL. No machine-specific provider path ships.

| Host | Network peak tracked bytes | Protocol peak | Capacity peak | Backend peak | Final tracked bytes per probe |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 100,214 | 1,964 | 5,152 | 4,392 | 0 |
| WSL Linux x64 | 100,046 | 1,964 | 7,200 | 6,408 | 0 |
| Experimental macOS arm64 | 99,901 | 1,964 | 5,504 | 4,712 | 0 |

All three passed the quick tier, architecture, distribution verification,
package loading and rollback. Loopback checks covered localhost resolution,
two outstanding TCP requests drained after listener close, UDP timeout,
truncation and task cancellation, WebSocket upgrade and control exchange,
a trusted temporary certificate, rejected untrusted and wrong-host
certificates, HTTP reuse, redirects, a 20,000-byte streamed echo, response
overflow, cancellation and timeout. Offline checks covered split input,
fragment assembly, control interleaving, oversize rejection, close and
six targeted allocation denials followed by a clean retry.

The admission fixture held four requests and eight bytes across isolates.
The stalled backend used one worker, one running request and one queued
request. A third was rejected. Expiring the queued request reduced two
charged bytes to one. The running request retained its charge until worker
acknowledgement. The backend recorded one late acknowledgement and drained
all three providers. A stalled OS lookup can still delay shutdown.

Linux and macOS ran ASan and UBSan, with LeakSanitizer on Linux. The ledger
covers tracked application and adapter allocations. External providers and
OS caches have independent accounting. Provider code can remain mapped
for resolver safety. The tests used bounded loopback traffic only. No stress
suite or 10.10 rerun. These results cover the documented HTTP/1.1 subset,
client HTTPS and application-managed WebSocket framing. They do not establish
production server throughput, public internet compatibility or exhaustive
native failure coverage.

## Phase 24A — Reusable TLS and HTTP in Meo

**Linux and experimental macOS verified for the bounded suite. Windows and release verification remain open.**
The revision 61 candidate uses the [package TLS session](../stdlib/tls/src/tls/api.meo)
and [Meo HTTP exchange](../stdlib/http/src/http/exchange.meo) for an empty
provider string. That revision retained explicit Windows DLL selection until 24B.4.
The [networking guide](guides/phase-24.md) describes the candidate.

Keep the [revision 60 API](guides/phase-24.md)
working during migration. Aim for the same HTTPS client code on all three
hosts, without a user-supplied libcurl path or a separate installation.
Implement protocol logic in Meo with bounded incremental parsers and no
regex dependency. Keep TLS negotiation, certificate validation and
cryptography in maintained providers behind package-local adapters.
The package APIs, platform adapters, single-owner reuse and explicit
legacy selection were approved. Checkmarks below record completed design
and implementation work. Final release and retirement require separate
verification.

### 24A.1 Baseline and ownership feasibility

- [x] **24A.1.1** Inventory the [client](../stdlib/http/src/http/api.meo), former native adapter, [server](../stdlib/http/src/http/server.meo) and [WebSocket codec](../stdlib/http/src/http/websocket.meo). Identify the behavior to preserve and reuse the existing Meo codecs.
- [ ] **24A.1.2** Capture revision 60 results for URLs, headers, redirects, uploads, downloads, reuse, exceptions and cancellation. Record executable size, latency, peak bytes, allocations and native handles per host.
- [x] **24A.1.3** Prototype one connection from open through shutdown under the [strong-local socket rules](language/syntax.md#built-in-tcp). Prove reuse in an owning task or scoped session before designing a pool. Never store an escaping socket borrow in a client field.
- [x] **24A.1.4** Review public APIs, errors, trust configuration and compatibility with existing provider-path callers. Seek an explicit decision if a language, runtime, ABI or ownership change proves necessary.

### 24A.2 Shared TLS contract

- [x] **24A.2.1** Specify client connect, handshake, partial reads, writes, authenticated close and abort. Separate the original server identity from the resolved address. Require chain and hostname verification before application data.
- [x] **24A.2.2** Map every socket, provider context, certificate, callback, queued operation and buffer to one owner and one final release point. Bound pending operations and bytes before admission.
- [x] **24A.2.3** Carry one monotonic deadline through resolution, connect, handshake, transfer and shutdown. Follow [cancellation and shutdown](language/async-runtime.md#cancellation-and-shutdown-785). Withdraw delivery immediately and retain provider-visible storage until final acknowledgement.
- [x] **24A.2.4** Build a deterministic fake provider. Test partial progress, cancellation at each transition, late completion, repeated close, allocation denial and shutdown during handshake. Require zero outstanding charges after drain.

### 24A.3 Provider prototypes and packaging

- [x] **24A.3.1** Windows x64 — prototype Schannel. Check fragmented handshake input, extra bytes, trust failures and cleanup of credentials, contexts and provider buffers.
- [x] **24A.3.2** Linux x64 — prototype OpenSSL with nonblocking retries. Verify trust roots, supported library versions, missing-provider diagnostics and cleanup. Compare host loading with redistribution for clean-machine installs.
- [x] **24A.3.3** Experimental macOS arm64 — prototype Network.framework with a provider-owned connection. Prove cancellation, queue drainage and callback lifetime without assuming it wraps an existing Meo TCP socket.
- [ ] **24A.3.4** Compare the same temporary CA, trusted peer, wrong name, untrusted issuer, expired certificate, truncated stream and stalled handshake on each host. Keep system trust stores unchanged. Record provider versions, dependencies, update policy and redistribution decisions.

### 24A.4 URL and HTTP/1.1 codecs

- [x] **24A.4.1** Replace libcurl URL operations with Meo scanning and serialization. Cover IPv6 authorities, ports, path resolution, query encoding, fragments, malformed escapes and userinfo rejection.
- [x] **24A.4.2** Implement resumable request and response parsing with bounded line, field, head and body sizes. Advance a scan cursor across reads. Test every split point and preserve bytes for the next message.
- [x] **24A.4.3** Support fixed-length, chunked, bodyless and close-delimited responses. Bound trailers and reject ambiguous lengths, conflicting framing, arithmetic overflow and premature EOF.
- [x] **24A.4.4** Test serialization and parsing against independent wire fixtures. Reject header injection and malformed messages before dispatch or connection reuse.

### 24A.5 Client, streaming and connection reuse

- [x] **24A.5.1** Drive the same HTTP state machine over plain TCP and verified TLS. Preserve common methods, caller-owned buffers, response limits, status and headers.
- [x] **24A.5.2** Exercise short reads and writes, slow consumers, cancellation between chunks and partial upload failures. Bound staging memory independently of body size. Never replay an uncertain write automatically.
- [x] **24A.5.3** Enforce redirect limits, prevent HTTPS downgrade and prevent credential forwarding across origins. Include redirects in the original deadline.
- [x] **24A.5.4** Bound idle time and connection count. Partition reuse by origin and trust configuration. Evict cancelled, stale, partially consumed and ambiguously framed streams. Verify cleanup when the client exits.

### 24A.6 Server and WebSocket integration

- [x] **24A.6.1** Extend the existing server utilities with incremental body reads, bounded routing and response streaming. Exercise overlapping requests, slow peers and admission limits.
- [x] **24A.6.2** Stop accepting before draining active requests. Bound shutdown, cancel remaining work and verify listener, task and stream release.
- [x] **24A.6.3** Integrate the existing WebSocket codec with plain and TLS client streams. Verify upgrade responses, preserve buffered frame bytes and test fragmentation, masking, ping, pong, message limits and close deadlines.
- [x] **24A.6.4** Document the supported subset. Defer server-side TLS credentials, HTTP/2, HTTP/3 and WebSocket compression to separate reviews.

### 24A.7 Verification and migration

- [ ] **24A.7.1** Extend the [real CLI suite](../tests/harness/phase24_tests.py) with the candidate and compare against the baseline. Run Windows, WSL Linux and experimental macOS sequentially. Obtain explicit approval for live loopback or stress workloads.
- [ ] **24A.7.2** Block migration on any leaked allocation, socket, native context, task, operation or retained buffer. Inject allocation failures, retry cleanly and check success, rejection, timeout, cancellation and delayed acknowledgement. Report sanitizer coverage and external accounting gaps separately.
- [ ] **24A.7.3** Repeat size, throughput, latency and peak-memory measurements. Build and run from clean installations without libcurl. Check native dependencies of both networking and unrelated applications.
- [ ] **24A.7.4** Review parity and migration guidance before switching defaults. Adapter retirement moved to 24B.4 by explicit decision. Keep the Windows release gate open. Keep independent C interop fixtures. Verify package revision, rollback, architecture, quick tier, distribution and documentation.
- [x] **24A.7.5** Carry the results into the Phase 26 REST client and service exercises and Phase 27 redistribution, clean-machine and resource audits.

### 24A verification checkpoint

Revision 60 and the first revision 61 candidate ran the same bounded
[loopback workflow](../tests/harness/phase24_tests.py) on each host.
These are single observations, including fixture delays, not throughput
benchmarks. The later expanded suite has more work and is excluded here.

| Host | Executable bytes 60 → 61 | Replay ms 60 → 61 | Allocation attempts 60 → 61 | Peak tracked bytes 60 → 61 |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 538624 → 742912 | 697.9 → 4288.9 | 1335 → 4968 | 100214 → 157888 |
| WSL Linux x64 | 471096 → 656712 | 367.1 → 294.4 | 1332 → 4957 | 100046 → 42823 |
| Experimental macOS arm64 | 422968 → 567400 | 161.3 → 97.1 | 1340 → 4927 | 99901 → 42703 |

The expanded candidate passed trusted, expired, wrong-host and untrusted
certificate checks, stalled handshake cancellation, chunked and truncated
responses, split request heads and plain and TLS WebSocket upgrades on all
three hosts. Each network audit acquired and released 14 session owners,
peaked at two and ended with zero active owners and zero tracked bytes.
Linux and macOS used ASan and UBSan, with leak detection on Linux.
These counts exclude provider-private allocations. Windows staggered dialing
reduced an intermediate expanded replay from 6354.7 to 902.1 ms. Repeat
the matched measurements before drawing performance conclusions.

**Stop condition.** After the Windows TLS buffer allocation change and
additional admission-denial fixture, the CLI run completed. Microsoft
Defender blocked direct replay of the generated temporary services.exe
with WinError 225 and quarantined it as Behavior:Win32/DefenseEvasion.A!ml.
Cause unresolved. No protection settings changed. The final source has
not passed three-host verification. Treat the local development distribution
as unverified. Keep the release gate closed pending security review.

### 24A Linux and macOS follow-up

The revision 61 [suite](../tests/harness/phase24_tests.py) ran sequentially
on fresh installations. The scripted provider forced four late completions
during connect, read, write and shutdown. All six owners drained. Failed
connect now closes even on pre-worker staging errors. The server rejects
duplicate Connection fields. Independent wire checks cover conflicting
framing, split responses, interrupted uploads without replay, stale reuse,
slow reads and cancellation between chunks. Two admitted streams exercise
listener-first shutdown, streamed output and a stalled peer deadline.
Both WebSocket peers observed masked close replies within bounded tests.

| Host and provider | CLI bytes | Replay ms | Attempts | Peak tracked bytes | Server read KiB/s (CLI / replay / audit) |
| --- | ---: | ---: | ---: | ---: | --- |
| WSL x64 OpenSSL 3.5.5 | 771616 | 552.1 | 20201 | 49248 | 412.2 / 450.6 / 40.3 |
| Experimental macOS 27.2.1 arm64 Network.framework | 669608 | 307.9 | 20175 | 49024 | 2897.9 / 2791.2 / 95.4 |

These single 20 kB reads include scheduling and instrumentation effects.
The workload differs from revision 60. Each network audit released 19 of
19 owners, peak two, zero active and zero final tracked bytes. Fifteen
targeted denial points cover admission, scripted transport and protocol
handling. ASan and UBSan passed on both hosts, with leak detection on
Linux only. ASan has limited support for context switching. Tests exclude
provider-private allocations and do not exhaust all failure points.

Both passed Phase 20, quick, architecture, distribution and rollback.
Neither installation bundled a libcurl runtime. The Mac SDK includes
curl headers and linker stubs. The service, scripted test and
unrelated CLI had no direct libcurl link. System libraries remained in place.
Keep 24A.1.2, 24A.3.4 and 24A.7.1–4 open for missing historical handle
counts, final Windows verification, comparable repeated measurements,
clean machines and migration review. The later 24B.4 decision supersedes waiting for Windows to remove the adapter.

## Phase 24B — Make std.http entirely Meo

**24B.1–5 complete on Linux and experimental macOS.** 24B.6 measurements and migration checks are recorded below. The Windows functional retry passed with release review still open. The Apple framework loads system libcurl. All HTTP and WebSocket source in `stdlib/http` must be Meo.
The package must ship without native sources, native manifest settings,
C declarations or library loading. Lower-level packages may still use
platform services. Keep TCP, TLS, hashing and randomness behind their
existing package boundaries. No new compiler hooks, syntax, runtime
primitives or ownership exceptions. Keep the [24A verification checkpoint](#24a-verification-checkpoint)
open until its outstanding evidence is reviewed.

### 24B.1 Establish compatibility and ownership requirements

- [x] **24B.1.1** Trace the nine legacy calls in [Client](../stdlib/http/src/http/api.meo) and the digest and two masking sites in [WebSocket](../stdlib/http/src/http/websocket.meo). Record callers, error stages and cleanup paths.
- [x] **24B.1.2** Inventory examples, tests and packages using an explicit DLL path. Separate the HTTP compatibility tests from independent libcurl interop fixtures.
- [x] **24B.1.3** Record revision 61 reference results for identical offline vectors and approved loopback workloads. Capture output, sizes, timings, allocations, peak bytes and owner counts by host.
- [x] **24B.1.4** Review the migration contract. The original proposal to preserve `Client("")` was superseded in 24B.4 by explicit approval for `Client()` only. Never silently ignore a requested provider.

### 24B.2 Implement WebSocket masking in Meo

- [x] **24B.2.1** Verify integer operator support against V1 and compiler tests. Use a private byte helper with existing checked operations. Integer XOR is unavailable. Use V1 checked conversions and XOR on an eight-bit flags type.
- [x] **24B.2.2** Replace both send and receive calls to `meoWsXor`. Preserve mask offsets, frame boundaries, fresh random client masks and direction checks. Remove the declaration and C helper.
- [x] **24B.2.3** Compare all 65,536 byte pairs with an independent oracle. Test known wire bytes, four mask positions, empty frames, fragmentation, control frames, maximum payloads and short destinations.
- [x] **24B.2.4** Compare debug and release output and masking throughput. Require no per-byte heap allocation and no partially published message on rejection.

### 24B.3 Separate the WebSocket handshake digest

- [x] **24B.3.1** Review a bounded raw SHA-1 digest operation in [std.hash](../stdlib/hash/src/hash/api.meo). Approve its signature, caller-owned 20-byte destination, error contract and legacy protocol scope before publishing it. Preserve SHA-256 behavior.
- [x] **24B.3.2** Move only generic digest work into the hash package. Reuse maintained platform providers. Release handles and scratch storage on every exit, including unavailable providers and allocation failure. Publish the digest only on success.
- [x] **24B.3.3** Keep key validation, GUID concatenation, Base64 and accept comparison in Meo. Replace `meoWsDigest` and remove its native implementation. Preserve the HTTP error stage on provider failure.
- [x] **24B.3.4** Test digest vectors, short buffers, failure without destination changes, known upgrade pairs, malformed responses and buffered first frames. Check that ordinary hash users acquire no HTTP dependency.

### 24B.1–3 verification

Revision 62 moves WebSocket masking into a shared Meo payload loop.
[Flags](language/syntax.md#flags) support checked XOR over all eight
declared bits. The [hash API](guides/phase-24.md#legacy-protocol-digest)
stages 20 bytes and releases the provider before publishing. HTTP retains
all WebSocket protocol logic. The only new package edge is HTTP to hash.
The [caller inventory](guides/phase-24.md#phase-24b-compatibility-inventory)
now describes the final 24B.4 migration. Revision 62 retained the nine legacy calls.

The same [offline and loopback projects](../tests/harness/phase24_tests.py)
ran sequentially on revision 61 and 62. Decode times are medians of three
release runs, each decoding 16 masked 65,535-byte frames. Loopback times
are single observations including deliberate delays.

| Host | Offline CLI bytes | Decode ms | Offline attempts / peak bytes | Service bytes | Replay ms | Service attempts / peak bytes |
| --- | ---: | ---: | --- | ---: | ---: | --- |
| WSL Linux x64 | 360312 → 367120 | 71 → 86 | 10345 / 263496 → 10349 / 263496 | 771856 → 779928 | 553.7 → 550.2 | 20201 / 49248 → 20217 / 49248 |
| Experimental macOS arm64 | 327128 → 327976 | 30 → 30 | 10345 / 263496 → 10349 / 263496 | 669608 → 670488 | 312.9 → 300.7 | 20176 / 49024 → 20192 / 49024 |

The Linux decode median rose 21% while the Mac median stayed flat.
Keep the Linux cost visible for 24B.6.3. The measured loop excludes the
oracle. The sanitizer suite checks one maximum-size decode instead of the
16 timing repetitions after the repeated instrumented version exceeded
its 25-second limit. Both revisions used the same final harness.

Both debug and release returned `vectors-ok`. The independent oracle covered
65,536 byte pairs, all four mask positions and maximum payloads. Equal-sized
buffers carried 16 and 2,048 byte payloads with 21 allocation attempts each.
Digest vectors, failed publication, invalid accept responses, pipelined
frame bytes, SHA-256 and targeted allocation denials passed. Service runs
returned `services-ok` and released 19/19 owners per audit, peak two.
The separate invalid-accept audits released both owners on each host.
All tracked audits ended at zero. ASan and UBSan ran on both hosts with
leak detection on Linux only. Provider-private memory remains outside
the counters. Quick, Phase 20, architecture, distribution and rollback
passed. Windows was deferred and release remains blocked.

### 24B.4 Retire the legacy HTTP client

- [x] **24B.4.1** Complete 24B.2 and 24B.3 independently of Windows. Retire the adapter on the development branch under the updated migration decision. Defer Windows verification and keep 24A.7.4 and Windows security review as release gates.
- [x] **24B.4.2** Route URL handling, request setup, headers, uploads, downloads, progress and cancellation through the existing Meo codecs and [Exchange](../stdlib/http/src/http/exchange.meo). Preserve public limits, deadlines and diagnostics.
- [x] **24B.4.3** Remove the legacy session owner, provider switch and nine extern declarations. Audit `nextAsync` and `stop` so completion preserves only a reusable connection and all exceptional exits clear the busy state and abort pending work.
- [x] **24B.4.4** Apply the approved constructor migration, update examples and test both the supported path and legacy caller diagnostic. Delete `stdlib/http/native/http.h` and the HTTP manifest's native section. Keep independent C interop coverage.

#### Revision 63 verification

The approved [migration](guides/phase-24.md#phase-24b-compatibility-inventory)
uses `new http.Client()` only. Both empty and nonempty provider arguments
now fail at compile time. The [CLI regression](../tests/harness/phase24_tests.py)
checked the source location, preserved executable and successful retry.
The installed package on each host contained six Meo sources and the manifest.
The client embeds one Exchange. Its finally block clears busy and stops
failed requests. Exchange decides whether a completed response permits reuse.
The independent native curl fixture remains outside the HTTP package.

| Host | Service executable bytes | Allocation attempts | Peak tracked bytes | Final tracked bytes |
| --- | ---: | ---: | ---: | ---: |
| WSL Linux x64 | 753272 | 20150 | 49232 | 0 |
| Experimental macOS arm64 | 653032 | 20125 | 63611 first run, 49008 repeat | 0 |

Sequential quick, offline debug and release, bounded loopback, Phase 20,
architecture, distribution and rollback tests passed. Each service audit
released 19 of 19 session owners and each rejected upgrade audit released
both owners. ASan and UBSan passed with leak detection on Linux only.
Provider-private allocations are outside the counters. No direct libcurl
link was found. Clean-machine verification remains in 24B.6. Windows was
deferred by request. This change does not clear the Windows release hold.

### 24B.5 Enforce package separation and memory safety

- [x] **24B.5.1** Add a regression that rejects native files, native manifest entries, C declarations and legacy helper references in source and installed HTTP packages. Check for HTTP-specific work moved into the compiler or runtime.
- [x] **24B.5.2** Update the standard library revision, manifests and provider index together. Regenerate embedded sources with `scripts/embed_basic.py`, verify TOML synchronization and inspect the installed package contents.
- [x] **24B.5.3** Extend the [CLI suite](../tests/harness/phase24_tests.py) with real `meo create cli`, build and run cases. Cover offline codecs, provider rejection, redirects, truncated bodies, interrupted uploads, stale reuse and both WebSocket directions.
- [x] **24B.5.4** Inject failures at digest, frame, request and transfer boundaries. Exercise cancellation, late acknowledgement, repeated close and successful retry. Require zero live tracked allocations and balanced session, socket, operation and buffer counts after drain. Block release on any leak.
- [x] **24B.5.5** Run available sanitizers and native resource checks. Record provider-private accounting gaps and untested failure points separately. Verify failed builds preserve prior output and the first diagnostic.

### 24B.6 Verify and publish the migration

- [x] **24B.6.1** Run WSL Linux x64 and experimental macOS arm64 sequentially. Use only explicitly approved bounded loopback tests. Stop on alarms. Keep stress tests separate.
  - [ ] **24B.6.1 Windows** Complete Windows release review. The authorized [Windows functional retry](#windows-revision-64-retry) passed.
- [x] **24B.6.2** Build fresh HTTP, HTTPS, WebSocket and unrelated CLI projects. Check direct links and runtime loading separately. Run all four without libcurl in an isolated Linux filesystem.
  - [ ] **24B.6.2 macOS limitation** The framework control also loads system libcurl. A process without that image has not been demonstrated. Review the platform backend before making that stronger claim.
- [x] **24B.6.3** Repeat the matched 24B.1.3 measurements. Investigate regressions in latency, throughput, executable size, allocations or peak memory before sign-off.
- [x] **24B.6.4** Pass quick, Phase 20, architecture, distribution, rollback and documentation checks. Update the [networking guide](guides/phase-24.md), support matrix and roadmap with per-host evidence, migration instructions and remaining lower-level native dependencies.

### 24B.5 and 24B.6 verification

Revision 64 keeps [std.http](../stdlib/http/meo.toml) source-only.
The [offline check](../tests/harness/phase24_tests.py) compares the installed
package with the repository, rejects four deliberately invalid packages,
and scans compiler and runtime sources for HTTP-specific helpers. The
[networking guide](guides/phase-24.md#verification) covers opt-in commands,
deployment dependencies and the migration to `new http.Client()`.
The independent libcurl C interop fixture is outside this package.

| Host | Offline bytes | Decode ms | Attempts / peak bytes | Service bytes | Replay ms | Attempts / peak bytes | Server read KiB/s |
| --- | ---: | ---: | --- | ---: | ---: | --- | ---: |
| WSL Linux x64 | 366688 | 75 | 10349 / 263496 | 752696 | 546.0 | 20150 / 49232 | 451.7 |
| Experimental macOS arm64 | 327976 | 24 | 10349 / 263496 | 653032 | 305.0 | 20124 / 49008 | 2574.2 |

Compare the revision 61 and 62 rows above. Decode is the median of three
16-frame runs. Service replay and 20 kB server reads are single observations
with scheduling and fixture delays. The extra loader run and failure cases
are separate. The migration removes a placeholder provider argument.
Linux generated C showed repeated branches and task checks during mask
selection. One checked flags expression and a switch reduced the local
median from 82 to 75 ms, versus 71 ms on revision 61. macOS improved from 30 to 24 ms. The offline binary
grew by under 2% since revision 61. Timings are host observations.

| Main audit | Owners released | Transport handles released | Worker calls returned | Borrowed bytes returned | Final tracked bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| WSL Linux x64 | 19/19 | 19/19 | 98/98 | 545680/545680 | 0 |
| Experimental macOS arm64 | 19/19 | 19/19 | 95/95 | 496528/496528 | 0 |

The separate invalid-upgrade and retry audits released two owners and one
owner respectively on each host. Targeted allocation denials cover handshake,
frame, request and active download. The staged digest failure preserves
output. The scripted provider covers delayed acknowledgement. Failed builds
reported the old constructor on its source line and preserved the previous
binary. ASan and UBSan passed on both hosts. Linux also used leak detection.
ASan has limited context-switch support. Counters cover adapter-owned sockets
or Network.framework objects and worker-visible bytes. They exclude internal
provider caches and OS-managed resources. Failure injection is selective.

Fresh HTTP, HTTPS, WebSocket and unrelated CLI projects had no direct libcurl link. All four ran on Linux in a minimal
filesystem without libcurl. The host OpenSSL build also needs zlib and
zstd. The unrelated Mac CLI loaded no curl image. All three Mac networking projects loaded `/usr/lib/libcurl.4.dylib` indirectly. A standalone C control linked only to Network.framework and libSystem loaded the same image UUID. No separate application curl installation is required. The stronger Mac process-level absence criterion remains open. See the [platform matrix](architecture/platform-support.md#http-package-availability). Quick, Phase 20, architecture,
distribution, rollback and documentation passed. Windows and its release
security review remain deferred. No stress tests or 10.10 rerun.

#### Windows revision 64 retry

A separate fresh Windows x64 build passed distribution verification, quick,
offline debug and release, constructor rollback and bounded loopback tests.
The first listener refusal check timed out at one second. Matching the
existing five-second TCP refusal deadline allowed Windows to return the
connection error. A timeout still fails the regression. No production
deadline changed. The CLI and direct replay passed with Defender real-time
protection and behavior monitoring active. No new detection appeared.
The earlier quarantined executable remained untouched and its classification
is unresolved. Keep release review open.

Service replay took 3390.5 ms including the refusal check. The tracked audit
peaked at 246620 bytes and ended at zero, releasing 19/19 owners, returning
99/99 worker calls and 578403/578403 borrowed bytes. The Windows path has
no independent native socket counter. POSIX-only probes, sanitizers and
loader traces were outside this retry.

## Phase 25 — Developer experience and packages

- [x] **25.1 CLI consistency.** Make `meo --help`, `meo --version` and command help discoverable. Test exit codes and report compiler and standard library versions.
- [x] **25.2 Installation diagnostics.** Design `meo doctor` to check the compiler, packages, toolchain, debugger, binding tool and optional prerequisites.
- [x] **25.3 Project creation.** Add a library template with a public API, test module and consuming application. Specify safe build cleanup.
- [x] **25.4 Dependency commands.** Design add, remove and tree views over existing path and Git dependencies. Preserve pins and explain conflicts.
- [x] **25.5 Offline distribution.** Support vendoring, integrity checks, portable cache management and reproducible locked builds in a clean environment.
- [x] **25.6 API documentation.** Reuse compiler analysis for signatures, constraints, ownership, exceptions, examples and cross-references.
- [x] **25.7 Build performance.** Baseline clean, unchanged and edited builds, generic workloads, debug startup and LSP latency. Validate cache invalidation before adopting incremental builds.
- [x] **25.8 VS Code onboarding.** Verify installation, compiler discovery, diagnostics, completion, tests and debugging from a clean editor profile.
- [x] **25.9 Official catalogue.** Start with reviewed Git packages. Document maintainers, versions, native dependencies, compatibility and update policy.
- [x] **25.10 Learning materials.** Publish a first-hour tutorial, ownership recipes, package authoring guide, troubleshooting and runnable examples.

### Phase 25 verification

See the [first-hour and package author guide](guides/developer-workflow.md)
for the commands, cleanup procedure, dependency design and catalogue policy.
The driver reports its development series and stdlib revision, probes
installation components and creates a library with tests in a consuming
application. No syntax, ownership, runtime ABI or compiler API changed.

- **25.4 is a design milestone.** Direct Git resolution and add/remove/tree
  commands remain future work. [Snapshot tooling](../scripts/package_snapshot.py)
  stages two [reviewed Git packages](../scripts/catalogue.json) for the
  existing path resolver. Verify bytes separately from the graph lock.
  Tests relocate the application without build output or cache, detect extra
  and modified files, rebuild after dependency edits, and reject stale locks.
- [API documentation](../scripts/package_api.py) uses LSP diagnostics,
  symbols and hover. It preserves simple uninstantiated generic headers from
  source. Authors supply examples, exception notes and local references.
- [Project checks](../tests/harness/phase25_tests.py) and the quick suite
  ran on Windows x64, Linux x64 under WSL and experimental macOS arm64.
  [Template fault injection](../tests/fixtures/phase25_allocations.c)
  covers eleven allocation failures and checks zero live template allocations.
  This is scoped evidence. No stress or network application tests were run.

Single-run observations in milliseconds. Unchanged builds still use the full
pipeline. The generic workload uses a relocated locked application. LSP
includes cold startup through rendering and shutdown. Debug measures DAP
initialization before launch. No incremental cache was introduced.

| Host | Clean | Unchanged | Edited | Generic | Debug | LSP docs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 741.3 | 734.1 | 740.1 | 751.2 | 939.8 | 212.0 |
| Linux x64 WSL | 214.0 | 216.8 | 213.9 | 203.1 | 665.2 | 99.7 |
| macOS arm64 | 72.4 | 71.6 | 81.7 | 69.6 | 194.9 | 39.1 |

Clean VSIX profiles on all three hosts passed compiler selection, diagnostics,
completion, Test Explorer and a source breakpoint. Windows and Linux also
passed native Undo. On the locked Mac the first LSP host timed out, the
shorter temporary path run reported a canceled request, and a fresh profile
passed with explicit edit restoration. Native Undo for formatting, an import
fix and three renames remains unverified on that host. The Windows Phase 24
Defender investigation remains separate.

## Phase 25A — Regular expressions in Meo

**Complete on three test hosts.** Revision 65 provides `std.regex` for validation, search,
capture, replacement and splitting. The parser, Thompson NFA compiler and
matcher are **100% Meo**. They reuse ordinary standard package APIs with no
regex-specific C, native adapter, external engine, dynamic loader or build-time
dependency for consumers. Patterns are ordinary Meo strings. The package preserves the
[V1 rule hierarchy](language/specification.md#which-rule-governs),
[ownership and cleanup](language/ownership.md) and existing string methods.
No compiler special cases, new syntax, ABI changes or implicit imports.

The package provides reusable patterns with whole-input matching and a
leftmost-first search. An ordered list of active instructions replaces
recursive backtracking. Backreferences, lookaround, recursive patterns,
executable expressions and full PCRE compatibility are out of scope. Reject
unsupported constructs at their source positions. Keep protocol parsers
independent of regex.

**Acceptance examples for 25A.1.** Patterns below show the text
received by the engine after Meo has decoded the string. A span `[a, b)`
includes scalar `a` and excludes scalar `b`.

| Operation | Pattern | Input | Expected result |
| --- | --- | --- | --- |
| Whole input | `[a-z]+[0-9]+` | `hello123!` | False |
| First search | `[a-z]+[0-9]+` | `hello123!` | `[0, 8)` |
| Ordered choice | `a\|aa` | `aa` | Search gives `[0, 1)`. Whole-input matching succeeds via the second branch. |
| Capture | `(x)?(é)` | `🙂é` | Group 1 absent, group 2 at `[1, 2)` |
| Empty capture | `(a*)b` | `b` | Group 1 present at `[0, 0)` |
| Replace all with `-` | Empty | `🙂a` | `-🙂-a-` |
| Split | `,` | `,a,,` | Four fields, three empty |
| Reject | `(a)\1` | Any | Unsupported backreference at scalar 3 |

### 25A.1 Define the public contract and acceptance cases

- [x] **25A.1.1** Write a behavior table for whole-input `matches`, first `find`, non-overlapping matches, captures, replacement and split. Include empty input, empty patterns, a miss and a successful zero-length match.
- [x] **25A.1.2** Review the public signatures for caller-created `Pattern`, a one-shot helper, nullable value spans and result owners. Pin argument order, defaults, copy costs and which operations can throw before publishing the API.
- [x] **25A.1.3** Specify precedence, branch order, greedy and lazy repetition, dot and newline behavior, anchors, shorthand classes, group names and replacement escapes. Distinguish Meo string escaping from pattern escaping in examples.
- [x] **25A.1.4** Set finite defaults and hard ceilings for pattern and input bytes, nesting, expanded instructions, ranges, captures, scratch storage, work, result count and output bytes. Define units and check arithmetic before allocation or expansion.
- [x] **25A.1.5** Define pattern and limit errors with a reason and position where applicable. Keep ordinary misses distinct from malformed input, exhausted budgets and [allocation failure](language/functions-and-closures.md#emergency-allocation-failures). Turn the table into expected outputs and rejection cases.

### 25A.2 Establish the package boundary and test project

- [x] **25A.2.1** Create `stdlib/regex/meo.toml` and `stdlib/regex/src/regex/`. Keep the public API in `api.meo` and `results.meo` with private parsing, compilation and matching in the same module.
- [x] **25A.2.2** Register the explicit import in the [provider index](../stdlib/providers.toml). Keep default bindings unchanged in behavior. Synchronize the standard package revision, manifests, revision checks and generated sources through the existing scripts.
- [x] **25A.2.3** Add an installed-package regression harness to the [test inventory](../tests/test_inventory.json). Create a real CLI with `meo create cli`, import `std.regex`, build, run and check arguments, output, errors and exit status.
- [x] **25A.2.4** Audit package source, manifest, dependency graph and emitted program for regex-specific foreign calls or native inputs. Compare an unrelated application before and after registration and check a clean install without an external regex library.
- [x] **25A.2.5** Record size, time, allocation count and peak bytes for literal search, splitting and a hand-written validator using existing Meo APIs. Reuse these workloads for the final comparison.

### 25A.3 Scan Unicode text and build character classes

- [x] **25A.3.1** Follow the [text scanner](../stdlib/text/src/text/tokens.meo) to encode each bounded string once. Walk UTF-8 in Meo, tracking byte positions internally and zero-based, half-open [scalar spans](language/syntax.md#string-values) publicly. Avoid repeated prefix scans with `slice`.
- [x] **25A.3.2** Decode literal scalars, escaped metacharacters and control escapes. Check ranges using explicit scalar-to-integer conversions. Reject truncated escapes, invalid scalar values and reversed endpoints at the first offending position.
- [x] **25A.3.3** Merge overlapping class ranges into sorted, disjoint intervals. Implement negation, shorthand classes and dot using the approved newline rules. Bound both stored ranges and membership work.
- [x] **25A.3.4** Pin the supported Unicode property set, including letter categories such as `\p{L}`. Verify data version, provenance and notices against the [existing Unicode inputs](../scripts/generate_unicode_case.py). Produce reproducible Meo range data and reject unknown properties.
- [x] **25A.3.5** Test ASCII, Vietnamese, combining marks, supplementary scalars, embedded NUL, CRLF and class boundaries. Confirm exact scalar positions without implicit normalization, locale changes or case expansion.

### 25A.4 Parse patterns without recursive descent

- [x] **25A.4.1** Tokenize literals, classes, assertions, grouping, alternatives and quantifiers with start and end positions. Preserve the original pattern offset across escapes and multibyte text.
- [x] **25A.4.2** Use bounded operator and operand stacks for grouping, concatenation and alternation. Emit a flat intermediate form. Cover empty branches, nested groups, missing operands and unmatched delimiters.
- [x] **25A.4.3** Parse `*`, `+`, `?`, `{m}`, `{m,}` and `{m,n}` with the approved greediness modifiers. Reject invalid order, conflicting suffixes and overflow before multiplying nested repetition counts.
- [x] **25A.4.4** Assign capture numbers in opening order. Validate named and noncapturing groups, duplicate names and reserved constructs. Reject unsupported syntax explicitly instead of treating it as a literal.
- [x] **25A.4.5** Test exact error positions and reasons, including failures after partially built classes and groups. Check the last accepted and first rejected nesting, count and pattern sizes.

### 25A.5 Compile an indexed Thompson program

- [x] **25A.5.1** Define value instructions for scalar or class consumption, ordered branches, jumps, assertions, capture saves and acceptance. Store instructions and ranges in private embedded lists with checked integer links.
- [x] **25A.5.2** Compute expansion sizes and scratch requirements before allocating. Include duplicated fragments, both endpoints of every capture and the whole-match slots. Reject oversized programs before materializing them.
- [x] **25A.5.3** Lower concatenation and alternatives with explicit pending edges. Patch each edge once, preserve source order and test forward links, loops and empty fragments.
- [x] **25A.5.4** Lower optional, finite and open-ended repetitions. Encode greedy and lazy decisions in branch order. Keep group numbers stable when a counted repetition duplicates its body.
- [x] **25A.5.5** Verify the entry point, every target, range and capture slot before construction succeeds. Unwind incomplete owners on failure. Keep the completed program read-only during matching, with no global pattern cache.

### 25A.6 Implement full matching and search

- [x] **25A.6.1** Allocate current, next, pending and visited storage in an operation-local owner. Pre-fill indexable slots and reset logical lengths. [List reserve and clear](language/syntax.md#lists) do not provide this behavior by themselves.
- [x] **25A.6.2** Follow non-consuming instructions iteratively in priority order. Visit a program counter once per input position, handle generation rollover and prove termination for nested empty repetitions.
- [x] **25A.6.3** Implement whole-input matching, start and end assertions, consumption and the final end-of-input step. Check that an early accepting branch cannot hide a later full match.
- [x] **25A.6.4** Implement search by adding eligible starts during one forward scan. Retain a candidate while higher-priority paths remain viable. Test `a|aa`, `aa|a`, greedy and lazy matches, and a long failing prefix.
- [x] **25A.6.5** Count state visits and class comparisons on bounded fixtures. Verify linear growth in input length for a fixed program on a single search. Account separately for capture copying and repeated searches. Enforce a shared work budget across the whole operation.

### 25A.7 Publish captures without escaping ownership

- [x] **25A.7.1** Add bounded per-path capture slots only when needed. Keep alternative histories independent and retain the first eligible history when paths merge. Release losing state immediately for reuse.
- [x] **25A.7.2** Publish group zero, numbered groups and name lookup. Specify the final capture of a repeated group. Distinguish an unmatched optional group, an empty capture and an invalid group request.
- [x] **25A.7.3** Return plain span values where possible. For variable results, let callers construct a result owner with private embedded storage. Keep borrowed pattern and scratch references inside the call. Copy requested text explicitly.
- [x] **25A.7.4** Check captures after the original input scope ends, after another search, and after pattern destruction. Verify independent result copies, weak expiry and early exits without any transfer of strong ownership.
- [x] **25A.7.5** Compare capture and Boolean paths for the same patterns. Exercise nested optional groups, competing alternatives, repeated captures, Unicode and exact scratch limits. Verify that rejected searches leave the pattern reusable.

### 25A.8 Deliver bounded find-all, replacement and split

- [x] **25A.8.1** Share one non-overlapping scan policy. After an empty match advance the search by one scalar, preserve the unmatched text and emit the terminal empty match at most once.
- [x] **25A.8.2** Collect spans into a privately constructed bounded result. Track total matches and capture slots. Test no hits, adjacent hits, a zero result allowance and a limit reached halfway through scanning.
- [x] **25A.8.3** Implement literal replacement first. Parse capture substitutions separately, validate names and numbers before writing, and define escaping and unmatched-group behavior. Cover first and all replacements.
- [x] **25A.8.4** Split at matched spans. Pin leading, trailing and adjacent empty fields, zero-width separators, delimiter captures and the final unsplit tail. Compare literal cases with [std.text](../stdlib/text/src/text/tokens.meo) where semantics agree.
- [x] **25A.8.5** Stage output privately using bounded storage. Bound template parts and the final byte buffer, including the returned string. Verify no partial publication on error and preserve preexisting destination contents.

### 25A.9 Make cleanup and correctness release gates

- [x] **25A.9.1** Write an ownership table for pattern construction, stack and state storage, input buffers, capture slots, result owners and output assembly. Cover success, miss, rejection, early return and exception unwinding.
- [x] **25A.9.2** Extend the [allocation probe](../tests/fixtures/allocation_probe.c) through a focused harness following [Phase 20](../tests/harness/phase20_tests.py). Inject one-shot and persistent failure at every allocation in small representative programs, including failed constructors and partial output.
- [x] **25A.9.3** Require zero live tracked allocations and bytes on every tested exit. Verify the first error, unchanged published results and a clean retry. Test the tracking mechanism with a known failing control. Block completion on any unexplained residue.
- [x] **25A.9.4** Compare deterministic small pattern/input combinations against an independent test-only reference for their shared semantics. Keep explicit fixtures for different priority, capture and empty-match rules. Turn every discrepancy into a minimal regression.
- [x] **25A.9.5** Measure fixed-pattern reuse, ambiguous alternatives, nested nullable loops, large rejected bounds and output expansion with small, deterministic budgets. Check peak memory, per-scalar allocations and work counters. Keep stress testing separately authorized.

### 25A.10 Verify installed packages and document the release

- [x] **25A.10.1** Exercise an installed file-search CLI with literal and regex modes, Unicode paths, a malformed expression and a bounded result set. Reuse the fixture in Phase 26.1. Verify a failed build preserves the previous executable.
- [x] **25A.10.2** Run the focused projects in debug and release on Windows x64, Linux x64 through WSL and experimental macOS arm64. Serialize builds. Compare spans, captures, output, diagnostics, limits and cleanup on each host.
- [x] **25A.10.3** Run the quick tier, installed Phase 20 tests, architecture and distribution checks, default-binding checks, embedded-source regeneration and TOML synchronization checks per [AGENTS.md](../AGENTS.md). Confirm clean installation and unrelated builds without regex dependencies.
- [x] **25A.10.4** Publish API examples, escaping rules, Unicode version, complexity bounds, supported syntax, limits, copy costs and migration advice for literal string operations. Verify examples with `meo run` and run `python scripts/check_docs.py`.
- [x] **25A.10.5** Record host-specific baselines and final timings, executable size, peak bytes, failure coverage and any skipped checks. Review regressions before closing the phase. Carry package notices and the memory audit into Phase 27.

### 25A verification and implementation notes

[Usage and limits](guides/regex.md) · [Package](../stdlib/regex/src/regex/api.meo) · [File search](../examples/regex_search/README.md) · [Functional tests](../tests/harness/phase25a_tests.py) · [Allocation and scaling tests](../tests/harness/phase25a_memory.py)

Revision 65 adds a source-only provider. The only new package dependencies are
general UTF-8 conversion in std.text, byte copying in std.bytes and interval
sorting in std.order. The compiler receives the ordinary regenerated provider
snapshot. No regex-specific code was added to the compiler, runtime or default
string methods. The [Unicode 17.0 data](../stdlib/regex/src/regex/unicode.meo)
contains 684 letter ranges and 72 decimal ranges and retains the Unicode
License v3. The [maintainer generator](../scripts/generate_regex_unicode.py)
checks the data independently of application builds.

| Lifetime | Owner and cleanup |
| --- | --- |
| Pattern compilation | The constructor owns temporary scalar data, parse frames, syntax nodes and lowering jobs. A failed constructor unwinds the partially built program. |
| Compiled pattern | Private embedded instruction, interval, class and name lists. All control flow uses integer indices. |
| One operation | A local machine owns input tables, reusable state arrays, pending branches and capture saves. Losing paths release their slots for reuse. A miss, error or early return drops all scratch. |
| Captured results | A caller-created owner holds a string value, copied names and nullable spans. No input or program borrow survives the call. |
| Output | A bounded byte buffer stages replacement before decoding. Split and capture append operations remove any added suffix on failure. Previous list contents survive. |

The bounded replacement buffer supersedes the proposed builder snapshot. It
has a single output capacity and the returned string is copied only after
success. A separate loop-entry and loop-back split preserves the first empty
alternative in `(|a)*`. Regression cases also distinguish absent groups from
empty groups, restore nonempty destinations and reuse a pattern after rejection.

Windows x64, Linux x64 under WSL and experimental macOS arm64 each passed
640 independent Python reference cases in **each** of debug and release,
plus explicit syntax, limit, Unicode, nullable-branch and expiry cases.
An isolated catalog toggle rejected the explicit import while unregistered.
The unrelated CLI's analysis and lockfile were identical before and after
registration. The guide project and Unicode-path file search passed with
real `meo run` calls and a failed build preserved the earlier executable.

All three hosts passed the quick tier including the intentional leak control,
architecture and default binding checks, distribution verification and the
14 installed Phase 20 projects. During that broader suite one macOS
`std.process` stream run logged a child process group termination failure
(code 1) with zero final tracked bytes. A separate stream rerun passed
without the warning and no matching test child remained at inspection.
The cause is unconfirmed. Track this separately under 27.6. The regex engine
does not launch child processes.

The [baseline](../tests/fixtures/phase25a/baseline.meo) uses literal search,
literal splitting and a hand-written validator. The [regex workload](../tests/fixtures/phase25a/profile.meo)
reuses three compiled patterns. Both perform 32 iterations and return 416.
Times are the median of three ordinary executable runs including process
startup. These small workloads measure end-to-end cost, not peak throughput.

| Host | Baseline ms | Regex ms | Baseline executable bytes | Regex executable bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 9.123 | 12.938 | 117,248 | 267,776 |
| Linux x64 under WSL | 1.541 | 4.415 | 82,872 | 236,568 |
| Experimental macOS arm64 | 3.002 | 6.582 | 109,864 | 217,320 |

All hosts recorded 681 allocation attempts and 710 peak tracked bytes in the
baseline, versus 6,864 attempts and 7,104 peak bytes for regex. Both ended
at zero. Matching prepares a fresh workspace per call even when the compiled
pattern is reused. Keep literal APIs for fixed text. Any future workspace
reuse must preserve owner isolation, error cleanup and result independence.

The [scaling probe](../tests/fixtures/phase25a/scale.meo) searched for
`(?:[a-b]|aa)*z` in 64, 128 and 256 copies of `a`. Instruction visits were
453, 901 and 1,797. Interval probes were 64, 128 and 256. Work units were
1,411, 2,819 and 5,635. Allocation attempts stayed at 129 and peak tracked
bytes rose from 5,251 to 6,019 to 7,555. A single search with a fixed pattern
is linear in input length. Repeated search can revisit suffixes and shares
the per-operation work ceiling.

The [failure fixture](../tests/fixtures/phase25a/fault.meo) exercised
malformed construction, captures, limited replacement, list rollback and
reuse. All three hosts passed 452 one-shot and 452 persistent failure cases
each, with zero live tracked allocations and bytes and a successful retry.
POSIX regex probes also ran under AddressSanitizer and UndefinedBehaviorSanitizer.
Linux enabled LeakSanitizer. macOS used the allocation ledger with leak
detection disabled in ASan. Coverage is exhaustive over the fixture's
observed allocation points. Larger and different programs remain outside
that sweep. No stress, live network or Phase 10.10 tests were run.

### 25A performance follow-up

- [x] Profile the repeated search, split and full-match workload. Avoid building
  capture state for Boolean tests. Read UTF-8 sequentially with one four-region
  integer list and retain the original work charges and scalar error locations.
- [x] Route short plain literals through equality and scalar search. Split
  one-byte literals directly with the same suffix rollback. No shared cache,
  compiler special case, ABI or syntax change. General captures, replacements
  and nonliteral searches still allocate per operation.
- [x] Compare both source trees with the same installed compiler. The
  [comparison harness](../tests/harness/phase25a_compare.py) accepts
  `--compiler` and `--before` (the earlier package's `src/regex` directory).
  Each local module project builds and runs before timing. Eight alternating
  runs per executable include startup, each returning 6,656 over 512 iterations.

| Host | Prior median ms | Optimized median ms | Speedup | Prior → optimized executable bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 66.093 | 24.170 | 2.73× | 267,264 → 288,768 |
| Linux x64 under WSL | 49.948 | 13.680 | 3.65× | 236,424 → 257,680 |
| Experimental macOS arm64 | 34.168 | 11.716 | 2.92× | 217,320 → 234,936 |

The installed 32-iteration regex workload now uses 1,265 allocation attempts
(down 81.6%) and 5,480 peak tracked bytes (down 22.9%) on each host. The
plain workload remains cheaper at 681 attempts and 710 bytes. The extra
execution paths increase executable size. Pattern metadata costs 32 more
tracked bytes in the general scaling probe, with unchanged work and 129
allocations at every size. These results apply to the mixed fixture only.

The expanded failure fixture includes Boolean execution and multibyte split
rollback. Each host passed 502 one-shot and 502 persistent failures with
zero final tracked allocations and bytes and a clean retry. The same POSIX
sanitizer settings apply as above. All hosts repeated debug and release
differential tests, installed projects, distribution verification and quick
checks. No stress or live network tests ran.

## Phase 25B — Mobile portability and Meo libraries

**Remaining work deferred, 29 of 30 complete.** [Five-host evidence, package matrix and reproduction](guides/mobile-libraries.md).
Resume with 25B.5.4 for Android tasks and mobile TLS. See the separate
[SDL and GUI lifecycle checks](guides/mobile-workbench.md) for 25C and 25E.
The shared library ran on Windows, WSL, macOS, Android x86_64 Emulator and
iOS arm64 Simulator. Both ARM64 device builds linked. Physical devices
remain unverified. Android task stacks need a separately reviewed runtime
implementation. Both apps verified denied writes. The iOS capture path
reports `unsupported` and preserves both output buffers. The Android test
image lacks OpenSSL 3 and the iOS SDKs lack the macOS certificate import
API. The five allocation sweeps and both mobile
UI checks ended with zero live tracked Meo blocks and bytes.

Prove one library can serve five native hosts before introducing graphics.
Use the [current platform matrix](architecture/platform-support.md#current-platform-matrix)
and [C export rules](language/syntax.md#c-library-exports) as the starting point.
The historical [Android](records/platform/linux-and-android.md) and
[Apple](records/platform/macos-backend-and-linker.md) results need fresh verification.
Defer LVGL and microcontroller ports. Keep existing historical fixtures intact.

### Acceptance rules for 25B through 25E

- Follow [AGENTS.md](../AGENTS.md) and the [V1 rule hierarchy](language/specification.md#which-rule-governs).
  Preserve explicit ownership, weak expiry, final values, checked operations and identical debug/release semantics.
  Review public interfaces before implementation. Obtain separate approval for syntax, ABI, ownership, concurrency or backend changes.
- Keep SDL3 and Nuklear in independent external packages. Only the integration package depends on both.
  Prefer Meo and reviewed generated bindings. Document every handwritten native adapter.
  Use the existing project plan, lock and atomic publication path. Keep the first diagnostic and previous working artifact on failure.
- For each resource, identify who owns it, when borrows expire and which thread performs cleanup.
  Test success, rejection, partial construction, allocation failure, exceptions and clean retry.
  Require zero live tracked allocations and bytes after teardown, plus balanced native handles, registrations and graphics resources.
  Report uninstrumented provider memory separately. A leak or skipped teardown blocks acceptance.
- Add real `meo create cli`, build and run regressions for user-facing changes alongside native consumers.
  Start with quick checks, serialize Windows x64, WSL Linux x64 and experimental macOS arm64 builds, retain the Windows guard and stop on alarms.
  Run relevant architecture, distribution and installed-package checks. No stress or live TCP tests without explicit authorization.
- Record build, link, launch, interaction and cleanup separately. Distinguish simulator, emulator, translated ABI and physical hardware.
  Mark unavailable checks blocked or unverified. Never count a host build as device execution.

### 25B.1 Audit mobile prerequisites

- [x] **25B.1.1** Inventory the installed Meo, JDK, Android SDK, NDK, Gradle, Xcode, simulator runtimes and signing availability. Record versions and missing prerequisites without changing the hosts.
- [x] **25B.1.2** Check available RAM, disk and virtualization before starting one emulator or simulator at a time. Record which resources the harness must stop.
- [x] **25B.1.3** Trace generated C, startup, allocator, exception, thread and filesystem dependencies to the target SDK or a desktop-only assumption.
- [x] **25B.1.4** Reproduce the [Android driver tests](../tests/harness/run_android_driver_tests.py) and [iOS simulator smoke test](../tests/harness/run_ios_simulator_tests.py) where available. Preserve first failures.
- [x] **25B.1.5** Publish a baseline by target triple, SDK, ABI, deployment floor and available hardware. Assign each gap to the compiler, driver, runtime, package or host application.

### 25B.2 Verify Meo as a consumable library

- [x] **25B.2.1** Trace [export generation](../compiler/src/codegen/c/emit_c_library.c) from an exported function to the generated header, status code, output slots and release functions.
- [x] **25B.2.2** Build the [calculator](../examples/93_c_library/README.md) and stock libraries. Link independent C and C++ clients against supported static, shared and generated-source forms. Record unsupported combinations.
- [x] **25B.2.3** Validate symbol names and ABI version checks against frozen clients. Reject mismatched headers and incompatible libraries without replacing good output.
- [x] **25B.2.4** Test independent statics, same-context exclusion, reentry, exception details and fatal-context disposal. Quiesce callers before destroying contexts.
- [x] **25B.2.5** Measure code size, initialization, call and copy costs. Inject failures into context creation and result allocation, check unchanged outputs and release every successful result exactly once.

### 25B.3 Integrate Android libraries

- [x] **25B.3.1** Cross-build x86-64 and arm64-v8a libraries with the NDK. Check architecture, minimum API, dependencies and exported symbols.
- [x] **25B.3.2** Rebuild the [Android Studio consumer](../examples/94_android_calculator/README.md) with Gradle. Confirm each APK includes the matching Meo and JNI libraries.
- [x] **25B.3.3** Extract a reusable JNI bridge for Java and Kotlin. Check lengths, standard UTF-8 conversion, embedded NUL, nullability and exception translation.
- [x] **25B.3.4** Exercise scalars, buffers, supported records and collections. Release pinned arrays, JNI references and Meo outputs on every exit.
- [x] **25B.3.5** Launch on the emulator, recreate the activity and verify shutdown with pending work. Record physical ARM64 results separately from translation.

### 25B.4 Integrate iOS libraries

- [x] **25B.4.1** Repeat the simulator build, installation, UIKit probe and launch. Keep the missing-provider and malformed-bundle rejection checks.
- [x] **25B.4.2** Audit the device target separately. Fill approved gaps in SDK selection, deployment version, target validation and linking. Inspect the resulting architecture and platform.
- [x] **25B.4.3** Produce a static library and public header per target. Link independent Objective-C and Swift clients in Xcode and compare return values, errors and cleanup.
- [x] **25B.4.4** Evaluate XCFramework packaging with distinct simulator and device slices. Verify selection from a clean consumer project and reject mismatched slices.
- [x] **25B.4.5** Test launch, backgrounding, restoration and teardown in Simulator. Track provisioning, signing, installation and physical-device execution as separate checks.

### 25B.5 Audit the mobile standard library

- [x] **25B.5.1** Inventory every installed package and transitive native dependency. Classify each target as usable, restricted, unsupported or unverified.
- [x] **25B.5.2** Run portable vectors for text, regex, JSON, TOML, math, time, random and collections. Compare output and checked errors with desktop builds.
- [x] **25B.5.3** Exercise app-private storage, Unicode paths, denied access and logging. Verify unavailable process operations fail clearly without creating partial output.
- [ ] **25B.5.4** Check async cancellation, timers, TLS trust selection and HTTP cleanup with offline fixtures. Record any outstanding live checks separately.
- [x] **25B.5.5** Publish the package matrix with reproducible commands and diagnostics. Recheck unaffected desktop paths after any portability fixes.

### 25B.6 Prove shared application logic

- [x] **25B.6.1** Create one shared Meo library with stable inputs and expected results covering classes, structs, embedded ownership, weak expiry, collections, regex, JSON and exceptions.
- [x] **25B.6.2** Consume the same sources from desktop C clients, Android Kotlin through JNI and iOS Swift through the C interface. Keep platform startup outside the shared logic.
- [x] **25B.6.3** Compare outputs, error locations, UTF-8 round trips and sandboxed persistence across hosts. Test interrupted work and restart with fresh contexts.
- [x] **25B.6.4** Verify resource counters after each lifecycle and failed call. Compare initialization, peak memory, artifact size and call overhead by target.
- [x] **25B.6.5** Publish reproducible builds and a five-platform evidence table. Identify unresolved device checks before attributing any later failure to graphics.

## Phase 25C — SDL3 external package

Deliver `packages/sdl` for windowing, input and basic rendering. Defer audio, controllers and advanced GPU APIs.

**Desktop and mobile preview.** [SDL3 setup, ownership and verification](guides/sdl.md)
cover Windows x64, Linux x64 through WSL and experimental macOS arm64.
The [lake example](../applications/sdl_window/src/lake/main.meo)
ran on all three with a reusable star texture, resizing and input handling.
Visible tests checked scaled pixels and fresh frames after software renderer
recreation on Windows, X11 and Cocoa. Windows and X11 also verified moving
between two displays. Dummy video covered fullscreen, clipboard, event
replay, simulated device loss, failed recreation and 186 allocation failures
per host. The event loop uses polling or bounded waits and registers no
callbacks. Physical input and high-DPI transitions remain unverified.
The [desktop performance baseline](guides/sdl.md#desktop-performance)
records startup, idle CPU, frame times, executable size and peak memory.
The fixed lake scene used SDL 3.4.22 software rendering at 800 × 448.
Visible median frame times were 2.33 ms on Windows, 2.28 ms on WSL X11
and 8.06 ms on Cocoa. Section 25C.5 uses the
[mobile workbench](guides/mobile-workbench.md) on Android Emulator
and iOS Simulator. Hardware and forced GPU loss remain unverified.

### 25C.1 Establish the package boundary

- [x] **25C.1.1** Pin SDL3 source, checksum, license notices, configuration and supported link modes per target.
- [x] **25C.1.2** Inventory required symbols with `meo-bind`. Review generated declarations against actual headers and isolate macros, unions and callback adapters.
- [x] **25C.1.3** Specify subsystem initialization, thread affinity, owner and borrow lifetimes, error snapshots and shutdown ordering for every exposed handle.
- [x] **25C.1.4** Build a standalone SDL consumer and a control project without SDL. Check dependency isolation and reproducible offline builds.
- [x] **25C.1.5** Reject wrong versions, missing libraries and incompatible architectures. Verify diagnostics, staging cleanup and rollback.

### 25C.2 Manage windows and displays

- [x] **25C.2.1** Implement scoped subsystem startup and shutdown. Test failed initialization and two independent clients sharing an initialized subsystem.
- [x] **25C.2.2** Create and close windows with checked dimensions and owned titles. Reject stale handles and prevent double destruction.
- [x] **25C.2.3** Expose display bounds, logical window size, pixel size and scale. Test resizing and moving between displays where available.
- [x] **25C.2.4** Exercise fullscreen transitions, minimize and restore. Check failures preserve a usable window or report closure.
- [x] **25C.2.5** Route events by window identity. Close one of two windows and verify the surviving window still renders and receives input.

### 25C.3 Deliver input and events

- [x] **25C.3.1** Define copied event values with explicit handling of unknown kinds. Copy temporary text before the next poll and release owned payloads per SDL contract.
- [x] **25C.3.2** Implement bounded polling and waiting. Test quit, wakeup, timestamps and ordered dispatch without busy spinning.
- [x] **25C.3.3** Translate key transitions, modifiers, repeat, committed text and composition. Pair text-input activation with deactivation.
- [x] **25C.3.4** Cover pointer buttons, wheel movement, touch IDs and clipboard transfers. Check cancellation, focus loss and duplicate synthetic mouse events.
- [x] **25C.3.5** Replay deterministic input traces and verify registration removal, exception cleanup and no callback after shutdown.

### 25C.4 Implement basic rendering

- [x] **25C.4.1** Bind renderer lifetime to a live window. Test renderer creation failure and teardown before window destruction.
- [x] **25C.4.2** Draw known colors, lines and rectangles. Verify clipping, scaling and presentation against reference pixels.
- [x] **25C.4.3** Validate format, dimensions, pitch and checked byte counts before texture upload. Document copy and lock duration.
- [x] **25C.4.4** Exercise texture updates and destruction. Reject cross-renderer and expired resources before native calls.
- [x] **25C.4.5** Simulate renderer loss and failed recreation. Invalidate stale texture identities and verify a clean subsequent frame.

### 25C.5 Integrate mobile lifecycle

- [x] **25C.5.1** Build minimal Android and iOS SDL hosts using the platform entry mechanism. Route work to the required UI thread.
- [x] **25C.5.2** Map orientation, safe areas, display density and touch coordinates to one documented coordinate system.
- [x] **25C.5.3** Verify soft keyboard show, composition, commit, dismissal and focus changes on each available target.
- [x] **25C.5.4** Suspend rendering during background transitions, cancel pending input and rebuild lost surfaces before resuming.
- [x] **25C.5.5** Exercise activity or scene recreation and final termination. Verify old events cannot reach the replacement instance.

### 25C.6 Qualify SDL independently

- [x] **25C.6.1** Run bounded create, draw, resize and close cases with interactive and offscreen results reported separately.
- [x] **25C.6.2** Inject failures at subsystem, window, renderer and texture initialization. Check reverse-order release and retry.
- [x] **25C.6.3** Compare tracked allocations with native resource counts and available sanitizer reports after shutdown.
- [x] **25C.6.4** Measure startup, idle CPU, frame cost, binary size and peak memory using a fixed scene and documented renderer.
- [x] **25C.6.5** Publish a minimal consumer, redistribution instructions and results for each target. Document any untested input or display scenarios.

## Phase 25D — Independent Nuklear package

Deliver `packages/nuklear` without SDL imports. Reuse prior headless fixtures as a baseline and keep rendering backend selection external.

The [headless package and consumption guide](guides/nuklear.md) covers the
unchanged v4.13.4 pin, generated adapter declarations, fixed and dynamic
storage, the bitmap atlas and checked triangle output. The
[sample](../applications/nuklear_headless/src/panel/main.meo) consumes both
modes without SDL. The [regression suite](../tests/harness/phase25d.py)
passed on Windows x64, WSL Linux x64 and experimental macOS arm64. Per host,
110 Meo failures and 12 native failures exercised both allocation policies.
The native cases ran through C and Meo. Both ledgers ended at zero.
Renderer integration remains in 25E.

### 25D.1 Bind the core context

- [x] **25D.1.1** Compare the previously pinned Nuklear input with the selected release. Record provenance, license, feature macros and ABI-sensitive layout checks.
- [x] **25D.1.2** Generate reviewed bindings and compile the implementation in one translation unit. Reject inconsistent configuration across consumers.
- [x] **25D.1.3** Design one explicit context owner. Define input, layout, drawing and teardown phases with checked transitions.
- [x] **25D.1.4** Support caller-owned fixed storage with verified alignment and lifetime. Test exhaustion without publishing truncated output.
- [x] **25D.1.5** Offer explicit dynamic allocation with paired release hooks where supported. Compare both modes in a headless consumer.

### 25D.2 Implement layouts

- [x] **25D.2.1** Wrap window begin and end with guaranteed pairing, including collapsed windows and exceptional exits.
- [x] **25D.2.2** Add row and column layouts with checked fixed and dynamic widths. Verify computed bounds at multiple sizes.
- [x] **25D.2.3** Cover panels, groups, spacing and nesting. Match each conditional begin to its documented end rule.
- [x] **25D.2.4** Exercise scrolling, clipping and resize behavior with deterministic input sequences.
- [x] **25D.2.5** Reject invalid phase, nesting or context use. Prove the next frame remains usable after an interrupted layout.

### 25D.3 Expose widgets

- [x] **25D.3.1** Implement labels, buttons and checkboxes. Verify events, disabled controls and caller-owned state across frames.
- [x] **25D.3.2** Add radio groups, sliders and progress bars. Check ranges, conversions and boundary interactions.
- [x] **25D.3.3** Implement bounded editable text with explicit UTF-8 byte capacity. Test selection, deletion and failed edits without losing prior text.
- [x] **25D.3.4** Add combos, menus, trees and dialogs. Test focus, dismissal and cleanup of open scopes on exceptions.
- [x] **25D.3.5** Exercise charts, images and tooltips with validated data and resource identities. Compare command output against headless reference cases.

### 25D.4 Manage fonts and styles

- [x] **25D.4.1** Choose redistributable test fonts and record glyph coverage. Validate font sizes and input byte limits.
- [x] **25D.4.2** Document ownership of font bytes, atlas pixels and texture references through baking, upload, replacement and shutdown.
- [x] **25D.4.3** Verify Unicode input, missing glyph behavior and text measurements. Record shaping or composition limitations.
- [x] **25D.4.4** Implement theme, color and font overrides. Restore nested style changes on normal and exceptional exits.
- [x] **25D.4.5** Inject atlas and upload failures. Keep the prior usable font until replacement succeeds and release temporary storage.

### 25D.5 Verify lifetime and failure behavior

- [x] **25D.5.1** Prevent access to frame data after clearing, beginning another frame or destroying the context. Keep native pointers private.
- [x] **25D.5.2** Test fixed and dynamic buffer exhaustion, oversized commands, invalid indices and expired image identities.
- [x] **25D.5.3** Interrupt input, layout and command conversion. Unwind active scopes and discard incomplete frames exactly once.
- [x] **25D.5.4** Sweep bounded allocation failures with native and Meo counters. Check clean retry, destructor order and no retained callbacks.
- [x] **25D.5.5** Run headless tests without SDL linked. Publish allocation costs, storage requirements and the backend consumption contract.

## Phase 25E — Nuklear and SDL3 integration

Deliver `packages/nuklear_sdl` and a shared GUI demonstration. Keep application state in Meo and platform entry code in the host.

The [desktop workbench](guides/workbench.md) and
[integration package](../packages/nuklear_sdl/src/nuklear_sdl/session.meo)
ran on Windows x64, WSL X11 x64 and experimental macOS arm64.
The [replay and lifetime harness](../tests/harness/phase25e.py) checks
release and debug, failed publication, image and input lifetimes and
522 allocation failures per host. Visible window launches and simulated
interaction are recorded separately. The [C comparison](guides/workbench.md#desktop-comparison)
uses the same SDL software renderer and Nuklear scene.
The [mobile run](guides/mobile-workbench.md#evidence-and-limits) adds
Android x86_64 Emulator and iOS arm64 Simulator, with software keyboard
taps, platform composition, clipboard, rotation and background recovery.
The APK also contains arm64-v8a libraries. Device execution remains open.

### 25E.1 Render Nuklear commands

- [x] **25E.1.1** Define the frame sequence from SDL event polling through Nuklear layout, conversion, draw, present and clear. Document when each borrow ends.
- [x] **25E.1.2** Convert commands into checked vertex and index buffers. Validate offsets, counts and capacity before submission. Discard incomplete frames on failure.
- [x] **25E.1.3** Map texture identities to live SDL resources. Upload the font atlas and reject stale textures after recreation.
- [x] **25E.1.4** Transform clip rectangles and coordinates for high-density displays. Restore renderer state after drawing or error.
- [x] **25E.1.5** Compare known scenes against reference images. Test renderer loss, partial upload and release ordering with no borrowed commands outstanding.

### 25E.2 Translate input

- [x] **25E.2.1** Bracket each input batch correctly and preserve event order. Route input to the focused window and context only.
- [x] **25E.2.2** Map mouse buttons, movement, scrolling, keyboard navigation and shortcuts. Replay focus changes and lost releases.
- [x] **25E.2.3** Translate primary touch to pointer events. Define secondary-touch behavior and suppress duplicate synthesized clicks.
- [x] **25E.2.4** Test clipboard, text composition and committed UTF-8 with desktop and virtual keyboards. Document any unsupported editing behavior.
- [x] **25E.2.5** Cancel gestures, clear pressed state and stop text input on suspension or teardown. Verify no stuck controls after resume.

### 25E.3 Review and implement the application API

- [x] **25E.3.1** Compare a desktop event loop with platform-driven mobile frame callbacks. Review signatures, thread rules and cancellation before implementing public APIs.
- [x] **25E.3.2** Define explicit application ownership of the window, renderer, GUI context and resource registry. Avoid global application state.
- [x] **25E.3.3** Expose frame-scoped layout and widget access with deterministic cleanup on early return, exception, failed presentation and close.
- [x] **25E.3.4** Provide a small counter example with state owned by the application. Test illegal call order, double close and use after shutdown.
- [x] **25E.3.5** Verify shutdown stops dispatch before releasing dependents, then destroys native owners in dependency order. Document safe restart.

### 25E.4 Run a shared demonstration

- [x] **25E.4.1** Create one GUI project with a counter, calculator and settings view. Keep logic shared and isolate host startup and packaging.
- [x] **25E.4.2** Add a bounded text editor, chart, theme switching and a sandbox-aware file viewer. Handle cancellation and denied file access.
- [x] **25E.4.3** Replay mouse, keyboard and touch sequences against expected application state. Include resizing, rotation and background recovery.
- [x] **25E.4.4** Build and exercise Windows, Linux and macOS windows, an Android APK and an iOS simulator app. Record interactive checks independently of headless output.
- [x] **25E.4.5** Provide clean build and launch instructions with SDK versions, assets, licenses and a separate physical-device checklist.

### 25E.5 Measure performance and close the phase

- [x] **25E.5.1** Build a C reference with the same SDL and Nuklear versions, renderer, scene, frame count and optimization settings.
- [x] **25E.5.2** Separate startup, first frame and steady state. Report frame time distribution, idle CPU, input response and artifact size per host.
- [x] **25E.5.3** Measure allocations per frame, peak bytes, retained capacity, texture counts and native handles. Explain provider memory outside the ledger.
- [x] **25E.5.4** Test failed frames, suspension, restoration, window closure and full teardown. Require balanced resources and a working restart before sign-off.
- [x] **25E.5.5** Publish commands, coverage and unresolved risks. Carry the demo into 26.4 and any outstanding release checks into Phase 27.

## Phase 25F — Complete the Nuklear application API

Extend the [independent package](guides/nuklear.md) for the 26.4 database
manager. Keep window events and texture ownership in 25E. Preserve the
existing context and frame lifetimes, caller-owned widget state and the
single native implementation. Keep raw pointers and callbacks private.
Track coverage by application operation against the pinned v4.13.4 header.
Document any unsupported operation and its reason before closing the phase.

### 25F.1 Selectable data lists

- [x] **25F.1.1** Support mixed fixed and flexible columns, checked widths and aligned text. Verify bounds after resize.
- [x] **25F.1.2** Add selectable labels with caller-owned selection. Test click, release, deselection and clipping.
- [x] **25F.1.3** Expose a scrolling list's visible row range. Cover empty and shrinking data, clipped panels, balanced ends and interrupted frames.
- [x] **25F.1.4** Ship a headless data browser. Test created projects in both storage modes and audit Meo and native cleanup under allocation denial.

The [sample](../applications/nuklear_headless/src/panel/main.meo) draws the
visible slice of 10,000 records. The [list guide](guides/nuklear.md#selectable-data-lists)
describes selection, template widths, scrolling and scope cleanup. The
[extended headless suite](../tests/harness/phase25d.py) checks the sample
and a second consumer in release and debug, then repeats 194 Meo and 12
native allocation failures. Windows x64, WSL Linux x64 and experimental
macOS arm64 passed with zero live tracked blocks and bytes. The
[storage measurements](guides/nuklear.md#storage-and-verification) include
48 more bytes per context and no new native allocations.

### 25F.2 Editing and forms

- [x] **25F.2.1** Support multiple fields per frame with stable identities, focus traversal, selection and clipboard routing.
- [x] **25F.2.2** Add multiline editing, read-only fields, commit and cancellation. Check UTF-8 capacity before copyback and preserve prior values on failure.
- [x] **25F.2.3** Add signed integer and floating-point properties, sliders, input filters and color pickers. Test precision, limits and disabled state.

The [sample form](../applications/nuklear_headless/src/panel/main.meo)
uses caller-owned buffers and stable field IDs in both storage modes.
The [form guide](guides/nuklear.md#editing-and-forms) covers copyback,
keyboard commands, filters and numeric precision. Focus, selection and
rollback add 2,888 bytes per context without new native allocations.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
[headless suite](../tests/harness/phase25d.py) and the
[dummy-video SDL replay](../tests/harness/phase25e.py) in release and
debug. Each host passed 274 Meo allocation failures in the headless
suite, 12 native failures through each of C and Meo, and 522 Meo failures
in the SDL suite. All tracked blocks and bytes returned to zero. The
replay used synthetic events and left the system clipboard untouched.

### 25F.3 Desktop layout and navigation

- [x] **25F.3.1** Support multiple named Nuklear windows per frame with position, sizing, focus, collapse and close. Distinguish native SDL windows.
- [x] **25F.3.2** Add free positioning, ratio layouts, minimum column widths and explicit scrolling. Review frame budgets for large forms.
- [x] **25F.3.3** Complete menu bars, context menus, popup placement, tree identities and keyboard navigation. Test dismissal and exceptional unwind.
- [x] **25F.3.4** Build a reusable table example with headers, resizing, sorting, filtering and stable selection across changes to the visible rows.

The [panel guide](guides/nuklear.md#desktop-panels-and-navigation)
covers eight logical windows per context, shared frame budgets and scope
pairing. The [Records example](guides/workbench.md#records) keeps stable
IDs across sorting, selection, filtering and resizing. The
[replay](../tests/fixtures/phase25e/replay.meo) exercises the desktop
view through SDL events, including clipboard paste and renderer loss.

### 25F.4 Styling, drawing and fonts

- [x] **25F.4.1** Expand scoped widget styles, symbols, image controls, wrapped text and multi-series charts. Restore nested overrides on every exit.
- [x] **25F.4.2** Expose clipped canvas drawing for lines, shapes, paths, text and images. Validate geometry and command budgets before submission.
- [x] **25F.4.3** Review font licensing and baking, then add scalable fonts, glyph ranges and fallback. Specify shaping, bidirectional text and IME coverage separately.

The [drawing guide](guides/nuklear.md#scoped-controls-and-canvas)
describes clipped geometry and the 128-command allowance. The
[stroke rasterizer](guides/nuklear.md#scalable-stroke-fonts) accepts
caller-supplied vector glyphs and a required fallback. It keeps file
parsers and third-party faces out of the core package. See 25F.6 for
shaped captions. IME candidate positioning remains outside this release.

### 25F.5 Coverage and integration

- [x] **25F.5.1** Publish a family-by-family inventory of upstream operations, Meo equivalents, exclusions, examples and regression coverage.
- [x] **25F.5.2** Exercise forms and tables in the SDL workbench with mouse, keyboard, clipboard, resizing and renderer recreation. Recheck mobile input separately.
- [x] **25F.5.3** Repeat desktop project, sanitizer and allocation checks. Record memory budgets, retained resources, failed-frame recovery and unresolved limitations before 26.4.

The [inventory](guides/nuklear.md#application-coverage) maps 567 public
function names in the pinned header to 18 families. The Meo context
exposes 91 operations. The inventory records exclusions and their reasons.
The [headless](guides/nuklear.md#storage-and-verification) and
[workbench](guides/workbench.md#verification-and-limits) project and
failure tests passed on Windows x64, WSL Linux x64 and experimental macOS
arm64. Each host passed 326 headless Meo failures, 16 native failures
through each of C and Meo, and 618 workbench failures. Tracked blocks and
bytes returned to zero. Linux and macOS used ASan and UBSan. The
[mobile input checks](guides/mobile-workbench.md#evidence-and-limits)
passed on Android Emulator and iOS Simulator on rerun. First runs on both
missed the two keyboard taps after composition. Physical devices
and desktop hardware interaction remain release checks.

### 25F.6 OpenType captions and first-use keyboards

- [x] **25F.6.1** Load TTF and OTF outlines, shape mixed-script text and render bidirectional lines through the existing image API. Verify rollback and cleanup.
- [x] **25F.6.2** Check software keyboard delivery on fresh Android and iOS targets and preserve the application event checks.

The optional [OpenType package](guides/nuklear.md#opentype-lines) handles
single-line captions. It leaves built-in labels and editing unchanged.
The [project regression](../tests/harness/phase25text.py) passed on
Windows x64, WSL Linux x64 and experimental macOS arm64. Each host
passed release and debug, rejection with executable preservation,
38 managed allocation failures and two adapter allocation failures.
The tracked counts returned to zero. Linux and macOS used ASan and
UBSan on the diagnostic adapter and Meo program. The SDL dummy driver
also exercised the caption on Windows.

The [first-use checks](guides/mobile-workbench.md#evidence-and-limits)
passed on fresh Android API 37 and iOS 26.3 virtual devices. XCUITest
now dismisses the QuickPath tutorial covering the iOS keyboard. Android
waits for the input connection, visible keyboard and response to the first
press. The cause of the original Android miss remains uncertain. Both
targets reached thirteen bytes after the keys, twenty-six after paste
and zero tracked allocations at shutdown and after restart.

## Phase 25G — Nuklear application readiness

Keep Nuklear external. A user should be able to start from an installed
Meo toolchain and a prepared package, edit a GUI in Meo and run it without
writing C, generating bindings or locating shared libraries by hand.
Track application behavior, native interoperation and deployment separately.
Treat a missing language capability as a compiler issue only after a
minimal project demonstrates the limitation. Preserve the ownership
rules, explicit unsafe boundary and single project build pipeline.

- [x] **25G.1 Inventory.** Record a [decision for every upstream name](guides/nuklear.md#application-coverage). Check the pin, family and referenced Meo methods. Initial review identified 108 routes, 129 partial mappings, 209 gaps and 121 private mechanisms across 567 names. These counts do not establish feature parity.
- [x] **25G.2 First project.** Deliver versioned desktop packages with notices and a minimal editable GUI starter. From a clean installation verify create, check, build, run, debug and deployment with the native libraries in place. Test paths with spaces, stale packages, missing runtimes and failed upgrades. Start with Windows x64, Linux x64 and experimental macOS arm64.
- [x] **25G.3 Interaction and layout.** Complete key and pointer queries, window visibility, content bounds, group scrolling, coordinate transforms, disabled scopes, hover, focus and keyboard traversal. Test actual user interactions and cancellation.
- [x] **25G.4 Controls and styling.** Cover links, selection and menu variants, delayed tooltips, repeat buttons, knobs, color conversions, chart feedback, cursor and skin controls, subimages, nine-slice images and drawing primitives.
- [x] **25G.5 Editable text.** Extend font selection and fallback to ordinary widgets. Cover shaping, wrapping, grapheme selection, bidirectional caret motion, filters, undo and redo, clipboard and IME composition in real fields.
- [ ] **25G.6 Evidence.** Require a tested Meo workflow for each application operation, including alternatives to private C mechanisms. Review every remaining partial or missing behavior explicitly. Keep private storage, mutable pointers and retained callbacks behind the adapter. Verify debug and release, previous executable preservation, zero tracked resources on success, rejection and allocation failure, and the [device checklist](guides/workbench.md#device-and-release-checklist). Keep unresolved gaps visible in release claims.

The [desktop starter](guides/gui-starter.md) first shipped as an external 0.1.0
kit for each host. The [project regression](../tests/harness/phase25g.py)
passed with SDL dummy video on Windows x64, Linux x64 through WSL and
experimental macOS arm64. Each host hit a Meo breakpoint, resumed,
launched a relocated release and finished 162 injected allocation failures
with zero tracked allocations. Windows also presented one frame with the
native video driver. Physical interaction remains a separate check.

The 0.2.0 starter uses [keyboard focus and input queries](guides/nuklear.md#interaction-and-keyboard-focus).
The [headless interaction project](../tests/fixtures/phase25d/interaction.meo)
checks panel visibility, group offsets, free layout coordinates and scope
recovery. The [SDL traversal project](../tests/fixtures/phase25e/traversal.meo)
exercises mixed controls, disabled and removed targets, held keys, pointer
activation and focus loss. At 25G.3 the review recorded 158 routes, 124 partial
mappings, 164 gaps and 121 private mechanisms across 567 names.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed release
and debug interaction checks. Each passed 346 headless, 618 workbench
and 162 starter allocation failures, plus 16 native failures directly
and through Meo. Tracked blocks and bytes returned to zero. Linux and
macOS used ASan and UBSan on the diagnostic builds. SDL replay used
dummy video. The foreground Windows counter also passed pointer activation,
Tab, Shift+Tab, Enter, Space and Escape via desktop automation.

The 0.3.0 starter includes [controls and styling](guides/nuklear.md#controls-and-styling).
The [controls project](../tests/fixtures/phase25d/appearance.meo) uses links,
aligned toggles, selectable trees, icon menus, timed tooltips, knobs, chart
events, colors, skins, cursors and canvas primitives in both storage modes.
The [native replay](../tests/fixtures/phase25d/probe.c) checks held buttons,
wheel motion, click feedback, style stack exhaustion and cursor expiry.
The [SDL replay](../tests/fixtures/phase25e/replay.meo) checks region
lifetimes across removal and renderer reset. A subimage shares its parent's
texture. Neither cursors nor skins retain Meo buffers.

The 25G.4 [inventory](guides/nuklear.md#application-coverage) covers 170 public
`Context` methods. Across 567 upstream names it records 302 routes,
130 partial mappings, 14 gaps and 121 private mechanisms. The gaps concern
row sizing, text filters, undo and redo, and widget font loading.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
release and debug projects, rejection and rollback checks and relocated
starter with SDL dummy video. Each host passed 374 headless, 664 workbench
and 162 starter allocation failures, plus 16 native failures directly and
through Meo. All tracked resources returned to zero. Linux and macOS
diagnostic builds passed ASan and UBSan. Windows and macOS also passed
an interactive breakpoint, continue and exit. WSL lacked an LLDB adapter.

The 0.4.0 kit adds minimum rows, pixel ratios, grid fonts, eight edits
of history and ASCII, binary and octal filters. Ordinary controls still
advance by scalar. The optional [paragraph editor](guides/nuklear.md#editable-opentype-text)
and [composer](../applications/lettering/src/lettering/main.meo) use
HarfBuzz, SheenBidi and utf8proc for visual selection, grapheme wrapping,
fallback and IME previews. They support one bounded paragraph per font.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
headless, workbench, starter, typography and method coverage projects.
Per host, single and persistent failures accounted for 382 headless,
664 workbench, 162 starter and 66 typography cases. Native tests also
denied allocation and retried. All tracked resources returned to zero.
Diagnostic builds used ASan and UBSan on both POSIX hosts. Windows and
macOS passed the interactive breakpoint check. WSL had no LLDB adapter.

**25G.6 remains open.** The [workflow regression](../tests/harness/phase25_workflows.py)
requires all 173 public Context methods to run in real projects. The
[review](guides/nuklear.md#application-coverage) records 310 routes,
134 partial mappings, two missing compressed-font loaders and 121 private
mechanisms. Method coverage does not establish full upstream parity.
The workbench and database manager exercise the combined packages.
Physical input, IME candidate placement, accessibility, display changes,
mobile hardware and clean-machine release checks still need evidence.

## Phase 26 — Real-world application validation

- [x] **26.1 File-search CLI.** Extend the [25A file search](../examples/regex_search/README.md). Combine traversal, text search, argument parsing, JSON output, timing and cancellation on real files.
  The [project and allocation regression](../tests/harness/phase26_search.py)
  covers sorted traversal, Unicode spans, exact file and match limits, a
  scoped interrupt after matching, timeout, late rejection and retry.
  Windows x64, WSL Linux x64 and experimental macOS arm64 passed release
  and debug, 38 sampled allocation failures per host and the original
  25A publication checks. Linux and macOS used ASan and UBSan on the
  instrumented executable. Only Linux enabled LeakSanitizer.
  The ledger finished with zero live blocks and bytes. An interruption
  during a synchronous walk or match is observed at the next checkpoint.
- [x] **26.2 REST client.** Repeat the [24A checks](#24a-verification-checkpoint) for interrupted uploads and stale connections. Exercise HTTPS, authentication headers, JSON construction, downloads, streaming and deadline recovery.
  The [Meo example](../examples/rest_client/README.md) sends bearer-authenticated
  JSON and publishes complete 2xx responses up to 1 MiB. The
  [project regression](../tests/harness/phase26_rest.py) checks exact binary
  downloads and preserves the previous file on rejection or timeout. One
  client recovers from a stale socket, an interrupted upload and a stalled
  download without replaying a request. The checker now carries the native
  release contract through resource transfers from fields and calls so
  `meo check` and `meo build` agree on the TLS worker pointer.
  Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
  release and debug CLI cases and 13 allocation failures per host,
  including response growth during HTTPS. All four recovery session
  owners were released on each host with zero live tracked bytes.
  See the [measurements and exclusions](../examples/rest_client/README.md#tracked-resources).
  The [24A release review](#24a-verification-checkpoint) remains open.
- [x] **26.3 SQLite.** Build an external package and application covering prepared statements, nullable rows, transactions, rollback and connection lifetime.
- [x] **26.4 GUI database manager.** Extend the 25E demo with the 26.3 SQLite package. Verify window events, input, callbacks, timers, file selection, transaction rollback and orderly destruction of database and GUI resources. Keep LVGL deferred.
- [x] **26.5 REST service.** Preserve the 24A admission cap and listener-first drain under load. Combine concurrent requests, database access, structured logging, cancellation and shutdown.
- [x] **26.6 Pure Meo numerical example.** Implement vectors, matrices, activations, weight loading and small-model inference. Compare against known results.
- [x] **26.7 Native AI integration.** Wrap an external inference runtime. Verify tensor layout, model lifetime, output conversion, cancellation and performance.
- [x] **26.8 Findings.** Publish reproducible builds and summarize usability problems, native glue, performance, peak memory and outstanding resource risks. Assign fixes to the appropriate layer.

The [application guide](guides/application-validation.md) covers the
five new release and debug projects, verified dependency pins, ownership
and platform-specific deployment. Windows x64, WSL Linux x64 and
experimental macOS arm64 passed the [project regression](../tests/harness/phase26_data.py).
It checks stored rows, GUI rollback and commit, bounded two-client
admission, listener-first drain, a stalled peer, single and malformed
requests and the same four known model outputs. Every project preserved
its previous release after an intentionally rejected build.

The allocation fixture denied creation of each native owner and exercised
102 managed allocation failures per host. Meo, adapter and SQLite counters
returned to zero. The service is a local one-batch example. Sustained
load, production deployment and the 24A release review remain separate.
The [release samples](guides/application-validation.md#measurement-procedure)
include OS peak memory and launch-to-exit time for four offline projects
and one native starter frame on Windows, X11 and Cocoa.

## Phase 27 — Public release preparation

**Local 0.1.0 candidate only.** The corrected private tag points to
`53a8f545dd502a034ca559368a08a952c6886605`. It is separate from the
development branch. Public distribution is on hold. Do not rerun the
Windows 24A services case until the previous Defender quarantine has
security clearance. Keep protections enabled.

Carry the [25E release checklist](guides/workbench.md#device-and-release-checklist)
into the package API, redistribution and platform reviews before publishing
desktop or mobile GUI support claims.

- [x] **27.1 API review.** Inventory supported language and package APIs, experimental features, deferred work and compatibility commitments. See the [0.1.0 candidate notes](guides/release-0.1.0.md).
- [x] **27.2 Redistribution.** The [local source review](guides/release-source-review.md) covers all 20 MSYS2 and 24 Ubuntu inventory entries, the [Unicode notice](../stdlib/regex/src/regex/unicode.meo) and host dependencies. The companion provides 12 signed MSYS2 archives and 13 Ubuntu source versions. Mac archives exclude Apple tools and SDK files. External delivery requires a separate review.
- [ ] **27.3 Clean-machine installation.** Linux passed a new project in an empty filesystem without host development tools or networking. The Mac passed a clean-home check with Xcode. Windows passed both MinGW layouts, missing-header rejection and the [offline check](guides/installation.md#offline-archive-checks) on the development host. A fresh Windows machine run is explicitly pending. Keep 24A blocked.
- [x] **27.4 Archive size.** Measured both archive and payload sizes in the [installation matrix](guides/release-verification.md#installation-matrix). Linux header staging is restricted to the development packages. The Mac uses host Xcode.
- [x] **27.5 Platform compatibility.** Recorded exact tested systems, runtime providers, debugger prerequisites and unverified targets in the same matrix.
- [ ] **27.6 Memory and resources.** Repeated the [25A fault sweep and child warning investigation](#25a-verification-and-implementation-notes). The Mac child-status fix passed normal and sanitized sweeps. Linux and Mac balanced sockets or connections, operations, borrows and adapter-owned references. [Windows live counts](guides/release-verification.md#memory-and-performance) remain blocked by 24A.
- [x] **27.7 Stability.** The [local regression matrix](guides/release-verification.md#acceptance-and-recovery) includes native desktop VS Code on all three hosts. Windows and Linux exercised native Undo. Locked Mac tests checked edits and restoration separately. Native Undo remains unverified on that Mac.
- [x] **27.8 Documentation site.** Staged the local 0.1.0 handbook with [installation](guides/installation.md), tutorials, API references, examples, known issues and migration guidance. The [renderer](../scripts/release_site.py) uses Markdown 3.9. The offline ZIP and directory matched across 70 pages, 1,238 local links and fragments, and all 27 package headings.
- [x] **27.9 Release candidate.** The clean private tag produced the three desktop archives and matching VSIX. The local candidate includes provenance, component inventories, SHA-256 checksums, the [signing review](guides/release-verification.md#release-decision) and rollback evidence.
- [ ] **27.10 Publication.** Local-only and unsigned by decision. The [release hold test](../tests/harness/release_hold_tests.py) checks the workflow guard, signing status record and hashes. No tag push, public release or external feedback collection. Keep the public gate closed.

## Phase 28 — Concurrency and asynchronous programming

Make concurrent applications practical with the existing [task, isolate and
channel rules](language/concurrency.md) and [asynchronous operation
lifecycle](language/async-runtime.md). Start on Windows x64 and WSL Linux
x64, then verify experimental macOS arm64 separately. Preserve synchronous
APIs, explicit ownership, task-local suspension and deterministic cleanup.
Follow the [V1 rule hierarchy](language/specification.md#which-rule-governs).
Obtain a design decision before changing syntax, ownership, concurrency
semantics, public compiler contracts or ABI.

- [x] **28.1 Design and implementation audit.** Compare the rules with executable evidence and publish [package guidance and gaps](guides/concurrency-audit.md).
  - [x] **28.1.1** Trace ownership, captures, result copies, suspension checks, exception propagation, cancellation and shutdown from compiler to runtime.
  - [x] **28.1.2** Review isolate scheduling, message eligibility, bounded channels, native blocking, thread affinity and delayed completion.
  - [x] **28.1.3** Inventory standard libraries, external packages and application call sites. Identify where to use cooperative tasks, isolates, readiness or bounded native workers.
  - [x] **28.1.4** Document how to expose suspending APIs, limit admission, handle owner loss and retain native storage through final access.
  - [x] **28.1.5** Verify a real package consumer, rejection and rollback. Run the offline runtime probes with allocation accounting and demonstrate that incorrect output fails the smoke tier. [Windows and WSL results](guides/concurrency-audit.md#verification-results) cover 25 executed cases per host.
- [x] **28.2 Runtime maturity.** Check scheduler fairness with one and multiple workers, starvation, cyclic waits, exception delivery, cancellation priority, channel backpressure and backend drain. Measure delays and classify limitations before changing scheduling.
- [x] **28.3 Standard packages.** Extend asynchronous filesystem and stream operations, process and console handling, timers and deadlines where needed. Validate concurrent TCP, TLS and HTTP use with bounded admission, per-operation budgets and explicit shutdown.
- [x] **28.4 External packages.** Keep SQLite transactions serialized per connection. Keep SDL and Nuklear on their required thread while background work completes. Give each Genann worker its own model and compare batched inference with pure Meo. Exercise notes through the database owner.
- [x] **28.5 Reusable patterns.** Provide runnable producer/consumer, bounded worker pool, pipeline, parallel computation, request, progress, timeout, cancellation and shutdown examples. Review repeated code before proposing public helpers.
- [x] **28.6 Applications.** Apply those patterns to the notebook, GUI workbench, note service, REST client, file search and inference. Test UI responsiveness, independent client progress, output ordering and clean shutdown. Retain the service admission cap and close the listener before draining.
- [x] **28.7 Failure and resource verification.** Exercise success, rejection, allocation failure, exceptions, owner loss, channel close, late acknowledgement and shutdown during active work. Check zero live tracked allocations and balanced native resources, registrations and workers. Apply these checks as each earlier change lands.
- [x] **28.8 Performance and scaling.** Record repeatable task creation, switching, channel throughput, parallel speedup, cancellation latency and memory measurements against sequential workloads. Separate launch, I/O, computation and teardown costs.
- [x] **28.9 Static TCP stream map trial.** Construct accepted streams directly in an isolate-local static map. Use optional indexed reads and writes without moving a strong local. Check [rejection, cancellation, removal, ID reuse and allocation failures](guides/phase-28.md#static-stream-map-trial).

The [revision 66 guide](guides/phase-28.md) records application checks,
resource accounting and timing results. The [accepted socket experiment](guides/socket-handoff.md#cleanup-experiment)
passed bounded cleanup tests on Linux and macOS. Moving the stream
violates [permanent strong binding](language/ownership.md#3-ownership-and-lifetime).
The service keeps streams in the accepting function and dispatches copied jobs.

Keep builds and host test groups sequential. Use real CLI projects alongside
low-level probes. Stress, live TCP and 10.10 remain opt-in. The Windows
24A quarantine and the [Phase 27 release hold](#phase-27--public-release-preparation)
remain in effect.

## Phase 28B — Concurrency hardening

Check the [V1 concurrency rules](language/concurrency.md) under bounded
contention with the [hardening suite](guides/phase-28b.md). Keep the static
stream map a trial and strong owners local.
Stress and live loopback require separate opt-ins. Keep Windows networking
and 10.10 excluded.

- [x] **28B.1 Scheduler fairness.** Measured individual task progress and checked every isolate sequence with one, two and four workers.
- [x] **28B.2 Deadlock and cancellation.** Checked cyclic awaits, owner loss, cancellation around commit and shutdown under deadlines.
- [x] **28B.3 Allocation failures.** Exercised both denial modes at every measured position on seven paths. All [13,692 injections](guides/phase-28b.md#verification-results) passed cleanup checks and the workloads passed retry.
- [x] **28B.4 Channel saturation.** Checked FIFO waiters, byte and item limits, close and drain.
- [x] **28B.5 Memory stability.** Live counts and bytes stayed steady between batches and reached zero at exit on all three hosts.
- [x] **28B.6 Concurrent applications.** Verified overlapping file tasks, directory search and bounded HTTP and HTTPS pairs on eligible hosts.
- [x] **28B.7 Scaling.** Removed [redundant pool wakeups](guides/phase-28b.md#linux-wakeups) on local requeue. Measured equal work across worker counts and added a broadcast regression check.

## Phase 28C — Unsafe resource transfers

Require an explicit `unsafe` block at every [native resource transfer](language/syntax.md#explicit-resource-transfers).
Keep managed roots permanently bound and preserve the existing native
release contracts, lifetime checks and deterministic cleanup.

- [x] **28C.1 Compiler.** Reject transfers outside the current callable's unsafe scope at the keyword, including transfers in arguments, initializers, replacements and returns.
- [x] **28C.2 Migration.** Updated the private TLS helper, standard packages to revision 67, examples and fixtures. The package API and ABI are unchanged.
- [x] **28C.3 Regression coverage.** Added a [CLI project](../tests/harness/phase28c.py) to the quick tier. It checks 15 rejected programs, including nested callables and managed-owner misuse, then verifies rollback, repair and release counts. The [native owner tests](../tests/fixtures/native_owner_returns_tests.py) retain their allocation-failure and release checks.
- [x] **28C.4 Verification.** Windows x64, Linux x64 through WSL and experimental macOS arm64 passed the quick tier, all 773 rejection cases, 14 installed package projects, final-value checks and the native ownership, transfer, view and deferred-worker suites.

On each host, the deferred workers released all 31 owners and left no work
pending. The [concurrency tests](../tests/harness/phase28b.py) held live
allocation counts and bytes steady over 20 batches with one, two and four
workers. Each run ended with zero tracked bytes.

Linux and macOS also passed four rounds of simultaneous loopback HTTP and
HTTPS requests. All tracked TLS connections and operations closed and all
borrowed bytes were returned, including during recovery. Windows live TCP,
the quarantined 24A test and the 10.10 rerun remained excluded.

## Phase 28D — Permanent native resource ownership

Keep every standard library resource in its intended owner from acquisition
through release. Preserve [explicit transfers](language/syntax.md#explicit-resource-transfers)
inside `unsafe` for native integrations and the permanent binding of managed roots.

- [x] **28D.1 Direct acquisition.** A [direct external factory](language/syntax.md#direct-resource-field-construction) can initialize a closed, independent embedded resource inside `unsafe`. Meo checks the exact release contract and revalidates the destination before borrowing arguments or calling C.
- [x] **28D.2 Worker lifetime.** [`NativeBuffer.runAsync`](language/async-runtime.md#package-operations-789) can borrow an independent resource field inside `unsafe`. Closing the field revokes delivery. Native release waits for the worker's last access. Reopening starts a separate generation.
- [x] **28D.3 Standard packages.** Revision 68 removes all 12 transfers from hash, filesystem, paths, process, TLS and TOML. The public APIs are unchanged. A [regression check](../tests/harness/phase28d.py) scans all standard package sources.
- [x] **28D.4 Verification.** Windows x64, Linux x64 through WSL and experimental macOS arm64 passed the quick tier, 773 rejection cases, 14 installed package projects, final-value tests and the native owner, view, flow and deferred-worker suites.

The [CLI project and allocation probes](guides/verification.md#lightweight-development-suite)
checked release and debug builds, rollback after 11 rejections, partial
construction, duplicate worker arguments, expiry during argument evaluation,
busy reads, cancellation and reopening. Each host released 10 of 10 handles
in the lifetime scenario. Both failure modes at all 32 measured allocation
points ended with zero tracked bytes and no pending operations. Retry passed.

Linux and macOS each passed four rounds of simultaneous loopback HTTP and
HTTPS requests. TLS recovery released all four owners on each host and
returned all borrowed bytes. Windows used the offline REST checks. Windows
live TCP, the 24A quarantine case and the 10.10 rerun stayed excluded.

## Phase 29 — Classes, abstract classes and inheritance

The [design decisions and verification](guides/phase-29.md) cover fresh
construction, exact runtime types for copies, method dispatch and cleanup.
The [regression project](../tests/harness/phase29.py) exercises these rules
across modules and checks rejection, rollback and allocation failures.

Preserve [permanent ownership](language/ownership.md#3-ownership-and-lifetime).
Every object must have one owner in an acyclic tree rooted in a scope or
isolate. Base and interface views share the same weak control block.
Construct children in their destination without moving an existing owner.
Keep constructor `this` from escaping, prohibit virtual calls on unfinished
objects and release derived fields before base fields on every exit.

- [x] **29.1 Polymorphic ownership.** Extended fresh construction through a base type to local and embedded owners.
  - [x] **29.1.1** Support `Animal s_pet = new Dog()` for concrete and abstract bases. Require a concrete, compatible constructor and retain the actual type for dispatch and cleanup.
  - [x] **29.1.2** Apply the same rule to `Animal e_pet`. Test replacement by a different subclass, weak expiry and failed construction that leaves the previous child intact.
- [x] **29.2 Embedded collections.** Exercise a `List<embed Widget>` containing fresh `Button` and `TextBox` instances. Allow concrete subclass construction for class keys and values in maps and elements in sets. Keep collection types invariant. Check dispatch, removal, replacement where supported and cleanup of each concrete type.
- [x] **29.3 Class copies and identity.** Enforce [exact runtime types for copies](language/syntax.md#class-copies).
  - [x] **29.3.1** Reproduced lost derived state through a weak base view. A mismatched live root or embedded child now raises `InvalidCastException`. Retained native resource exclusions. Reviewed the separate [identity opt-out](guides/phase-29.md#copy-sources).
  - [x] **29.3.2** Allow constructor arguments in `new Customer.copy(w_customer) ?? new Customer(0)`. Evaluate the fallback only for an absent or expired source. A failed copy must unwind and report its error.
- [x] **29.4 Overloads.** Use the [function argument-count rule](language/syntax.md#function-overloads-and-named-parameters) for class methods and constructors.
  - [x] **29.4.1** Select constructors by argument count, including `super(...)`, named arguments, `final` initialization and cleanup after a throwing constructor.
  - [x] **29.4.2** Select methods by argument count. Resolve inherited overloads and ambiguity before virtual dispatch. Keep overrides explicit and interface contracts intact.
- [x] **29.5 Base method calls.** Use `super?.method(...)` to call a concrete base implementation on the same weak receiver. Revalidate after argument evaluation and reject calls to bodyless methods. Keep `super(...)` first in derived constructors when explicit.
- [x] **29.6 Visibility across inheritance.** Exercise the [member access rules](language/syntax.md#protected-and-virtual-members) across modules.
  - [x] **29.6.1** Scope private names to the declaring class so adding a private base member cannot break a subclass. Preserve checks against hiding public or protected members.
  - [x] **29.6.2** Allow a protected method to become public in an override. Reject narrower visibility.
  - [x] **29.6.3** In a subclass, require a receiver typed as that subclass or a descendant. Reject protected access through base and sibling receivers.
- [x] **29.7 Value field initialization.** Run declaration initializers for mutable instance values in declaration order after base construction and before the constructor body. Test declaration order, exceptions and interaction with [final values](language/syntax.md#final-values).
- [x] **29.8 Documentation and verification.** Added project checks to the quick tier and a separate fault sweep.
  - [x] **29.8.1** Reconcile [abstract method guidance](language/syntax.md#abstract-classes-and-interfaces) with [generic dispatch](../tests/fixtures/generic_virtual.meo), overload guidance with current rejection cases, and the [copy guide](language/class-copy-and-field-prefixes.md) with [derived and generic copy tests](../tests/harness/class_copy.py). Preserve historical decisions.
  - [x] **29.8.2** For each changed rule, create a real project with `meo create cli`, check, build and run it in release and debug. Verify rejected programs report the source location and preserve the previous executable. Run Windows x64 and WSL Linux x64 sequentially and report experimental macOS arm64 separately.
  - [x] **29.8.3** Trace ownership through construction, replacement, copying, cancellation and destruction. Exercise success, rejection, exceptions and allocation failure with zero live tracked allocations and balanced native releases. Verify weak expiry and exactly-once cleanup through base and interface views.

## Data-only structs

The [previous milestone](../struct_class_redesign.md#completed-milestone-data-only-structs)
superseded the earlier struct method, constructor and receiver rules,
including the mutating receiver checks in 19A. At that milestone ordinary
and generic structs had public fields only. A `final` value field received
its type default or its positional argument. Option A supersedes those
declarations.

- [x] Reject private fields, declaration initializers, methods and custom
  constructors, including in unused generic declarations.
- [x] Remove struct receiver inference and dispatch. Preserve enum methods,
  direct field writes, recursive copies, weak expiry and cleanup on failure.
- [x] [Migrate existing code](language/syntax.md#migrating-struct-behavior)
  to positional construction, ordinary functions and classes. Keep editor
  navigation and debugger inspection for fields.
- [x] Verify the [project and cleanup cases](../tests/harness/struct_data_tests.py)
  on Windows x64 and then Linux x64 through WSL. Both passed all 24
  rejection and rollback cases, the 179-site runtime fault sweep in both
  modes and the 161-site compiler fault sweep. See the
  [verification results](../struct_class_redesign.md#verification-results).

## Removing ordinary structs (Option A)

[Option A](../struct_class_redesign.md#removing-ordinary-structs-option-a)
removes ordinary struct declarations. Classes own application data.
[Records](language/syntax.md#boundary-records) describe typed channel
snapshots, C exports and ordered text replies. Imported C layouts keep
`extern "C" struct`. The [migration guide](guides/class-migration.md)
covers the revision 69 standard package changes.

- [x] Inventory public APIs and establish regression and allocation baselines.
  Prove caller-owned results and mutation of embedded class state.
  The Windows runtime ledger measured 104 allocation attempts for the
  ownership examples, 58 for nested messages and 115 for derived copies.
  Each ended at zero live bytes. One-shot and persistent failures passed
  at all 58 message and 115 copy sites.
- [x] Agree on C export and callback layouts, channel payloads and the
  migration path for existing packages before removing ordinary syntax.
- [x] Migrate the standard library, binding author, generators, packages,
  applications, examples and tests with the current grammar available.
- [x] Reject ordinary declarations, remove obsolete compiler paths and
  update the specification, editor tooling and migration guidance.
- [x] Keep class and record storage separate through nested collections,
  generic class fields and closure captures. Use top-level functions to
  convert between objects and messages in both database applications.
- [x] Rebuild and verify the toolchain on Windows x64 and Linux through WSL.
  The [verification results](../struct_class_redesign.md#option-a-verification-results)
  cover the quick tier, packages, C clients, typed channels, debugger and
  allocation checks. They also list the unrun and unsupported cases.

## Phase 30 — Language consistency and correctness

The [completed work order](../phase%2030.md) records the class and record
review, ownership decisions and verification results.

- [x] **30.1 Checked channel results.** Use [`ReceiveResult<T>`](language/concurrency.md#using-channels)
  for `receive()` and `tryReceive()`. Check the status before reading the
  payload. Reject output arguments and preserve normal `final` and nullable
  assignment rules. Windows x64 and WSL Linux x64 passed the
  [project and cleanup tests](../tests/harness/phase30.py) with 14 rejection
  cases, 99 runtime allocation sites and 150 compiler allocation failures.
- [x] **30.2 Atomic blocks and cleanup.** Enforce the
  [suspension rules](language/concurrency.md#suspension-in-cleanup) for
  enum methods, implicit base construction, callbacks and dynamic dispatch.
  Compare [restricted calls](../tests/harness/phase30_2.py) with and
  without a peer task. Preserve nonblocking channel operations.
  Windows x64 and WSL Linux x64 passed 45 rejection cases, debug and
  release execution, and failed-build rollback. Runtime checks covered
  30 allocation sites with zero live bytes at exit. Compiler cleanup passed
  151 allocation failures on Windows and 150 on Linux.
- [x] **30.3 Native calls and destruction.** Check the
  [native promise](language/concurrency.md#using-atomic-blocks) for
  explicit close and implicit cleanup through embedded fields, collections,
  inherited owners and scope exit. Keep resource queries and weak removal
  legal. Check [unsafe boundaries and release accounting](../tests/harness/phase30_3.py).
  Windows x64 and WSL Linux x64 passed 29 rejection cases, debug and
  release execution, bounds checks and rollback. Nine native acquisitions
  matched nine releases. Runtime probes covered 30 allocation sites and
  compiler probes covered 157, with zero tracked allocations left live.
- [x] **30.4 Parameters and borrowing.** Align the [parameter table](language/type-capabilities.md#parameters-and-results)
  with scoped access, callback views and C export copies. Verify
  [borrow diagnostics and filesystem rollback](../tests/harness/phase30_4.py).
  The 30.11 migration supersedes these original signatures.
  Windows x64 and WSL Linux x64 passed 24 rejection cases, debug and
  release, directory rollback and the frozen C and C++ export clients.
  Runtime checks covered 52 allocation sites and compiler checks covered
  148, with zero live tracked allocations. The scoped buffer suite also
  passed 18 rejections and 75 allocation sites on both hosts. Copied and
  borrowed callback frames passed release and stopped-dispatch checks.
- [x] **30.5 Closures and exceptions.** Reject capture of a catch binding
  or a strong callable owner. Require [explicit handles](language/functions-and-closures.md#callable-ownership)
  before capture. Verify [snapshots, expiry and rollback](../tests/harness/phase30_5.py).
  Windows x64 and WSL Linux x64 passed 12 source-located rejections,
  debug and release execution, failed-build rollback and 19 existing
  runtime cases. The new probes covered 87 runtime allocation sites and
  152 compiler allocation failures with zero live tracked allocations.
- [x] **30.6 Tasks, isolates and channels.** Check [completion and capture types](language/type-capabilities.md#capture-suspension-and-communication)
  and channel calls during semantic analysis. Verify [nested snapshots,
  isolate-local roots, endpoint captures and repeated awaits](../tests/harness/phase30_6.py).
  Windows x64 and WSL Linux x64 passed 36 project rejections, debug
  and release execution, rollback, native record checks and 17 runtime
  cases. The snapshot probe covered 165 runtime allocation sites and
  compiler cleanup covered 148 failure points with zero live tracked
  allocations. Linux ASan warned about partial support for context switching.
- [x] **30.7 Cancellation and resources.** A TLS session tracks a local
  operation through a weak reference. Cancellation expires it even when
  the cleanup budget skips `finally`. The session stays disconnected until
  reconnect. Close, reconnect or destruction retires any remaining handle.
  [Session tests](../tests/harness/phase30_7.py) on Windows x64 and WSL
  Linux x64 held a worker across reconnect, rejected overlapping calls
  and verified exactly one release per owner after last use. Debug,
  release and tracked runs passed with budgets 10,000 and zero. WSL
  loopback TLS balanced two connections and four operations per tracked
  run with zero live bytes. ASan warned about partial context switching
  support. Windows networking and macOS were not run.
- [x] **30.8 Classes and records.** Add opt-in
  [`noncopyable class`](language/class-copy-and-field-prefixes.md#identity-and-copying)
  across inheritance, generic specializations and embedded fields. Preserve
  weak targets and exact-type checks. Keep [record conversions in top-level
  functions and measure nested copies](guides/class-migration.md#measure-the-cost-of-each-snapshot).
  Windows x64 and WSL Linux x64 passed [13 project rejections, rollback,
  debug and release](../tests/harness/phase30_8.py), 118 runtime allocation
  sites across three probes and 154 compiler allocation failures with zero
  live tracked bytes. Linux ASan warned about partial context switching support.
- [x] **30.9 Calls and callbacks.** [Optional calls](language/functions-and-closures.md#callable-ownership)
  skip arguments on absent targets and recheck before dispatch. Make
  captures read-only and reject provably dead weak and callable returns.
  Preserve weak parameter returns and ordinary overload priority. Point
  named argument errors at their labels. Windows x64 and WSL Linux x64
  passed [20 project rejections, debug, release and rollback](../tests/harness/phase30_9.py),
  20 runtime cases and 773 existing rejection checks. The new probes
  covered 134 runtime allocation sites and 161 compiler failures with
  zero live tracked bytes.
- [x] **30.10 Primitives and collections.** Check signed and unsigned
  64-bit conversions for all enums and flags. Out-of-range output raises
  `ConversionError`, invalid input raises `EnumConversionError` and
  `try` variants return null. Rename conflicting members and methods.
  Replace weak null assignments with `removeAt(index)` or `remove(key)`.
  Reject expired replacements and retain automatic cleanup on target death.
  Windows x64 and WSL Linux x64 passed the [project tests](../tests/harness/phase30_10.py)
  in debug and release, 11 rejections with rollback, 26 runtime cases and
  773 existing rejection checks. The focused probes covered 77 runtime
  allocation sites and 158 compiler failures with zero live tracked bytes.
- [x] **30.11 Visible ownership.** Reject direct strong arguments to
  Meo functions, methods, constructors, callables, collection methods and
  class copy. Create an explicit weak observation before calling. A copy
  requires its existing same-class fallback. Native resource owners
  cannot be passed to Meo or given local weak aliases. Unsafe C adapters
  and export copies retain their separate contracts.
  Replace scoped list parameters with ordinary weak lists. Exchange
  value list contents without exchanging storage pointers. Directory
  output commits only after enumeration and close, with a live destination.
  Use `NativeBuffer w_data = s_data;` for scoped buffer access. Preserve
  read-only access and detect conflicting aliases through forwarding.
  Migrate revision 70 packages, applications, author tools and examples.
  Windows x64 and WSL Linux x64 passed the [project and cleanup checks](../tests/harness/phase30_4.py)
  with 40 rejections, debug and release execution, rollback, 80 runtime
  allocation sites and 155 compiler failures with zero live tracked bytes.
  Both hosts passed 19 runtime cases, 773 rejection checks, the quick tier,
  final values, class copy, scoped buffers and 15 installed-package projects.
  Windows also emitted C for 72 examples without running them.
- [x] **30.12 Regression and cleanup.** Windows x64 and WSL Linux x64
  passed the quick tier and all 15 [offline groups](../tests/harness/phase30_12.py).
  Compare the first diagnostic and preserve both release and debug binaries
  across 223 Phase 30 rejection cases. Correct the unsafe `NativeView`
  diagnostic to identify its constructor line. Verify tracked allocation
  cleanup, balanced native releases and no pending workers after cancellation.
  See the [verification guide](guides/verification.md) for the repeatable run.

## Phase 31 — Ownership and memory safety hardening

The [Phase 31 implementation record](../phase%2031.md) covers compiler
checks, task cancellation and isolate shutdown. It preserves V1 ownership,
prefixes and standard library revision 70.

- [x] **31.1** Make native buffer conflict checks independent of argument order.
  Windows x64 and WSL Linux x64 passed 42 scoped-buffer project rejection
  cases, including both mixed owner/alias orders and publication rollback.
- [x] **31.2** Check [native worker retirement](../tests/harness/phase31_workers.py)
  at both cleanup budgets, including submission failure and retry with two leases.
- [x] **31.3** Revalidate weak receivers across suspension and exercise
  captured task locals and independent cleanup budgets.
- [x] **31.4** Follow [return dependencies](../compiler/src/sema/sema_lifetimes.c)
  through specialized calls, bound methods and known dispatch targets.
- [x] **31.5** Track weak collection targets independently of their
  containers. Preserve caller-owned and uncertain [results](../tests/harness/phase31_lifetimes.py).
- [x] **31.6** Enforce [constructor restrictions](language/ownership.md#construction-cd).
  Verify scheduling, nested exits and cancellation in [atomic blocks](../tests/harness/phase31_atomic.py).
- [x] **31.7** Check isolate roots and descendants with a native worker
  active. Document [process-wide native state](guides/phase-31-native.md).
- [x] **31.8** Check [channel commitment and retirement](../tests/harness/phase31_channels.py)
  with parked waiters, nested copies and allocation failures.
- [x] **31.9** Windows x64 and WSL Linux x64 passed the quick tier,
  all 15 Phase 30 groups and the [six Phase 31 groups](../tests/harness/phase31.py).
  Both passed architecture and documentation checks. The
  [verification record](../phase%2031.md#319-verification) includes
  the Linux toolchain setup and sanitizer limits.

## Phase 32 — Language rule consistency and semantic enforcement

The [Phase 32 record](../phase%2032.md) preserves the original 50 cases
and the six approved decisions. All [88 regression cases](../tests/fixtures/phase32.json)
agreed across checking and both build profiles on Windows x64 and WSL
Linux x64. See the [verification results](../phase%2032.md#verification-results)
and [migration examples](guides/class-migration.md#updating-class-code-for-phase-32).

- [x] **32.1** Check constructor final fields across switch exits and copy fallbacks.
- [x] **32.2** Enforce the class and record boundary for received payloads.
- [x] **32.3** Align semantic diagnostics across check, build, debug and the editor.
- [x] **32.4** Resolve optional access to static methods consistently.
- [x] **32.5** Unify switch patterns and coverage, and recognize empty finalizers.
- [x] **32.6** Specify and test compile-time scalar conversions and enum equality.
- [x] **32.7** Resolve constructor capture checks and virtual effect contracts.
- [x] **32.8** Reconcile language documentation and publish migration examples.
- [x] **32.9** Verify CLI regressions, rollback and cleanup on Windows x64 and WSL Linux x64.

## Phase 33 — Nullable semantics and presence analysis

The [Phase 33 record](../phase%2033.md) covers 66 baseline cases and
26 additional controls. Windows x64 and WSL Linux x64 passed all
[92 cases](../phase%2033.md#verification-results). All 21 original
check/build disagreements now reject during checking. The [approved decisions](../phase%2033.md#approved-decisions)
cover promotion after assignment, switch fallbacks and module equality.

- [x] **33.1** Preserve the baseline in reproducible CLI projects.
- [x] **33.2** Share expression typing, nullable storage and presence facts.
- [x] **33.3** Validate null literals and value destinations.
- [x] **33.4** Check operators, conditions and fallbacks before lowering.
- [x] **33.5** Preserve optional results across collections and calls.
- [x] **33.6** Reconcile presence proofs, assignment and suspension.
- [x] **33.7** Align nullable equality in module and local finals.
- [x] **33.8** Verify diagnostics, editor recovery, rollback and cleanup.
- [x] **33.9** Update the language guides and verify Windows x64 and WSL Linux x64.

## Phase 34 — Generics, static members and collections

The [Phase 34 record](../phase%2034.md) covers 163 project cases on
Windows x64 and WSL Linux x64. All 35 original check/build discrepancies
now reject during analysis. [The approved rules](../phase%2034.md#approved-decisions)
reject literal null in weak collection storage and keep generic bodies
checked per used specialization. The [verification results](../phase%2034.md#verification)
include rollback, cleanup, the generic matrix and earlier regression suites.

- [x] **34.1** Capture the CLI baseline and positive controls.
- [x] **34.2** Validate collection operands during semantic analysis.
- [x] **34.3** Validate explicit and inferred calls and specialized bodies.
- [x] **34.4** Check set algebra sources and destinations before lowering.
- [x] **34.5** Resolve weak storage and null handling.
- [x] **34.6** Protect static ownership, isolation and specialization.
- [x] **34.7** Evaluate generic declaration checking and compatibility.
- [x] **34.8** Verify diagnostics, editor recovery, rollback and cleanup.
- [x] **34.9** Reconcile documentation and verify Windows x64 and WSL Linux x64.
