# Ownership syntax review

> **Status** — Design review only. No syntax or language change is approved here.

The [Phase 45 work order](phase-45.md) uses this review as its reference
for ownership cases, baseline behavior and migration risks.

The question is whether Meo could replace role prefixes with declarations such
as `own Person person` and an explicit weak observation `&person` without losing
any of its guarantees. The [V1 principles](../docs/language/principles.md),
[ownership rules](../docs/memory/ownership.md) and
[type capabilities](../docs/language/type-capabilities.md) still govern.
Examples without prefixes below are proposed spellings.

The [compiler checks](#checks-against-the-existing-language) found one
important difference between weak map writes and routine calls, two stale
runtime fixtures and three handbook discrepancies. Resolve those before
using the current tests as the complete migration specification.

## The rule to keep

**Storage determines who destroys an object. An expression determines what
the caller receives.** Check both, and keep the origin of every weak result.

```text
class Person { string name; }

weak T first<T : object>(weak List<embed T> items) {
    return items?.[0];
}

void inspect(weak Person person) { /* use person?.name */ }

void main() {
    own List<embed Person> people = new List<embed Person>();
    people.add(new Person());
    weak Person saved = people[0];
    inspect(people[0]);
    inspect(first(&people));
    inspect(first<Person>(&people));

    people.insertAt(0, new Person());
    // saved still observes the original person, now at index 1.
    people.replaceAt(1, new Person());
    // saved now compares equal to null. The new occupant is a different person.
}
```

The example establishes a nonempty list before calling `first`. Optional
indexing handles an absent receiver. An empty live list still fails the bounds
check. There is no implicit deep copy, new owner, reference to a movable slot
or extension of the child's lifetime.

| Expression or declaration | Recommended meaning |
|---|---|
| `own Person person = new Person();` | Unique, non-rebindable local root. A permitted class static root retains its existing isolate lifetime. |
| `weak Person view = &person;` | A weak handle to the current object. A weak binding can later point elsewhere. |
| `embed Person manager;` | Parent-owned instance field. Allow fresh construction, replacement or clearing under the existing field rules. |
| `&company.manager` | Observe the current embedded child. An empty field yields null. Use `&(parent?.manager)` through a weak parent. |
| `company.contact` for a weak field | Already weak. Its target may be independent of the company. |
| `&people` | `weak List<embed Person>`. Only the outer access changes. Each person still belongs to the list. |
| `people[i]`, `viewOfPeople?.[i]` | Weak observation of the selected person. A live invalid index fails. |
| `&people[i]` | Reject. The result is already weak. Suggest `people[i]`. |
| `&(people[i]?.manager)` | Allow only if the final field is an eligible embedded slot. Resolve the complete operand first. |
| `int64 count = 1;`, `final int64 size = count;` | Ordinary value and contextual final value. Keep all existing copy and write restrictions. |

### A generic class that owns an indexed list

```text
class Group<T : object> indexed {
    embed List<embed T> people;

    weak T get(int64 index) {
        return this?.people?.[index];
    }
}

own Group<Person> group = new Group<Person>();
group.people = new List<embed Person>();
group.people?.add(new Person());

weak List<embed Person> listView = &group.people;
weak Person a = group.people?.[0];
weak Person b = group[0];
weak Person c = first(&group.people);
```

There are three destruction responsibilities. The local owns the group, the
group owns the list, and the list owns its members. All three person views
observe the same child. Removing that child leaves the list view live.
Clearing the list field also expires the list view. The getter can return
the caller's child. A function creating the group locally cannot return a
known-dead `group[0]`.

The final operation matters. If a person has an embedded `manager` field,
`inspect(group[0])` is already a weak call, while
`inspect(&(group[0]?.manager))` explicitly observes that field. For a
weak `manager` field, the call is `inspect(group[0]?.manager)`.

### Where the ampersand belongs

Give prefix `&` one meaning. It forms a weak observation of an eligible owner
or embedded field. Require it when that slot supplies a weak reference, including
initialization, reassignment, fields, calls, weak returns and weak collection
positions. Receivers, iteration sources and null checks retain their existing
operations. Identity-based membership does not imply support for comparing
two weak handles with `==`. Access an owner's methods with `.`.
Weak and embedded managed receivers keep `?.`. A weak handle can still call
a mutating method. It does not promise exclusive or read-only access.

- Reject a second projection, `&null`, `&new Person()`, `&value`, `&fn()`,
  `&list[i]`, and projection of a whole cast, switch or coalescing expression.
  Check each arm before joining it. An owner arm needs its own projection
  wherever the corresponding weak arm would be legal. A cast must not erase
  ownership or lifetime information.
- Parse postfix operations before projection. `&team.lead` means
  `&(team.lead)`. `(&team)?.lead` accesses a field through the observed
  parent. Keep binary `a & b`, `a && b`, and `S : Named & iterable<T>`
  unchanged. Retain existing tokenization of `&&`.
- Never lower this expression to a raw C address. Reject taking the address
  of a value, mutable slot, array element or temporary. Native pointer,
  copyback and transfer permissions remain independent.
- If resolving the operand cannot establish an eligible slot, give a
  diagnostic at the operand. Do not fall back to a name prefix or infer a
  weak conversion from the expected parameter.

## Generics

Keep the type parameter, binding role and nested collection shape distinct.
For example, `weak T observe<T : object>(weak T x) { return x; }` can observe
`&person` or `people[i]`. In both cases `T` is `Person`. The projected
expression must retain its origin as well as its type.

| Case | Required check |
|---|---|
| `first(&people)` and `first<Person>(&people)` | Same concrete tuple, result role, diagnostics, lifetime summary and cleanup. Explicit type arguments cannot authorize a bare owner. |
| `weak List<embed T>` versus `weak List<weak T>` | Distinct even when both index to a weak `T`. A mutable collection cannot be widened to a collection of a base class or interface. |
| `Map<K, embed List<weak T>>` | Match key capability, each nested ownership edge, leaf type and nullability. Never erase a qualifier while inferring through a weak outer view. |
| `T : object`, named class or interface bounds | Allow a qualifying interface in a weak position. Require a constructible, permitted concrete type at every owning construction. An interface cannot provide embedded storage. Keep abstract base and subtype rules. |
| Generic field, constructor and static root | Check storage and initialization after substitution, including unused branches. Preserve visibility, lazy initialization per closed class and isolate, and teardown. A bound alone grants no new constructor. |
| `T : value`, `unmanaged`, `numeric`, `integer`, `hashable`, `message` and intersections | Use the existing capability table, including nullable values, endpoints, callable handles, C records and boundary records. No projection can satisfy a missing bound. |
| `S : iterable<T>` and `S : iterable<K, V>` | The weak source keeps its full shape. Infer each item independently. Object items are weak and values are copied. A single binding over a map gets keys. Reject ambiguous cursor contracts and mismatched repeated source parameters. |
| Functions, methods, classes, interfaces, callable aliases | Match explicit and inferred calls where supported. Preserve overload precedence, module visibility, invariant specializations, named labels, defaults, overrides, dynamic dispatch and recursion limits. |

Reject a guaranteed-dead return through any spelling. For example, creating a
local owning list and returning `first(&local)` must be diagnosed just like
returning `local[0]` when the result is known to die at scope exit. Returning
an observation of the caller's list can be valid. A weak element in a local
list can point to a caller-owned object. Track the element's actual origin.
Preserve [the existing limits of the proof](../docs/language/closures.md)
when the receiver or target is unknown.

## Indexing, collections and iteration

Use the [collection contract](../docs/language/collections.md) and
[iteration contract](../docs/language/iteration.md) for every substituted
type. A weak view of a collection can still perform the operations that
its shape permits.

| Storage | Read or iteration | Write and removal |
|---|---|---|
| `List<V>` for an eligible value | Independent value copy, including managed cleanup and exact nullability. | Checked indexed assignment. Preserve final restrictions and all required copying. |
| `List<weak T>` | Weak to an externally owned target. | `seen.add(&person)`, `seen[i] = &person` or an existing weak result. Removal never destroys the target. Expired entries disappear. |
| `List<embed T>` | `people[i]` is weak. Growth and shifting do not change object identity. | Only fresh matching construction via `add`, `insertAt`, `replaceAt`. Reject `people[i] = new Person()`, adoption, null and projected handles. Removal or replacement expires the old subtree. |
| `List<embed List<embed T>>` | `rows[i]?.[j]` is weak to the inner child. `rows[i]` is weak to the inner list with its element role intact. | `rows[i]?.add(new Person())` constructs in the row. Removing a row expires both row and descendant observers. A weak inner edge preserves the external owner. |
| `embed List<embed Person> people;` on a class | `team.people?.[i]` observes an element. `&team.people` observes the list field. | An empty field skips optional work. Replacing the field destroys its previous list and owned children. |
| `Map<K, V>` | A missing key yields null. Use `containsKey` to distinguish a present nullable value. Single iteration selects keys. | For eligible ordinary keys, indexed assignment can insert or update a value or weak entry. Duplicate `insert` fails. |
| `Map<weak K, weak V>` | Check key and value independently. With owners, propose `links[&key] = &person`. With weak expressions, use them directly. | Either target expiring removes the entry and unregisters the other observation. Cover the same object on both sides. |
| `Map<embed K, V>` | Use the original live key's identity, including after evaluating the right side. | Construct the key with `insert(new Key(), ...)`. Updating a missing identity fails, even on address reuse. No adoption. |
| `Map<K, embed V>` | An existing value is observed weakly. | Use `insert` or `replace` with a fresh constructor. No indexed replacement. Weak key expiry destroys an owned value. |
| `Set<V>`, `Set<weak T>`, `Set<embed T>` | No indexing. Value membership or live identity. Owned elements iterate weakly. | Preserve uniqueness. Embedded set algebra writes to a compatible weak set. No implicit transfer. |
| User-defined `indexed` | Use the visible getter's declared value or weak result. No new addressable slot. | Use only a visible, matching setter. Apply ordinary argument rules to keys and values. Preserve read-only interfaces, generic dispatch, effects and exceptions. |
| Native buffers, views, C arrays and special stream maps | Follow each adapter's specific element and access rules. | No new address taking, write access, resizability, stream reference or escape. |

Exercise all valid combinations of the three map key roles with the three
value roles. Check lookup, insert, update, replacement, removal, clear, paired
iteration and destruction. A null identity search can miss. Reject literal
null for weak storage and fail a store whose evaluated target is dead. Keep
`--no-weak-sets` and `--no-weak-map-keys` effective after specialization and
across imports.

### Observable order and failure

1. Evaluate each receiver, index or key, argument and right side at most once,
   in source order. Preserve named argument order. Never reevaluate a slot to
   recover its former target. An absent optional receiver skips dependent work.
2. Revalidate the original weak identity at the required boundaries. For
   `take(people[0], clear(&people))`, the first argument must behave exactly
   like a saved weak local. The later clear can destroy the child before entry.
   Never retain a live raw pointer through that call.
3. Retain the operation's existing checks before committing a write. Examples
   include list bounds before and after argument effects, weak map keys after
   construction, and optional setter receivers before dispatch. No indexed
   `??=`. Preserve the operation-specific difference between skipping an
   expired optional receiver and failing a required store.
4. Preserve constructor staging and rollback. Destroy staged children and
   release weak handles and value copies on all exits. A failed replacement
   leaves a still-live old entry intact unless user effects already removed it.
5. Keep loop guards across aliases and nested loops. Structural mutation under
   a guard fails. Automatic weak expiry adjusts built-in iterators and can
   invalidate custom cursors. Cover paired accessors, early exits, throws,
   suspension, and cleanup if selecting either item fails.

### Cases that look similar but have extra restrictions

- Keep the explicit weak local requirement for
  [class copies](../docs/memory/copying.md) and `swapContents`. A projected
  expression alone does not meet a local-only contract. A copy still requires
  a permitted class, a fresh destination and the explicit fallback.
- A weak return, bound method or aliased element can outlive a source slot
  only under today's origin and expiry rules. A weak field can point outside
  its container. An embedded field and its owned descendants die with it.
- A method's ordinary `this` is weak. Construction and destruction use their
  own access and escape rules. Projection must never expose a partially
  initialized or dying object through a callback, generic wrapper or field.

## Keep records simple

Use one [record](../docs/language/records.md#boundary-records) declaration
for data passed through channels or exposed to C. Keep public fields and
positional construction. In the proposed syntax, a point reads
`record Point { int32 x; int32 y; }`. Pass `Point(3, 4)` by value.
No `own`, `weak` or `&` is needed on the record itself.

- Keep ordinary fields plain. Reserve `embed` for supported collection
  fields such as `embed List<Point> points;`. Copying the record copies
  the collection. Check nested data recursively and exclude object
  references, pointers, handles and endpoints.
- A [channel send](../docs/concurrency/channels.md#using-channels) takes an
  independent snapshot. Changing the sender's data afterward must leave
  the receiver's copy intact.
- A [C export](../docs/interop/c-export.md#declaring-an-exported-c-layout)
  checks layout and release rules separately. Preserve existing exported
  names and field order during migration. Keep `extern "C" struct` for
  layouts supplied by C headers and retain the existing C reply-row rules.

The same record can serve both uses when it satisfies both checks. Keep
behavior in top-level functions or classes. No record methods, custom
constructors, inheritance, generic record declarations or new ownership
mechanisms are needed. Preserve the [snapshot](../tests/language/records/struct_data_tests.py)
and [C layout](../tests/interop/export/runtime/c_exports_structs.meo)
tests as independent migration checks.

## Boundaries that must remain closed

| Boundary | Preserve |
|---|---|
| Values, `final`, records and nullable payloads | Keep explicit value types, contextual `final`, initialization on all paths, nested write checks, native copyback and receiver mutation restrictions. No object role on a value. |
| Closures and callable aliases | Keep the [explicit callable handle](../docs/language/closures.md) required by Phase 41. A closure environment needs its own owner. Inline capturing arguments, owner capture and returning a dead environment stay illegal. Preserve optional and ordinary invocation order. |
| Capture and suspension | Writing `&localOwner` **inside** a closure still references the owner. Create a weak binding outside and capture that handle where allowed. Revalidate after suspension. Preserve task and isolate observation only in the positions that permit it today. |
| Channels, isolates and messages | Keep isolate heaps separate, endpoint direction and generation checks, snapshot rules and immutable receive results. Projection cannot turn a channel, native handle, callable or object into a message. |
| Native resources and borrowed buffers | No general weak local for a native resource. Preserve synchronous contract, scoped forwarding, const access, alias checks, no suspension, no capture, explicit transfer and release on failure. |
| Native views, callbacks, I/O, C imports and exports | Preserve descriptor lifetime, reply-only access, adapter-owned temporaries, copy-in and copyback, explicit unsafe boundaries and native symbol spelling. No new permission to keep a raw address. |
| Visibility and API surface | Keep privacy independent of ownership. Preserve current leading-underscore visibility during an ownership migration unless separately redesigned. Account for public labels, inherited members, interface implementations, package sources and generated bindings. |

## One owner for each decision

1. **Parsing** records the declared role, privacy, identifier and source spans
   separately. Replace prefix-dependent decisions in
   [names](../compiler/src/frontend/parser_names.c),
   [bindings](../compiler/src/frontend/parser_statements.c),
   [declarations](../compiler/src/frontend/parser_declarations.c) and
   [switch patterns](../compiler/src/frontend/parser_switch.c). Include loop
   variables, catches, lambda parameters, generic and imported named types.
   Decide whether `own` is contextual before reserving identifiers. Preserve
   [operator tokens](../compiler/src/frontend/lexer.c) and
   [constraint intersections](../compiler/src/frontend/parser_generics.c).
2. **Semantic analysis** derives projection eligibility and the result role
   from resolved expressions. [Lookup](../compiler/src/symbols/sema_lookup.c)
   can report `EMBEDDED` for an indexed storage slot.
   [Expression ownership](../compiler/src/sema/sema_capabilities.c) must
   distinguish the observed read from that storage. Make
   [arguments](../compiler/src/sema/sema_arguments.c) and
   [collection operations](../compiler/src/sema/sema_collection_calls.c)
   consume the same checked facts for every weak input, including both map
   axes. Keep fresh construction and local-only contracts separate.
3. **Inference and specialization** retain the exact
   [collection shape](../compiler/src/types/sema_types.c) and consult the
   same capability checks as concrete declarations. Verify
   [inference](../compiler/src/sema/sema_inference.c) and
   [specialization](../compiler/src/sema/sema_specialization.c) against
   handwritten equivalents. Do not acquire a handle during speculative
   overload resolution or execute any operand twice.
4. **Lifetime and effects** give projection an explicit case in
   [return analysis](../compiler/src/sema/sema_lifetimes.c) and the
   [flow walker](../compiler/src/sema/sema_paths.c). Merely traversing an
   unknown unary expression can discard its origin. Preserve owned-child
   provenance, callable targets, capture checks, alias invalidation and all
   exits including weak acquisition failure. Track lifetime separately from
   the permission to observe.
5. **Lowering and runtime** use the checked result and existing weak-handle
   operations. Keep deterministic destruction, revalidation and cleanup on
   success, null, throw, allocation failure, early return and cancellation.
   Debug and release must preserve the same behavior. No new ABI is implied.
6. **Tooling** consumes compiler facts. Remove role inference by spelling
   from [LSP rename](../driver/lsp/lsp_rename.c), [debug locals](../compiler/src/codegen/c/emit_c_debug.c)
   and [task ownership](../compiler/src/codegen/c/emit_c_task_graph.h).
   Check completion, hover, signature help, definitions, references,
   diagnostics and rename, including unsaved buffers and Unicode spans.
   Hover on `people` should display the owner and full container shape.
   Hover on `people[i]` should display the weak result. Watch expressions
   must remain side-effect free. Diagnose unsupported syntax explicitly.
   Regenerate the [VS Code grammar](../editors/vscode/syntaxes/meo.tmLanguage.json)
   from its source, including the contextual `final` rule. Verify snippets,
   semantic tokens, task frames, breakpoints, expired children and variables
   in the installed extension.

## Migration gates

- Approve declarations and the spelling of projection separately from any
  new permission. Decide how to spell callable handle extraction, scoped
  native parameters and task observations. Until then, preserve those
  contracts. Do not let a new expression bypass a local-only operation.
- Translate resolved symbols and their uses together. Report collisions such
  as `s_person` and `w_person` becoming `person` before writing anything.
  Include labels, shadowing, overrides, private names, cross-package references
  and names already starting with `own`. Never edit external C identifiers by
  prefix stripping. Check generated interfaces and public ABI explicitly.
- Compare old and proposed spellings across valid, rejected and runtime
  failure cases. Check the exact diagnostic span and first error, successful
  rerun after repair, preservation of both published executables on failure
  and zero live tracked allocations. Repeat for direct and imported code,
  explicit and inferred generics, generic and concrete indexers, weak
  receivers, branch arms, aliasing and expiry caused by later arguments.
- Exercise real CLI projects through check, build, debug build and run, plus
  raw compilation where applicable. Verify LSP, DAP and installed VS Code
  independently. Include stdlib, embedded providers, package tooling, Meow,
  templates and bootstrap compatibility. Keep the language rule in Meo.
- Require Windows and Linux qualification, with distribution and editor
  checks on supported hosts before retiring prefixes. A green run of the
  current compiler cannot qualify an unimplemented grammar.

## Checks against the existing language

Baseline source revision `d639864a`, packaged compilers from run
`53103036364`, Windows x64 and Linux x64 through WSL. These checks use
today's prefixes. They establish behavior to preserve or reconcile.

### Differences to resolve

| Case | Expected or documented | Observed and recommended action |
|---|---|---|
| Built-in weak maps | A reader might expect the same argument rules as `insert`. | For `Map<weak Item, weak Item>`, `s_map[s_item] = s_item` compiled and stored one entry. `s_map.insert(s_item, s_item)` failed on the strong argument. [Existing tests](../tests/language/generics/runtime/dual_weak_maps_generic.meo) use the former. Requiring explicit projection in both positions would be a deliberate source change. Migrate it to `map[&item] = &item`. |
| [Weak custom indexer](../tests/language/ownership/runtime/indexed_weak.meo) | The [runtime inventory](../tests/runtime/cases/runtime_cases.json) expects `entry`, `true`, `true`. | Line 13 passes an embedded field. Both the setter and its indexed spelling reject it. A weak local restored exactly that output in a temporary project. Keep the rejection as a negative test when repairing the fixture. |
| [Map mutation fixture](../tests/language/collections/runtime/map_stress_shared_collections_fault.meo) | The inventory expects a structural mutation failure during iteration. | Compilation stops at line 16. Both `insert` and `add` use `s_owner["one"]?.e_child`. The index is weak, but the final field is embedded. Introduce a weak child local before both calls, then separately verify the intended mutation fault. Only compilation was checked here. |
| [Interface constraint row](../docs/language/type-capabilities.md#generic-compatibility-matrix) | The table says an interface fails `object`. | The [generic example](../tests/language/generics/runtime/generic_interface_bounds.meo) ran with `7`, `7`, `true`. Interface substitution in weak positions works. An embedded list of an interface failed. Align the table with the [generics chapter](../docs/language/generics.md). |
| [Message constraint](../docs/language/generics.md) | The wording includes nested records among accepted generic arguments. | Passing a boundary `record Row { int64 v_id; }` to `checkMessage<Row>` with `T : message` was rejected. Separate channel snapshot eligibility from user generic argument eligibility. |
| [Generic traversal](../docs/language/iteration.md) | Two passages show `show(s_words)` and `show<string, List<string>>(s_words)`. | Both calls failed on the strong argument. The [working example](../tests/language/generics/runtime/iterator_generic.meo) passes a weak local to both. Correct the passages together. |

### Reproducing the combined case

Create a project with `meo create cli probe`. The following is the
current-syntax core of the generic indexed project, with unrelated setup
removed. In the project, use `meo check`, `meo build`, `meo build --debug`
and `meo run`. Expect five lines of `42`, then `-1` and `true`.

```text
module probe;
import std.console { print };
class Item { int64 v_n = 42; }
class Group<T : object> indexed {
    List<embed T> e_people;
    weak T get(int64 v_index) { return this?.e_people?.[v_index]; }
}
weak T first<T : object>(List<embed T> w_list) { return w_list?.[0]; }
int64 emptyList(List<embed Item> w_items) { w_items?.clear(); return 1; }
void take(Item w_item, int64 v_ignore) { print(w_item?.v_n ?? -1); }
void main() {
    Group<Item> s_group = new Group<Item>();
    Group<Item> w_group = s_group;
    s_group.e_people = new List<embed Item>();
    s_group.e_people?.add(new Item());
    List<embed Item> w_people = s_group.e_people;
    Item w_saved = s_group.e_people?.[0];
    take(s_group.e_people?.[0], 0);
    take(s_group[0], 0);
    take(w_group?.[0], 0);
    take(first(w_people), 0);
    take(first<Item>(w_people), 0);
    take(s_group[0], emptyList(w_people));
    print(w_saved == null);
}
```

The last call reads an element before another argument destroys it. Passing
the saved local produced the same expiry in the direct list test. Inserting
at zero shifted a marked child to index one without expiring the handle.
Replacing that child expired the old handle and left the new child live.
Removing an outer row also expired an observed inner child.

Negative controls rejected a weak/embedded shape mismatch, an embedded list
indexed write, a bare embedded list argument, a bare child field reached
through an index and a known-dead result through direct indexing, generic
forwarding, a generic list helper or a custom getter. Returning a caller's
observation through a local list of weak entries remained legal.

### Coverage and limits

The two hosts agreed on the following checks.

| Check | Outcome on each host |
|---|---|
| [Generic matrix](../tests/language/generics/generic_matrix.py) | 622 accepted and 1,273 rejected as expected, covering functions, methods, aliases, classes, interfaces, implications and nesting. |
| [Collection arguments](../tests/language/generics/collection_arguments.py) with `--only projects` | 163 project cases passed. |
| [Argument ownership](../tests/language/ownership/arguments.py), [expressions](../tests/language/ownership/expressions.py) and [factoring](../tests/language/ownership/factoring.py) | Passed the default suites, including LSP checks, publication rollback, repair and the argument suite's allocation-failure checks. |
| 42 temporary CLI project variants | Check, normal build and debug build agreed on acceptance or rejection. For accepted variants, `meo run` and both executables agreed, including three intentional runtime failures. The stale custom indexer was among the rejections. |
| [Rejection inventory](../tests/language/diagnostics/rejection_cases.json) | All 711 entries in the `rejections` section produced the expected diagnostic substring without publishing C. |
| [Runtime inventory](../tests/runtime/cases/runtime_cases.json) | Of 449 single-source entries under `language/`, 447 emitted C with the required provider headers. The two compilation failures are listed above. This scan did not execute the inventory. |

The groups overlap. They are evidence for the current compiler only. This
review did not change the compiler, runtime, handbook, fixtures or editors.
Live debugger and VS Code behavior were reviewed in source. There was no
live editor session, macOS run, stress execution or network test in this audit.
