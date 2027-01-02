# Phase 46 — Ownership, access and weak projection

> **Status:** implemented in the development compiler · **Owner:** Meo language and tooling maintainers · **Scope:** design and qualification

## Implementation and migration

Both decisions in 46.0 are approved. The following table describes the
development compiler with stdlib 72. The observations in the baseline
section describe Phase 45.

| Old source | Migrated source | When to change |
| --- | --- | --- |
| `weak Report r = &student?.report;` | `weak Report r = student?.report;` | A guarded field read already supplies an observation. |
| `show(items[i]);` | `show(&items[i]);` | An owned built-in list holds embedded elements. |
| `show(byId[key]);` | `show(&byId[key]);` | An owned map holds embedded values. |

Leave direct field projections, guarded indices, weak elements, custom
getters, intermediate traversal and assignment targets alone. In particular
`&person.student`, `items[i]?.report` and `student?.report = null` retain
their meanings. No global replacement of brackets or ampersands is safe.

The [project regression](../tests/language/ownership/access.py) checks the
original comparison cases and the nine replacements. It builds and runs
the populated school and tests every integer width, both floating-point
widths, bool, char4 and string. It checks unsaved editor diagnostics and
hover labels and injects allocation failures into the school program.
The [debugger regression](../tests/tooling/debugger/debug_evaluate_tests.py)
checks both indexed levels during a real pause. The
[installed editor test](../tests/vscode/extension_host_test.js) exercises
direct and guarded indexing with task inspection enabled.

### Development verification

The [three host pins](../meow/bootstrap/compiler-pin.json) share compiler
input digest `11d96951e014b2c917dda3fadb2550cd4db8fe0ca03db7c39ffcfac4ebdb5bdc`.
Each seed was built and checked on its own host. The project regression
passed all 41 decisions, nine migrations and 12 baseline runtime results.
Both single and persistent failures at all 104 allocation points in the
populated school left zero tracked bytes. The debugger read the live grade,
reported null for the missing report and rejected both invalid indices.

| Host | Verified |
| --- | --- |
| Windows x64 | Project matrix, primitive presence, all 15 installed stdlib groups, LSP, LLDB, package and binding tools, pinned Meow rebuild, installed VSIX for Meo and Meow, Test Explorer and watches |
| Linux x64 through WSL | Project matrix, primitive presence, all 15 installed stdlib groups, LSP, LLDB, package and binding tools, pinned Meow rebuild and original-source sessions |
| Experimental macOS arm64 | Project matrix, primitive presence, package and binding tools, pinned Meow rebuild, LLDB, LSP rename and cursor checks, editor assets and original-source sessions |

The Linux development installation uses system Clang at its installed
tool path. Native VS Code host acceptance on Linux and macOS, extracted
release bundles, physical devices and exhaustive scale tests are outside
this verification record. The debugger supports mapped field paths with
bounded literal indices. It cannot evaluate arbitrary map keys, custom
getters or nullable/string list elements through the scalar reader.

## The grade question

**Use `int64?` when any step can be absent**, even if the root is strong
and every descendant is embedded. Ownership tells us who destroys a child.
It does not guarantee that the child exists. An [embedded field](../docs/language/classes.md)
starts empty, can be constructed or replaced, and can be cleared with
`null`. A constructor assigning the field once does not make it permanent.

For an owned school with embedded lists of embedded objects, an embedded
report and an ordinary `int64` field, the working spelling is

```meo
int64? grade = school.classes?.[0]?.students?.[2]?.report?.physicGrade;
int64 displayed = grade ?? 0;
```

If the school itself is weak, begin with `school?.classes`. A present zero
is a real grade. Only use the fallback when the application intends to
display missing grades as zero. A missing list skips its index. A live
list with too few entries still raises a bounds error. An absent report
produces null. A missing map key remains a normal miss.

