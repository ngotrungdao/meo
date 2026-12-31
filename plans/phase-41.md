# Phase 41 — Ownership across expressions, native calls and debugging

> **Status:** implemented with verification notes · **Authority:** work order · **Owner:** compiler, debugger and verification

## Outcome

A maintainer should be able to trace which binding owns a closure, how
long each handle is valid and why a particular use is legal. Enforce the
same source rules in complete editor buffers, check-only analysis, release
and debug builds, and debugger launches. At a breakpoint, show the actual
owner and lifetime state without invoking user code or extending a lifetime.

Follow [AGENTS.md](../AGENTS.md), the [V1 hierarchy](../docs/language/principles.md#which-rule-governs)
and the [Phase 40 record](phase-40.md#implementation-record). Preserve
the public compiler API, ABI, runtime layout, explicit ownership, existing
generic policy, deterministic cleanup and serialized build pipeline. Keep
the package lock and Windows guard active. Stop on an alarm.

## Approved inline argument decision

**Decision recorded 2026-12-31:** The user explicitly approved Option A:
require an `s_` closure owner and pass an explicit callable handle for an
inline capturing lambda. Preserve capture-free literals, named functions,
bound methods, callback registration and embedded `.create` contracts.

The baseline compiler accepted an inline capturing lambda passed to an
ordinary Meo function. The synchronous test printed 42. The handbook
defines strong locals and embedded fields as closure owners. It also
excludes direct owner arguments. See [closures](../docs/language/closures.md)
and [passing arguments](../docs/language/type-capabilities.md#passing-arguments).

| Choice | Consequences |
| --- | --- |
| A. Require explicit ownership, recommended | Reject an inline capturing lambda in an ordinary argument. Create an `s_` closure, copy its handle to a compatible `w_` or `v_` binding and pass the handle. Preserve named function references and legal bound methods. |
| B. Permit a scoped temporary | Specify creation, last use, suspension, cancellation, forwarding, storage and escape behavior first. Require evidence the callee cannot leave a dangling observation under the approved contract. |

- [ ] Inventory current inline uses in stdlib, packages, tools, examples
  and tests. Distinguish capturing literals, capture-free literals, named
  references, callback registration and embedded `.create`. Present any
  source compatibility impact and obtain an explicit decision. Record it
  here and in the owning handbook page before changing this behavior.
- [ ] Keep this branch independent. Proceed with confirmed ownership,
  constructor, native validation and debugger work while awaiting a choice.
  Do not silently extend the decision to other callable forms or the C ABI.

## 41.0 — Reproduce and freeze the baseline

The audit used Windows x64. The earlier Phase 40 Windows debugger run
rejected 62 invalid launches and passed live DAP, stepping, evaluation
and ownership checks. WSL built the debug profile but lacked LLDB DAP.
Those observations do not demonstrate closure inspection support.

- [ ] Snapshot the current tree including uncommitted changes. Record
  compiler and stdlib identities, Clang, LLDB adapter path and version,
  host and test selection. Build separate baseline and candidate installs.
  Keep all generated evidence outside tracked sources.
- [ ] Run quick first. Reproduce the cases below with small complete
  sources and real `meo create cli` projects on both hosts. Record the
  first diagnostic, range, status, output, debug artifacts and observed
  lifetime. Keep intentionally invalid programs out of runtime tests
  after the compiler rejects them.
- [ ] Establish a real debugger session on each host early. Follow the
  [debugger prerequisites](../docs/getting-started/installation.md#debugger-prerequisites).
  Check `meo debug --adapter-path`, including versioned Linux adapters.
  If WSL still lacks one, provision a compatible Linux LLDB DAP through
  the approved setup with any required permission. Use `MEO_LLDB_DAP`
  for a nonstandard path. Keep missing-adapter diagnostics as a separate
  negative test. Never count an adapter lookup failure as source rejection.

| ID | Reproducer and baseline observation | Required result |
| --- | --- | --- |
| O1 | Declare a callable using a named function, then assign a capturing lambda to a `v_` local, `w_` local or callable value field. These built and the next call used its fallback. | Reject creation without an eligible persistent owner at the assignment. |
| O2 | Return the reassigned alias or return a switch whose arms create capturing lambdas. Both built and the caller saw an expired handle. | Reject the first illegal operation. Diagnose an independently proven local escape at the return. |
| O3 | Direct `consume(s_fn)` fails. A switch selecting `s_fn` in both arms succeeded. | Enforce explicit argument ownership on each reachable result path. Preserve valid handle selections. |
| O4 | Inline capturing argument ran successfully. | Follow the recorded decision above. |
| E1 | Embedded callable `.create` accepts invalid input during check. Direct assignment of a function to the embedded field also passed check. | Reject before lowering and preserve valid replacement behavior. |
| N1 | NativeBuffer missing, extra or Boolean size passed check. | Require one positional `int64` size. |
| N2 | NativeView missing count or Boolean offset passed check. | Validate shape, source eligibility, permission and integer ranges at the appropriate stage. |
| N3 | A `c_in c_int[]` input accepted 42, null, a string list and a weak integer list during check. | Reject incompatible storage before provider or header processing. |
| D1 | Prior Windows launch checks used a temporary script. | Make rejection, rollback and repair permanent project tests. |
| D2 | Closure owner, captures and expiry still need dedicated live inspection evidence. | Trace and repair missing or misleading debugger data. Preserve correct current behavior. |

**Exit** — Each row has a reproducible failure or a documented baseline
control. Distinguish confirmed violations from proposed debugger support.

## 41.1 — Establish one ownership decision for each use

- [ ] Trace [capabilities](../compiler/src/sema/sema_capabilities.c),
  [arguments](../compiler/src/sema/sema_arguments.c),
  [discovery](../compiler/src/sema/sema_specialization.c),
  [flow](../compiler/src/sema/sema_flow.c) and
  [lifetime evaluation](../compiler/src/sema/sema_lifetimes.c).
  Record which facts exist before and after specialization and capture analysis.
- [ ] Reuse resolved bindings, expression identities, callable signatures
  and lifetime summaries. Describe the result category, environment origin,
  owner identity, borrow restrictions, referent, temporary lifetime and
  possible expiry separately. A callable signature alone cannot establish
  who owns the environment.
- [ ] Define private queries for expression facts and destination legality.
  Keep name-prefix diagnostics at declaration and use the resolved binding
  for ownership. Distinguish unknown origin from a proven local owner,
  external target, explicit null and ordinary expiry. Preserve branch-local
  facts until the join. Avoid a second expression walk that changes inference,
  duplicates effects or reevaluates a receiver.
- [ ] Store invocation state in [CompilerContext](../compiler/src/core/context/compiler_context.h).
  Keep speculative queries free of diagnostics and persistent mutations.
  Never cache flow-dependent facts across writes, specializations or requests.

**Exit** — A compiler probe distinguishes a strong closure, a handle copied
from it, a bound receiver, an embedded environment and a temporary literal
with the same signature. Repeated analysis leaves zero tracked allocations.

## 41.2 — Unify declarations, assignments and field writes

- [ ] Extend the contract of `require_local_initializer` in
  [validation](../compiler/src/sema/sema_validation.c) to share the
  relevant checks with `ASSIGN` and field stores. Check finality and
  destination capability before lowering. Preserve ordinary value assignment.
- [ ] Reject O1 for direct, parenthesized, conditional and switch results.
  Include optional receiver writes and generic callable aliases. Confirm
  the destination cannot acquire a fresh environment through a value copy.
- [ ] Accept a named function, compatible bound method or handle copied
  from a separately owned environment. Test replacing the handle, changing
  the captured source value, releasing the owner and calling after expiry.
  Preserve one evaluation and the skip behavior of optional writes.

**Exit** — A declaration and a subsequent assignment cannot disagree on
who may own a fresh closure. A legal copy observes the original environment.

## 41.3 — Closure construction and temporary lifetimes

- [ ] Trace `analyze_closure`, capture selection, `lower_environment` and
  [closure lowering](../compiler/src/lowering/emit_c_closure.c). Classify
  every environment creation site and its cleanup boundary. Reject invalid
  creation before allocating an environment or emitting a temporary.
- [ ] Preserve by-value capture snapshots, weak captures and strong or
  embedded capture prohibitions through nested closures, tasks, isolates
  and generic bodies. Keep constructor receiver and catch-binding restrictions.
- [ ] Apply O4 only after the decision. Test direct, named, method,
  constructor, generic and callable arguments. Include immediate invocation,
  callback retention, indirect forwarding, suspension, throw and cancellation.
- [ ] Verify exactly one destruction on scope exit, failed capture copy,
  allocation failure, replacement and a callback replacing itself during
  execution. Ensure an active invocation retains its execution frame.

**Exit** — Every allowed creation has an identified owner and cleanup
point. No successful store creates an immediately expired handle by accident.

## 41.4 — Returns and escape analysis

- [ ] Inspect `validate_return_ownership`, `check_local_return` and
  `evaluate`. Preserve the distinction between a callable target and
  its environment. Trace local aliases, field reads, collection observations,
  casts, switch arms, bound receivers and forwarding-call summaries.
- [ ] Apply direct prohibitions at the originating expression before
  joining branches. Use the approved proof standard for inferred expiry.
  Include all-local, caller-owned, null, mixed-origin and unknown paths.
  Keep legal caller-owned weak returns and Phase 40 L1 coverage.
- [ ] Test O2 through a helper, generic identity, nested switch and
  interface dispatch. Include a later specialization that changes possible
  targets. Prevent stale summaries and repeated effect collection.

**Exit** — Wrapping a prohibited return cannot hide its origin. A legal
external target remains callable until its real owner expires.

## 41.5 — Enforce argument roles through composed expressions

- [ ] Replace the variable/field-only shortcut in `require_explicit_reference`
  with resolved ownership checks at the actual argument boundary. Bind
  named and positional inputs before checking each destination.
- [ ] Test O3 with strong callable owners in either or both switch arms,
  nested selections, explicit handles, private names and imported generics.
  Cover functions, methods, constructors and callable invocations.
- [ ] Retain receiver privileges, explicit weak observations, indexed
  observations of embedded elements, fresh owning collection insertion and
  dedicated native transfer contracts. Do not reject a legitimate weak
  result merely because its receiver is a strong owner.

**Exit** — Expressions selecting direct owners follow the same argument
rule as direct references. A switch of legal callable handles still runs.

## 41.6 — Embedded callable operations

- [ ] Resolve `.create` once in analysis. Check the managed parent,
  embedded callable field, access syntax, lack of type arguments, exactly
  one positional closure literal, signature, capture eligibility and effects.
  Remove the early return that visits only the first input without checking
  the operation. Reject direct function assignment to embedded storage.
- [ ] Add E1 cases for zero inputs, extra inputs, scalar input, named
  function, labeled literal, explicit generic arguments, wrong signature
  and wrong receiver. Include strong and weak parents, expired parents,
  private fields and callbacks replaced from inside an invocation.
- [ ] Lower the validated operation once. Preserve the previous callback
  until construction commits. Verify old observers expire on successful
  replacement and remain live if construction fails.

**Exit** — Check-only analysis and build agree on operation shape.
Valid embedded callbacks have a stable lifetime until replacement or release.

## 41.7 — NativeBuffer and NativeView constructors

- [ ] Move source-level decisions from
  [statement bindings](../compiler/src/lowering/emit_c_statement_bindings.c)
  into shared semantic validators. Follow [native views](../docs/interop/native-views.md)
  and distinguish an eligible scoped buffer alias from an independent owner.
- [ ] Check N1 and N2 arity, labels, computed argument types, backing
  identity, read-only capability, resource lifetime and unsafe permission.
  Test aliases and forwarding without widening access. Validate offset
  and count separately. Keep dynamic extent, expiry, resize invalidation
  and allocation failure checks at runtime.
- [ ] Exercise zero length, valid boundaries, negative dynamic values,
  out-of-range access, failed resize, resource release and retry. Assert
  previous storage survives failed operations where required.

**Exit** — Invalid shapes and types fail before emission. Safe programs
and documented runtime errors retain their behavior and cleanup.

## 41.8 — Native array and borrow compatibility

- [ ] Compare `discover_native_arguments` with
  [C construction](../compiler/src/lowering/emit_c_construction.c).
  Classify each check by its earliest available facts. Resolve element
  types, list dimensions, slot identity, mutability, direction, permitted
  nullability and required ownership before selecting the C adapter.
- [ ] Pair N3 with a real local C provider and matching header. Test
  correct integer lists, mismatched elements, weak lists, literals, null,
  byte buffers, string arrays, nested arrays, pointer aliases, final
  copyback destinations and incompatible simultaneous borrows. Verify
  missing unsafe permission independently of argument compatibility.
- [ ] Preserve legitimate C-specific requirements for strong storage.
  Keep host layout, header identity and provider availability in their
  existing build stages. Check copyback, cancellation, staged buffers and
  release counts on success, rejection, exception and allocation failure.

**Exit** — No header is needed to reject an obviously incompatible source
argument. The valid provider runs in both profiles and preserves its ABI.

## 41.9 — Debugger fixes and remaining compiler boundaries

### D1. Launch validation and rollback

- [ ] Trace `meo debug --dap` through the existing package plan, lock,
  [package compiler](../driver/common/package_compile.c) and atomic
  publication. Reuse the shared semantic result. Keep all language rules
  out of DAP handlers, host launchers and the VS Code extension.
- [ ] Extend [DAP launch tests](../tests/tooling/debugger/debug_dap_tests.py)
  with a real CLI project. First publish a working debug executable and
  map. Save the bytes of both and of the release executable if present.
  Run all 62 [Phase 40 inputs](../tests/language/expression_cases.py)
  and the applicable new negative cases through actual `debug --dap`.
  Provide companion sources and native inputs for cases that require them.
- [ ] Require nonzero exit, the expected source diagnostic on stderr,
  no protocol output or child execution, and unchanged published files.
  Use a launch marker to detect accidental execution of a stale image.
  Keep missing-adapter, invalid-project and source failures distinguishable.
  Fix any failure in the shared driver path. Repair the same project,
  launch it, hit a breakpoint in the corrected source and verify new output.

### D2. Closure frames, ownership and captures

- [ ] Before changing representation, record stack frames, source ranges,
  scopes, variables, child references and evaluation responses for a
  named function, bound method, strong closure, copied handle, embedded
  callback and nested capture. Match each observation against program output.
  Record whether a mismatch originates in emission, mapping or presentation.
- [ ] Trace synthetic closure and task functions in
  [C debug emission](../compiler/src/codegen/c/emit_c_debug.c) and the
  [source map](../compiler/src/debug/debug_map.h). Correct missing source
  identities, lexical scopes, local roles and capture mappings. Preserve
  the distinction between a callable handle and the environment owner.
  Prefer existing metadata. If a map change is necessary, update reader,
  writer, compatibility checks and malformed-map tests together. Seek
  approval for a public contract or runtime layout change.
- [ ] In [debug views](../driver/debug/debug_view.c) and
  [ownership snapshots](../driver/debug/ownership_snapshot.h), show
  the live owner, callable target, captured values and weak receiver where
  available. Identify copied handles without implying they own a second
  environment. Distinguish null, live, expired and unavailable data using
  existing evidence. Never infer expiry from a failed adapter read.
- [ ] Keep [evaluation](../driver/debug/debug_evaluate.c) read-only.
  Compare Locals, Watches and supported hover/evaluate responses at the
  same stop. Avoid user calls, property execution, owner promotion and
  stale memory reads. Invalidate cached child references after resume,
  frame change, replacement, scope exit or restart as applicable.
- [ ] Fix stepping and breakpoints so closure bodies resolve to the correct
  Meo file and line, including nested and generic bodies. Step in, over
  and out, then continue through replacement, exception unwinding and
  asynchronous resumption. Preserve existing generated-frame filtering.
  Change editor presentation only if the DAP evidence identifies an
  editor-specific problem. Run the VS Code host tests for such changes.

### Live debugger regression scenarios

| Stops in the same session | Required observations |
| --- | --- |
| Before capture, after changing the source local, inside the callback | Original captured snapshot and current outer value remain distinguishable |
| Strong closure and two handles, then owner scope exit | One environment, correct role for each handle, safe expired or absent state after cleanup |
| Before and after embedded replacement, then failed replacement | Old observer expires only after commit. Failed construction leaves the prior target usable |
| Bound method before and after receiver destruction | Weak receiver changes from live to expired without invoking the method |
| Nested callback and self-replacement | Correct source frame and captures during invocation. Old frame references cannot expose unrelated values later |
| Task suspension, continuation and cancellation | Correct frame identity and available capture state at each stop. No stale child objects after resume |
| Repeated inspection followed by normal exit | Same output, release order and final tracked allocations as an uninspected run |

- [ ] Extend [ownership](../tests/tooling/debugger/debug_ownership_tests.py),
  [evaluation](../tests/tooling/debugger/debug_evaluate_tests.py),
  [stepping](../tests/tooling/debugger/debug_stepping_tests.py) and
  [map tests](../tests/tooling/debugger/debug_map_tests.py). Include missing
  debug information, malformed data and unavailable memory. Bound waits,
  terminate child sessions on failure and preserve logs for diagnosis.
- [ ] Audit the remaining semantic checks in lowering and classify each
  as shared validation, dynamic safety, ABI/target constraint, writer
  failure or internal invariant. Record symbol, required facts and test.
  Review each dependency change in [architecture.edges](../scripts/architecture.edges).
  Keep source mapping under `compiler/src/debug` and `compiler/src/codegen/c`,
  DAP logic under `driver/debug` and host process control in `driver/host`.

**Exit** — Real adapter sessions on Windows and Linux demonstrate launch
rollback, corrected breakpoints, closure inspection, safe expiry and clean
shutdown. A debug build alone cannot close D1 or D2.

## 41.10 — Permanent regression matrix and sign-off

### Shared coverage

- [ ] Extend feature-owned harnesses using [test placement](../tests/README.md),
  [inventory](../tests/test_inventory.json) and the
  [rollback helper](../tests/support/rollback.py). Give each source a
  stable ID, governing rule, expected outcome, first diagnostic and
  applicable execution paths. Reuse fixtures across consumers.
- [ ] Cross primitives, strong and embedded objects, weak observations,
  capturing literals, strong closures, copied handles, bound methods,
  switch results and native borrows with declaration, assignment, field,
  argument, return, capture and collection positions. Include direct and
  composed expressions, imported generics, aliases and mixed branches.
  Pair each illegal case with a legal control. Record inapplicable cells.
- [ ] Run complete sources through the compiler API, `meo check`, release
  and debug builds, the relevant CLI workflow, LSP edits and actual debugger
  launches. Compare status, path, first diagnostic, API span and editor
  range. Verify incomplete-buffer recovery separately. Require rejection
  before C generation for source errors. Keep native provider errors
  separate. Check valid output, exit status, evaluation order and repair.
- [ ] Keep representative controls in quick, full combinations in focused
  groups and LLDB-dependent launches in engine tests. Preserve the existing
  62 cases. Compare earlier accepted programs and rejection diagnostics
  against the frozen compiler. Review intended changes individually.
- [ ] Run allocation and cleanup probes with and without debugging.
  Measure repeated analysis time, peak bytes and traversal counts using
  the Phase 40 inputs plus a nested closure and native borrow case.
  Compare debugger stop latency and read counts against the same session
  before changes. Investigate unexplained growth and repeated traversal.

### Execution sequence

Use the [verification guide](../docs/internals/verification.md) and
[installation guide](../docs/getting-started/installation.md). Start with
quick and run the nearest groups after each change. Run the complete final
selection on Windows x64, then Linux through WSL, sequentially. Set `$meo`,
`$cc` and `$baseline` to the candidate, matching Clang and retained
compiler respectively. Use native Linux paths and shell syntax under WSL.

```powershell
python -B tests/run.py quick --compiler $meo --cc $cc
python -B tests/run.py --id phase30-9 --id phase36 --id phase34 --id phase33 --id phase32 --id phase31 --id final-values --compiler $meo --cc $cc
python -B tests/run.py --id context-leaks --id resolved-program --id effect-diagnostics --id lsp-reuse --compiler $meo --cc $cc
python -B tests/run.py --id native-projects --id native-unit-lifetimes --id native-resource-flow --id native-lifetimes --id native-call-plans --id native-transfers --id native-worker --id native-reply-lifetime --id native-reply-layout --compiler $meo --cc $cc
python -B tests/language/nullable/optional_calls.py --compiler $meo --only allocations
& $meo debug --adapter-path
python -B tests/run.py --id debug-map-contract --id debug-locations --id debug-client-contract --id debug-dap --id debug-stepping --id debug-evaluate --id debug-view --id debug-ownership --id debug-exception --id debug-tasks --id debug-task-pages --compiler $meo --cc $cc
python -B tests/language/diagnostics/run_rejection_tests.py --compiler $meo --reference $baseline --scratch dist/phase41-rejections
python -B tests/compiler/analysis/frontend_diagnostics.py --candidate $meo --reference $baseline --save dist/phase41-diagnostics
python -B tests/infrastructure/check_architecture.py
python -B tests/check_inventory.py
python -B scripts/check_docs.py
git diff --check
```

Include newly registered groups, distribution checks for build changes,
example checks for handbook examples and relevant publication tests.
Run applicable macOS checks if a macOS-only path changes. Exclude stress,
live TCP and the 10.10 rerun unless explicitly requested.

### Completion record

- [ ] Record the O4 decision, changed symbols, removed duplicate checks,
  retained exceptions, regression IDs and before/after outcomes per row.
  Update [semantic analysis](../docs/internals/semantic-analysis.md),
  [debugging](../docs/tooling/debugging.md), the relevant language and
  interop pages, [roadmap](../docs/roadmap.md) and plan index.
- [ ] Record exact commands, host and tool versions, artifact identities,
  evidence locations, allocation results and measurements. Report passed,
  failed, skipped, unsupported and unrun tests separately. Keep adapter
  availability, source rejection, successful launch and inspection results
  separate for each host.
- [ ] Leave the phase open while a required design decision, host run,
  live debugger scenario, cleanup failure or unexplained diagnostic
  difference remains unresolved. Never downgrade a missing adapter to a
  successful debugger test.

## Implementation record

The implementation and verification evidence below supersede the original
work-order checklist. Coverage samples the listed contracts; it is not an
exhaustive enumeration of every nested expression or incomplete editor buffer.

### Baseline and approved scope

The starting tree included the uncommitted plan and index changes. The
source snapshot is `dist/phase41/baseline.zip`, SHA-256
`925513b219035de250558c6bb9bcb7d9a8283662f60bb38c2dd9e3b0b68525ab`.
The retained Windows Phase 40 installation is
`C:\Users\darte\AppData\Local\Temp\meo-p40-install-k7leyhks`;
its compiler SHA-256 is
`10431baa8211ac9c0f64d99b750311e36201f25f87f06016f982802d0c87b341`.
Linux uses `/home/dngo10/meo38.qz38cM/40install3`, compiler SHA-256
`760c6f112c66d705c3a8abc6da7ba325f91e6bea25c4bd79252831a5059652b6`.
Both use stdlib revision 70. Windows Clang/LLDB is 23.1.5; Linux Clang and the newly provisioned
LLDB DAP are 21.1.8. Candidate installations are separate.

The user explicitly approved Option A for capturing ordinary arguments.
The source inventory found three valid capturing argument uses, in
`nested_closures.meo` and `generic_reference_cleanup.meo`; these now
declare owners and pass handles. Seven capture-free argument literals,
five embedded-create uses and the intentional generic-owner rejection
remain in the reviewed `.meo` candidate inventory. No inline capturing
argument migration was needed in stdlib, packages, tools, examples or
applications. Scripted test sources were searched separately. The local
candidate inventory is `dist/phase41/inline-inventory.txt`.

### Decision owners and permanent evidence

| Work | Implementation | Evidence |
| --- | --- | --- |
| O1, O2 | `binding_ownership` classifies resolved declarations, excluding scoped native borrows. Discovery records the result capability of each use. `expression_ownership` joins switch and fallback results without evaluating them. `require_callable_store` rejects environment creation in handle storage. | `ownership_cases` in the shared expression catalogue, API and editor consumers, and real ownership projects |
| Return origins | Lifetime evaluation records a literal environment's frame origin independently of its callable target. Owned closure bindings retain the target. Local flow joins require every result path to prove a local origin. Unknown and mixed origins keep ordinary weak expiry. | Alias/switch return controls and the existing cast/forwarding lifetime projects |
| O3, O4 | Bound ordinary arguments use `require_argument_ownership` after discovery. The earlier named diagnostic remains an early guard; spelling is not the resolved ownership decision. Capture-free literals and dedicated native contracts keep their existing behavior. | Switch, nested, mixed, generic, method, constructor and callable cases |
| E1 | `require_embedded_callable_create` owns parent, field and operation shape. Discovery checks signature/captures. Lowering reuses the gate and stages replacement before commit. Direct embedded callable assignment is rejected. | Embedded-create cases, valid replacement, live self-replacement and failed-allocation preservation |
| N1, N2 | `require_native_constructor` owns buffer/view shape, backing eligibility and unsafe permission. Discovery checks integer inputs; lowering reuses the source gate and retains dynamic range, allocation and expiry checks. | Constructor cases and buffer/view lifetime suites |
| N3 | `require_native_array` checks numeric, struct and string-array storage and dimensions. Discovery rejects conflicting element borrows. Lowering uses the same storage gate; duplicated storage diagnostics were removed. | Invalid arrays in the shared API/editor catalogue and a real local `total` C provider |
| D1 | The permanent project harness supplies native inputs, saves published images and debug artifacts, checks actual DAP rejection without protocol output or a stale-image launch marker, then repairs the source and stops in the new program. | `debug-ownership-launches`, all original 62 plus 38 new cases |
| D2 | Existing map fields describe the strong closure environment and its captured snapshots. Copied callable values expose a weak `target` child for the environment or bound receiver. Source frames and capture locals reuse existing mappings. No runtime layout or public map format changed. | `debug-closures`, existing stepping, evaluation, ownership and task suites |

### Remaining lowering responsibilities

The [Phase 39 inventory](phase-39.md#late-check-inventory) remains the
classification for unaffected sites. The changed sites have these owners:

| Symbol or area | Facts and retained responsibility |
| --- | --- |
| `emit_c_lower_embedded_closure_create` | Shared semantic gate first; then actual weak-parent revalidation, staged capture copies, callback storage and child commit. |
| Native local construction in `emit_c_statement_bindings.c` | Shared constructor gate first; then evaluated sizes, backing addresses, runtime extent, cleanup marks and allocation. |
| `emit_c_lowering_native_arguments` | Shared static array storage gate first; retain concrete borrow staging, ABI conversion, provider/header identity, copyback and actual alias storage. Other native pointer and factory contracts remain at the boundaries inventoried in Phase 39. |
| `emit_c_prepare_closure` and `lower_environment` | Consume the analyzed callable signature/captures; construct layout, acquire/copy captures and arrange deterministic cleanup. Task/isolate ownership keeps its separate semantic gate. |
| `emit_c_debug_locals_sync` | Copy source metadata into the existing debug map; no target calls, promotion, persistent compiler cache or runtime representation change. |

No new compiler source unit or dependency policy exception was needed.
The public compiler API, ABI, generic checking policy, package lock and
single Windows guard remain unchanged.

### Verification evidence

The initial baseline quick run reached the newly added LSP case and
correctly exposed the old compiler's missing diagnostic. It is baseline
failure evidence, not a passing quick run. The expanded Windows baseline
accepted 37 of the 38 new cases; the alias/switch local-return case was
already rejected and remains a negative control.
These are input variants, not 37 independent defects. The existing 62
cases remain in every shared consumer; the four imported controls are a
separate project extension rather than additions to that catalogue.

The selected Windows x64 and Linux WSL groups passed sequentially. Earlier
failed runs and their first-failure logs remain under `dist/phase41`.

| Final selected evidence | Windows x64 | Linux WSL |
| --- | --- | --- |
| Distribution verification, stdlib revision 70 | Passed | Passed |
| Quick commands | 43 passed | 43 passed |
| Focused language, API, ownership and native groups | 21 passed across the initial and resumed selections | 21 passed |
| Live debugger and map groups | 13 passed across the initial and resumed selections | 13 passed |
| Shared API suite | 813 passed | 813 passed |
| Expression project and editor rejection/repair cases | 100 passed | 100 passed |
| Actual DAP source rejection, rollback and repair | 100 passed | 100 passed |
| Imported callable aliases and generic forwarding | 4 additional rejection controls and valid calls | 4 additional rejection controls and valid calls |
| Existing rejection diagnostics against Phase 40 | 772 matched | 772 matched |
| Frontend diagnostics and preserved output | 9 passed | 9 passed |
| Executable documentation examples | 49 stdout and 6 expected failures passed | 49 stdout and 6 expected failures passed |
| Documentation examples with declared prerequisites | 25 skipped | 25 skipped |

The focused selection includes all nine context/analysis probes, four
deterministic semantic dumps, final-value checks and native lifetime,
transfer, worker, reply and package checks. Native unit failure injection
covered 75 Windows and 96 Linux positions without staged-file leakage.
The new expression runtime sweep covered 47 allocation attempts, peaked
at 784 tracked bytes and finished at zero. Its compiler sweep covered 155
failures with zero live allocations. Existing optional-call lifetime
checks covered 176 runtime attempts and 174 compiler failures with zero
final bytes on both hosts. The three migrated and preserved callable
runtime fixtures passed on both hosts.
The inventory reconciled 208 commands, 2,475 assets and 132 reviewed
paths. Architecture checks, including forbidden-edge and stale-artifact
negative controls, passed without policy exceptions. Documentation
navigation, metadata and links passed for 123 handbook files; the existing
547-line C-export page remains a size-review notice.

The baseline live closure probe showed unknown/unavailable owner and
handle data even though capture locals inside the callback were mapped.
The correction maps the strong local to its existing environment storage
and maps a copied handle's target using the existing weak-field format.
The new live Windows closure session verified one environment shared by
two handles, captured versus outer values, Watch/hover agreement,
stale-reference rejection and expiry. The replacement session verified
embedded self-replacement, nested captures, a retained invocation frame,
bound-method expiry and failed replacement preserving the prior target.
Its allocator ledger checked unchanged allocation counts across stops
and zero outstanding allocations at exit. A separate runtime sweep
passed 62 single and persistent failure positions, peaking at 744 bytes
and finishing with zero tracked bytes.

The same live closure and replacement scenarios passed on Linux. The
new imported-module project uses the existing qualified generic callable
alias syntax, checks generic forwarding and return origin, preserves
published images after each rejection and runs the repaired program.

Exact commands are retained in `dist/phase41/windows-verify.ps1`, its
final-build continuation `windows-finish.ps1`, `windows-last.ps1`,
`windows-publish.ps1`, `linux-verify.sh`, `linux-finish.sh` and
`linux-final.sh` in that evidence directory. Results JSONs are in
`windows-final-quick2`, `windows-focused`, `windows-focused2`,
`windows-engine`, `windows-engine2`, `windows-engine3`, `linux-quick`,
`linux-focused` and `linux-engine`. Resumed selections retain earlier
failures rather than overwriting them; their union supplies the passed
group counts above. Linux failure evidence now uses persistent
`/home/dngo10/meo-phase41/tmp`: WSL's `/tmp` disappeared when its instance
stopped. The persistent Linux candidate is
`/home/dngo10/meo-phase41/install/meo`, SHA-256
`ba4c32d1b9b1f65989e1559ccdf118e43d85f6a4d70b74bd6c301a543724c75d`;
distribution set
`381ea5ae0bacdf4094ccc1f62e5107c3459fdd4dc0ba24337283be825d323564`.

No failed or unsupported groups remain in the selected candidate runs.
WSL ASan warned about incomplete `makecontext`/`swapcontext` support;
those tests passed. Stress, live TCP and the 10.10 rerun were excluded.
No macOS-specific path changed; macOS was not run. No VS Code extension
code changed; the DAP client-contract tests cover its existing request
shape. These results do not broaden the platform matrix.

The full Windows run exposed a classifier crash in the existing capability
probe, which deliberately supplies a lambda node without an attached
function. The native backtrace identified `expression_ownership`.
Classification now conservatively rejects that incomplete node instead
of reading a null function. Review also preserved legal embedded callback
clearing with `null` and the existing NativeBuffer constructor-mismatch
diagnostic. The rebuilt Windows compiler SHA-256 is
`2cfa4a76ef1cfef74c79172c6af8b9004b685dfa6eb8c6f462e6949b87531fc5`.
Its complete quick run passed all 43 commands, including 100 LSP edits
and repair. The remaining focused groups passed in `windows-focused2`.
The same source was rebuilt into the normal `dist/meo.exe` installation,
SHA-256
`4731329f1b4c9e8df4ed615ca3508c62a93c0a06e52c81ff0f27ac5a6906692d`,
distribution set
`d6da4677b47366de5793de9a07f0e305279d40551fa9869c6de38b1d7c447bc4`.
That installation passed the 100-case actual DAP rejection/repair matrix
and the four imported generic controls, followed by all 43 quick commands.
The additional installation receipt is `windows-published-quick/results.json`.
Windows GNU objdump also failed to open an absolute Unicode executable
path in the existing line-table harness. The harness now runs the ASCII
executable leaf from its Unicode directory and checks objdump's status.
Both the original source-location probe and the full matrix then passed.

### Known pre-existing parser follow-up

During fixture development, a strong closure declaration using an imported
non-generic callable alias failed at `()`, with `expected 'new', got '('`.
A separate real project reproduced identical complete diagnostics in the
frozen Windows Phase 40 and Phase 41 compilers, for both selective and
qualified imports. This is an existing parser defect, not an ownership
diagnostic or a corrected Phase 41 case. The permanent imported ownership
regression uses the existing working qualified generic alias form. The
minimal project, comparison script and results are retained as
`dist/phase41/import-form-hb1xp9q1`, `check-import-form.py` and
`import-form.json`. Fixing non-generic imported alias declaration parsing
remains roadmap work; this phase makes no claim that it is fixed.

### Repeated analysis and debugger measurements

The Linux O1 probe counts nonempty `discover` visits and runs five batches
of 150 check-only calls per input. The first sequential timing samples
read fixtures from `/mnt/c` and spent roughly 227–261 microseconds per
call. To investigate that variation, the same binaries read identical
inputs on native Linux storage, alternating baseline and candidate order.
Every batch finished with zero tracked bytes. Peak bytes and traversal
counts were identical in the two builds; no repeated discovery was added.

| Input | Phase 40 median µs | Phase 41 median µs | Peak bytes | Visits per check |
| --- | ---: | ---: | ---: | ---: |
| Forwarded cast and caller-owned child | 49.200 | 49.573 | 49,152 | 11 |
| Generic identity calls | 25.900 | 26.373 | 32,768 | 4 |
| Nullable loop | 29.480 | 29.627 | 32,768 | 16 |
| Nested closure | 32.293 | 33.380 | 49,152 | 8 |
| Native list borrow | 26.027 | 27.200 | 32,768 | 6 |

The small remaining increases accompany the added source-role and native
validation checks. These are regression samples, not whole-build speed
claims. Instrumentation, raw initial samples and paired samples are in
`measure.py`, `measure-before/results.json`, `measure-after/results.json`,
`measure-paired.py` and `measure-paired.json` under `dist/phase41`.

Three alternating paired debugger sessions used one adapter per host.
Windows retained 122 reads and 107,200 requested bytes in both versions;
median combined stack/inspection time was 134.229 ms before and
133.528 ms after. Linux retained 86 reads and 73,792 requested bytes;
combined medians were 128.829 and 131.212 ms. Both versions preserved
release order 21, 144 target allocator events and zero final outstanding
allocations. The closure-specific stops separately assert that inspection
does not allocate in the target. Read counts are the useful stable
comparison; these timings do not establish a speed improvement.
