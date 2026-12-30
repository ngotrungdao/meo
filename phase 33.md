# Phase 33 — Nullable semantics and presence analysis

> **Status:** completed · **Authority:** approved work order · **Owner:** language and compiler

## Goal

Make the editor, `meo check`, release and debug agree on whether a nullable
expression is legal. Give the user an error at the first invalid use and
explain which value may be absent. Keep the existing ownership prefixes,
weak expiry, checked arithmetic, cleanup, native ABI, public compiler API
and standard library revision 70. No new syntax is proposed.

Follow the [V1 rule hierarchy](docs/language/specification.md#which-rule-governs).
Build on [Phase 32](phase%2032.md) and track delivery in the
[roadmap](docs/roadmap.md#phase-33--nullable-semantics-and-presence-analysis).
All three changes in the decision table were approved for Phase 33.

## Evidence and priorities

The review ran 66 targeted CLI programs on Windows x64 and then WSL Linux
x64. Both hosts agreed on acceptance and output. The selection was designed
to exercise boundaries and does not measure the error rate in applications.

| Pre-change result | Cases | Required follow-up |
| --- | ---: | --- |
| Check accepts, both builds reject | 21 | Reject during semantic analysis with the same first diagnostic across commands |
| All three accept | 24 | Preserve release and debug output |
| All three reject | 21 | Separate valid rejections from conservative rules and constant evaluation limits |

No accepted probe produced an unexpected runtime result. That observation
does not establish memory safety. Test cleanup separately in 33.8.

The work items below retain the original problem descriptions and
acceptance criteria. See the [verification results](#verification-results)
for the final outcomes and the [syntax guide](docs/language/syntax.md#nullability)
for the current rules.

## Approved decisions

| Topic | Pre-change behavior | Approved behavior and affected cases |
| --- | --- | --- |
| Ordinary assignment | Assignment clears an existing presence proof. A fresh guard is required after `v_x = 4`. | For a stable local or parameter, establish presence on successful initialization or assignment of a proven present value. Preserve nullable storage. Case 18 must print 4. Cases 79 and 83 cover generic calls. |
| Switch fallback | The flow analysis excludes switch expressions from proof after `??=`. | Join all reachable, normally completing arms. Case 43 must print 1. Case 44 must still reject. A throwing arm supplies no value. |
| Module final equality | A present nullable integer can compare with zero, while the absent form rejects. Reversing operands changes the diagnostic. | Support presence-aware `==` and `!=` for already comparable constant payloads and typed null comparisons. Cases 33, 53, 54 and 55 must print false, true, false and false respectively. Keep arbitrary calls excluded. |

Map lookup and weak ownership retain their existing contracts. The
[fixture set](tests/fixtures/phase33.json) records the original check,
release and debug exit codes as three digits in that order. The
[runner](tests/harness/phase33.py) keeps baseline mode separate from the
approved expectations.

## 33.1 Reproduce and preserve the baseline

- [x] Add `tests/fixtures/phase33.json` and `tests/harness/phase33.py` using
  the [Phase 32 runner](tests/harness/phase32.py) as a model. Use the
  [case catalogue](#case-catalogue) as the stable numbering. The second
  Windows batch starts at 41. Store source, baseline, expected result,
  diagnostic location and decision dependency separately.
- [x] Create real projects with `meo create cli sample`. Establish good
  release and debug images, replace the source, then run `meo check`,
  `meo build` and `meo build --debug`. For successes compare `meo run`
  with the debug executable, including output and exit status.
- [x] Keep case 14 as an arity control. The original `count()` call fails
  for missing arguments. Cases 41–42 use `byteLength()` to isolate
  receiver presence. Pair each new rejection with a valid neighboring case.

**Acceptance.** Reproduce the 24/21/21 split above by outcome, on both
hosts, before updating the expected results. Account for every case once.

## 33.2 Share expression typing and presence facts

The [discovery pass](compiler/src/sema/sema_specialization.c) skips a
literal null and restricts destination checks to selected expression kinds.
[Expression typing](compiler/src/sema/sema_expressions.c) also provides
inference hints that can omit nullable storage. [Lowering](compiler/src/lowering/emit_c_expressions.c)
performs checks that a semantic-only command never reaches.

- [x] Trace the declared storage type, contextual target, actual result
  type and current proof separately. A known-present `int64?` still has
  nullable storage. A later assignment of null remains legal.
- [x] Resolve contextual literals and concrete generic substitutions before
  validating consumption. Use the existing [value checks](compiler/src/sema/sema_validation.c).
  Preserve numeric widths, signed minimums, enum identity and callable
  signatures. Keep an unresolved type distinct from a nullable result.
- [x] Resolve null using the destination or the other operand. Distinguish
  optional value absence, a weak reference without a live target and a
  permitted native null pointer. Preserve the existing rules for each.
  Do not infer a generic payload from an untyped null alone.
- [x] Keep analysis state in the current compilation and specialization.
  Recompute flow-sensitive facts at joins and loop back edges. Never cache
  a presence proof across writes or editor requests. Lowering consumes the
  semantic outcome and retains internal consistency checks.

**Acceptance.** The same semantic path can diagnose each covered expression
without emitting C or launching Clang. No ownership or storage conversion
is introduced by a proof.

## 33.3 Validate destinations and null literals

**Disagreements 01–03, 26, 59 and 61.** For example, the following three
uses currently pass checking and fail during a build.

```meo
int64 get() { return null; }
void show(int64 v_x) {}
void main() {
    int64 v_x = null;
    show(null);
}
```

- [x] Test each use independently. Validate declarations, later stores,
  field initializers, returns, positional and named arguments, callbacks,
  specialized functions and every switch arm against its destination.
- [x] Reject null for non-nullable values and a weak object as the source
  of a nullable scalar. Preserve legal clearing of nullable slots and weak
  handles. Keep owner construction, embedded replacement, native pointers,
  final bindings and native copyback subject to their existing rules.
- [x] For a null literal targeting `int64`, report the literal and the
  expected type, for example `cannot assign null to int64`. Reserve weak
  reference diagnostics for actual reference expressions.

**Acceptance.** All six cases reject at the offending expression. Case 27
continues to accept a null arm in a nullable destination. Test a valid
weak clear and nullable scalar clear with the same source spelling.

## 33.4 Check operators, conditions and fallbacks

**Disagreements 04–13, 41, 60 and 62.** Reconcile [operator lowering](compiler/src/lowering/emit_c_operators.c)
with semantic typing before checking any enclosing assignment or call.

| Expression | Required rule |
| --- | --- |
| `T? ?? T` | A guaranteed present fallback produces `T` |
| `T? ?? T?` or `T? ?? null` | Absence can survive unless a path proves presence |
| `T? ?? throw` | Only the present path continues, with payload `T` |
| `T ?? fallback` | Reject a left operand with no nullable storage or optional result |
| `T? == null`, `null != T?` | Compare presence. Preserve guard refinement in both orders |
| Ordering, arithmetic, unary operators, Boolean conditions and string methods | Require appropriate present operands |

- [x] Cover local, field, static, call, index, switch and nested operands.
  Preserve `v_x ?? 9` inside a guard on declared nullable storage (35).
  Apply the same left-operand rule to [throwing fallbacks](docs/language/syntax.md#throwing-on-absence).
- [x] Validate the fallback even when it is skipped at runtime. Evaluate
  the left operand once and the fallback only on absence. Test evaluation
  counts, precedence, short-circuiting, throwing calls and cleanup.
- [x] Match equality by presence before payload. Distinguish absence from
  zero, false and the empty string. Keep weak liveness checks independent.

**Acceptance.** All 13 cases reject during checking. Guarded string access,
nullable equality and nested fallback cases 35, 42, 46–47, 57 and 63–64
retain their outputs.

## 33.5 Preserve optional results across collections and calls

**Disagreements 24 and 65.** A missing map key and a nullable list element
can both feed a non-nullable destination without a check-time error.

- [x] Propagate the exact result of indexing, conversion, optional dispatch,
  generic calls, callable invocation and `await` through enclosing expressions.
  Cover imported aliases and specializations. Keep `tryTo` results nullable.
- [x] Preserve the [collection rules](docs/language/syntax.md). An ordinary
  list access checks bounds and preserves the element type. A missing map
  key yields absence. For nullable map values use `containsKey` to distinguish
  missing from stored null. Test a present zero and a null key separately.
- [x] Preserve a single nullable layer when a weak call returns an optional
  value. Test live, absent and expired receivers, skipped arguments and
  expiry during argument evaluation. A weak result retains weak semantics.

**Acceptance.** Cases 24 and 65 reject consistently. Case 25 prints true
then 7. Cases 50 and 51 distinguish a present zero from absence. All 21
original disagreements are closed before optional policy changes.

## 33.6 Reconcile flow analysis and assignment

- [x] Compare the [conditional assignment rule](docs/language/syntax.md#conditional-assignment)
  and [control-flow contract](docs/language/control-flow.md) with
  [flow analysis](compiler/src/sema/sema_flow.c), [exit paths](compiler/src/sema/sema_paths.c)
  and [assignment lowering](compiler/src/lowering/emit_c_assignment.c).
  Use one transfer rule for discovery, loop convergence and lowering.
- [x] Apply approved promotion rules only to stable locals and parameters.
  On assignment evaluate the source with the old facts, then update the
  destination only on successful commit. Clear stale proofs on possible
  absence. Keep fields, static properties, indexed reads and weak targets
  outside stable-local promotion.
- [x] Join only facts true on every continuing path. Cover early returns,
  short-circuit guards, nullable Boolean and enum switches, labeled loops,
  catches, finalizers and suspension. Test one arm assigning null, one
  arm throwing, and an unmatched null path. Preserve final-field checks.
- [x] Keep `??=` lazy. Revalidate receiver identity and slot absence after
  evaluating the fallback. Discard staged storage if another write wins
  or the receiver expires. Compare [promotion](tests/fixtures/nullable_promotion.meo)
  and [revalidation](tests/fixtures/nullable_revalidate.meo) with the new cases.

**Acceptance.** Record decisions for 18 and 43. Cases 17, 20–22, 36,
44–45, 48 and 52 stay rejected. Case 39 prints 5 across suspension and
58 prints `first` after the competing write. No proof extends a lifetime.

## 33.7 Align module and local finals

Compare the [constant evaluator](compiler/src/sema/sema_finals.c) and
[final rules](docs/language/syntax.md#final-values) with runtime equality.
The following expression currently works inside a function and rejects
at module scope. Changing null to zero makes the module form succeed.

```meo
final int64? v_a = null;
final bool v_b = v_a == 0;
```

- [x] Preserve the declared nullable type separately from presence and
  payload in folded values. Never use a zero payload to encode absence.
  Apply the approved operation set consistently in both operand orders.
- [x] Compare folded and runtime outputs for null, zero, false, enum
  members and aliases. Test string and managed values only within their
  supported constant subset. Include mismatched enum types, imported
  finals, cycles, invalid conversions and short-circuited expressions.
- [x] Preserve single assignment, static lazy initialization, visibility
  and compile-time evaluation. Never silently defer a module final to runtime.

**Acceptance.** Resolve 33, 53–55 against the decision table. Preserve
30–32, 56–57 and 66. Run the dedicated [final suite](tests/harness/final_tests.py).

## 33.8 Verify diagnostics, rollback and cleanup

- [x] Compare the first source path, line, span where available and
  diagnostic across project and single-file checking, both build profiles
  and applicable raw compiler paths. Extend [editor recovery](tests/harness/lsp_protocol_tests.py)
  with repeated invalid edits, repairs and changed generic arguments.
- [x] Use the [rollback helper](tests/harness/phase30_rollback.py) to check
  both published images after each rejection. Verify prior output, repair
  the source and build again. Include a module import and a reused compiler
  context. Keep the first real error visible.
- [x] Extend [allocation probes](tests/harness/phase29.py) to nullable
  strings, managed copies, replacement and discarded fallbacks. Exercise
  success, rejection, throws, cancellation, single and persistent allocation
  denial and retry. Assert zero live tracked bytes and balanced native
  releases separately. Retain Phase 31 worker and channel coverage.

**Acceptance.** No stale editor proof, lost executable, duplicate fallback
evaluation, skipped cleanup or unexplained profile difference.

## 33.9 Documentation and sign-off

- [x] Reconcile [syntax](docs/language/syntax.md), [type capabilities](docs/language/type-capabilities.md),
  [control flow](docs/language/control-flow.md) and the [functions guide](docs/language/functions-and-closures.md).
  Show how to guard a local, copy a field before testing, use `??` or
  `?? throw`, and distinguish a missing key from a stored null.
- [x] Register the full offline suite and a small quick subset in the
  [inventory](tests/test_inventory.json) and [verification guide](docs/guides/verification.md).
  Include a null destination, nullable operator, map lookup, guard, final
  comparison and suspended replacement in the subset.
- [x] Follow the [installation guide](docs/guides/installation.md).
  Start with the quick tier and repeat it on the final build. Serialize
  compilation, keep the Windows package guard and stop on an alarm.
  Run Windows x64 first and then a fresh WSL Linux x64 build of the same
  sources with the matching installed compiler, Clang and bundled tools.

The runner is `phase33.py`. Use these Windows commands and the
corresponding Linux paths on WSL.

```sh
python -B tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/harness/phase33.py --compiler dist/meo.exe
python -B tests/harness/final_tests.py --compiler dist/meo.exe
python -B tests/harness/phase32.py --compiler dist/meo.exe
python -B tests/harness/phase30_12.py --compiler dist/meo.exe
python -B tests/harness/phase31.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
python -B scripts/check_docs.py
```

**Completion criteria.** Resolve all decisions, account for all 66 cases
and added controls, and record exact host outcomes. Require agreement on
all 21 original discrepancies, matching output in both profiles, rollback
and zero tracked storage. Report passes, failures, skips and unsupported
checks separately. Document Linux ASan limits for `makecontext` and
`swapcontext`. Exclude stress, live TCP and the 10.10 rerun unless
explicitly requested. Update the roadmap only after verification.

## Verification results

The baseline runner reproduced the original results on Windows x64 and WSL
Linux x64. The final Windows build ran first, followed by a fresh WSL
build from the same sources with the local Clang and LLD toolchain.
Both used standard library revision 70. The public compiler API, native ABI
and ownership conventions are unchanged.

| Final verification | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Quick tier and repeated editor updates | Pass | Pass |
| Dedicated final-value tests | Pass | Pass |
| Phase 33 projects and imported package | 92 passed | 92 passed |
| Phase 32 projects | 88 passed | 88 passed |
| Phase 30 offline groups including installed packages | 15 passed | 15 passed |
| Phase 31 offline groups | 6 passed | 6 passed |
| Focused runtime fixtures and prebuilt native analysis | Pass | Pass |
| Architecture and documentation | Pass | Pass |

Of the original 66 cases, 30 now run and 36 reject. The six new successes
are 18, 33, 43, 53, 54 and 55. The original 24 successes retained their
outputs. All 21 check/build disagreements now reject during checking.
The 26 additional controls bring the total to 51 accepted and 41 rejected.
The runner checks both published images, repair, first diagnostics and
selected single-file paths. No release/debug difference was observed.

The runtime probes for revalidation, managed string copying and throwing
fallbacks recorded 15, 25 and 11 allocation attempts respectively.
Single and persistent denial with retry finished at zero tracked bytes.
Compiler arena cleanup passed after diagnostics and 150 injected failures
on each host. The companion suites exercised native releases, cancellation
and channel retirement.

### Regression notes

- The former unwrap, numeric constraint and conversion rejection cases
  now start with null. Their original present initializers are legal.
  See cases 67, 83 and 84. Case 90 clears a local copy of an immutable
  capture and verifies that the nested closure retains its own snapshot.
- A promoted slot retains its null pattern and fallback operations.
  Cases 85 and 89 cover a known live receiver and a nullable switch.
  Cases 91 and 92 cover absence when awaiting a weak task.
- The Windows review also checked C emission for 288 selected fixtures.
  Both hosts ran the task, promotion, revalidation, capture, nested closure,
  nullable switch and nullable fault runtime fixtures with allocation probes.
- **Failures** No failures remain in the scheduled verification groups.
- **Skipped** Stress, live TCP, the 10.10 rerun and macOS were outside
  this two-host work order.
- **Warnings and limits** Linux ASan reports partial support for
  `makecontext` and `swapcontext`. Clang warned about extra parentheses
  around equality comparisons in generated switch code. The affected
  fixtures passed on both hosts.

## Case catalogue

These are pre-change observations. The entries identify each original probe by
behavior and expected output or rejection. They are a reconstruction guide
for the planned fixtures. Use a CLI project with `module sample;` and
`import std.console { print };`. Each row groups related case numbers.

| Check accepted and builds rejected | Operation |
| --- | --- |
| 01, 02, 03 | Assign, return or pass literal null as `int64` |
| 04, 05, 06, 07 | Compare a plain integer with null, coalesce a plain local or function result, use `3 ?? throw Stop()` |
| 08 | Assign the result of coalescing two nullable integers to a plain integer |
| 09, 10, 11, 12, 13 | Nullable addition, ordering, Boolean condition, unary minus and logical negation |
| 24, 26 | Missing map entry and null switch arm used as a plain integer |
| 41 | Call `byteLength()` on an unguarded nullable string |
| 59, 60 | Assign a weak object to `int64?`, consume `v_a ?? null` as a plain integer |
| 61, 62, 65 | Clear a plain field, coalesce a plain field, read a nullable list element into a plain integer |

| All commands rejected | Operation |
| --- | --- |
| 14, 17, 18 | Wrong string method arity, clear after guard, assign 4 then consume without a guard |
| 20, 21, 22 | Nullable fallback, repeated field read and weak field access consumed without proof |
| 28, 29 | Nullable enum statement and Boolean expression missing null coverage |
| 32, 33 | Absent module final assigned to a plain value or compared with zero |
| 36, 37, 38 | Weak fallback, `tryToUInt8()` result and nullable argument to `id<int64>` |
| 43, 44, 45 | Consume after `??=` with all-present switch, switch with null arm or literal null |
| 48, 52 | Missing map fallback and constructor final skipped on null Boolean subject |
| 53, 54, 55 | Compare absent or present nullable Boolean module final with null, compare zero with absent integer in reverse order |

| All commands accepted | Observed output in case order |
| --- | --- |
| 15, 16, 19 | Default absence prints true then 7. Guard and non-null fill each print 4. |
| 23, 25, 27 | Missing weak receiver prints 7. Stored null map entry prints true then 7. Nullable switch prints 9. |
| 30, 31, 34 | Absent final prints true then 7. Present zero prints false then 0. Copied null prints true then false. |
| 35, 39, 40 | Guarded fallback prints 4. Guard across await prints 5. Null Boolean arm prints 3. |
| 42, 46, 47, 49 | Guarded string length, short-circuit guard, zero fallback and guarded fill print 2, 2, 0 and 4. |
| 50, 51 | Live weak field prints 9 then 0. Nullable weak method result prints 9. |
| 56, 57, 58 | Present module zero compares true. Local equality prints false, false, true. Competing write prints `first`. |
| 63, 64, 66 | Nested fallback prints 7. Null string comparisons print false then true. Local final equality prints false. |
