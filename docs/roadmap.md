# VO4 roadmap

[Phase 11 work order and architecture](clean_house_1.md) · [Earlier phases and L1–L36 history](roadmap_LEGACY.md) · [Approval gates](roadmap_LEGACY.md#17-open-issues-and-approval-gates)

## 11.1 — Pin the baseline

**8 of 8 complete** at `55811e5`. The [host record](design/phase-11-baseline.json) identifies each installation separately. The bounded checks establish a comparison point. [L8.8 remains closed](roadmap_LEGACY.md#windows-1010-rerun-and-l88-closure).

- [x] 11.1.1 Pin [tracked inputs and generated data](design/phase-11-baseline.md#inputs).
- [x] 11.1.2 Identify [candidate and rollback installations](design/phase-11-baseline.md#pairs).
- [x] 11.1.3 Trace [CLI, embedding and linking](design/phase-11-baseline.md#build-path).
- [x] 11.1.4 Inventory [state, ownership and teardown](design/phase-11-baseline.md#state-and-cleanup).
- [x] 11.1.5 Classify [test cost and effects](design/phase-11-baseline.md#test-selection).
- [x] 11.1.6 Build from [clean sources on three hosts](design/phase-11-baseline.md#reproduction).
- [x] 11.1.7 Compare [success, rejection, preserved C and memory](design/phase-11-baseline.md#observations).
- [x] 11.1.8 Publish [coverage and rollback](design/phase-11-baseline.md#rollback).

## 11.2 — Reconcile the language specification

**9 of 9 review steps complete.** [88 observations per host](design/phase-11-rules.json)
matched on Windows, WSL and macOS. All 35 runtime cases per host ended with zero
tracked bytes. The [verification record](design/phase-11-rules.md#verification)
separates expected faults, source inspection and platform leak checks.

- [x] 11.2.1 Index the [approved rule families and evidence](design/phase-11-rules.md#rule-index). Preserve L1–L36.
- [x] 11.2.2 Compare [tokens, identifiers and Unicode paths](design/phase-11-rules.md#1122--tokens-and-source-paths).
- [x] 11.2.3 Check [values and conversions](design/phase-11-rules.md#1123--values-and-conversions).
- [x] 11.2.4 Check [declarations and initialization](design/phase-11-rules.md#1124--declarations-and-initialization).
- [x] 11.2.5 Compare [calls and substitutions](design/phase-11-rules.md#1125--calls-and-substitutions).
- [x] 11.2.6 Trace [ownership and cleanup](design/phase-11-rules.md#1126--owner-and-cleanup-trace).
- [x] 11.2.7 Check [control flow and failure](design/phase-11-rules.md#1127--control-and-failure).
- [x] 11.2.8 Check [suspension and foreign access](design/phase-11-rules.md#1128--suspension-and-foreign-access).
- [x] 11.2.9 Classify [findings and decisions](design/phase-11-rules.md#findings). No language change approved.

## 11.3 — Enforce architectural boundaries

**6 of 6 complete.** Windows, WSL and macOS produced the same graph and rejected nine negative controls. The [compiler cleanup sequence](design/phase-11-boundaries.md#verification-and-next-steps) ended with zero tracked bytes on each host.

- [x] 11.3.1 Assign [rule, data and artifact owners](design/phase-11-boundaries.md#1131--owners).
- [x] 11.3.2 Map [dependencies and shared state](design/phase-11-boundaries.md#1132--dependency-map).
- [x] 11.3.3 Identify [cycles and crossing data](design/phase-11-boundaries.md#1133--cycles-and-crossing-data).
- [x] 11.3.4 Specify [interface lifetimes and failure paths](design/phase-11-boundaries.md#1134--interface-contracts).
- [x] 11.3.5 Enforce the [reviewed policy](../scripts/architecture.edges) with [negative controls](../tests/harness/check_architecture.py) on pushes and pull requests.
- [x] 11.3.6 Record [canonical inputs and freshness checks](design/phase-11-boundaries.md#1136--canonical-inputs-and-freshness).

## 11.4 — Give each compilation its own context

**9 of 9 complete.** [Windows, WSL and macOS](design/phase-11-context.md) matched 88 language cases each. The original closure discrepancy is fixed. The [paired record](design/phase-11-context.json) retains hashes, sizes, timings and memory results.

- [x] 11.4.1 Introduce [CompilerContext](../compiler/src/compiler_context.h) behind the unchanged public API.
- [x] 11.4.2 Scope arena and temporary resources to the [invocation](../compiler/src/compiler.c).
- [x] 11.4.3 Isolate source location, diagnostics and recovery.
- [x] 11.4.4 Scope [provider identities, caches and callbacks](../compiler/src/compiler_modules.c).
- [x] 11.4.5 Move declarations, type registries, proof state and indexes.
- [x] 11.4.6 Isolate [generic expansion](../compiler/src/frontend/parser_generics.c), iteration and closure numbering.
- [x] 11.4.7 Scope emission scratch and save, clear and restore driver link units.
- [x] 11.4.8 Verify [closure and package identity sequences](../tests/fixtures/compiler_context_probe.c) including nested rejection.
- [x] 11.4.9 Verify [failed initialization, late rejection and cleanup](../tests/harness/phase11_context.py). The compiler exposes no cancellation hook. Runtime cancellation coverage remains separate.

## 11.5 — Unify source management

**6 of 6 complete.** [Position contract and verification](design/phase-11-source.md) · [Matched measurements](design/phase-11-source.json).
All three hosts passed 88 cases each, the source and lifetime probes and same-path C comparison. The compiler arena grew from 320 to 352 KiB in the repeated-build check and returned to zero.

- [x] 11.5.1 Assign each source a stable identity within its compilation, including unsaved and generated inputs.
- [x] 11.5.2 Record half-open UTF-8 byte ranges on tokens and relevant syntax nodes.
- [x] 11.5.3 Centralize line indexing and conversions to display and editor positions.
- [x] 11.5.4 Preserve spelling and comment ranges without changing token meaning.
- [x] 11.5.5 Retain original locations through interpolation, specialization, synthetic receivers and lowering.
- [x] 11.5.6 Test LF, CRLF, tabs, multiline input, combining marks, supplementary Unicode characters and malformed input.

## 11.6 — Introduce structured diagnostics

**7 of 7 complete.** [Recovery and lifetime contract](design/phase-11-diagnostics.md) · [Host results](design/phase-11-diagnostics.json).
Each host passed 88 compatibility cases, nine paired CLI rejections, four compiler probes and the architecture checks. Tracked memory returned to zero. The internal collector stops before C generation. Recovery is limited to selected statement errors in one block.

- [x] 11.6.1 Give each diagnostic an identifier, severity, primary range and message.
- [x] 11.6.2 Separate collection from rendering. Define storage lifetime on failure.
- [x] 11.6.3 Preserve the default V1 command-line text and exit status.
- [x] 11.6.4 Add related declaration and origin ranges for detailed views.
- [x] 11.6.5 Keep fatal allocation failures and invalid internal state out of ordinary parser recovery.
- [x] 11.6.6 Recover at known grammar boundaries with guaranteed forward progress and bounded diagnostic storage.
- [x] 11.6.7 Verify multiple independent errors, incomplete files, deterministic ordering and cleanup.

## 11.7 — Clean up the lexer, parser and AST

**4 of 4 complete.** [Migration and ownership](design/phase-11-frontend.md) · [Matched host measurements](design/phase-11-frontend.json).
All three hosts passed the 88-case matrix, nine unchanged CLI rejections, four compiler probes and architecture controls. The approved exception rejects leading Unicode decimal digits. All other V1 spellings retain their behavior. Tracked memory returned to zero.

- [x] 11.7.1 Apply approved identifier and reserved-word decisions consistently to source and package names. Preserve contextual readiness clauses.
- [x] 11.7.2 Consolidate literal and operator parsing. Test precedence, interpolation, escapes and malformed delimiters.
- [x] 11.7.3 Document syntax-tree ownership and distinguish written syntax from synthesized nodes.
- [x] 11.7.4 Separate generic declaration parsing from specialization bookkeeping without changing expansion limits or diagnostic chains.

## 11.8 — Consolidate symbols and type capabilities

**4 of 4 complete.** [Identity and operation checks](design/phase-11-capabilities.md) · [Host measurements](design/phase-11-capabilities.json).
Windows, WSL and macOS passed the 88-case matrix, nine paired CLI comparisons, four compiler probes, five call paths and three additional generic programs. Tracked memory returned to zero. The V1 storage representation and public ABI are unchanged.

- [x] 11.8.1 Give declarations a consistent identity across aliases, imports, nested scopes and package boundaries.
- [x] 11.8.2 Centralize decisions about copying, assigning, embedding, borrowing, capturing, returning and crossing isolate or ABI boundaries.
- [x] 11.8.3 Isolate nullable and collection encodings behind tested helpers. Preserve layout and representation until a change is justified.
- [x] 11.8.4 Compare generic inference, explicit specialization, interface dispatch and ordinary calls using the same [capability tables](design/type-capabilities.md).

## 11.9 — Extract user-facing checks from C generation

**5 of 5 complete.** [Validation and host evidence](design/phase-11-validation.md) · [Failure inventory](design/phase-11-failure-sites.tsv) · [Measurements](design/phase-11-validation.json).
Windows, WSL and macOS passed 35 paired checks and 88 compatibility cases each. Shared semantic checks replace 34 direct language failure sites. The inventory assigns the remaining 207 to 11.10–11.13.

- [x] 11.9.1 Classify each code generation failure site as language validation, lowering invariant, target or ABI requirement, or operational failure.
- [x] 11.9.2 For each family, identify the facts currently discovered while emitting C. Record those facts independently first.
- [x] 11.9.3 Start with one assignment rule. Compare both implementations on accepted and rejected cases before removing the old decision.
- [x] 11.9.4 Repeat for expression types, conversions, constructors, fields, calls, parameters and collection operations.
- [x] 11.9.5 Keep genuine backend failures in place. Check diagnostic order, original locations and accepted output after every extraction.

## 11.10 — Consolidate ownership and lifetime analysis

**4 of 4 complete.** [Release paths and verification](design/phase-11-ownership.md) · [Host measurements](design/phase-11-ownership.json).
Windows, WSL and macOS passed 15 ownership programs, 89 resource diagnostics, 46 accepted resource cases and cross-module release protection. All tracked bytes returned to zero. Dispatch enumeration still precedes resource analysis.

- [x] 11.10.1 Trace each acquisition to its release obligation, including partially built objects, failed arguments and temporaries.
- [x] 11.10.2 Centralize weak revalidation across aliases, calls, mutations, iteration and suspension.
- [x] 11.10.3 Preserve lexical and isolate ownership, embedded identities and cleanup order through exceptional exits.
- [x] 11.10.4 Extract native resource flow decisions from C lowering into [semantic analysis](../compiler/src/sema/sema_resource_flow.c). Cover conditional transfers, borrowed storage and duplicate release controls.

## Next decision

Start [11.11 — Separate effects, suspension and initialization checks](clean_house_1.md#1111--separate-effects-suspension-and-initialization-checks). Build call and dispatch facts before emission. Preserve the conservative handling of unresolved targets.
Keep builds serialized. Track Windows toolchain provisioning separately.
