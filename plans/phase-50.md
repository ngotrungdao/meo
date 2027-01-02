# Phase 50 — Single ownership of compiler rules

**Implementation in qualification. No language change.** Preserve the
[Phase 49 checkpoint](phase-49.md#verification-record) and the
[approved rule hierarchy](../docs/language/principles.md#which-rule-governs).
This document authorizes no change to accepted programs, diagnostics, syntax,
ownership, safety, ABI, public APIs, debug maps or editor protocols.

## Completion standard

For each question at a given stage, one function or table decides the answer.
Every consumer must use that answer or invoke the same query. For example,
the native copy resolver determines direction once. Permission checking and
C emission both consume that direction. Neither interprets the method name again.

Distinguish selection, admission, flow proof, representation and runtime state.
A source check cannot establish that a weak handle is still alive at runtime.
Keep runtime guards, cleanup and target validation. An internal assertion may
check the integrity of a resolved result but may not reimplement admission.
Missing facts must stop publication safely. No guessed defaults.

## 50.1 Freeze behavior and inventory every decision

1. Preserve the three Phase 49 development pins, source digest and matched
   tools. Record case IDs, compiler options, diagnostics including first error
   and spans, output, exit status, public symbols, debug state, allocation
   positions, compiler memory and build times before refactoring.
2. Reconcile the [source inventory](phase-49-audit.md#source-index) against
   the current tree. Walk from each owner to every caller and from every
   consumer back to its decision. Include successful paths, early returns,
   silent filtering, indirect calls, macros, generated adapters and invalid
   editor input. Record transport-only files and the evidence for exclusions.
3. Extend the [existing registry](../compiler/rules/owners.json) in place.
   The starting snapshot has 87 groups and 135 decisions. Only 16 declare
   required direct calls. Review the other 119 individually, including
   existing adapter checks outside the registry. Preserve D01–D62 traceability
   and map merged IDs to successors. Do not count aliases as separate owners.
4. Give each decision a stable ID, precise question, stage, authoritative
   file and symbol, inputs, output, validity and invalidation conditions,
   diagnostic responsibility, consumer obligations and positive, negative
   and repair tests. Record direct calls, resolved data consumption and
   protocol-only consumers separately. Require a reviewed reason for any
   decision without a consumer. Generate a coverage report from this registry.

For every slice below, first add a baseline behavior test and a disposable
duplicate that the checker must reject. Move the decision and migrate all
callers together. Remove redundant checks, update the registry and rerun the
slice before proceeding. Preserve evaluation order and first-error precedence.

## 50.2 Consolidate the confirmed overlaps

| Decision and current evidence | Proposed single owner and migration | Required comparisons |
| --- | --- | --- |
| Native pointer copy names and direction in [expression typing](../compiler/src/sema/sema_expressions.c), [arguments](../compiler/src/sema/sema_arguments.c), [validation](../compiler/src/sema/sema_validation.c) and [lowering](../compiler/src/lowering/emit_c_methods.c) | One semantic operation resolver returns direction and result kind. Keep `require_pointer_copy` as the permission and operand checker. Emit the selected operation using its validated operands. | Both directions, mutable and const pointers, unsafe scope, five positional operands, invalid labels, bounds, failure during evaluation and unchanged destination on rejection. |
| Reply collection eligibility in [provider declarations](../compiler/src/sema/sema.c) and [handler analysis](../compiler/src/sema/sema_replies.c) | One semantic shape classifier for maps, sets, rows and lists. Pass explicit provider input, output or handler context. Keep ABI expansion, handler restrictions and record verification separate. | Scalar and floating keys, nested depth, weak IDs, text rows, borrowed bytes, answer and parameter limits, cleanup on callback failure. |
| Virtual root enumeration in [effects](../compiler/src/effects/sema_effects.c) and [program emission](../compiler/src/codegen/c/emit_c.c) | Semantic dispatch preparation owns ordered root selection after specialization. Expose the same roots to emission. Reuse existing dispatch cases. Preserve reachability filtering as a separate publication decision. | Compare root and target identities, order and multiplicity for concrete, interface, abstract, overridden and generic methods. Include transitive suspension and borrow rejection. |
| List arity in [validation](../compiler/src/sema/sema_validation.c) and [collection lowering](../compiler/src/lowering/emit_c_collections.c) | Keep `require_collection_arguments` authoritative. Remove repeated source arity checks after successful validation. Keep runtime bounds, mutation and replacement checks. | Missing and extra arguments for removeAt, insert and replace, embedded construction, expired receivers, index side effects and failed replacement. |
| Set operation families in [discovery](../compiler/src/sema/sema_collection_calls.c), validation and [map lowering](../compiler/src/lowering/emit_c_map_operations.c) | Give the existing built-in operation table one shared classification for the two-operand set operations. Bind source and destination by role. Lowering selects runtime symbols only. | Union, intersection and difference, each operand independently invalid, swapped roles, aliases and valid guarded access. |
| Embedded callable creation in typing, [specialization](../compiler/src/sema/sema_specialization.c) and method lowering | One semantic query identifies a candidate and resolved field. Keep `require_embedded_callable_create` authoritative for eligibility. Distinguish an ordinary method named create from a malformed intrinsic. | Nonembedded fields, generic parents, ordinary methods, captures, invalid labels and guards, failed closure allocation and destruction. |

**Reply discrepancy gate.** Provider checks explicitly exclude floating map
keys. The handler predicate does not spell out the same exclusion. Trace
earlier map validation and construct paired reproducers before unifying.
Do not assume a reachable bug or choose the stricter predicate by default.
Preserve intentional context differences. Escalate any behavior conflict
with its reproducer for a separate language decision.

## 50.3 Complete the compiler-wide review

The six rows are starting findings. Closure requires a disposition for all
other entries and newly discovered decisions.

- Review lexical and declaration rules, visibility, lookup precedence,
  generic constraints, overload and argument binding, conversions, patterns,
  collection indexing and iteration. Trace receiver classification through
  incomplete cursor input, specialization and generated code.
- Trace final writes, initialization, embedded replacement, weak projections,
  fallback, captures, native copyback, transfers, exceptions and cleanup.
  Compare normal, throwing, cancellation and allocation-failure exits.
- Trace async, yield, channels, receive proofs, isolates, atomic and unsafe
  regions, generated native calls, exports and library planning. Do not add
  generated calls to a sealed effect graph.
- Review all lowering and writer diagnostics, including new branches inside
  previously reviewed functions. Record the upstream decision or the distinct
  representation, runtime or internal invariant for each. Review driver
  analysis, package publication, runtime fragments and Meow integration too.

Prefer pure queries for stable facts. Keep flow-sensitive results scoped to
the occurrence, specialization and flow state. Use invocation-owned storage,
restore borrowed state on every exit and copy durable snapshot data. No global
semantic cache, second compiler pipeline or compiler policy in Meow.

## 50.4 Enforce ownership automatically

Extend the [ownership checker](../tests/infrastructure/check_rule_owners.py)
and [architecture tests](../tests/infrastructure/check_architecture.py).
Run them in the quick tier and CI. Review dependency edges individually.

1. Reject missing owners, stale consumers, duplicate identities, conflicting
   owners for the same question, unclassified decisions, missing fixtures and
   incomplete contracts. Verify owner identity against the actual call or
   consumed data, including wrong-but-existing symbols.
2. Check operation spellings, raw type flags, operand roles and branch
   conditions outside their approved owners. Inspect normalized code and
   helper calls, including early returns and silent filters. Scope checks to
   the relevant decision so legitimate representation switches still pass.
   Require review for unclassified changes within an existing function.
3. Keep the legitimate owner call intact in negative controls. Add a second
   arity rejection, reverse copy direction, omit a generic root, swap set
   operands, filter a valid completion, misread a receive field and suppress
   an exceptional edge. Also try a renamed helper, reordered condition and
   a stale resolved result. Each mutation must fail for the intended reason.
4. Run mutations on disposable copies. Pair them with controls that accept
   valid runtime guards, repeated calls to one owner and formatting-only
   changes. Use behavioral tests for decisions static checks cannot prove.
   Report uncovered decisions and manual reviews explicitly.

## 50.5 Tooling acceptance in every slice

| Consumer | Contract and tests |
| --- | --- |
| [Compiler cursor](../compiler/src/core/analysis.c) and [LSP](../driver/lsp/lsp_rename.c) | Reuse visibility, member, receiver, argument and receive-proof decisions. Reuse frontend visibility classification for rename while retaining editor target exclusions and dry-run binding preservation. Compare unsaved invalid edits, repair, completion, signature help, hover, definition, rename, cancellation and restart. |
| [Debug metadata](../compiler/src/codegen/c/emit_c_debug.c) and [DAP](../driver/debug/debug_evaluate.c) | Audit the embedded-list display-prefix check against existing validated metadata. Use one private decoder for supported legacy shapes if metadata is insufficient. No map version change. Test malformed maps, local and nested lists, expired weak handles, receive status, watches, variables, stepping and parked tasks. Preserve the read-only watch subset. |
| [VS Code](../editors/vscode/src/lsp/providers.js) | Keep language decisions in the server. Extend provider mutation tests and run the installed VSIX against real projects. Verify completion, rename and undo, diagnostics, build, breakpoint, watch, Test Explorer and recovery. Grammar highlighting cannot reject source. |
| Meow | Verify direct Meo and Meow builds, package resolution, original-source LSP and DAP sessions, tool selection and failure rollback with the same development compiler. |

## 50.6 Qualification and exit criteria

- Follow the [verification guide](../docs/internals/verification.md). Run
  Windows x64 then WSL Linux x64 serially. Compare Phase 49 case IDs and
  complete diagnostics, including 48 quick groups, nine context probes,
  772 rejections, 544 offline runtime cases and 15 debugger groups per host.
  Add coverage without dropping baseline cases.
- Use real `meo create cli` projects for each family. Build and run accepted
  code, introduce one invalid edit, compare check, debug and release builds,
  run, debug launch and LSP, verify previous artifacts survive, repair and
  rerun. Include raw compiler, native C/C++ consumers, package, generic,
  class-copy, final, flow, parser, allocation and installed stdlib suites.
- Require zero tracked leaks on success, rejection and injected failure.
  Preserve exact allocation budgets, cleanup order and retry behavior.
  Stop on alarms. Compare build times and compiler memory under matched
  conditions. Exclude stress, live TCP and 10.10 unless explicitly requested.
- Run installed editor tests where available. Qualify experimental macOS
  separately before updating the three development pins together. Verify
  fingerprints, bootstrap, bounded rollback and cleanup. Keep release
  publication separate. Report failures, skips and unsupported checks.
- Update the semantic rule map, roadmap, status and verification evidence.
  Run documentation, handbook and example checks. Close only with every
  decision accounted for, all duplicate controls effective, no unexplained
  behavior differences and no unresolved independent rule implementation.

## Verification record

The Linux x64 and experimental macOS arm64 candidates were built from source
with compiler input fingerprint
`835f5483152dbeb6d4eed9b4678662a43c50df38870028489d4c7e5aadbd23dc`.
Both used isolated development caches and host-specific candidate pins.
The [shared pin](../meow/bootstrap/compiler-pin.json) remains at Phase 49.

- **Registry.** Schema 2 covers 99 groups, 147 decision records and 131
  implementation contracts. Tests compare scanned callers and inject second
  predicates while keeping the owner call. Review is still necessary for
  indirect calls, silent filters and equivalent expressions outside the
  patterns checked. The checker distinguishes Meo privacy from Mach-O
  symbol decoration.
- **Both hosts.** Passed source builds, architecture, registry, parser
  allocation probes, initialized children, final bindings, 69 factoring
  cases, 772 rejections, 517 accepted and 1,378 rejected generic cases,
  LSP cursor and rename, LLDB evaluation, task and map checks, Meow
  bootstrap, distribution, original-source LSP and DAP sessions, and
  VS Code assets.
- **Linux.** The 48 quick groups, 15 debugger groups, 772 rejection cases
  and 544 offline runtime cases matched the Phase 49 IDs. Rejection
  diagnostics were compared directly. Nine context probes, typed pointer
  copies, ordered and advanced replies, native exports, class-copy faults,
  semantic and flow suites, packages and runnable examples also passed.
  The ordered reply fixture expected the leaf type instead of the full
  nested diagnostic path. Both compilers passed with the exact
  `Bound_Box.origin.x` diagnostic, including LSP and rollback checks.
- **macOS.** Passed 41 additional selected runtime cases covering dispatch,
  indexing, embedded lists, set algebra, weak references and closures.
  The full Linux runtime matrix was not run on this experimental target.
  The temporary remote source and build tree was removed.
- **Open.** Installed VS Code was unavailable on the two selected hosts.
  Windows testing stopped after Defender quarantined the staged executable
  during bootstrap. The cause remains unresolved. No Windows retry or
  shared pin promotion was performed. Stress, live TCP and 10.10 remain
  excluded.
