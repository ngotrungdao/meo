# Phase 35 — Documentation consolidation and maintenance

> **Status:** completed · **Authority:** work order · **Owner:** documentation and tooling

## Implementation record

The [handbook](../docs/README.md) owns current guidance. The work order
below preserves the original estimates and decisions for review.

| Measure | Before migration | Result |
| --- | ---: | ---: |
| All files in the handbook | 252 | 105 |
| Markdown files | 178 | 105 |
| Markdown lines | 96,343 | About 19,400 |
| Roadmap lines including this milestone | 8,368 | Under 50 |
| Longest language page | 5,129 | 470 |

The original file estimate was low. The separate native binding, platform
and application guides keep specialized setup out of the core references.
The C export guide remains above 500 lines so layout, versioning and
release obligations stay together.

### Reader checks

Start each route at the [task index](../docs/README.md#find-a-topic).

| Question | Path through the handbook | Evidence |
| --- | --- | --- |
| How do I run Meo? | [Installation](../docs/getting-started/installation.md) to [first program](../docs/getting-started/first-program.md) | CLI creation, build, arguments, debug build and test discovery |
| Is this read safe? | [Nullable values](../docs/language/nullable.md) to [flow analysis](../docs/internals/semantic-analysis.md) | Stable and invalidated proofs |
| Can I store null? | [Collections](../docs/language/collections.md) to [ownership](../docs/memory/ownership.md) | Weak insertion rejected, lookup allowed, expired key removed |
| Why did inference fail? | [Generics](../docs/language/generics.md) to [type capabilities](../docs/language/type-capabilities.md) | Explicit and inferred calls |
| Can I send this object? | [Channels](../docs/concurrency/channels.md) to [records](../docs/language/records.md) | Sender mutation after snapshot |
| Who releases a handle? | [Native resources](../docs/interop/native-resources.md) to [cleanup](../docs/memory/cleanup.md) | Native consumers, interruption and allocation probes |
| Where should I investigate a diagnostic? | [Compiler map](../docs/internals/compiler.md) to [diagnostic tracing](../docs/internals/semantic-analysis.md#trace-a-diagnostic) | First diagnostic and source location |

### Corrections and recovery

- Ordinary calls in examples now use weak views for borrowed objects.
  The compiler rejected strong arguments in sorting, smart-cast and
  caller-owned result programs. The ownership rule stays unchanged.
- The standard package index covers 27 manifests. The release site reads
  the provider revision. The console manifest now matches revision 70.
  Catalogue snapshots keep their original version and require local paths.
- Nine native JSON baselines moved without content changes to
  [tests/baselines/native](../tests/baselines/native). The original revision
  and instructions for recovering older evidence are in the
  [roadmap](../docs/roadmap.md#finding-earlier-evidence). Historical Phase 11
  comparisons require the matching archived installation and records.
- [Release notes](../docs/internals/releases.md#handbook-links-after-the-reorganization)
  give replacement destinations. No public redirects were deployed.

### Verification results

Windows x64 ran first, followed by a fresh Linux x64 build in WSL.
The interrupted Windows quick run was repeated from the beginning.

| Check | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Quick tier, architecture and distribution | Passed | Passed |
| Handbook links, navigation, metadata and negative controls | Passed | Passed |
| CLI examples | 46 outputs and 3 intended rejections passed | 46 outputs and 3 intended rejections passed |
| Deliberately wrong expected output | Detected | Detected |
| Regex tutorial and package regression suite | Passed | Passed |
| Sample recipes, Nuklear and LVGL fixture generation and consumers | Passed | Passed |
| Native discovery, authoring, generation, queues and installed binding tool | Passed | Passed |

The Windows release-site build also verified local HTML link targets.
No failing checks remain. The snippet runner classifies 106 excerpts and
skips 25 programs with host, provider, package or service prerequisites.
These counts exclude them from the 49 checked projects. The standalone
queue suite skipped its optional prebuilt widgets archive on both hosts.
The installed binding suite built widgets and verified eight queued clicks,
rejection of the ninth and zero live entries on each host.

No macOS, hardware, desktop interaction, stress, live TCP or 10.10 rerun
was performed. A passing snippet does not validate every surrounding
statement or every supported configuration. No language change or new
design decision was required. The original checklist follows as a record
of scope. Consult the handbook for current procedures.

## Goal

Make [the documentation index](../docs/README.md) the starting point for a
new user, a compiler contributor or an AI agent. A reader should find a
rule, a working example and the relevant implementation or tests without
knowing when a feature shipped. A maintainer should be able to change a
rule in one place.

Track delivery in the [roadmap](../docs/roadmap.md#documentation-consolidation).
Follow [AGENTS.md](../AGENTS.md) and the [V1 rule hierarchy](../docs/language/principles.md#which-rule-governs).
Preserve that hierarchy throughout the migration. This plan authorizes no
change to language behavior, ownership, runtime, compiler API, ABI, package
revision or platform support. Documentation tooling, test data paths and
their consumers are in scope.

## Starting point and success measures

The initial review counted 252 files under `docs/`, including 172 in
`records/`, 36 guides, 23 language files, nine architecture files, six
history files and six files at the top level. The count includes data
files. Recount before migration and compare like with like at sign-off.

| Measure | Initial review | Target |
| --- | --- | --- |
| Files under `docs/` | 252 | Roughly 70–90 useful files |
| Roadmap | 8,350 lines before adding this milestone | Under 300 lines |
| Largest language reference | 5,129 lines in `syntax.md` | Prefer fewer than 500 lines per topic |
| Historical material in current reference paths | Mixed with active guidance | No dependency on retired prose |
| Authority for each rule | Often split across pages | One authoritative location |
| Navigation | Phase and feature names mixed together | Task and topic names throughout |
| Example verification | Limited | Complete programs and intended failures tested |

Size targets guide editing. Preserve necessary contracts, edge cases and
examples even when they justify a longer page. Do not split a coherent
reference simply to meet a line count.

### Findings to resolve first

| Finding | How to settle it |
| --- | --- |
| The collections overview mentions weak null defaults and resizing. | Compare supported operations with the built-in method table, runtime behavior and Phase 34 fixtures. Distinguish nullable values, weak storage and identity lookup. |
| Release guides mention Git dependencies while the package driver rejects direct Git dependencies. | Verify the supported snapshot workflow and direct dependency diagnostic. Distinguish installing Git for a workflow from manifest support. |
| The specification opens with a Phase 7.9.10 review and points to old records. | Extract the governing hierarchy and current approvals. Move review-specific context out of the reading path. |
| The status guide mixes past library revisions and current support. | Derive current claims from manifests, installed packages, verification and the platform matrix. Keep version history separate. |
| The index sends readers to `urgent_refactor.md`. | Reconcile outstanding obligations with this plan and update scripts that require the old file before retiring it. |

## Proposed structure

Paths in this section are destinations. Confirm the final names against
the inventory. Give each directory a short `README.md` and use lowercase,
hyphenated topic names for individual pages.

```text
docs/
  README.md                 status.md                  roadmap.md
  getting-started/
    installation.md         first-program.md           projects.md
    examples.md
  language/
    principles.md           lexical.md                 types.md
    variables.md            nullable.md                operators.md
    control-flow.md         functions.md               closures.md
    classes.md              interfaces.md              records.md
    generics.md             static.md                  collections.md
    iteration.md            strings.md                  exceptions.md
    modules.md              type-capabilities.md
  memory/
    ownership.md            lifetime.md                copying.md
    cleanup.md              unsafe.md
  concurrency/
    async.md                tasks.md                   isolates.md
    channels.md             atomic.md                  cancellation.md
  stdlib/
    packages.md             console.md                 filesystem.md
    process.md              networking.md              regex.md
    ...additional pages based on actual package names
  interop/
    c-import.md             c-export.md                native-types.md
    native-resources.md     callbacks.md               native-packages.md
    binding-tools.md
  tooling/
    cli.md                  dependencies.md            testing.md
    debugging.md            formatting.md              vscode.md
  guides/
    migration.md            gui.md                     sdl.md
    nuklear.md              mobile.md                  ...task guides
  internals/
    compiler.md             semantic-analysis.md        code-generation.md
    runtime.md              driver.md                   debugger.md
    lsp.md                  platforms.md                verification.md
    contributing.md         releases.md                 documentation.md
```

Keep active work orders under `plans/` after migration. Keep machine-readable
test inputs under `tests/baselines/` when they belong to the test suite.
Create directories only when they have real content.

## Navigation and authority

The root index should offer three short paths. New users can install Meo
and run a first project. Language users can look up a rule or package.
Contributors and agents can follow a rule to implementation and tests.
Use the same topic table for humans and agents. Link to it from the
repository README and AGENTS.md rather than maintaining separate copies.

| Task | Start here | Related reference |
| --- | --- | --- |
| Choose `v_`, `s_`, `w_` or `e_` | `memory/ownership.md` | `memory/lifetime.md` |
| Understand `final` and nullable promotion | `language/variables.md` | `language/nullable.md` |
| Copy a class or expose a weak view | `memory/copying.md` | `language/classes.md` |
| Use generic collections | `language/generics.md` | `language/collections.md` |
| Reason about static initialization | `language/static.md` | `concurrency/isolates.md` |
| Send a record | `concurrency/channels.md` | `language/records.md` |
| Review native ownership | `interop/native-resources.md` | `memory/unsafe.md` |
| Diagnose a compiler mismatch | `internals/semantic-analysis.md` | `internals/verification.md` |

Preserve the following distinctions in page metadata and the index.

- **Approved rules.** Language, memory, concurrency and interop references
  own their respective semantics. Principles preserve precedence and the
  scope of approved exceptions. The capability table owns cross-type
  combinations and links to the explanations.
- **Implemented behavior.** Package references describe verified APIs.
  Internals describe the implementation. Status summarizes support and
  limitations and links to the authoritative platform matrix.
- **Usage.** Guides teach tasks with examples and link to rules. A tutorial
  cannot introduce a new conversion, lifetime or ownership exception.
- **Planning.** The roadmap owns priorities and unresolved decisions.
  Work orders describe proposed or authorized changes. Neither establishes
  shipped behavior by itself.

### Standard page pattern

Start with a descriptive title, status, authority and owner. Follow with a
short explanation, syntax and a minimal example. State the rules and allowed
combinations, then explain relevant ownership, lifetime and failure behavior.
Show invalid examples with the expected diagnostic and a corrected example.
Finish with related topics and focused evidence links. Omit irrelevant
sections. Prefer tables for comparisons and short examples for behavior.

Aim for 30–100 lines per directory index, 80–200 per introductory guide,
100–350 per reference and 200–500 for complex topics or architecture pages.
Use stable heading links and descriptive names. Avoid repeating API lists,
version numbers and platform claims across guides.

## 35.1 Inventory and dependency analysis

- [x] Inventory tracked and untracked documents, root work orders, generated
  indexes, historical data and auxiliary files. Identify generated sources
  and the commands that regenerate them.
- [x] Create a reversible migration map. Record source path and heading,
  disposition, destination and anchor, incoming references, unique rules,
  evidence or limitation IDs, verification and recovery location. Allow one
  source to split into multiple destinations.
- [x] Classify each item as keep, rewrite, split, merge, relocate or delete.
  Search Markdown, scripts, CI, tests, package tooling, editor assets and
  release workflows for paths, including paths assembled at runtime.
- [x] Compare the existing inventory and move maps with the live tree.
  Review `urgent_refactor.md`, `struct_class_redesign.md` and Phases 30–34.
  Identify decisions or outstanding obligations that exist only there.
- [x] Record conflicting statements with the approved rule, implementation,
  smallest reproducible case, observed result and proposed resolution.
  Flag unresolved design conflicts for review. Do not silently adopt a
  compiler bug as the specification.

**Exit criterion** Every source has a disposition, every required consumer
is identified and unique content has a destination or a recovery plan.

## 35.2 Establish the structure and migration rules

- [x] Create the indexes, page template, topic ownership table and contributor
  instructions. Start with one complete pilot topic such as collections.
- [x] Update the document checker early so new directories receive current
  metadata, link and navigation checks during migration. Keep the old
  hierarchy and entry points working until their replacements are available.
- [x] Move in topic-sized batches. Write and verify each destination, update
  incoming references, check links, then retire the superseded source.
  Keep an explicit list of externally published URLs needing a redirect or
  migration note. Avoid permanent duplicate pages.

**Exit criterion** A reader can navigate the pilot topic from the root,
find its governing rules and reach its tests without historical context.

## 35.3 Consolidate the language specification

- [x] Extract durable principles and the rule hierarchy from
  `master-specification.md` and `specification.md`. Map every major section
  of `syntax.md` into a topic before removing the monolith.
- [x] Merge the overlapping material on types, variables, functions,
  closures, operators, control flow, iteration, strings and modules. Give
  classes, interfaces, records, generics, statics and nullability their own
  focused references. Reconcile the capability table with each topic.
- [x] Check Phase 30–34 decisions against implementation and regression
  evidence. Cover class and record separation, restricted C layouts,
  visibility, final writes, nullable storage versus presence, generic
  constraints, used specializations and isolate-local static initialization.
- [x] Document list, map and set operations by operand role. Include
  nullable keys, weak storage, null searches, embedded identity updates,
  set destinations and optional receiver evaluation. Use the Phase 34
  regression cases as worked examples.

**Exit criterion** Every current rule has a primary reference. No rule
depends on reading a retired specification, roadmap or phase record.

## 35.4 Consolidate memory and concurrency

- [x] Define ownership roles, transfer boundaries, weak expiry, embedded
  lifetime, copying and cleanup. Distinguish ordinary weak references from
  weak collection storage. Show legal and rejected ownership transitions.
- [x] Trace normal returns, exceptions, constructor failure, allocation
  failure, cancellation and shutdown through the runtime and tests.
- [x] Separate unsafe operations, atomic restrictions, task capture,
  suspension, isolate boundaries and channel snapshots. Document which
  values can cross each boundary and which facts need revalidation.
- [x] Extract current rules from concurrency audits and phase guides.
  Keep measured performance claims tied to their actual host and workload.

**Exit criterion** Readers can determine who owns a value, when it expires,
what can cross a boundary and how cleanup works from current references.

## 35.5 Consolidate standard library and interoperability

- [x] Build the package index from current manifests, exported declarations
  and installed packages. Verify revision 70 at the start of migration and
  use the installed revision as the source of truth if it has advanced.
- [x] Replace wave and phase navigation with package names. Verify signatures,
  result ownership, exceptions, host prerequisites and availability. Keep
  old signatures only in clearly identified migration examples.
- [x] Split native documentation by import, export, ABI types, resources,
  callbacks, package delivery and binding tools. Preserve release obligations,
  callback lifetimes, pointer restrictions and cleanup contracts.
- [x] Cross-check examples against actual package sources, C headers and
  relevant interoperability tests. Keep generated artifacts reproducible.

**Exit criterion** Users can find an API, its ownership contract and a
tested example without knowing a release wave or phase number.

## 35.6 Consolidate tooling and practical guides

- [x] Establish one installation guide. Verify the first project from a
  clean directory with create, build, run, test and debugging workflows.
- [x] Check CLI options, manifests, locks, offline operation and dependency
  workflows against actual commands and diagnostics. Label proposals clearly.
- [x] Separate user testing from compiler verification, debugger usage from
  debugger internals, and editor setup from language-server architecture.
- [x] Consolidate GUI, SDL, Nuklear, mobile and deployment guides. Keep
  supported, experimental and unsupported hosts distinct.

**Exit criterion** A new developer can complete the documented workflow
using only the current entry points and the stated prerequisites.

## 35.7 Consolidate implementation documentation

- [x] Trace the driver, package lock, compiler context, parser, semantic
  passes, generic specialization, ownership and effects, C lowering,
  runtime, cleanup and atomic publication.
- [x] Map each subsystem to source entry points, invariants, relevant tests
  and common failure modes. Explain the boundary between semantic decisions
  and code generation.
- [x] Extract implemented debugger and LSP architecture from their roadmaps.
  Move future work and outstanding limitations to the short roadmap.
- [x] Maintain one platform matrix and one verification guide. Keep release
  procedures, distribution checks and contributor instructions discoverable.

**Exit criterion** A contributor can follow a feature from its language
rule to analysis, lowering, runtime and a focused regression test.

## 35.8 Retire legacy material safely

- [x] Move required evidence to its owning test suite. Phase 15 JSON files
  are read by native discovery, author, binding, event queue and generation
  harnesses. Update all readers and writers together. Compare file hashes
  for pure moves and verify the affected tests before removing old copies.
- [x] Preserve enduring decisions, open issues, limitation IDs and evidence
  needed for release or compatibility claims. Keep historical results tied
  to their original revisions. Remove obsolete memory-model drafts,
  duplicate specifications, old setup instructions and completed journals
  only after checking the migration map.
- [x] Inspect Git coverage before relying on history. Preserve untracked
  work orders and unique evidence in a recoverable location before removal.
  Keep anything with unresolved provenance until it has been reviewed.
- [x] Replace the roadmap with current priorities, planned work, open
  decisions, known limitations and a short recent-completions table. Move
  active plans under `plans/` and update the root entry points.
- [x] Review `scripts/check_docs.py`, `scripts/docs_inventory.py` and
  `scripts/apply_doc_metadata.py` before retiring old move maps, inventory
  files and `urgent_refactor.md`. The checker currently requires that work
  order and explicitly enumerates current directories.

**Exit criterion** No current workflow depends on a retired document.
Every deletion has a verified replacement or a documented reason and
recovery path. Test baselines retain their original meaning.

## 35.9 Automate maintenance

- [x] Extend `scripts/check_docs.py` to check links and anchors, directory
  indexes, reachability from the root, metadata, topic ownership, source
  paths, retired paths and stale phase navigation. Check revision claims
  mechanically where possible. Warn on unusually long pages.
- [x] Cover the repository README, AGENTS.md and active plans. Add negative
  tests for broken links, orphan pages, duplicate authorities and missing
  targets. Keep historical exceptions narrowly scoped until removal.
- [x] Add `scripts/check_doc_examples.py`. Distinguish runnable examples,
  expected rejections and explicitly partial snippets. Document the marking
  convention and required package, host and input metadata.
- [x] Create real temporary CLI projects for complete examples. Check
  working directory, arguments, output and exit status. For invalid examples
  assert the intended first diagnostic and source location. Report partial,
  unsupported and skipped examples separately.
- [x] Integrate fast structural checks and representative examples into CI.
  Register fuller verification in the test inventory. Document how to add
  a topic, update a rule, test an example and retire a page.

**Exit criterion** A deliberately broken link or example fails the correct
check. Automated checks complement manual semantic review.

## 35.10 Verify and publish

- [x] Reconcile the migration map against the final tree. Search for stale
  links, obsolete command names and missing decisions, including references
  outside Markdown. Check navigation from README.md and AGENTS.md.
- [x] Walk through installation, nullable promotion, weak collection
  storage, generic inference, isolate messages, native cleanup and compiler
  diagnostics as independent reader tasks. Record the paths used.
- [x] Run the quick tier first for implementation changes. Run Windows x64
  and then WSL Linux x64 sequentially with host-appropriate paths. Preserve
  the package guard and stop on an alarm. Run all consumers of moved data.

```text
python -B tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B scripts/check_docs.py
python -B scripts/check_doc_examples.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
```

The example checker is a proposed deliverable of 35.9. Use the current
[installation guide](../docs/getting-started/installation.md) and
[verification guide](../docs/internals/verification.md) until their replacements
are verified. Exclude stress, live TCP and the 10.10 rerun unless requested.

- [x] Publish before-and-after counts, tested examples, moved baselines,
  remaining conflicts and results by host. Separate passes, failures,
  skipped tests and unsupported checks. Record any outstanding links outside
  repository control.
- [x] Update the roadmap, root README and AGENTS.md. Retire the migration
  map and this work order only when their remaining decisions and evidence
  have durable homes.

**Completion criterion** The current documentation is navigable from a
single index, every rule has one owner, the supported examples and affected
tests pass, and no active consumer requires obsolete material.

## Maintenance after Phase 35

1. Change the authoritative reference and its examples with each approved
   language or API change. Link to it from related topics.
2. Keep permanent filenames independent of phase numbers and dates.
3. Keep proposals and implementation journals outside current references.
4. Keep machine-readable test data with its consumers.
5. Update navigation and verify examples in the same change as a new page.
6. Treat documentation and implementation disagreements as review findings.
   Preserve approved semantics until an explicit decision changes them.