The approved phase keeps this example valid. The shorter
`school.classes[0].students[2].report.physicGrade` is rejected today.
Making it unconditionally `int64` would need a guarantee for **every**
intermediate receiver, including across invalidating operations. Do not
silently create children, substitute zero, suppress a bounds error or add
a force unwrap. A future permanently initialized field contract would
need its own design and compatibility review.

## Evidence before design

The [41-case comparison](phase-46-cases.json) uses the Phase 45 development
compiler with input digest prefix `6180340d8d10` and stdlib 71. Windows
x64 and Linux x64 through WSL agreed on all 41 checks and the 12 selected
build/run results. These are baseline probes, not Phase 46 implementation
results. macOS and editor sessions were not part of this probe.

Reproduce with `meo create cli access`. For each row write the fixture
prefix, four spaces, its body and the suffix to `src/access/main.meo`.
Run `meo check` in the project. For rows with output or runtime failure,
also run `meo build` then `meo run`. Compare the exit code, first source
diagnostic, stdout or runtime error. The second fixture's direct list and
the last fixture's school deliberately start empty. Do not execute every
type-check success as though it were a successful runtime example.

| Cases | Observed Phase 45 behavior |
| --- | --- |
| 1–9 | A plain dot after an embedded field fails. Guarded grade access needs a nullable destination. Both direct and weak-parent embedded field observations require `&`. |
| 10–17 | An embedded list field requires `?.[i]`. The parser rejects `?[i]`. An indexed read supplies a weak observation even on a strong list and rejects `&`. A populated path printed 42. |
| 18–19 | A cleared list and an expired child both reached the fallback. A live list at index 999 failed with a bounds error. |
| 20–25 | An embedded element cannot be traversed with plain dot. A weak list reads weakly. A missing embedded map value reached the fallback. A value map lookup cannot initialize a non-null integer directly. |
| 26–32 | Guarded embedded replacement and clearing are legal. A weak parent still needs explicit projection of an embedded list. A live observed child accepted a write and returned 99. |
| 33–38 | The nested school fallback printed -1. Both generic call forms checked. A custom getter returning a weak result accepted direct use and rejected projection. |
| 39–41 | Replacing the report expired only the old report. Replacing a list element expired the old student. Clearing the student expired its report. |

