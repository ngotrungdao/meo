# Phase 47 — Channel delivery proofs and argument ownership

**Development implementation.** Guarded traversal remains valid. The compiler
now rejects unchecked receive payloads, generic receive wrappers and implicit
weak arguments to Set algebra. The changes preserve the runtime layout,
public compiler API and debugger protocol. See [verification](#development-verification).

## Compatibility boundary

The examples use an owned `List<embed Set<int64>>` named `sets` and an owned `Set<int64>` named `a`.

| Expression | Required outcome |
| --- | --- |
| `sets[0]?.count()` | Accept. The result is `int64?`. An empty live set gives zero. |
| `sets[0]?.add(42)` | Accept guarded mutation of a live receiver. |
| `sets[0].count()` | Reject unguarded traversal. |
| `int64 n = sets[0]?.count();` | Reject loss of nullability. |
| `a.union(&sets[0], &a)` | Accept explicit weak arguments, including the aliased destination. |
| `a.union(sets[0], &a)` | Reject the implicit conversion at the source argument. |
| `a.union(&a, sets[0])` | Reject the implicit conversion at the destination argument. |

Guarding a receiver does not pass it as an argument. Preserve checked indexing,
expiry, short circuiting and evaluation order. A guarded call cannot turn an
out-of-range index into a successful lookup. Already weak values need no new
`&`. Reject double projection. Keep Phase 46 nested field and primitive rules.

## Test contract before implementation

Freeze the [audit](language-audit-after-46.md) and its
[observations](language-audit-after-46.json). Add a real project runner for the
[Phase 47 expectations](phase-47-cases.json). Validate the baseline fingerprint,
unique IDs, original exits and disjoint groups before applying expectations.
Create fresh projects with `meo create cli audit`, replace the generated source,
and compare check exits for every case. Never learn expectations from the
candidate compiler.

| Baseline group | Accepted to rejected |
| --- | ---: |
| Payload reads without delivery proof | 6 |
| Generic use of the receive wrapper | 9 |
| Indexed Set arguments | 4 |

Of 127 cases, 108 retain their verdict. Expect 31 accepted and 96 rejected.
Three existing generic rejections should point to the earlier illegal use.
Review any other diagnostic change. Additional projects and their edited
variants are outside these counts. Build and run the guarded Set example for
output `1`, then test each rejected edit independently against the good source.
Keep this passing through every implementation step.

## Rule owners and implementation order

Paths below are relative to `compiler/src` unless otherwise stated. Record each
decision once in [the owner registry](../compiler/rules/owners.json), with
callers and tests listed separately. Use named entries outside the historical
D01–D62 set where needed. Review D20.1 and D20.2 for repeated checks.
Separate recognition of type syntax from validation of a binding. Consolidate
any identical decision. Extend `tests/infrastructure/check_rule_owners.py`
with negative fixtures for a disconnected caller and a duplicate decision.
Require behavioral parity as well as structural checks.

### 1. Prove delivery before reading a payload

**Owner** — `sema/sema_flow.c::receive_member_available` decides payload access.
Both `require_received` and cursor completion query it.
Its flow analysis establishes facts by binding identity and the resolved
ChannelStatus.Received member. Use the synthetic type's `receive_payload`
metadata to distinguish ordinary fields with the same spelling.

- In `sema/sema_specialization.c`, replace the variable-only precondition with
  a call after field resolution for every receiver. Pass the resolved member,
  type and binding facts. An unproven temporary has no eligible binding.
  Cover calls, joins, indexing, optional chains and specialized bodies.
- Allow `rx.tryReceive().status`. Reject `rx.tryReceive().value` and
  `rx.receive().value` even inside atomic blocks or switch expressions.
  Diagnose the payload member. A second receive is a different operation.
- Require proof for the exact immutable local on every reaching path. Exercise
  equality in both orders, inverted early exits, switches, short circuiting,
  shadowing, joins and loop back edges. Preserve same-type immutable local
  copies as a compatibility choice. Check the copy's own status before use.
- Keep `lowering/emit_c_methods.c` responsible for executing the receive once,
  initializing storage and cleaning it up. No proof inference in generated C.
  Test delivered zero, false, empty string, nullable null and records against
  Empty, Closed and Expired where supported. Never expose placeholder bytes.

### 2. Close generic escapes before specialization

**Owner** — `sema/sema_capabilities.c::validate_generic_value_storage` owns
generic eligibility. Detect the synthetic receive wrapper before early returns
for unordered or deferred types. Recheck unresolved arguments when concrete.
Use one resolved type classifier shared with flow and binding validation.

- Route explicit and deferred validation in `frontend/parser_generic_validation.c`,
  inference in `sema/sema_inference.c` and specialization through that gate
  before reuse or publication of a specialization. Cover imported definitions,
  cold and warm caches, nested substitutions and inferred returns.
- Reject passing the wrapper as T, including identity functions, mutable
  parameter copies that forge Received, containers, indexed copies and
  channels of wrappers. Point to the offending type or inference site.
  Preserve valid generic payloads, endpoints and ordinary record types.
- Keep syntax in the parser. Resolve legitimate wrapper locals as immutable
  and route assignment, receiver mutation and native copyback through
  `sema/sema_validation.c::reject_final`. Capture, task result and snapshot
  checks retain their own context restrictions and reuse type classification.
  Test explicit locals, copies, aliases and capture attempts.

### 3. Apply ordinary ownership rules to Set operands

**Owners** — `sema/sema_capabilities.c::read_ownership` determines storage
role using projection metadata. `require_argument_ownership` visits resolved operands and delegates to
`require_argument_role`, which decides whether
that role satisfies a parameter. `sema/sema_destinations.c::require_projection`
validates creating a projection. These decisions have different inputs.

- In `sema/sema_collection_calls.c::discover_set_arguments`, discover each
  operand once and call the ordinary resolved argument checker for both
  source and destination. Keep Set element compatibility and destination
  shape checks there. Remove independent ownership guesses from early
  `sema/sema_arguments.c::require_explicit_reference` checks. Avoid a new
  index-specific rule or scanning for an ampersand.
- Exercise union, intersection and difference with list and map slots in
  both positions, generic substitutions, nested fields, switch and coalescing
  arms. Compare ordinary weak parameters with built-ins. Preserve valid
  already weak elements, getters, guarded indexing and Set<embed T> operations
  producing Set<weak T> destinations. Check aliasing, expired and null
  destinations, temporary cleanup and single evaluation of key expressions.

### 4. Align reference material and diagnostics

- `frontend/parser_expressions.c::parse_expression` owns prefix precedence.
  Document prefix `&` alongside await and transfer in
  [operators](../docs/language/operators.md) and cross-link
  [symbols](../docs/language/symbols.md). Retain binary bitwise AND.
- `sema/sema_validation.c::require_await_target` owns await eligibility and
  its diagnostic. Name both Task<T> and Isolate<T>. Reuse the decision in
  discovery and emission. Test typed and void results, expiry and cancellation.
- Keep the existing async, channel, atomic and unsafe restrictions. Exercise
  indirect calls through generic helpers, callbacks, constructors, indexers,
  finally and static initialization. Verify blocking versus try operations,
  capture restrictions and independent unsafe boundaries in nested work.
  An atomic_safe annotation cannot authorize unsafe access or vice versa.

## Tooling acceptance for each step

| Consumer | Evidence required |
| --- | --- |
| CLI and compiler analysis | Use the same semantic decisions through `core/analysis.c` and project compilation. Compare first error, path and source range across check, build, run and debug build. Failed builds preserve the previous artifact and never launch it. |
| LSP | Open, edit without saving, repair and reopen each rule's fixture. Compare UTF-16 ranges including non-ASCII text. Verify nullable count hover, guarded completion, definition and rename. Use compiler facts for payload availability. Invalidate stale diagnostics and specializations. |
| Debugger | Reject invalid launches before execution. Stop on live, empty, closed and expired cases. Verify locals, watches and task views, including delivered zero versus absent payload. Inspect the stored count without calling a method. |
| VS Code | In `tests/vscode/extension_host_test.js` and the installed VSIX, exercise diagnostics, fixes, hover, completion, breakpoints and launch for Meo and Meow projects. Consume LSP and DAP results without extension-side policy. |

Source legality and stopped data visibility are separate. Have
`codegen/c/emit_c_debug.c` describe payload validity from compiler metadata.
Use one shared stopped-value reader for `driver/debug/debug_evaluate.c`,
`debug_view.c` and task snapshots. Require an actual Received status before
showing a payload. Report unavailable on missing metadata or stale stops.
Never parse source to reconstruct branch proofs, execute a receive or invoke
`sets[0]?.count()` in a watch. Invalidate handles on resume. Review any need
for a public metadata change before proceeding.

## Migration and release gates

1. Inventory stdlib, Meow, packages, examples, tests and editor fixtures.
   Bind each receive once and handle non-delivery explicitly. Pass a proven
   payload to generic code. Add projections only for resolved strong or embedded
   operands. Avoid blanket rewrites of guarded access or invented defaults.
2. Extend channel receive, completion type and ownership project suites.
   Replay the matrix and build all fixtures, including debug builds. Run
   deterministic positives and assert rejection before launch for negatives.
   Check zero tracked allocations on success, rejection and failure injection.
3. Run the lightweight tier, final-value tests, owner and architecture checks,
   documentation and example checks, then affected concurrency, ownership,
   generic, LSP, debugger, Meow and VS Code suites. Regenerate stdlib artifacts
   and verify installed packages if touched. Follow the
   [verification guide](../docs/internals/verification.md).
4. Qualify Windows x64 then Linux x64 through WSL sequentially. Report macOS
   arm64 separately. Refresh development pins only from qualified matching
   inputs using existing rollback and cleanup rules. Keep installed Meow on
   bundled Meo. Exclude stress, live TCP and 10.10 unless requested.
5. Publish case counts, diagnostics, tool results, skips and unsupported hosts.
   Update the handbook, status and roadmap only for verified behavior.

## Development verification

The [project runner](../tests/language/ownership/receive_ownership.py) passed
on Windows x64, Linux x64 through WSL and experimental macOS arm64. Each
reported 31 accepted and 96 rejected checks with all 19 expected corrections.
The guarded Set project printed `1`. Its unguarded and non-nullable edits
failed in check, release build and debug build. The runner also checks
independent local proofs and both operands of all three Set operations
on list and map slots.

- Windows and WSL passed all 48 quick commands and the 61-case factoring
  suite with debug launches, LSP checks and rollback. Windows resumed at
  the pin freshness check after the three-host refresh. WSL used its
  candidate pin. Both hosts also passed final-value and architecture checks.
- All three hosts passed the receive suite, including 99 runtime allocation
  attempts with zero final tracked bytes and 164 compiler allocation failures.
  Linux ASan warns about incomplete support for context switching.
- Compiler-backed LSP completion excluded unchecked payloads and included
  them inside a proven branch. Debugger tests read a delivered nested value
  and rejected empty and closed watches. Parked task inspection distinguished
  a delivered zero from an empty result.
- All three hosts passed pinned Meow rebuilds, package-tool builds and Meow
  original-source LSP and DAP sessions. The [shared pin](../meow/bootstrap/compiler-pin.json)
  records one source fingerprint and host-specific binary hashes.
- Installed VSIX qualification ran on Windows, including Meo and Meow,
  unsaved diagnostics, repair, navigation, Test Explorer, breakpoints,
  watches and termination. Linux and macOS editor hosts were skipped.
  No stress, live TCP, 10.10, device or release qualification is claimed.
