# Phase 49 — One owner for each compiler decision

**Development checkpoint verified. No language change.** The [Phase 48 contract](../docs/language/nullable.md#phase-48-contract), [rule hierarchy](../docs/language/principles.md#which-rule-governs) and existing observable behavior are the baseline. This plan authorizes no change to syntax, inferred types, ownership, expiry, evaluation order, arithmetic, concurrency, records, native ABI, compiler API, debug map format, LSP or DAP protocols. Preserve diagnostic ordering, text and source spans. Keep Meow separate.

**Goal.** When a maintainer changes a rule, there should be one implementation to review and a test that fails if a consumer makes a different decision. A compiler may apply a rule many times. The rule has one authoritative predicate or plan builder, with explicit inputs and consumers. Keep the [existing registry](../compiler/rules/owners.json) as the only machine-readable ownership record.

## Audit findings

The [audit inventory](phase-49-audit.md) maps 180 files, all 84 compiler C translation units and 19 repeated diagnostic literals to review. This is a static survey with selected call paths traced. A blank registry entry or a repeated message is a lead, not evidence of incorrect behavior.

| Priority | Observed path | Risk and proposed action |
| --- | --- | --- |
| P0 | [Compiler orchestration](../compiler/src/core/compiler.c) discovers and seals specializations and checks effects and resources before the report branch returns. Emitting builds continue to the C writer. | A source restriction enforced only after the split can escape analysis. Classify all 41 textual fail sites across 15 lowering files, plus helper calls and silent returns. Trace each to an earlier decision, a target requirement or an internal invariant. |
| P0 | [Assignment validation](../compiler/src/sema/sema_validation.c) uses `required_child` to reject null. [Embedded construction](../compiler/src/sema/sema_capabilities.c) accepts a null source in isolation. Both [specialization](../compiler/src/sema/sema_specialization.c) and [assignment lowering](../compiler/src/lowering/emit_c_assignment.c) call both helpers. | The ordering currently matters. Build one checked write decision that includes destination category, permissible source, initialization obligation and replacement behavior. Preserve the distinction between class children, record storage, native resource descriptors and weak slots. Do not ban null globally. |
| P0 | [Flow](../compiler/src/sema/sema_flow.c) now treats string methods as potentially throwing package calls. [Function lowering](../compiler/src/lowering/emit_c_functions.c) recognizes borrowable adapters from body shape. [Call lowering](../compiler/src/lowering/emit_c_construction.c) queries the same helper. [Dispatch](../compiler/src/codegen/c/emit_c_dispatch.c) separately recognizes a call-site wrapper. | The two borrowing consumers already share a predicate. Its placement makes lifetime reasoning depend on the writer. Separate exceptional reachability, borrow safety and trace attribution. Preserve the Phase 48 fix for the 480-byte fallthrough leak and exact parser allocation budgets. |
| P0 | [Resource flow](../compiler/src/ownership/sema_resource_flow.c), [return lifetimes](../compiler/src/sema/sema_lifetimes.c), [control paths](../compiler/src/sema/sema_paths.c) and [effect discovery](../compiler/src/effects/sema_effects.c) track different state. [Suspension lowering](../compiler/src/lowering/emit_c_suspension.c) applies region checks to generated operations too. | Compare their handling of abrupt exits, cancellation and generated calls. Keep separate state where transfer rules differ. Generated adapters must retain safety checks without appending edges to a sealed source graph. |
| P1 | [DAP evaluation](../driver/debug/debug_evaluate.c) recognizes `List<embed ` and two receive-result prefixes. It identifies the payload by position. [Debug view](../driver/debug/debug_view.c) also uses layout order and the shared received-status helper. | Display strings and positions can drift from emitted layouts. Centralize decoding against existing map metadata and keep legacy spellings in one compatibility reader. Validate malformed and stale maps before access. |
| P1 | [Compiler cursor](../compiler/src/core/analysis.c) enumerates members and formats ownership. [Rename](../driver/lsp/lsp_rename.c) prefilters names with module-name validation and preserves a leading underscore before reanalysis. [VS Code](../editors/vscode/src/lsp/providers.js) translates server results. | Audit inconsistent filtering as carefully as diagnostic failures. Preserve rename-specific restrictions and dry-run binding checks. No confirmed extension-side ownership checker was found. Keep it that way. |
| P1 | [Registry checker](../tests/infrastructure/check_rule_owners.py) checks 77 groups, 128 distinct decision IDs and selected adapter bodies. These IDs point to 107 distinct file/symbol pairs. Its source scan covers compiler/src, driver/lsp and driver/debug. | Unique IDs cannot detect two differently named predicates for the same rule. D15.3 describes template parsing but names `emit_c_lower_string_method`, which resolves a default method and stages a receiver. Reconcile the record against real callers. Extend coverage to analysis snapshots and editor contracts. |

## Decision map

These are starting locations for the audit. Each row contains several decisions. Split them into individual registry entries, retaining existing IDs where accurate. Never assign a rule jointly to two modules. If two stages need different facts, name both decisions and the dependency between them.

| Decision family | Authority and boundary | Required comparisons |
| --- | --- | --- |
| Tokens, identifiers, source positions | Frontend lexer and `lexer_vocabulary.h` own lexical classification. Source code owns byte spans. Protocol adapters own position conversion. | Unicode names, reserved words, contextual final, templates, comments, CRLF, UTF-16 surrogate pairs, incomplete text |
| Grammar and generics | Parser owns well-formed syntax. Keep `parser_check_value_suffix` as the source suffix gate. Generic scanning and recovery may observe tokens without accepting programs. | Local, field, parameter, return, alias, nested type arguments, native pointer contracts, interpolation depth |
| Modules, symbols and visibility | Core module resolution owns identity. Symbol lookup owns accessible members, inheritance and protected receivers. Class and record validators own their respective declaration rules. | Imports, private and protected names, shadowing, overload candidates, constructors, record boundary, rename collisions |
| Types and specialization | Type helpers own canonical identity and storage. Inference owns substitutions. Specialization owns instance identity, closure of the worklist and proof rechecks. | Explicit versus inferred, dependent constraints, aliases, generic methods, late virtual or interface implementations, repeated invocations |
| Expressions and operators | Semantic destinations own contextual conversion and fallback legality. Numeric helpers own literal fit. Expressions own result type and presence. C owns spelling and checked operation implementation. | Signed minima, overflow, float rounding, enum and flags, short circuit, string formatting, comparison and switch exhaustiveness |
| Calls and ownership | Argument slots own binding order. `require_argument_ownership` owns role admission. Callable analysis owns signature compatibility. The selected call describes receiver, argument order and temporary lifetimes. | Named and positional calls, constructors, closures, embedded callbacks, bound methods, weak callables, inline observations, failure during a later argument |
| Storage and writes | Semantic validation owns the checked destination. Initialization owns path completeness. Final-value validation owns mutability, including receiver mutation and native copyback. Lifetime analysis owns escape checks. | Every constructor exit, inherited fields, failed replacement, observing an old child, self-alias, class copy, native descriptors and resource moves |
| Collections and indexing | Collection resolution owns operation and operand roles. Lookup owns custom indexing. Iteration owns cursor selection and effects. Runtime owns bounds, mutation detection and actual presence. | List versus map misses, weak keys, embedded elements, paired iteration, Set aliases, nested generic indexing, expired receivers and failed inserts |
| Control flow and exceptions | Shared paths own route composition. Flow owns binding proofs, receiver liveness, joins and handler reachability. Lowering implements cleanup for the selected routes. | Break, continue, return, rethrow, typed catches, finally, loop back edges, constructor failure and partially evaluated expressions |
| Tasks, channels and effects | Effect analysis owns direct and transitive suspension restrictions. Semantic validation owns await targets. Receive proof owns static payload access. Runtime owns delivery status and cancellation. | Await, yield, isolate captures, atomic and unsafe regions, task cleanup, closed channels, receive status on both branches and after reassignment |
| Native calls and exports | Frontend owns declaration syntax. Semantic capabilities own legal signatures. Resource flow owns transfer and borrow duration. Reply analysis owns callback restrictions. Library planning owns target names and layout. | Borrowed buffers, release on every exit, in/out rollback, records, arrays, callbacks, symbol collisions and C/C++ consumers |
| Analysis and publication | Compiler context owns invocation data. Driver analysis owns copied snapshots and invalidation. Common driver owns package planning, locks and atomic publication. Host adapters own OS operations. | Unsaved edits, stale references, dependencies, cancellation, previous executable and library preservation, shared packages, Meow and direct Meo projects |

## Implementation order

### 49.1 Freeze behavior and close registry gaps

1. Record the Phase 48 source fingerprint, stdlib revision, three development pins, host/tool versions, editor build and test exclusions. Preserve a matched baseline compiler and stdlib using the existing bounded rollback mechanism. Never replace the baseline mid-comparison.
2. Walk the [source index](phase-49-audit.md#source-index) in both directions. Start from diagnostics, success paths, silent filters and failure exits. Then trace each registered owner to every caller. Include compiler/include, generated inputs, driver/check, driver/common, native validation, runtime fragments and editor assets where they consume the facts. Mark transport-only files explicitly.
3. Extend the current registry with the decision question, owner symbol, input facts, validity stage, outcome, diagnostic owner, positive and negative fixtures, and per-consumer obligations. Distinguish facts computed at parse, resolution, specialization, control-flow, target and runtime stages. Account for incomplete editor input separately. Map retired IDs to their successors. Resolve D15.3 and review D05.6/7, D33, D35, D42/43 and D49/50 first.
4. Classify every repeated diagnostic and lowering exit. Record whether both sites can reject the same validly formed input. A shared helper with separate target formatting is acceptable. An independent acceptance test requires consolidation. Preserve necessary runtime checks and the first real diagnostic.

**Exit gate.** Each reviewed decision has one named owner, a list of actual consumers and test evidence. Unknowns stay open. Preserve historical Phase 43 and 47 records.

### 49.2 Consolidate writes, arguments and guarded reads

Start with the embedded assignment path as a complete vertical slice. Trace declaration, constructor, replacement, guarded write, collection element, capture and native copyback. Make each caller obtain the same checked result. Keep constructor completeness and individual write eligibility distinct. Test an intervening call that replaces the child before the original receiver is used.

Next trace `own`, `weak`, `embed`, explicit `&`, `this?.`, guarded indexing, callable handles, collection methods and transient primitive results through checking, inference, lowering and cursor queries. Keep weak expiry, skipped evaluation, native pointer absence and business-level status records distinct. Preserve implicit behavior exactly where Phase 48 already allows it. Exercise all primitive widths, bool, char4, strings, enum and flags. Include records only in already legal contexts.

**Exit gate.** Removing the shared write or argument check from a consumer fails a focused test. No alternate path accepts a cleared required child, loses a final-value check or inserts an implicit observation.

### 49.3 Consolidate lifetime, exceptional flow and effects

Move the existing scalar-adapter borrowing proof behind one private compiler query. Neither caller nor callee may derive eligibility independently. Keep C calling convention and trace formatting in code generation. Preserve conservative handling of package calls. Never infer an absence of exceptions from an adapter's first statement.

Use the existing flow and effect machinery. Enumerate fallthrough, success, rejection, partial initialization, OOM, unwind and cancellation at every ownership transfer. Trace generated operations separately. Verify both direct and transitive calls through generics, aliases, callbacks, virtual dispatch and the final specialization recheck. Keep static receive availability separate from the debugger's observation of a live delivery.

**Exit gate.** Replay [caught conversion cleanup](../tests/language/syntax/runtime/conversion_catch_cleanup.meo), [parser allocation tests](../tests/language/text/direct_parser_tests.py) and [initialized children](../tests/language/ownership/initialized_children.py). Require zero allocations for the existing no-allocation probes, exactly one for the heap-backed parser input and zero final live bytes on all paths. Include changed adapter bodies that capture, overwrite or reuse their input. Preserve single and persistent fault injection, retries and previous-output checks.

### 49.4 Finish the remaining compiler families

Proceed through the decision map in dependency order. Resolve lexical and declaration checks before lookup, then constraints and call binding, expression types, numeric operators, collections, iterators, pattern flow, native resources, replies and exports. For each family add a failing parity test first, change one owner, migrate all consumers and remove superseded checks in the same review.

Prefer a pure shared query when inputs are cheap and stable. When the answer depends on flow or specialization, retain the result only for that occurrence, resolved instance and relevant flow state. Recompute after invalidation. Never cache by expression pointer alone. Keep facts in invocation-owned storage. Restore borrowed state before freeing it. Analysis snapshots must copy durable data. Do not introduce a second AST, compiler pipeline or global semantic cache.

Keep semantic decisions out of the writer. Retain representation checks, ABI planning, runtime guards and generated-adapter safety checks. A missing required fact must stop publication with a useful error. Do not substitute a guessed type, zero value or silently successful result. Audit every changed dependency edge individually.

### 49.5 Verify tooling in every slice

| Consumer | Boundary and test |
| --- | --- |
| Check, build, run and debug launch | Use the same package plan and compiler analysis. Compare first source failure before native compilation or debugger startup. Keep target availability and linker failures separate. Preserve the last good output. |
| LSP | Follow compiler/core analysis through driver/analysis snapshots, overlays and driver/lsp. Check completion, hover, signature help, definitions, references, semantic tokens and rename. Test unsaved break, repair, close, reopen, imported edits, stale requests and cancellation. Compare stable source facts only where the document is sufficiently resolved. Keep rename dry-run and binding preservation. |
| Debug maps and LLDB/DAP | Follow emitted locals, field roles, source stamps and task metadata through map write/read into evaluation and variable expansion. Use typed metadata already present. Isolate any unavoidable string decoding in a single validated compatibility helper. Keep watch expressions read-only and within the existing supported subset. Reject unsupported expressions without executing user code. Test expiry, missing entries, received versus unavailable payloads, stepping, frames, tasks, stale maps and zero additional tracked allocations during inspection. |
| VS Code | Check package contributions, TextMate grammar, language configuration, LSP providers, DAP factory, command routing and test discovery. Compare lexical assets to compiler vocabulary, including contextual tokens. Keep syntax coloring useful without a server. Verify actual installed VSIX operation in direct Meo and Meow projects, nested roots, Unicode paths and unsaved documents. Confirm the selected compiler, original-source breakpoint, watch, continue and teardown. |
| Meow | Preserve installed bundled-compiler behavior and the development pin workflow. Run bootstrap, shared package, generated-project and session tests. Do not add platform recipes or language decisions to the other project. |

If existing metadata cannot distinguish two cases, record the limitation and retain compatible behavior. Any proposed public API, map or protocol extension requires a separate decision.

### 49.6 Make drift detectable

Extend [the owner checker](../tests/infrastructure/check_rule_owners.py) and [architecture checks](../tests/infrastructure/check_architecture.py). Check owner and consumer symbols, declared stages, allowed dependencies, tested adapters and stale entries. Include driver analysis and editor coverage through suitable C and JavaScript tests. Keep the historical D01–D62 completeness check. Treat newly added independent predicates and unclassified diagnostics as review items. Text search is insufficient to establish semantic equivalence.

Add disposable negative controls that bypass a shared decision, swap the two Set operands, drop an exceptional edge, misclassify a native resource, hide a cursor member, change a receive-field mapping or introduce an editor-only restriction. Each control must fail for the intended reason. Test the checker itself with a missing owner, duplicate identity, wrong-but-existing symbol and obsolete consumer.

## Verification and completion

- For each decision family create a real project with `meo create cli`. Build and run the accepted form. Introduce one invalid edit, compare check, release/debug build, run and debug launch, verify prior artifacts and source locations, then repair and rerun. Include raw compiler, library, LSP, DAP and editor tests where those interfaces own part of the contract.
- Compare baseline and candidate outcomes, values, side effects, exit codes, diagnostic text and spans, public ABI and debugger-visible state. Normalize only documented nondeterminism such as temporary roots and process IDs. Preserve exact fault-position assertions. Track compiler memory, analysis reuse and build times against the same inputs. Stop on alarms.
- Run Windows x64 then WSL Linux x64 serially using [verification guidance](../docs/internals/verification.md). Include quick, context, semantic, promotion, generic, rejection, final, class-copy, allocation, runtime, installed stdlib, native export, debugger, LSP, editor and Meow suites. The Phase 48 reference includes 544 eligible runtime cases, 15 debugger groups and 772 rejection checks per main host. Compare case IDs, not counts alone. Inspect bundled subtests before running. Exclude stress, live TCP and 10.10 without explicit approval.
- Run the installed VSIX on available supported hosts. Report passed, failed, skipped and unsupported checks independently. Qualify experimental macOS arm64 separately before refreshing all three development pins together. Verify fingerprints, bootstrap, rollback bounds and cleanup. Never publish an unqualified compiler or silently update distribution binaries.
- Update the [semantic rule map](../docs/internals/semantic-analysis.md#rule-and-test-map), including its older nullable-local discussion, the registry, roadmap and verification record as each slice lands. Run documentation checks and runnable examples. Keep historical plans historical.
- Close only after every decision and review item has a disposition, each owner has a consumer regression, all applicable gates pass and **no unexplained behavior difference remains**. If a baseline bug, language ambiguity, public contract change or unavoidable behavior difference appears, preserve the reproducer and seek a separate decision. Do not change the language during consolidation.

## Implementation review

The table below records the disposition of the 19 repeated diagnostics in the
[initial inventory](phase-49-audit.md#diagnostic-review-queue). The historical
locations refer to Phase 48. Use the [registry](../compiler/rules/owners.json)
for current symbols and test paths.

| Observation | Decision |
| --- | --- |
| Callable mismatch | Generic inference checks shape before substitution. Resolved callable compatibility checks the complete signature and module eligibility. |
| Literal range | Checked integer and floating conversions return the validated value to discovery and emission. Negative integer magnitude stays unsigned until representation. |
| Message forwarding | A format string containing only a substitution carries a failure from another owner. Follow the supplied diagnostic. |
| Fallback operand | Flow tracks a binding proof. Lowering also needs a presence bit on the selected temporary. |
| Isolate and Task initializers | Both `new` parse paths call the same name check. Resolved task-body validation retains the capture and owner checks. |
| Resource returns and parameters | Capability checks share declaration eligibility. Header-only information remains explicit. Release contract admission precedes staging. |
| NativeView | Runtime method selection checks the operation name. Argument validation checks the count of the selected operation. |
| ReceiveResult | The type parser excludes ordinary type positions. Statement parsing separately requires an initializer on the allowed local. |
| Interpolation and formatter | Source and sink share scalar admission and missing-target checks. Discovery resolves the formatter for the specialization. |
| Duplicate class and interface | Generic declaration names, resolved class identity and duplicate implemented interfaces use different symbol sets. |
| Duplicate method | Class lookup includes arity. Struct lookup uses its own name table. |
| Enum method | Semantic intrinsic validation owns admission. Dispatch retains a terminal error for an unhandled selection. |
| Interpolation depth | Scanning, parsing and formatting each bound their own recursive traversal. |
| Guarded struct access | Binding flow checks the source proof. Both lowered temporary reads use one presence check. |
| Custom indexing | Contract lookup selects the indexed clause. Collection writes reject an untagged reference without a storage operation. |

The [ownership check](../tests/infrastructure/check_rule_owners.py) now
scans every lowering translation unit for direct diagnostics. Reviewed
functions identify the reason for a retained failure. A new failing function
requires review. The check cannot detect every new condition inside a
previously reviewed function. The real-project matrix and diagnostic
comparison are independent checks for that risk.

### Lifetime and tool boundaries

- The semantic lifetime pass owns borrowed string forwarding and wrapper
  classification. Exceptional flow still treats string methods as package
  calls. A safe borrow does not prove a call cannot throw.
- Source effects and generated suspension operations use the same region
  restrictions. Generated operations have no source call graph to extend.
  Flow, resource transfer and return lifetime analyses retain distinct state
  for the same abrupt exits.
- Assignment admission checks required children before source inspection.
  The checked target is local to a write. Discovery and lowering recompute
  it in their current specialization. No pointer survives an invocation.
- The debugger shares one receive field decoder and status check across
  watches and variables. The map version and supported watch expressions
  are unchanged. Rename excludes editor-only targets before reanalysis.
  VS Code provider tests check that the client forwards server members
  and candidate names even when they resemble reserved words.

## Verification record

The three development candidates use stdlib 73 and compiler input digest
`838df1d747375019fad4025b45a16fbf31413a9cce41f9d3b7c8b775d8f468bb`.
The previous Phase 48 compiler stayed available for direct comparison.
The [development pin](../meow/bootstrap/compiler-pin.json) was refreshed
after separate host checks. No release installation was replaced.

| Check | Result |
| --- | --- |
| Windows x64 and Linux x64 through WSL, sequential | Both passed 48 quick groups, nine compiler context probes, 15 debugger groups, 544 offline runtime cases and 772 rejections each. The last three sets matched Phase 48 by ID. Rejection diagnostics matched the previous compiler directly. |
| Language and allocation checks on both hosts | Passed 64 project cases with debug launch, 155 expression cases, 97 semantic projects, 517 accepted and 1,378 rejected generic cases, class-copy fault sweeps, final values, child initialization, flow, string parsing, ownership transfer, installed packages and native C/C++ exports. Windows class-copy reran with an isolated evidence directory after a previous scratch directory blocked setup. |
| Meow and debugger | All three hosts passed package bootstrap, distribution, original-source LSP and DAP sessions, cursor, evaluation, task and debug-map checks. Zero-allocation parser probes and the three single and three persistent conversion failure positions passed. |
| Installed VS Code on Windows | Passed LSP including rename and recovery, breakpoints, stepping, task inspection, Test Explorer and Meow watches and termination. The original debug fixture omitted initialization of an embedded list. Initializing the field fixed the fixture while preserving the replacement write and watch. |
| Experimental macOS arm64 | Targeted build and host checks only. The temporary remote source and build tree was removed after pin retrieval. |
| Infrastructure | 87 registry groups, all 62 historical diagnostic groups, reviewed architecture edges, handbook checks and runnable documentation examples. |

Linux runtime selection produced identical generated sample sizes and
allocation counts for minimal, list, case and task programs. Compiler size
changed from 2,206,920 to 2,208,720 bytes. Single-run times vary by host
and are insufficient for a performance claim.

Stress, live TCP and 10.10 were excluded. Environment-dependent examples
were skipped. Installed editor checks were Windows-only. This checkpoint
does not establish release qualification or exhaustive equivalence of every
possible source program. Direct-call checks cover the declared edges.
Existing transport and stage-specific entries retain their earlier
fact descriptions. Reviewing silent filters and newly introduced predicates
inside already reviewed functions remains a manual obligation.
