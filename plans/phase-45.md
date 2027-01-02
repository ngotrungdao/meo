# Phase 45 — Replace ownership prefixes with explicit declarations

> **Status:** repository naming migration complete, qualification ongoing · **Authority:** language migration plan · **Owner:** Meo language, compiler and tooling maintainers

The development compiler now requires explicit ownership roles. The
stdlib revision is 71. Run
`python -B tests/language/ownership/projection.py --compiler <candidate> --debug-launches`
to exercise projection, weak expiry, argument failure, allocation failure,
project rollback, LSP edits and debugger launch. This focused suite does
not qualify the repository migration or the release pins.

Windows x64, Linux x64 through WSL and experimental macOS arm64 passed
the focused suite with 59 and 56 runtime allocation sites tested in both
failure modes. The compiler cleanup sweeps covered 163 sites on each
host. Each host rebuilt Meow from its verified seed
and cache. The [development pin](../meow/bootstrap/compiler-pin.json)
records these artifacts. Windows also passed the installed VS Code tests.

The [preview](../scripts/ownership_preview.py) stages declaration suggestions.
Run `python -B scripts/ownership_preview.py --check` to detect remaining
legacy spellings across tracked Meo files. The original 647 file-level
warnings are resolved. The audit found no remaining suggestions or
collisions across 1,844 files. This is a repository check. The compiler
still permits arbitrary names, covered by the migration regression.
The [stdlib field mapping](phase-45-stdlib-fields.json) records renamed
fields for consumers. The preview cannot resolve arbitrary external
projects or safely apply public renames on its own.

### Development qualification record

The following IDs are the first 12 characters of each bootstrap identity.
The three candidates share compiler input digest `6180340d8d10` and stdlib
revision 71. The pin records full digests for the compiler and its inputs.

| Host | Previous | Candidate | Checks |
| --- | --- | --- | --- |
| Windows x64 | `c65ed7ed01a2` | `cd3e2f0f8e50` | Projection, pinned Meow rebuild, installed packages, 772 rejection cases, debugger and Test Explorer |
| WSL Linux x64 | `ffecd8ba1157` | `4afa35a18b3b` | Projection, Meow rebuild and recovery, LSP, generic matrix and documentation examples |
| Experimental macOS arm64 | `70f19381a6f0` | `82ffa58ae393` | Distribution, projection, Meow rebuild and recovery, semantic rename, cursor completion and signature help |

All 48 quick entries passed on both Windows and WSL across the final
runs and focused retries. On Windows a package upgrade reported host
error 5 during rename. The same test passed in a fresh directory without
a code change. On Linux the binding checker and an escaped diagnostic
expectation needed updates. The compiler accepted all 651 previously
valid standalone fixtures in the comparison set.

Windows also passed the package build and failure suite, installed
packages, 772 rejection checks, both installed VS Code extension hosts
and Meow source debugging. Linux passed the longer Phase 31, 32, 33,
34 and 36 checks, final values, the debugger engine inventory, Meow and
shared package integration and memory tests, compiler context isolation,
four resolved-program dumps and 871 diagnostic comparisons. Additional
Linux checks covered native records, constants, generated events,
resources, text replies, transfers, releases and stdlib distribution.
The Mac passed the merged pin freshness check.

The example suite executed 49 programs and 6 rejection cases on Linux.
It skipped 25 examples with external requirements. The generic matrix
accepted 622 inputs and rejected 1,273. No stress, live TCP or 10.10 rerun
was selected. Mobile devices, extracted release bundles and the complete
native matrix remain outside this evidence.

Move ownership out of identifiers. A developer should be able to rename
`person` without changing its lifetime. The compiler must still explain
who owns it, who can observe it, and when an observation can expire.

The [ownership review](ownership-syntax-review.md) is the case-by-case
specification for this work order. The [Meow adoption plan](../meow/plans/phase-45-adoption.md)
owns its rollout inside Meow. The [current handbook](../docs/language/principles.md)
governs until implementation ships. Keep Phase 44 qualification and release
holds independent. This plan changes no installed compiler, pins or public ABI.

## Delivery order

1. Freeze the current results and build the migration preview in 45.0–45.1
   while the old frontend can still resolve every legacy binding.
