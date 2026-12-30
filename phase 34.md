# Phase 34 — Generics, static members and collections

> **Status:** completed · **Authority:** approved work order · **Owner:** language and compiler

## Goal

Make the editor, `meo check`, release and debug builds agree on collection
operations, including those reached through explicit type arguments, generic
bodies, embedded fields and static properties. Report the first invalid
argument at its source location before lowering. Keep runtime checks for
facts that depend on execution, including bounds, weak expiry and allocation.

Follow the [V1 rule hierarchy](docs/language/specification.md#which-rule-governs),
[working guide](AGENTS.md) and [Phase 33](phase%2033.md) presence rules.
Track progress in the [roadmap](docs/roadmap.md#phase-34--generics-static-members-and-collections).
Preserve ownership prefixes, collection representations, isolate-local
statics, ABI, public compiler API and standard library revision. No new syntax.

## Review baseline

The review exercised 113 source variants in temporary CLI projects on Windows
x64 and then WSL Linux x64. Both hosts agreed on all results. Release and
debug agreed on acceptance, output and exit status. These targeted probes
measure specific boundaries, not the frequency of errors in applications.

| Before implementation | Cases | Required result |
| --- | ---: | --- |
| Check accepts, both builds reject | 35 | All three reject during analysis for the intended reason |
| All three reject | 36 | Preserve the reason and verify the first source span |
| All three accept, execution succeeds | 38 | Preserve all 38 outputs |
| All three accept, execution rejects a null weak insertion | 4 | Follow decision A and retain dynamic liveness tests |

The existing [generic matrix](tests/harness/generic_matrix.py) passed on
each host with 622 accepted and 1,273 rejected substitutions. It covers
constraints at declaration sites. It does not establish argument compatibility
inside every specialized operation. The table captures the pre-change review. See the verification section for delivery evidence.

### Approved decisions

| Decision | Pre-change behavior | Approved outcome |
| --- | --- | --- |
| A. Literal null in weak storage | Indexed weak replacement and list `replaceAt` reject literal null during compilation. Several insertion methods fail at runtime. | Reject a literal null in every weak storage position, including weak map keys. Keep dynamic liveness checks and null searches. |
| B. Checking generic declarations | A body is checked for each used type tuple. | Keep this rule. Defer unused-body checking until the constraint guarantees and package compatibility can be reviewed separately. |

Decision A applies to collection storage, including weak keys on indexed
writes. A weak variable that is null or expires still requires a runtime
check. No change to ordinary weak assignments was approved. Decision B
keeps cases 45, 83 and 94 valid and cases 46 and 84 invalid. A declaration
such as `T add<T : value>(T v_a, T v_b)` may only work for some tuples.
Reviewing all declarations would require parsing bodies the current
compiler defers, plus a separate compatibility review for users of
specialization. No public bounds have been tightened.

### Implementation record

[Destination analysis](compiler/src/sema/sema_specialization.c#L190) checks
the resolved storage type with its operand role. [Collection calls](compiler/src/sema/sema_specialization.c#L868)
use the resolved operation to distinguish storage from lookup. An indexed
write can store a weak key, while an embedded key identifies an existing
entry. Only insertion constructs an embedded key. During review eight
existing fixtures caught the initial mistake of requiring construction for
an embedded-key update. Case 163 protects that distinction in a real project.

The compatibility review identified two generic printing functions in
[console](stdlib/console/src/console/api.meo) and nine generic helpers and
operations in [order](stdlib/order/src/order/values.meo). These depend on
contextual nullable values, formatting, comparator calls and list element
substitution. The [catalog example](examples/97_generic_catalog/catalog/src/catalog/main.meo)
uses hashable keys and the [stack and queue example](examples/99_stack_queue/main.meo)
uses a dependent iterable constraint. A source scan found no comparable
explicitly constrained declarations in the tracked `packages` tree. This
is a source inventory, not proof of compatibility with a hypothetical
declaration checker. That analysis remains deferred under decision B.

The architecture policy moves the diagnostic-report dependency from
`discover_value` to `discover_destination`. The other reviewed access lets
`builtin_arguments` check calls with no arguments during the build’s effect
pass. Without it a missing set operand could escape the shared checks.

## 34.1 Capture the regression suite first

- [x] Add `tests/harness/phase34.py` following [phase33.py](tests/harness/phase33.py).
  Register it in [the inventory](tests/test_inventory.json). Use stable case
  IDs from the catalogue below. Keep new probes separately numbered from 114.
- [x] Use `meo create cli` in a temporary directory. For each case write a
  complete module, run `meo check`, `meo build` and `meo build --debug`
  from the project root. Exercise valid programs through `meo run` and both
  produced binaries. Assert exit code, output, working directory where relevant
  and absence of unexpected stderr. Never run a stale binary as a passing case.
- [x] Give each negative case one intended failure. Assert file, line, token
  span and diagnostic reason independently of the other commands. Pair with a
  positive control differing in one operand. Keep expected results independent
  of the compiler. Record the initial mismatches before changing analysis.
- [x] Reduce the motivating example to two separate callers of this class.

```meo
class Store<T : value> {
    static List<T> s_items = new List<T>();

    static void put(T v_item) {
        Store<T>.s_items.add(v_item);
    }
}
```

| Caller | Before | After |
| --- | --- | --- |
| `Store<int64>.put("x")` | All reject | Reject at the argument |
| `Store<int64>.s_items.add("x")` | Only builds reject | Reject at the argument |
| `Store<int64>.put(7)` and `Store<string>.put("x")` | Both succeed | Read back 7 and x from independent lists |

## 34.2 Validate collection arguments during semantic analysis · P0

- [x] Trace [ordinary destinations](compiler/src/sema/sema_specialization.c#L190),
  [indexing](compiler/src/sema/sema_specialization.c#L817),
  [built-in calls](compiler/src/sema/sema_specialization.c#L868) and
  [argument counts](compiler/src/sema/sema_validation.c#L321). Inventory
  checks performed only in [list lowering](compiler/src/lowering/emit_c_collections.c)
  and [map/set lowering](compiler/src/lowering/emit_c_map_operations.c).
- [x] Resolve the receiver and operation once per analysis pass. Describe each
  operand by its actual role, expected value type, nullable storage, referent,
  ownership and nested collection shape as applicable. Use the resolved
  operation rather than guessing from the method name or argument position.
- [x] Validate arity, positional form and receiver access first. Apply ordinary
  destination checks to values, including contextual literals, checked
  narrowing, null, presence proofs, switch arms and nested calls. Use the
  existing reference and construction rules for weak and embedded operands.
  Keep compiler analysis independent of the C writer.
- [x] Ensure reporting and full compilation apply the same rules after types
  resolve. Avoid duplicate discovery, premature errors for unresolved generic
  expressions and duplicate diagnostics during editor recovery. Preserve
  specialized built-ins such as stream factories and nested collections.
- [x] Test source-order evaluation with side effects. A missing optional
  receiver skips argument execution while its arguments remain type-checked.
  Preserve final-binding checks, native copyback restrictions and weak expiry.

| Operation group | Validate before lowering | Positive controls |
| --- | --- | --- |
| List add, insertAt, replaceAt, indexed write | Stored type, index, range, construction or weak source | `int8` minimum and maximum, nullable null, fresh embedded object |
| List index, removeAt, reserve, join, swap | Index or capacity type, separator, compatible swap operand and arity | Valid indices, string join, compatible lists |
| List search and removal by value | Search operand, including identity lookup for object lists | Null search, duplicate removal, absent receiver |
| Map insert, replacement and indexed write | Key and value independently, including ownership on each side | Distinct missing key and present null value |
| Map read, containsKey and remove | Declared key type and lookup rules | Nullable key, expired weak key |
| Set add, contains and remove | Distinguish storage from membership and removal | Null hashable value, duplicate add, live weak identity |
| Count, capacity, isEmpty, clear and pruning | Receiver support and zero-argument form where defined | Correct result type and optional propagation |

**Exit criterion** Cases 1–37, 57, 79, 102, 104 and 110 agree across commands
under the selected weak rule. Out-of-range indices on a live collection
still follow the runtime contract.

## 34.3 Validate resolved generic calls and bodies · P0

- [x] Compare [inference](compiler/src/sema/sema_inference.c#L196),
  [constraint validation](compiler/src/frontend/parser_generic_validation.c)
  and [weak source compatibility](compiler/src/symbols/sema_lookup.c#L604).
  Resolve inferred or explicit type arguments, check bounds, substitute the
  concrete signature, then validate every bound argument against it. Reuse
  the same compatibility logic for ordinary functions, methods and static
  methods. Preserve named arguments, defaults and expected-result inference.
- [x] Check the outer collection kind, every nested element, map key and
  value, nullability, ownership and referent. Keep collection types invariant.
  Preserve permitted outer weak subtype conversions. A strong owner still
  needs an explicit weak binding at an ordinary Meo call boundary.
- [x] Pair inferred and explicit calls to `size<T : value>(List<T> w_items)`.
  Infer `string` from `List<string>` and `int64?` from `List<int64?>`.
  Reject either when explicitly passed to `size<int64>`. Reject a
  `List<embed Item>` for `List<weak T>` in both forms. Repeat with maps,
  sets, nested shapes and a wrong collection kind.
- [x] Validate each used body and static initializer after substitution,
  including calls reached only through other specializations. Keep facts
  scoped to the concrete tuple and compiler invocation. Test valid then
  invalid tuples and reverse the order. For a body error, point at the bad
  operand and identify the instantiation without obscuring the first error.
- [x] Preserve [Phase 33](phase%2033.md) promotion for stable values without
  changing the declared storage of a collection element. Recheck numeric
  bounds, nullable arguments, bare null inference and conflicting arguments.

**Exit criterion** Cases 50, 52, 89 and 91 reject at check time. Case 90
stores null in a nullable specialization. Existing constraint tests still pass.

## 34.4 Check set algebra before C generation · P1

- [x] Replace the unchecked path for union, intersection and difference in
  [semantic validation](compiler/src/sema/sema_validation.c#L321). Share the
  source and destination rules currently enforced in
  [set lowering](compiler/src/lowering/emit_c_map_operations.c#L13).
- [x] Require two positional operands. Validate the other set and destination
  separately. Cover wrong kind, element, nullable shape, ownership and nested
  referent. Embedded set results require the corresponding weak destination.
  Preserve existing null and expiry behavior for set references.
- [x] Test all three operations with missing and extra arguments, invalid
  source only, invalid destination only and valid aliases. Preserve legal
  input/destination aliasing, insertion order, optional short-circuiting,
  active iteration restrictions and unchanged destinations on allocation
  failure. Confirm no embedded element is copied or transferred implicitly.

**Exit criterion** Cases 98–100 reject in analysis. Case 101 remains legal.
Add nonempty ordering and alias tests for each operation.

## 34.5 Resolve weak storage and null handling · Decision A

- [x] Inventory list add, insertAt, replaceAt and indexed writes, set add,
  map insertion, replacement and indexed writes. Classify each key and
  value independently as storage or lookup. Include weak keys paired with
  embedded values. Compare [list](docs/language/syntax.md#L612),
  [map](docs/language/syntax.md#L750) and [set](docs/language/syntax.md#L787)
  rules with current diagnostics. Record existing outcomes before editing.
- [x] Reject literal null, including parenthesized null, at
  every weak storage site during analysis. Do not infer a new restriction
  on a weak variable from its current value. Keep runtime revalidation
  when later arguments can destroy an earlier target.
- [x] Keep search, membership and removal with null legal where supported.
  Keep nullable value keys, elements and map values legal. Preserve null
  handling for absent receivers and unrelated weak function parameters.
- [x] Verify expired weak variables on live receivers fail before mutation.
  Check that failed insertion releases temporary handles and constructed
  values. Test automatic removal on target death, including cascading
  weak-key cleanup and active iteration. Preserve the existing rejection
  of literal null on indexed replacement under decision A.

**Exit criterion** Cases 33–35 and 113 become compile failures. Test dynamic expiry separately.

## 34.6 Protect static ownership and specialization · P0 regression coverage

- [x] Exercise [static properties](compiler/src/sema/sema_classes.c#L275)
  and [member lookup](compiler/src/symbols/sema_lookup.c#L430). Preserve
  class-qualified dot access, visibility, inherited members, absence of
  instance `this`, constructor matching, final rules and cycle detection.
  Isolate the first error in case 64 before asserting its reason.
- [x] Test static values, lists, maps and sets across different generic
  tuples. Access a specialization twice to verify initialization once.
  Instantiate a second tuple and prove that mutation does not carry over.
  Check both direct property operations and a generic static wrapper.
- [x] Verify isolate-local state with parent value 7 and child default 1.
  Extend to mutable collections. Keep static strong bindings permanent,
  permit mutation of contents and require a weak argument at ordinary calls.
- [x] Observe one embedded object from a static weak set and a local weak map.
  Clear the owner and verify expiry and automatic removal. Exercise normal
  shutdown, failed initialization and fatal cleanup with allocation tracking.

**Exit criterion** Cases 55–73, 77–87 and 107 preserve all valid static
behavior. Cases 57 and 79 reject earlier. Treat unused declarations under B.

## 34.7 Evaluate generic declaration checking · Decision B

- [x] Compare the [specialization rule](docs/language/syntax.md#L4948)
  with the [capability matrix](docs/language/type-capabilities.md).
  Inventory explicitly constrained declarations in the standard library,
  packages and examples. The full unused-body compatibility assessment
  belongs to the deferred declaration-checking proposal.
- [x] Distinguish a universally invalid expression, an operation requiring
  a stronger bound and a check dependent on a concrete tuple. For example,
  returning a string as arbitrary `T : value` fails for some valid tuples.
  Adding two arbitrary values needs a bound that guarantees addition.
  Audit named bounds, intersections and dependent parameters before
  recommending a stronger constraint.
- **Deferred with B** A future work order could validate operations against declared bounds
  without manufacturing a sample specialization or initializing statics.
  Reuse existing constraint implications. Retain per-tuple checks for
  concrete representation, literal range, ownership and overload resolution.
  Test unused, directly used and transitively used declarations across modules.
- [x] Keep unused bodies legal under current V1 and document
  when errors surface. Record affected clients and any required migration
  before changing library contracts. Do not silently tighten public bounds.

**Exit criterion** Record the decision and expected results for 45, 83 and
94. Cases 46 and 84 must still fail. Separate the unused `bad<T>` helper
from unrelated inference controls so an earlier error cannot mask those tests.

## 34.8 Diagnostics, editor recovery and cleanup · P1

- [x] Identify the operation and failing role, such as map key, map value,
  list index, set destination or generic argument. Show the expected and
  actual types including ownership and nullability. Render literal null as
  `null`. Replace the generic embedded-list error for mismatched maps and
  sets. Suggest removal only where it expresses the intended operation.
- [x] Compare the first diagnostic across check, both builds, editor
  diagnostics and selected low-level C emission tests. Verify that fixing
  the first argument exposes the next error, stale diagnostics disappear
  and editing a generic body rechecks dependent calls.
- [x] Build a valid executable, introduce each class of failure, confirm
  the previous artifact remains unchanged and runnable, then repair and
  rebuild. Repeat for an affected library target. Test repeated good/bad/good
  compilations in one process for stale specialization or source references.
- [x] Run tracked allocation and failure-injection probes for analysis,
  argument evaluation, set result construction, weak cleanup and static
  initialization. Require zero live tracked allocations on successful and
  rejected paths, including exceptional exits. Retain first-error evidence.
  Keep defensive lowering checks until analysis coverage is demonstrated.

## 34.9 Documentation and release verification

- [x] Align the [syntax guide](docs/language/syntax.md), [type capabilities](docs/language/type-capabilities.md)
  and [static lifetime rules](docs/language/io-and-native.md). Include static
  `s_` in the Set creation section. Explain invariant collection arguments,
  explicit and inferred calls, nullable values versus weak storage, legal
  set destinations and the timing of generic diagnostics. Include examples
  for both accepted and rejected calls and migration advice for approved changes.
- [x] Follow the [installation](docs/guides/installation.md) and
  [verification](docs/guides/verification.md) guides. Keep the package lock
  and single Windows guard. Stop on an alarm. Run Windows x64 first, then
  Linux x64 through WSL, with the host compiler and Clang paths substituted.
  Start each host with the quick tier. The full harness includes editor repair and shared-library rollback.

```text
python -B tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/harness/phase34.py --compiler dist/meo.exe
python -B tests/harness/generic_matrix.py --compiler dist/meo.exe
python -B tests/harness/final_tests.py --compiler dist/meo.exe
python -B tests/harness/phase33.py --compiler dist/meo.exe
python -B tests/harness/phase32.py --compiler dist/meo.exe
python -B tests/harness/phase31.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
python -B scripts/check_docs.py
```

- [x] Run relevant offline collection, static, editor, package and allocation
  fixtures from the inventory. Keep stress, live TCP and the 10.10 rerun
  excluded unless explicitly requested. Report unsupported and skipped
  checks separately from failures. Do not claim other platforms.
- [x] Publish host results, exact case counts, decision outcomes and remaining
  limitations here and in the roadmap. Require zero unexplained check/build
  differences, zero debug/release differences and no lost diagnostics or
  cleanup regressions. With decision A expect 75 semantic rejections and
  38 successful executions among the original 113 programs.

## Verification

**Completed on Windows x64 followed by WSL Linux x64.** Of the 113
original cases, all 35 check/build disagreements now reject in analysis.
The 36 original rejections still reject. Cases 33–35 and 113 moved from
runtime errors to compile errors under decision A. All 38 original
successful programs retained their outputs. The expanded 163-case suite
has 106 compile errors, 52 successful executions and five expected runtime
failures for null or expired weak variables. Release and debug agreed.

| Final check | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Quick tier including six Phase 34 controls | Pass | Pass |
| Phase 34 projects, editor repair, library and executable rollback | 163 passed | 163 passed |
| Generic matrix | 622 accepted, 1,273 rejected | 622 accepted, 1,273 rejected |
| Selected C emission and rejection fixtures | 529 passed | 529 passed |
| Focused offline runtime probes | 27 passed | 27 passed |
| Final values, rejection suite and installed packages | Pass | Pass |
| Phases 33, 32 and 31 | 92 projects, 88 projects, 6 groups passed | 92 projects, 88 projects, 6 groups passed |
| Architecture and documentation | Pass | Pass |

The four runtime sweeps for cases 77, 87, 130 and 161 recorded 22, 35,
42 and 39 allocation attempts on each host. Single and persistent
denial followed by retry ended with zero tracked bytes. Compiler arena
cleanup passed after diagnostics and 151 injected failures per host.
These probes cover the tested paths and cannot establish general leak freedom.

**Resolved during verification.** The Windows quick tier passed in full
after the two reviewed policy changes above. The Linux installed-package
review requires `MEO_CLANG` to be unset after staging the bundled tools.
The fresh run passed with the override removed. No scheduled failures remain.

**Limits.** Stress, live TCP, the 10.10 rerun and macOS were outside this
two-host run. Linux ASan warned that its support for `makecontext` and
`swapcontext` is incomplete. No sanitizer failure was reported.


The [CLI harness](tests/harness/phase34.py) and [fixture catalogue](tests/fixtures/phase34.json)
preserve the original IDs. The following additions test both legal and
illegal uses independently of the original measurements.

| IDs | Additional coverage |
| --- | --- |
| 114–131 | Set algebra arity, source and destination mismatches, nonempty input aliasing and result order |
| 132–139 | Parenthesized null, weak indexed keys, dual weak storage, null weak variables and legal searches |
| 140–149 | Explicit set, map and nested list calls, isolate-local static lists, integer width, join, insert, replacement, removal and first diagnostic |
| 150–156 | Indexed, coalesced, Boolean, weak, constructor and negative expressions, contextual arithmetic |
| 157–162 | Weak replacement, embedded map values, evaluation order, cascading expiry and expired local targets |
| 163 | Indexed update with an existing embedded key preserves its identity and the map count |

## Case catalogue

IDs follow the combined review order. Each entry describes the pre-change
result. Preserve the original failing operand when creating permanent tests.

| Check accepted, builds rejected | Probe |
| --- | --- |
| 1–3, 10 | Integer list add with string, null, absent nullable integer or Boolean |
| 5–8 | Wrong indexed value, string index, string removeAt index, null reserve capacity |
| 11–18 | Map insert with wrong value, key, null or nullable value, indexed null or wrong key, bad containsKey and remove keys |
| 20–24 | Integer set add with string, null or nullable value, then wrong contains and remove operands |
| 26, 37 | Add 128 to an int8 list or null to an embedded list |
| 50, 52, 91 | Explicit generic call with wrong element type, nullability or ownership |
| 57, 79, 89, 102, 104 | Invalid add through two static generic lists, a specialized body, embedded field or absent weak receiver |
| 98–100 | Union missing both arguments, wrong source or wrong destination |
| 110 | Fresh construction passed to weak list add |

| All rejected | Probe |
| --- | --- |
| 9, 28–29 | Extra list argument, floating-point set element or map key |
| 38–39, 41–42, 46 | Inferred and explicit range failure, wrong explicit value, untyped null inference, used invalid body |
| 53–54, 74, 78 | Strong owner argument, bare null, inferred ownership mismatch, wrong static wrapper argument |
| 59–61, 64–70 | Optional static call, instance access errors, static final, private access, cycle, owner rebinding, wrong construction, initializer or nullable use |
| 84–86, 92–93, 95, 97 | Used invalid initializer, private field, static owner argument, inferred constraint, conflicting arguments, explicit constraint, wrong collection kind |
| 105–109, 111–112 | Wrong receiver access, class access to an instance field, strong weak-key or weak-set arguments, indexed null in weak list or map |

| All built | Probe |
| --- | --- |
| 4, 19, 25, 27, 30–32, 36 | Valid list, map and set inserts, int8 minimum, nullable storage and fresh embedded construction |
| 33–35, 113 | Runtime rejection of null weak list element, set element, map key or map value |
| 40, 43–45, 47–49, 51 | Nested inference, contextual result, nullable result, unused body, matching explicit and inferred lists |
| 55–56, 58, 62–63, 71–73 | Generic static separation, generic static method, inheritance, lazy initialization and weak views |
| 75–77, 80–83 | Generic set and map calls, wrapper mutation, static set and map separation, isolate independence and unused initializer |
| 87–88, 90, 94, 96 | Automatic expiry, generic mutation, nullable specialization, unused body, promoted numeric argument |
| 101, 103 | Aliased set union and absent receiver skipping argument side effects |