The handbook already distinguishes [indexed observations](../docs/language/type-capabilities.md#passing-arguments)
from [embedded storage](../docs/memory/ownership.md). Some examples in
[collections](../docs/language/collections.md) omit the role modifier in
their table cells. Correct those examples and the stale private-field
prefix wording in the classes page at cutover. Follow the
[rule hierarchy](../docs/language/principles.md#which-rule-governs).

## 46.0 — Approved rules

An explicit guarded read produces an observation
when the selected child is managed. Require `&` to take an observation
from directly selected owned storage. Keep mutation and value reads
separate. A weak path can never regain ownership.

1. **Presence.** Retain `.` and `[i]` on a strong receiver, and `?.` and
   `?.[i]` on weak or potentially empty embedded receivers. Continue to
   allow the current restricted constructor operations and narrow live
   `this` proof. No new operator, transitive proof or implicit chaining.
2. **Guarded reference reads.** Accept `student?.report` as weak when
   report is embedded. The same applies to a guarded embedded collection
   field. Reject a second projection on that result after migration.
   Continue to require explicit projection for `person.student` when
   person is an owner. This relaxes a Phase 45 boundary only for a
   syntactically guarded read. Approved for Phase 46.
3. **Direct built-in indexing.** For an owned list or map selecting an
   embedded object, require `&items[i]` or `&byId[key]` when producing a
   weak reference. Keep traversal via `items[i]?.report` legal. A direct
   selection is never transferable and cannot be bound as an owner.
   The projection of a missing map entry yields an absent observation.
   A guarded index already returns an observation. A weak element never
   accepts another projection. This is a source break. Approved separately.
4. **Rejected compatibility alternative.** Keeping every indexed result
   weak would preserve the old inconsistency for cases 16, 17, 23 and 24.
   Applying `&` to an existing weak observation remains an error.

The JSON's `check46` assumes decisions 1–3. A changed result is a review
item, not permission to weaken a test. Cases 6–9, 13, 16–17, 21, 23–24,
28–30, 39 and 41 are the intended changes. All other outcomes stay fixed.
For each of the nine newly rejected forms, `migratedBody46` supplies the
proposed replacement. Check both spellings and require the replacement
to reproduce any recorded runtime result before shipping.

### Reading, calling and writing

Assume `person` and `items` are owners, `student` is weak, and
`person.student`, `person.students` and `student.report` are embedded slots.

| Proposed expression | Meaning |
| --- | --- |
| `&person`, `&person.student`, `&person.students` | Explicit weak observation. Empty embedded storage yields absence. |
| `person.student?.report`, `student?.report` | Guarded weak observation of the report. No extra `&`. |
| `person.students?.[0]` | Guarded observation. Neither `person.students[0]` nor `&person.students[0]` bypasses the list's possible absence. |
| `&items[0]` for `own List<embed Student>` | Direct observation of the element. Check the live list index exactly once. |
| `items[0]` for `own List<weak Student>` | Already weak. Reject `&items[0]`. |
| `items[0]` for `own List<int64>` | Value copy. Keep `int64`. A nullable element or a guarded receiver yields `int64?`. |
| `student?.report?.physicGrade` | Nullable value. Skip the remaining read on absence. Never wrap a nullable value twice. |
| `student?.report = new Report()` or `= null` | Conditional write to the original embedded slot. Preserve fresh construction, clearing and rollback. |
| `student?.report?.physicGrade = score()` | Conditional scalar write. Skip the RHS when absent and revalidate before committing. |

The last operation determines whether a slot is a write destination or a
read. A weak result in a local can be rebound without changing the parent.
Assigning it into embedded storage, transferring it, returning it as owned,
or writing through a projected temporary as if it were a slot is illegal.
Preserve the existing null comparison, `is`, narrowing, method binding and
identity rules. Do not add general conversions for these operations.

## 46.1 — Give each decision a single owner

| Responsibility | Existing owner and change |
| --- | --- |
| Syntax and spans | [Postfix parser](../compiler/src/frontend/parser_expressions.c). Preserve precedence, parentheses, call boundaries, token spans and recovery. Parse `&items[i]` as one projection of a selection. Distinguish `(&items)?.[i]`. |
| Storage lookup | [Lookup](../compiler/src/symbols/sema_lookup.c). Keep visibility, inherited fields, static roots, substituted collection shapes and `resolve_index` dispatch here. Today `lookup_binding_context` synthesizes an embedded binding for some index reads and allows projection only on variables or fields. A storage tag alone cannot determine the read result. |
| Read capability | [Capabilities](../compiler/src/sema/sema_capabilities.c). Define one checked result for a use, carrying original slot role, receiver guard, result role, class or collection shape, projection eligibility, origin and allowed operations. Consume it from lookup and specialization without recursive rediscovery. Preserve separate facts on each switch or coalescing arm. |
| Presence | [Expressions](../compiler/src/sema/sema_expressions.c) and [flow](../compiler/src/sema/sema_flow.c). Derive optional value type from declared nullability, possible receiver absence and map miss. Keep storage presence for `??` and equality even where a payload read is proven. Do not make a reference into a nullable scalar wrapper. |
| Destinations | [Destinations](../compiler/src/sema/sema_destinations.c), [arguments](../compiler/src/sema/sema_arguments.c) and [collection calls](../compiler/src/sema/sema_collection_calls.c) consume that one result. Replace the variable/field-only projection test. Retain distinct store, lookup and replacement checks, including key checks. |
| Escape and effects | [Lifetimes](../compiler/src/sema/sema_lifetimes.c), [paths](../compiler/src/sema/sema_paths.c) and [effects](../compiler/src/effects/sema_effects.c) follow the original ownership edges through projections. Preserve invalidation and suspension boundaries. |
| Execution | [Field](../compiler/src/lowering/emit_c_fields.c), [collection](../compiler/src/lowering/emit_c_collections.c), [map](../compiler/src/lowering/emit_c_map.c) and [weak value](../compiler/src/lowering/emit_c_values.c) lowering consume the checked result. Today projection delegates acquisition to the operand. Do not acquire twice or rerun an index expression. |

Keep temporary semantic state in the invocation's compiler context. No
new public ABI, second type system in the writer, or independent editor
grammar. Keep the existing single project build, locking and publication
path. Review any new architecture edge individually.

## 46.2 — Preserve ownership in every combination

- **Roots and fields.** Keep permanent local and isolate-static owners,
  weak or embedded instance fields, fresh construction, visibility,
  constructor restrictions, single destruction and no cycles of ownership.
  Test uninitialized, live, replaced and cleared children at every depth.
  Replacing a sibling must leave unrelated observers valid. A weak field
  pointing outside the tree must retain its independent lifetime.
- **Collections.** Exercise local, static, embedded and weak receivers for
  every supported combination of value, nullable, weak and embedded
  elements, nested lists, map keys and values. No automatic widening of
  supported shapes. Preserve weak collection switches, identity, null-key
  policy, expiry removal, insert versus replace, iteration mutation guards,
  growth stability, shifting, clearing and set algebra. No set subscripting.
  Iteration still yields value copies or weak observations. Never obtain
  an owned element via a loop, lookup or assignment.
- **Generics and dispatch.** Test inferred and explicit calls, independently
  specialized statics, nested type arguments, generic owners, constraints,
  interface and virtual dispatch, aliases, named arguments, imports and
  unused generic bodies. Keep collection invariance at every dimension.
  A permitted object upcast never implies list covariance. Retain errors
  for ambiguous inference and an untyped null. A custom indexed getter
  is an ordinary call. Honor its declared return, including weak or
  nullable, even when implemented with embedded storage. Never project
  a getter result. Test paired setters, getter-only types and side effects.
- **Joins and lifetimes.** Check every reachable `switch` and `??` arm,
  including `?? throw`, casts, aliases and forwarded generic returns.
  Reject a reference or bound method known to expire on return through
  any newly accepted expression. Preserve permitted observations of
  externally owned targets. A null check does not promote a weak target.
  Keep stable nullable-local proofs separate from weak liveness.
- **Other boundaries.** Preserve final-write and receiver mutation checks,
  copy eligibility, explicit weak-local copy sources and fallbacks,
  `swapContents` restrictions, capturing callable handles, task and
  isolate capture restrictions, cancellation, atomic effects and channel
  message rules. Keep records simple. No new record object slots or
  layout changes. Keep native arrays, scoped buffers, views, resources,
  explicit transfer and C copyback on their existing paths. Never infer
  that any expression with brackets can be projected.

## 46.3 — Prove evaluation order and cleanup

1. Evaluate each receiver once. If an optional receiver is initially
   absent, skip its key, arguments, constructor, RHS and dependent
   continuation. Count calls at each depth. Preserve an explicit
   fallback's lazy evaluation and existing failure precedence.
2. Retain validated weak identities, never raw addresses, across calls,
   callbacks, allocation, collection growth and suspension. Recheck the
   original receiver before the next access. If a callback replaces the
   parent, do not redirect the pending operation to the replacement.
   Distinguish an already selected identity from a pending indexed store
   whose final lookup must follow existing collection rules.
3. Test a key that clears the parent, an argument that removes or shifts
   the chosen element, a setter that throws, a constructor that fails,
   an expired weak key and an awaited task cancelled before commit.
   Verify old state survives failed replacement, later arguments unwind
   correctly and no rollback resurrects an expired object.
4. Register cleanup before the next fallible step. Check nested argument
   evaluation, short circuits, returns, throws, catches, finally blocks,
   failed acquisition, partial construction, compiler rejection and task
   teardown. Count destruction exactly once. Sweep every allocation
   site with single and persistent denial, require zero tracked final
   bytes and handles, and retry. Test release and debug separately.

## 46.4 — LSP, DAP and installed VS Code

- [LSP analysis](../driver/lsp/lsp_analysis.c) must distinguish the
  declaration (`embed Report`) from the guarded expression (`weak Report`)
  and the terminal value (`int64?`). Check hover, definition, references,
  signature help, type hints, semantic tokens, rename and undo. Exercise
  [cursor recovery](../driver/lsp/lsp_cursor.c) after partial `&`, `?.`,
  `?.[`, generic closing brackets and incomplete calls. Retest overload
  choice after edits, cross-module changes and document close/reopen.
  Suggest adding or removing `&` only with an unambiguous checked
  destination. Never change evaluation order or insert a default grade.
- [Source maps](../compiler/src/codegen/c/emit_c_debug.c) retain declared
  ownership, scope, source positions and actual live storage. Keep
  stepping at original expressions, hide compiler temporaries and verify
  skipped operations do not fabricate stops. Inspect before and after
  replacement, reallocation, suspension and expiry.
- [DAP evaluation](../driver/debug/debug_evaluate.c) uses the scalar
  facts table for fixed-width strong list elements. Mapped object-list
  traversal checks the paused parent and storage before each indexed
  read. Validate every parent, slot, index and stop generation. Distinguish
  null, expired, out-of-range, optimized-out and unsupported states.
  Never invoke getters, execute arbitrary keys, allocate target handles,
  mutate the debuggee or accept arbitrary C. Reject unsupported map or
  custom access explicitly. Invalidate handles on resume and restart.
- Test the [extension](../editors/vscode) against an installed VSIX with
  Meo and Meow projects, unsaved edits, Unicode identifiers and multi-root
  workspaces. Check breakpoints, locals, watches, paging, exception stops,
  Test Explorer and LSP restart. Verify original-source mapping through
  Meow. Keep all language decisions in Meo.

## 46.5 — Migration and exit gates

1. Freeze the comparison set and obtain explicit decisions. Create
   permanent project regressions under [ownership](../tests/language/ownership)
   alongside [projection](../tests/language/ownership/projection.py).
   Require exact diagnostics and spans at the first offending segment.
   Add a populated school with at least three students, grade 42, zero,
   missing report and invalid indices at both levels. Compare check,
   LSP, debug and release before and after each intentional change.
2. Stage a type-aware migration. Remove only redundant guarded projections
   and insert projections only at newly direct embedded observation sites.
   Resolve the receiver, element, overload and expected role first.
   Never rewrite a weak-list read, a custom getter, a write target or an
   unrelated `&`. Preserve comments, strings, interpolation and trivia.
   Report unresolved cases. Recheck symbols and effects, verify a second
   pass produces no edits and retain the original graph for rollback.
3. Cover stdlib, templates, native generators, embedded C/Python fixtures,
   examples, Meow, packages and the shared package tool. Update the
   language, memory, collection, generics, nullable, tooling and migration
   pages together after approval. Regenerate only from readable inputs.
4. Run Windows x64 and Linux WSL sequentially. Use the
   [inventory](../tests/test_inventory.json) for quick checks, ownership
   projection, expressions, factoring, phases 31–34 and 36, generic matrix,
   final values, weak switches, rejection, offline runtime, compiler
   context, debugger engine and editor hosts. Include package rollback,
   distribution, architecture, docs and examples. Stop on an alarm.
   Keep stress, live TCP and 10.10 outside the run unless authorized.
5. Qualify experimental macOS arm64 separately. Verify Meow rebuilds,
   package tooling and active/rollback cache limits on all three hosts.
   Refresh the shared development pin only for one verified input digest.
   Record host-specific failures, skips and unsupported features. Keep
   previous artifacts until the corresponding release checks pass.

**Completion requires** every approved matrix change accounted for, no
other acceptance or lifetime changes, zero leaked allocations, no stale
reads, unchanged checked failures, parity across consumers and a reviewed
migration report. An unavailable debugger layout, missing qualifier or
unexplained difference is an open item.