2. Stage 45.2–45.4 together. The new compiler needs its matching standard
   library before end-to-end comparisons can start.
3. Verify Meow, LSP, debugging and VS Code against that candidate in
   45.5–45.7. Repeat affected checks after any change to the candidate.
4. Complete 45.8 with one coordinated upgrade and a tested rollback.
   Keep the existing installation usable throughout.

## Target syntax

```text
import std.console { print };

class Person {
    string name;
    constructor(string name) { this.name = name; }
}

class Team<T : object> indexed {
    embed List<embed T> members;
    weak T get(int64 index) { return this?.members?.[index]; }
}

weak T first<T : object>(weak List<embed T> items) {
    return items?.[0];
}

void show(weak Person person) { print(person?.name ?? "absent"); }

void main() {
    own Person person = new Person("Ana");
    weak Person observer = &person;
    show(&person);
    show(observer);

    own Team<Person> team = new Team<Person>();
    team.members = new List<embed Person>();
    team.members?.add(new Person("Lin"));
    weak Person saved = team[0];
    show(first(&team.members));
    show(first<Person>(&team.members));
    team.members?.replaceAt(0, new Person("Sam"));
    show(saved);
}
```

The proposed program must print `Ana`, `Ana`, `Lin`, `Lin`, then `absent`.
Replacing Lin with Sam expires the saved handle. The example populates the
list before calling `first`. A live empty list still fails the bounds check.

**Baseline verified with current syntax.** On Windows x64 and Linux x64
through WSL, the packaged compilers from run `53103036364` produced those
five lines in a temporary `meo create cli roster` project. The test used
today's prefixes and explicit weak locals for the two projected inputs.
`check`, `build`, `build --debug`, `run` and both executables passed.
Changing the first call to `show(s_person)` failed in all three checking
and build paths. Both previously published executables remained intact and
ran again. Repeat this as a permanent paired test with the proposed syntax.

| Current declaration | Phase 45 spelling | Preserved contract |
|---|---|---|
| `int64 v_count` | `int64 count` | Value, including existing copy and cleanup rules |
| `final string v_title` | `final string title` | Contextual `final`, values only |
| `Person s_person` | `own Person person` | One permanent root, initialized in its own slot |
| `static Person s_defaultPerson` | `static own Person defaultPerson` | Lazy isolate-local root, no reassignment or transfer |
| `Person w_view` | `weak Person view` | Non-owning observation, can expire |
| `Person e_lead` | `embed Person lead` | Child owned by its parent, fresh creation or clearing |
| `Person _e_lead` | `embed Person _lead` | Privacy remains independent of the role |
| `List<embed Person> w_people` | `weak List<embed Person> people` | Weak access to a list that still owns its people |
| `weak Person find(Person w_input)` | `weak Person find(weak Person input)` | Existing result qualifier appears once |

Only change the spelling where the role is already legal. A missing qualifier
requests a value. A class, interface or collection cannot silently become
a value or acquire a default owner. Keep the leading private underscore,
`protected` and existing visibility rules. No new `private` keyword.

### Weak observations

**Check the result of the complete operand.** Prefix `&` forms a weak handle
to an eligible root or embedded slot. Preserve the referent, nested type,
identity, lifetime origin and source range. Produce no C address, writable
reference, hidden clone, transfer, promotion or lifetime extension.

| Source or operation | Require |
|---|---|
| Owner to weak destination | Explicit `&person`, `&Store.person`, `&team.lead` or `&(parent?.lead)` in initialization, assignment, fields, arguments, returns and weak stores. An absent child gives null. |
| Already weak | Pass weak names, weak fields, legal weak results and observed elements directly. Reject `&observer` and `&people[i]`. |
| Owner receivers and tests | Keep direct `.` and `[i]`, iteration, null/type tests and existing receiver access. Retain `?.` and `?.[i]` on managed weak and embedded receivers. |
| Final operation after indexing | `show(team[i])` takes the weak result. `show(&(team[i]?.lead))` projects an embedded field. A weak field uses `show(team[i]?.lead)`. |
| Weak keys and values | For two owner sources write `links[&key] = &person` and `links.insert(&key, &person)`. Apply the same check independently to both positions, including lookup and removal. |
| Composite expressions | Check each `switch` and `??` result arm, preserving control flow and reachability. Require projection at owner sources. Preserve legal casts, narrowing and alias origins. No projecting the whole join, cast, call, constructor, lambda, null or value. |
| Restricted operations | Keep named weak-local requirements such as class copy with its explicit fallback and matching value lists for `swapContents`. A projection alone cannot replace a required local. |

Allow direct `show(&person)` where an ordinary weak argument is legal.
Still reject `show(person)`. Treat projection like computing an explicit weak
temporary **at that point in evaluation order**. A receiver or later argument
may invalidate it. Do not insert a temporary before a guarded operation or
evaluate an operand twice.

### Specialized declarations

The following are proposed spellings for less common cases. Validate these
against their current contracts in 45.0 before freezing the grammar.
See [type capabilities](../docs/language/type-capabilities.md) for allowed positions.

| Family | Migration decision |
|---|---|
| Closures | `own Reader reader = ...` owns an environment. `Reader handle = reader` and, where permitted, `weak Reader view = reader` copy callable handles. Keep `embed Reader callback` and explicit creation. Preserve Phase 41's explicit handle at call sites. Reject inline capturing arguments, passing owners and `&reader` as a shortcut. |
| Tasks and isolates | Keep `own Task<T> job = async { ... }` and `own Isolate<T> worker = isolate { ... }`. Use `&job` for a supported weak observation. Preserve permitted embedded slots and existing `await`, capture, return and cancellation rules. |
| Channels | `own Channel<Row> queue`, plain `Sender<Row>` and `Receiver<Row>`, implicitly immutable initialized `ReceiveResult<Row>`. Endpoints retain direction and generation. No `&queue`. |
| Records | [Keep records simple](ownership-syntax-review.md#keep-records-simple). Public values such as `record Point { int32 x; int32 y; }`, positional construction and supported `embed` collections. Preserve deep channel snapshots, C export checks and reply rows independently. No `&point`, object graphs, user-generic record arguments, methods or new storage permissions. |
| Scoped buffer | `own NativeBuffer data` and `weak NativeBuffer view = data` preserve the special scoped alias. Use an explicit alias or compatible parameter at Meo calls. Keep `const weak NativeBuffer` shared reads, mutable exclusivity, direct buffer access and all escape checks. No general object projection here. |
| Resources and replies | `weak NativeResource<release>` and its `const` form retain exact-contract forwarding or null only. No weak resource local or `&resource`. Keep `const weak NativeView` reply-only, and existing `c_reply` modifiers once. |
| C adapters | Preserve `own NativeBuffer` export parameters as adapter-owned copies. Distinguish `c_array_inout weak List<T>` and related exported arrays from `c_in T[]` and native imports requiring original storage. Keep `unsafe`, explicit `transfer`, release predicates, writable copyback and C symbol spelling. |
| Errors and patterns | `catch (Failure error)` binds an immutable exception. Proposed `case is weak Dog dog` binds a weak match in a statement or expression. `case is Dog` remains a test. Preserve guards, visibility and scope. |

## 45.0 — Establish the baseline and resolve discrepancies

1. Record the source commit, compiler and stdlib hashes, host toolchains,
   package locks, debug-map version, extension version and prior pin per host.
   Keep a verified old installation and matching source for comparison.
   Follow the [verification guide](../docs/internals/verification.md).
2. Start with the [measured baseline](ownership-syntax-review.md#coverage-and-limits)
   at `d639864a`. Reproduce the six [known discrepancies](ownership-syntax-review.md#differences-to-resolve).
   Record original and corrected expectations separately.
3. Keep rejection of bare embedded arguments. Repair the two stale positive
   fixtures with explicit weak locals, retain their original negative cases,
   and reach the intended setter and iteration checks. Use a bounded offline
   mutation case for the latter. A stress execution requires a separate request.
4. Align the interface row, boundary-record `message` wording and generic
   traversal examples with tested contracts. Record the built-in map change
   as intentional tightening. Preserve acceptance of migrated programs with
   explicit projection. Never relax method calls to match bare indexed stores.
5. Freeze a rule-to-test table covering every row of the review and the
   [semantic owner map](../docs/internals/semantic-analysis.md). Record the
   owner, source location, old and new spelling, positive and negative test,
   expected diagnostic or observable result and affected consumers. Mark
   spelling-only differences separately from deliberate acceptance changes.
   Require an explicit disposition for every prior failure or exclusion.

A read-only scan at that commit found 1,844 tracked `.meo` files. Of these,
1,716 matched `(?<!\w)(_?)([vswe])_(\w+)` and 680 contained two different
spellings with the same stripped name. These are file-level candidates,
including comments, strings and unrelated scopes. Recount at implementation
time. The scan cannot resolve symbols or authorize replacements.

**Exit** — A reproducible baseline, agreed grammar including special cases,
a compatibility policy and a test for each risk. Unknown differences block
the affected migration.

## 45.1 — Prepare a safe source migration

Use the last prefix-aware frontend to resolve old sources and produce a
reviewable edit plan. Build this capability before removing prefix parsing.
Keep it available as a versioned upgrade utility for existing projects.
The recommended transition uses an explicit old-source conversion step and
a separate staged build of the new compiler. The shipping compiler has one
grammar. Never guess a language version per identifier or retry a failed
parse with different ownership semantics.

1. Read the complete project through the existing module and package plans.
   Collect declaration identities, binding roles, references, named labels,
   overrides, interface implementations, module aliases and source ranges.
   Include import forms, interpolation expressions and multiple source files.
   Record unresolved sites in unused generic bodies, conditional sources,
   invalid fixtures and generated text for targeted conversion. Do not force
   new instantiations or silently leave unvisited code behind.
2. Plan each declaration and use together. Generate explicit `&` only on
   eligible sources feeding weak destinations. Retain existing weak locals
   and evaluation order. Avoid inlining, moving, adding copies or removing
   scopes. Preserve comments, ordinary literal text, Unicode, line endings,
   source encoding and visibility. Handle actual template producers separately.
3. Resolve collisions in scope. Check reserved/contextual names, newly
   private names, inherited members, bound labels, shadowing and overload
   selection. For example [Meow SDK services](../meow/src/services/api.meo)
   uses `s_record` and `w_record` together. Use `own json.Document document`
   and `weak json.Document documentView = &document`. Rebind every use.
   Public renames require a mapping for downstream callers. Never guess
   an external label, exported field or native name.
4. Make preview the default. Show path, span, old/new name, inserted role
   or projection, API implications and conflicts. Stage changes in an
   isolated tree. Check input hashes again before applying, fail on edits
   made since preview and recover on interruption. Prove rollback, no
   writes on rejection and idempotence against a completed migration.
   Preserve unrelated user edits and report ambiguous cases explicitly.
5. Compare old and new resolved targets with the rename mapping. Check
   signatures, named arguments, access, storage, dispatch and lifetime
   origins. Convert deliberate rejection fixtures by hand when needed so
   their first failure is still the rule under test. No repository-wide
   search-and-replace, implicit edits on build, or rewriting cached packages.

Document how to upgrade applications, path dependencies and published
packages together. Package authors ship compatible revisions. Consumers
select those revisions through normal lock updates. Diagnose an incompatible
dependency with its path and recovery steps. Keep the previous toolchain
and lock set usable until the whole graph passes.

**Exit** — Preview, conflict, stale-input, failure recovery and second-run
tests pass on real projects, including public labels across package boundaries.

## 45.2 — Make the frontend authoritative for written roles

- In [frontend](../compiler/src/frontend), parse a declaration role with its
  own span, separate from the identifier, type and visibility. Use one
  declaration lookahead for `own`, `weak`, `embed` and contextual `final`.
  Keep user types, functions, members, C tags, labels and calls named like
  contextual words valid wherever unambiguous. Preserve Unicode and
  reserved-name rules. Prefix-looking text has no ownership meaning.
- Replace `parser_has_prefix` and role tests on identifier strings across
  names, statements, declarations, external declarations,
  generic signature probes, constraints, deferred bodies, field scans and
  switch patterns. Do not classify a forward-declared named type as a
  record or class by its variable name. Resolve named types before checking
  role eligibility. Keep existing restrictions on bare names and module
  names separate from ownership. Use the same parsing policy for LSP recovery.
- Cover module and class finals, static and instance slots, parameters,
  constructors, optional `required` markers on named parameters, lambdas,
  callable signatures, catch bindings, both loop slots, patterns, tasks,
  isolates, aliases and imported/qualified specializations. Keep existing
  modifier order and applicability. Consume the role before generic pattern
  inference. Distinguish outer roles from nested `weak` and `embed`.
- Parse prefix `&` at unary precedence after postfix member access, calls
  and indexing. `&team.lead` means `&(team.lead)`. Keep `(&team)?.lead`
  distinct. Preserve binary `&`, `&&`, flags, bound intersections,
  parenthesized expressions and diagnostics for incomplete input.
- Keep a dedicated expression node through analysis. Retain the identifier
  range for navigation and rename, the modifier or operator range for
  diagnostics, and the full expression for lowering and source maps.
  Reject missing, duplicated, contradictory and misplaced roles at the
  first meaningful span. Offer a specific correction when it is provably safe.

**Exit** — All declaration sites produce the same role facts, including
imported and later-defined types. Test old-looking names with different
explicit roles, invalid forms and incremental recovery. No prefix fallback.

## 45.3 — Enforce ownership once and preserve runtime behavior

Follow [Phases 41–43](phase-43.md) and the
[review's owner boundaries](ownership-syntax-review.md#one-owner-for-each-decision).
Keep invocation state in `CompilerContext`. Retain public compiler API,
callback lifetimes, source-map compatibility, C99 and Clang/LLD.

| Decision | Implementation owner and required change |
|---|---|
| Legal storage, observation and result role | [Capabilities](../compiler/src/sema/sema_capabilities.c) resolves type, slot role, expression result, projection permission and any restricted access. [Lookup](../compiler/src/symbols/sema_lookup.c) may expose embedded storage for an index. Never use that alone as the result role. |
| Assignment and calls | [Destinations](../compiler/src/sema/sema_destinations.c), [arguments](../compiler/src/sema/sema_arguments.c) and [collection calls](../compiler/src/sema/sema_collection_calls.c) consume the same checked source facts. Remove early spelling tests. Apply checks to constructor, named, virtual, interface, generic, callable and custom indexer inputs as well as built-in keys, stores and searches. |
| Generic shape | [Types](../compiler/src/types/sema_types.c), [inference](../compiler/src/sema/sema_inference.c) and [specialization](../compiler/src/sema/sema_specialization.c) retain nested type, role and nullability per edge. Keep used-specialization checking, existing unused-declaration checks, constraints, budgets and overload priority. |
| Flow, effects and escape | Teach [lifetime analysis](../compiler/src/sema/sema_lifetimes.c), [path traversal](../compiler/src/sema/sema_paths.c) and existing flow, final, capture and effect checks about projection. Propagate origins through aliases, casts, joins, loops, calls, generic forwarding, method references and suspended frames. Keep unrelated weak targets distinct from owned children. |
| Evaluation and cleanup | [C lowering](../compiler/src/codegen/c) consumes checked roles and uses the existing weak-handle operations. Stage and release temporaries on every exit. Preserve operation-specific revalidation, copyback, destruction and allocation-failure behavior. Change readable [runtime](../runtime) sources only if required. |
| Exception messages | Resolve the string message field once, using `message` after migration of `v_message`. Feed the same field and ordinal to [throw emission](../compiler/src/codegen/c/emit_c_struct.c) and [debug metadata](../compiler/src/codegen/c/emit_c_debug.c). Cover absent, wrong-type, literal, computed and rethrown messages. |

Preserve unique lexical and static roots, immutable bindings, protected
and private access, `this` and `super` rules, construction and destruction
safety, explicit copying, partial initialization, deterministic unwind and
native release. No new implicit value conversion, address, owner result or
managed move. Keep `final` checks before lowering, including indirect writes,
receiver mutations, native copyback and nested record fields.

### Mandatory adversarial cases

Apply the full [generic](ownership-syntax-review.md#generics) and
[collection matrix](ownership-syntax-review.md#indexing-collections-and-iteration).
Run positive, rejection and repair variants for each applicable case.

- Compare concrete, explicitly specialized and inferred calls. Cover named
  bounds, intersections, interfaces in weak positions, invalid embedded
  interfaces, inherited methods, callable aliases and iterable cursor pairs.
  A weak view of `List<embed T>` cannot substitute for `List<weak T>`.
- Distinguish copied values from weak element reads. Exercise nested
  `rows[i]?.[j]`, optional receivers, side-effecting indexes, missing keys,
  checked bounds, nullable values, all valid map key/value role combinations,
  weak sets, embedded set algebra and both weak-collection disabling switches.
  Preserve getter visibility, setter checks and indexed `??=` rejection.
- Exercise growth, shifts, replacement, clear, owner death, address reuse,
  weak-key cascades, aliased mutation and automatic pruning in nested loops.
  A later argument that clears a list must expire the previously selected
  child. Skip dependent work when an optional receiver disappears.
- Reject known-dead returns through `&local`, embedded fields, generic helpers,
  custom getters and bound callables. Retain valid caller-owned observations
  passing through local weak collections. Check both branches of joins.
- Reject `&localOwner` inside a closure that would capture the owner.
  Test captured precomputed weak handles, inline lambda rejection, atomic
  restrictions, cancellation, exceptions, `await`, isolate separation and
  channel snapshots. Keep mutable versus shared native alias restrictions.
- Compare check, emitted C, release, debug and live execution on each relevant
  route. Require unchanged numeric and floating-point semantics, visible
  side effects, cleanup and first diagnostic after source-range translation.

**Exit** — No type, ownership, release or lifetime decision depends on the
identifier spelling in the new compiler. Every changed decision has a named
owner and a passing negative control.

## 45.4 — Migrate the standard library and every source producer

Stage 45.2–45.4 together so the first runnable candidate has a matching
stdlib. Implement tooling against the same candidate. Requalify pins after
the last compiler, driver, runtime or library input changes.

1. Convert `stdlib/`, built-in declarations, defaults, tests and providers.
   Increment `MEO_STDLIB_REVISION` in [standard_packages.h](../compiler/src/standard_packages.h)
   from the then-current revision (70 at baseline). Update the package
   manifests, [provider index](../stdlib/providers.toml) and
   [default bindings](../stdlib/default-bindings.toml) in step. Verify
   installed and embedded imports, selective names, `std.*` and `builtin.*`.
2. Update [regex generation](../scripts/generate_regex_unicode.py) before
   regenerating its Meo output. Run `python scripts/embed_basic.py` and
   `python scripts/sync_toml.py --check`. Regenerate readable runtime
   fragments through their normal generator if changed. Build the C compiler
   in an isolated installation and verify it with
   `python scripts/distribution.py --verify <install> --source-root .`.
   Reject mismatched old/new compiler and stdlib pairs.
3. Update [project templates](../driver/common/commands/cli_commands.c),
   [the test entry point](../driver/test/test_command.c), CLI help, diagnostic
   suggestions, examples, optional [AI CLI experiments](../experiments/cli/ai)
   and fixture strings in Python, C, JSON, Markdown and shell sources.
   Exercise `create cli`, `create package` and `create lib` separately.
   Preserve package/library distinctions, test discovery and interpolation.
4. Migrate [bindgen](../tools/bindgen/README.md), its inputs and the
   [binding author](../tools/bind/README.md). Generate `data.meo` and
   `template.meo` through the migrated generator, verify `--check` and
   rebuild with [build_bind.py](../scripts/build_bind.py). Audit native and
   Objective-C generators, schemas and parity fixtures. In particular remove
   role inference from `text_records` and resource-group field strings in
   both Meo and Python validators. Retain exact C contracts.
5. Protect existing C/C++ consumers. [Header emission](../compiler/src/codegen/c/emit_c_library.c)
   and [managed helper naming](../compiler/src/codegen/c/library_plan.c)
   depend on record field spelling. Preserve published names as literal
   identifiers where required, independent of role. Never strip imported
   native members or symbol aliases. Compare unchanged clients, declarations,
   helper names, ABI version, offsets, alignment, size, release behavior
   and output on failure. Any unavoidable ABI change is a separate decision.
6. Rebuild the [shared package tool](../tools/packages/README.md) in Meo
   using the staged compiler and matching candidate pin. Test both front
   ends, protocol 1, local Git sources, dependency diagnostics, offline
   restore and rollback. Leave package management outside compiler analysis.

**Exit** — A clean staged installation generates, builds and runs current
projects. Repeated generation is clean. Test installed stdlib packages,
generated bindings, native clients and project creation from the new bundle.

## 45.5 — Adopt the candidate in Meow

Follow [Meow's independent checklist](../meow/plans/phase-45-adoption.md).
Migrate its Meo sources, host declarations, packages, SDK recipes that emit
source, templates, applications, docs and tests. Verify installed operation
with bundled Meo and source development with the bounded pin cache.
Do not introduce language policy, alternate build pipelines or platform
recipes into the other product.

**Exit** — Both entry points use the same compiler facts and package tool.
A stale pin, interrupted update or incompatible dependency cannot damage the
last working installation. Final pin promotion waits for 45.8.

## 45.6 — LSP, formatting and developer commands

- Project checked roles into [analysis](../compiler/src/core/analysis.c)
  and [LSP](../driver/lsp). Keep declaration/reference occurrence roles
  separate from ownership. Preserve the public compiler API, protocol,
  UTF-8 source spans, UTF-16 client ranges and token legend. Never retain
  pointers across invocations.
- Use one signature and type renderer for diagnostics, hover, completion,
  signatures and inlay information where supported. Distinguish
  `own List<embed Person>`, `weak List<embed Person>` and a weak element.
  Test `people[i]?.`, `team.members?.[i]`, `(&person)?.`, generic bounds,
  incomplete edits, invalid then repaired code, overloads and imported aliases.
- Replace [rename prefix checks](../driver/lsp/lsp_rename.c) and
  [cursor probe text](../driver/lsp/lsp_cursor.c). Rename the identifier
  alone. Rebind affected files including unopened and unsaved documents.
  Reject scope, visibility, label or target changes. Update named argument
  uses and keep comments, interpolation text and modifiers intact.
- Verify navigation, references, workspace search, diagnostics, code
  actions, document changes, cancellation, cache reuse and restart.
  Ensure [formatting](../driver/common/source_format.c) is idempotent and
  preserves `&` grouping, `&&` and generic bounds. No automatic migration.
- Keep commands on the existing package plan, build lock and publication
  path. Compare `check`, `build`, `run`, `test`, `debug`, LSP and raw
  compilation on the same source. Reject stale launches after failed builds.

**Exit** — The first diagnostic and selected symbol agree across compiler,
CLI and LSP after every valid, broken and repaired edit.

## 45.7 — Debugging and VS Code

1. In [debug maps](../compiler/src/debug) and [C debug emission](../compiler/src/codegen/c/emit_c_debug.c),
   choose addresses by checked storage and binding identity. Remove prefix
   tests that can drop suspended locals or mislabel [weak callable slots](../compiler/src/codegen/c/emit_c_task_graph.h).
   Preserve actual user names, scopes, shadowing and original source ranges.
   Verify synthetics, generic instances, copyback, stop locations and old-map
   corruption/version handling. Keep compiler temporaries hidden.
2. Use [DAP](../driver/debug) to verify breakpoints, stepping, stack frames,
   locals, captures, ownership trees, static roots, native descriptors,
   exceptions and task pages. Observe a child before and after replacement
   and a parked task across weak expiry, cancellation and resume. Invalidate
   stale references. Keep [Watch](../driver/debug/debug_evaluate.c) read-only.
   Support existing safe paths with renamed identifiers. Explicitly refuse
   unsupported projection, calls, custom indexing or dereference. Never
   fall back to executing source or evaluating arbitrary LLDB expressions.
3. Update the [compiler vocabulary](../compiler/src/frontend/lexer_vocabulary.h)
   and [TextMate generator](../scripts/generate_meo_textmate.py), including
   contextual `final`. Regenerate the grammar and run its `--check` mode.
   Update [VS Code](../editors/vscode) snippets, configuration, help,
   walkthroughs and fixtures where applicable. Keep language decisions in
   Meo. Test lexical fallback alongside semantic highlighting.
4. Package a fresh VSIX. Exercise installed extension hosts with a clean
   profile on Windows and Linux. Include F2 and undo, hover, completion,
   diagnostics, Test Explorer, launch, terminal arguments, stepping and
   expired references in Meo and Meow workspaces. Verify the selected
   compiler, adapter and original sources. Report macOS editor evidence
   separately.

**Exit** — A live editor can edit, build and debug the migrated generic
team example and a Meow project. Rejected edits neither launch the last
executable nor replace its maps. Asset-only tests cannot close this gate.

## 45.8 — Verify, document and promote together

Start with the [test placement guide](../tests/README.md#where-to-add-a-regression)
and resolve current commands through `python -B tests/run.py --list`.
Use the [installation guide](../docs/getting-started/installation.md)
for the selected host. Run Windows x64 first and Linux x64 through WSL
second. Serialize compilations and retain the Windows guard. Stop on an
alarm. Qualify experimental macOS arm64 and any affected platform-specific
workflow separately. No stress, live TCP or 10.10 rerun without an explicit
request.

| Evidence | Required checks |
|---|---|
| First candidate | Lightweight tier with the matching compiler, Clang and candidate pin. Architecture audit, compiler context reuse, source ranges, release manifest, generated inputs and test inventory checks. |
| Language and memory | `phase30`, `phase31`, `phase32`, `phase33`, `phase34`, `phase36`, `ownership-expressions`, `factoring-rules`, `weak-collection-switches`, generic matrix, records, final values, native contracts, rejection and runtime inventories. Promote the review's temporary cases into permanent project tests before relying on them. |
| Tooling | `lsp-server-core`, `lsp-navigation`, `lsp-cursor`, `lsp-presentation`, `lsp-rename`, `lsp-reuse`, `debug-map-contract`, `meo-editor-assets`, engine tier including ownership, closures, exceptions, tasks and Test Explorer, `vscode-lsp-host` and `vscode-debug-host`. |
| Distribution | `stdlib-distribution`, installed package tests, `bindgen`, native ABI clients, [shared package suites](../tools/packages/tests/test_inventory.json), [Meow acceptance](../meow/plans/phase-45-adoption.md) and extracted-bundle tests. Recheck clean upgrade, incompatible pair and rollback. |

Use these Windows commands with the candidate installed at the indicated
location. Substitute the corresponding installation and tools on Unix.

```text
python -B tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/infrastructure/check_architecture.py
python -B tests/language/variables/final_tests.py --compiler dist/meo.exe
python -B tests/language/records/struct_data_tests.py --compiler dist/meo.exe
python -B tests/language/generics/generic_matrix.py --compiler dist/meo.exe
python -B tests/stdlib/packages/installed_packages_tests.py --compiler dist/meo.exe
python -B scripts/check_docs.py
python -B tests/documentation/handbook.py
python -B scripts/check_doc_examples.py --compiler dist/meo.exe
```

For each migrated rule, create a real `meo create cli` project and exercise
the relevant command. Compare accepted outputs, exit codes, evaluation
order and diagnostics against the old baseline. Include debug and release,
repair, single and persistent allocation failures, cancellation and retry.
Require zero live tracked allocations and resources on success and failure.
Check that rejected builds preserve previous executables, libraries, headers,
debug maps and locks. Compare analysis latency, compiler memory, repeated
builds and debug inspection against equivalent input. Investigate regressions.

Migrate current language, memory, interop, concurrency and tooling docs,
[the symbol index](../docs/language/symbols.md), examples, migration guide,
README files, `AGENTS.md` and [documentation checks](../scripts/check_docs.py)
together at cutover. Keep historical evidence recognizable. Add an automated
check for residual prefix policy and old generated snippets. Review literal
ABI names, intentional negative tests and migration inputs separately.
Verify a second source migration proposes no edits.

**Completion** — Attach a per-host report with baseline and candidate
identities, rule coverage, intentional source changes, commands, artifacts,
passed, failed, skipped, unsupported and unrun checks. Require zero
unexplained deltas and all mandatory gates green. Promote matching compiler,
stdlib, tools, Meow pins and extension as a coordinated change. Verify the
three platform ZIPs and one Linux-built VSIX. Retain the previous matched
set for rollback. Update both roadmaps and implementation status only with
evidence. A public release remains a separate decision.
