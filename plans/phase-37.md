# Phase 37 — Test cleanup, organization and coverage

> **Status:** completed with verification notes · **Authority:** work order · **Owner:** compiler and verification

## Implementation record

The [test guide](../tests/README.md) maps topics, old names and commands.
See the [inventory](../tests/test_inventory.json), [selection and execution](../tests/support/runner.py),
[checker](../tests/check_inventory.py) and [reviewed paths](../tests/asset_review.json).
The starting evidence below predates the migration.

### Changes and dispositions

- Preserved all 191 original inventory IDs and their order. Added two quick
  entries for registration checks and disposable negative controls. Eleven
  commands now target relocated implementations. The other original command
  arrays are unchanged. Legacy script paths still work for workflows,
  release tooling and manual callers. There is one shared executor.
- Moved seven suites into subject directories. The nullable and generic
  case arrays are identical to their originals, including ordering, IDs,
  baseline columns and expected diagnostics. Each now lives beside its
  harness. Other suites are accessible by topic through the inventory.
  Kept shared inputs, platform trees, editor projects, native baselines
  and documentation benchmark evidence at their established paths.
- Extracted CLI invocation, project publication, rollback, native delivery,
  toolchain selection, runtime ledgers, allocation sweeps and compiler
  arena checks into support modules. Retained compatibility imports for
  older suites. Four language suites share the same two-profile publication
  helper. The runner controls cover invalid selections, missing sources,
  invalid gates, stale exceptions, argument boundaries and first failure.
- Repaired [native iteration and borrowed frames](../tests/interop/practical.py).
  The full pre-change command on both hosts stopped at frame line 8 before
  the already identified list argument. Its range and read-only variants
  referenced a former buffer name. Both now exercise the actual borrowed
  view. Keep the original strong list call for the explicit Phase 18 mode
  and as a rejection on the current compiler. Its positive counterpart
  passes a weak view and returns 42.
- The Windows native project matrix exposed direct strong arguments in
  [resource flow cases](../tests/interop/resources/native_resource_flow_tests.py).
  The first named call failed before testing the closed handle. Corrected
  named, callable, interface, virtual and ordinary calls with explicit weak
  views. Preserved the existing resource diagnostics and native borrows.
- Retired only `tests/fixtures/reject_generic_struct_managed_type.meo`
  and its registration. The surviving [string case](../tests/language/generics/invalid/reject_generic_struct_string_type.meo)
  had identical bytes and the same unmanaged-value expectation. Checked
  the rejection driver and the Phase 11 manifest readers. Recover either
  original from the starting revision below. No distinct assertion was
  removed.

### Ownership review

The test tree grew from 2,458 to 2,477 tracked or proposed files. The
new support modules, wrappers, controls and documentation account for
the growth. Of the original 112 entry points without a direct inventory
command, 68 have candidate consumers and 44 have explicit review notes.
The static report traces 2,152 assets and lists 325 exceptions. These
include 154 directory-staged inputs and 25 marked unverified. Keep
standalone probes and unresolved inputs until their callers and host
requirements can be demonstrated. An indirect reference alone does not
prove execution. The report is reproducible with the command in the
test guide. Do not overwrite the decisions from a generated scan.

### Verification record

The original quick tier passed in order on Windows x64, then WSL Linux
x64. Both used development Meo with library revision 70, Windows bundled
Clang 23.1.5 and Ubuntu Clang 21.1.8 respectively. The original full
native practical test failed on both hosts as described above. The
post-change runs used the same hosts in the same order, with serialized
compiler access and a fresh Linux installation. Run times are single
observations, including command setup.

| Quick tier | Windows x64 | WSL Linux x64 |
| --- | ---: | ---: |
| Before, 40 commands | 290.6 s | 64.1 s |
| After, 42 commands | 332.1 s | 68.8 s |


Both hosts passed the following post-change checks.

| Group | Evidence per host |
| --- | --- |
| Runner | 42 quick commands, explicit nullable topic and Phase 36 ID, legacy entries, inventory validation and four runner control groups |
| Language | 88 semantic, 92 nullable and 163 generic projects, 24 ownership/native rejection cases, channel and final suites |
| Rejections | 711 individual inputs, one multi-file case and 60 module cases |
| Native | Current practical callbacks, resource flow and project analysis (91 diagnostics and 47 acceptances each), direct and dependency projects, native delivery and author review |
| Memory | Class-copy fault sweeps, single and persistent allocation denial, compiler cleanup and recovery, zero final tracked bytes in audited cases |
| Infrastructure | Architecture, distribution, documentation controls, representative examples and link checks |

The Windows native project failure was rerun successfully after the
fixture correction. The nullable suite was repeated through the new
runner after factoring out publication. No outstanding failure remains
in the selected runs. The comparison between the original and final
inventory checks command IDs and selection, not timing parity.

**Scope limits.** No Phase 18 compiler comparison, historical rerun,
live TCP, stress, 10.10, interactive desktop, device or macOS run was
performed. The existing 25 setup-dependent documentation examples remain
outside the quick sample. The full inventory includes opt-in commands and
specialized platforms. The results above apply to the named groups only.
The unchanged platform-specific suites retain their original locations.
Follow up the unresolved asset list before any further retirement.


## Objective

Make it easy to find the tests for a Meo rule, run the relevant cases and
tell whether an old test still protects current behavior. Repair proven
drift first. Move files in small, reversible batches. Preserve meaningful
coverage, diagnostic quality, memory checks and historical comparisons.

Follow [AGENTS.md](../AGENTS.md), the [rule hierarchy](../docs/language/principles.md#which-rule-governs)
and the [verification guide](../docs/internals/verification.md). This work
covers test infrastructure, fixtures, documentation and their callers.
It grants no change to language semantics, compiler behavior, C ABI,
library revision, package locking or release criteria. Escalate genuine
rule conflicts with a minimal reproducer and the relevant approval.

## Starting evidence

The read-only audit used revision `c7c2083be069d257255f70e6244a5f8891240fc2`.
Recount at implementation time and explain changes.

| Measure | Observed | How to interpret it |
| --- | ---: | --- |
| Tracked files under `tests/` | 2,458 | Includes baselines, tooling and data |
| Files under `tests/fixtures/` | 2,123 | Includes 1,572 Meo files and 79 Python files |
| Python files under `tests/harness/` | 285 | 85 filenames start with `phase` |
| [Inventory](../tests/test_inventory.json) entries | 191 | 40 quick, 52 manual, 99 across other tiers |
| Python harness files named directly by inventory commands | 158 | Several commands can use different modes of one script |
| Scripts with `__main__` and no direct inventory entry | 112 | Candidates for tracing through other callers |

All literal test paths checked in inventory commands existed. The audit
did not establish how many tests are obsolete. No deletion quota applies.

**Confirmed failure.** The [ordinary iteration fixture](../tests/interop/practical.py)
expects `total(s_values)` to print 42. A disposable Windows CLI project
failed both check and build at line 14 with a strong-argument diagnostic.
Binding `List<int64> w_values = s_values;` and calling `total(w_values)`
passed check and build and printed 42. The same script also serves a
Phase 18 comparison. Preserve that distinction during repair.

## 37.1 Establish a reproducible baseline

- [x] Record revision, host, installed compiler and library versions, Clang
  path, selected suites, elapsed time, case IDs, results and first failures.
  Use an ignored evidence directory per host and run. Keep tracked expected
  results separate from generated logs.
- [x] Start with the current quick tier on Windows x64, then WSL Linux x64.
  Record its ordered command expansion and compare it with the inventory.
  Capture focused before-results for each later migration batch.
- [x] Enumerate tracked files with `git ls-files tests`. Trace literal paths,
  Python imports, subprocess calls, generated fixture names, glob patterns,
  manifests, templates, includes and working-directory assumptions.
  Start with [runtime case selection](../tests/runtime/cases/run_runtime_cases.py)
  and its [case manifest](../tests/runtime/cases/runtime_cases.json). Resolve
  `FixtureRoot`, shared probes and alternate source roots.
- [x] Include callers outside tests. Inspect GitHub workflows, release and
  packaging scripts, editor tasks, documentation links, AGENTS instructions,
  platform drivers and manual commands. Distinguish directly runnable tests,
  imported helpers, transitive suites and data-only inputs.
- [x] Generate a review table with path or case ID, subject, owning command,
  call chain, host, prerequisites, tier, expected outcome, rule or historical
  revision, classification, evidence and proposed action. Derive the table
  from tracked sources. Keep only non-derivable decisions in maintained data.

**Exit:** Every tracked file and each of the 112 candidate entry points has
an owner or an explicit unresolved reason. Missing static references and
unavailable hosts alone cannot establish dead code.

## 37.2 Classify cases and protect historical evidence

Classify individual modes or cases when a file has mixed purposes.

| Classification | Required action |
| --- | --- |
| Current | Retain a live route to the rule and regression |
| Stale expectation or setup | Reproduce, establish the approved behavior and repair the fixture |
| Historical | Record the comparison revision, command, prerequisites and reason to keep it |
| Duplicate candidate | Compare observable assertions and failure paths before consolidation |
| Obsolete | Document the retired contract, all callers checked and remaining coverage |
| Unverified | Preserve the case with the missing evidence and next verification step |

- [x] Separate old compiler comparisons from current success and rejection
  cases. Review `native-practical-baseline`, `phase20-baseline` and
  `native-objc-baseline` individually. A baseline can still verify a current
  platform contract. Keep live reference data in `tests/baselines/`.
- [x] Preserve intentional rejection coverage for removed syntax, forbidden
  owners, invalid nullable reads and outdated manifests. For example,
  inspect [struct removal and class tests](../tests/language/records/struct_data_tests.py)
  case by case. Keep a successful control beside each rejection family.
- [x] Protect original benchmark questions, measured answers, manifests and
  logs under [documentation fixtures](../tests/documentation/navigation/README.md).
  Preserve original IDs and the meaning of historical baseline columns.
  Never regenerate a reference merely to match the compiler under test.

**Exit:** Every proposed retirement has reviewable evidence. Historical
comparisons cannot be selected accidentally by the current default suite.

## 37.3 Repair current fixtures before moving them

- [x] Split the current and historical ordinary-iteration inputs in the
  native practical harness. Keep the Phase 18 source and expected callback
  behavior available through its explicit comparison mode. Test the current
  weak call, the rejected direct strong call and valid ordered reduction.
  Do not report the historical mode as passed without its compiler.
- [x] Recreate the failure in a real `meo create cli practical` project.
  Verify check, release and debug builds, output 42, first diagnostic and
  source location, unchanged published artifacts, no stale launch on failure
  and successful recovery. Keep native provider and raw C checks intact.
- [x] Search Python strings, generated projects, JSON case bodies, standalone
  Meo files and editor fixtures for older assumptions. Review each match
  against its declared expectation and run its owning harness where possible.

| Area | What to verify |
| --- | --- |
| [Arguments](../docs/language/type-capabilities.md#passing-arguments) | Ordinary functions, methods, constructors, generics and callables accept compatible values or weak views. Reject direct strong and embedded arguments, including optional field reads. Preserve receivers, weak results, fresh insertion and explicit C contracts. |
| Classes and records | Removed ordinary structs, class and record separation, endpoint storage, guarded top-level record receives and C layouts |
| Nullable and final values | Stable promotion, invalidation, switch fallbacks, nested writes, list mutation and native copyback |
| Collections and static state | Used specializations, weak storage versus search, expiry, aliasing, iteration and per-isolate state |
| Memory and concurrency | Cleanup on success and failure, unsafe boundaries, atomic dispatch, cancellation, provider acknowledgement and shutdown |
| Tooling and packages | Current commands, manifests, package paths, installation assumptions, diagnostic spans, rollback, LSP and debugger behavior |

- [x] Keep separate tests for analysis, emission, real execution and editor
  behavior where they can disagree. Do not replace a specific diagnostic
  with an arbitrary nonzero exit. If the compiler contradicts an approved
  rule, preserve the failing reproducer and file the discrepancy separately.

**Exit:** Each repaired case has before-and-after evidence. No unrelated
expectations change in the repair batch.

## 37.4 Extract shared support

- [x] Map the public helpers and callers before changing import paths.
  Start with [project invocation](../tests/interop/resources/transfer.py),
  [allocation audits](../tests/language/classes/dispatch.py) and
  [publication checks](../tests/support/rollback.py).
  Then review [native authoring](../tests/interop/bindings/native_author_tests.py),
  [generation](../tests/interop/bindings/native_generation_tests.py) and
  [native projects](../tests/interop/projects/native_project_tests.py).
- [x] Move common code into `tests/support/` by responsibility. Separate
  child-process execution, project setup, compiler invocation, assertions,
  allocation auditing, publication rollback and native toolchain setup.
  Keep domain-specific expectations in the suite that owns the rule.
- [x] Preserve argv boundaries, paths containing spaces, environment,
  working directory, timeouts, stdout and stderr, exit codes and first
  failure evidence. Cover temporary directory cleanup and repeated invocation.
  Keep expected-error assertions separate from unexpected tool failures.
- [x] Make importing support side-effect free. Exercise direct script and
  runner invocation from a clean checkout. Avoid dependency cycles and
  reliance on ambient `PYTHONPATH`. Migrate one helper family at a time.
- [x] Compare prior and new outcomes on a successful CLI project, a
  rejected replacement, a provider failure and an allocation-denial case.
  Keep narrowly scoped forwarding imports while callers migrate.

**Exit:** Migrated suites depend on support modules for shared mechanics.
Support modules do not import executable suites. No loss of first-error,
tracked-allocation or rollback evidence.

## 37.5 Organize by subject

Proposed destinations follow the topic a maintainer would search for.
Create directories as cases move into them.

```text
tests/
  README.md
  run.py
  test_inventory.json
  support/
  language/
    ownership/  nullable/  classes/  records/
    generics/   collections/  expressions/
  memory/
  concurrency/
  interop/
  stdlib/
  compiler/
  runtime/
  tooling/
  platform/
  integration/
  documentation/
  baselines/
  historical/
```

| Batch | Pilot migration | Required comparison |
| --- | --- | --- |
| A | [Phase 33](../tests/language/nullable/promotion.py) and [nullable data](../tests/language/nullable/promotion.json) | Quick subset, all project IDs, raw diagnostics, imported cases and allocation checks |
| B | [Phase 36](../tests/language/ownership/arguments.py), [Phase 34](../tests/language/generics/collection_arguments.py) and class/record suites | Weak call boundaries, native parity, collections and static access. Preserve shared case IDs across topics. |
| C | Memory, concurrency, compiler and runtime probes | Allocation modes, channels, effects, fixture roots and host adapters |
| D | Native, standard library and integration suites | Headers, provider paths, package inputs, generated projects and installed tools |
| E | Tooling, platform and documentation workflows | Direct calls, VS Code assets, workflows, release checks and handbook links |

- [x] Keep single-suite fixtures beside their owner. Give shared fixtures
  one stable path. Use topic tags for cross-cutting coverage instead of
  duplicating a test. Retain established platform and VS Code layouts where
  moving them adds risk without improving discovery.
- [x] Preserve case IDs, command IDs and comparison keys. Record a compact
  old-to-new path map. Update callers, import roots, relative includes,
  fixture discovery, workflows, links and expected diagnostics in each batch.
  Keep a thin wrapper for documented legacy commands until callers migrate.
- [x] Compare selected IDs and outcomes before and after every move. Keep
  mechanical relocation separate from edits to test meaning. If a batch
  loses coverage, revert that batch or restore its previous entry point.

**Exit:** A maintainer can locate a test by subject, original command ID
or old phase number. Every moved file has a verified consumer.

## 37.6 Consolidate duplicates and retire obsolete code

- [x] Use content hashes and normalized case bodies to identify candidates.
  Compare rule, input, mode, host, assertions, failure reason, expected
  location, cleanup and recovery. Matching source text alone is insufficient.
- [x] Preserve distinct project, raw interface, diagnostic, editor, runtime,
  platform, fault-injection and baseline contracts. Parameterize compatible
  cases while keeping failures attributable to the original ID.
- [x] For each removal record the retired path or ID, former purpose, proof
  of retirement or surviving replacement, callers updated, validation run
  and recovery revision. Remove only reviewed cases. Keep unresolved cases
  visible. Never silently skip an expensive or failing test.
- [x] Remove temporary wrappers only after checking documented commands,
  external consumers and workflows. Keep historical instructions tied to
  their source revision when they depend on an old checkout.

**Exit:** Every lost ID is explained by a recorded retirement or replacement.
No current rule, platform or failure mode loses its only regression.

## 37.7 Provide one inventory-driven runner

Extend [the inventory](../tests/test_inventory.json) and reuse the command
expansion in [run_quick.py](../tests/run.py). Provide one
execution implementation with a compatible legacy entry point.

```text
python -B tests/run.py --list
python -B tests/run.py quick
python -B tests/run.py language ownership
python -B tests/run.py language nullable --list
python -B tests/run.py memory
python -B tests/run.py concurrency
python -B tests/run.py interop
python -B tests/run.py --id phase36
```

- [x] Retain existing IDs, tier, targets, prerequisites, cost, rule links,
  expected outcomes and argv arrays. Add structured subject tags, lifecycle,
  fixture ownership and special execution requirements where needed.
  Migrate schema readers together. Avoid a second command catalogue.
- [x] Define selection precisely. Default to quick. A subject alone selects
  its quick tests. Allow explicit tier and ID selection, with intersecting
  filters, stable inventory order and one execution per ID. List mode shows
  matched commands, exclusions and prerequisites without launching tools.
  Unknown IDs, incompatible filters and empty execution selections fail.
- [x] Keep manual evaluations, historical comparisons and restricted
  workloads out of automatic execution. Require an explicitly selected
  compatible compiler for historical runs. Never infer stress, live TCP or
  10.10 authorization from a broad tier or subject selection.
- [x] Preserve compiler, Clang, install, scratch, editor and evidence options.
  Keep compilation serialized and package locks intact. Stop on an alarm.
  Record requested, selected, passed, failed, skipped, unsupported and
  unrun IDs separately. A missing mandatory prerequisite cannot produce a
  green run. Preserve the first failure log and propagate the failing exit.
- [x] Test selection and argument forwarding with harmless fake commands.
  Also run a real CLI project through both entry points. Compare quick
  expansion, working directory, output, failure propagation and evidence.

**Exit:** Existing quick commands still work. A topic run and an explicit ID
run select the intended cases without invoking unrelated or restricted work.

## 37.8 Prevent drift and document maintenance

- [x] Add a deterministic inventory checker to quick verification. Validate
  unique IDs, tiers, topics, targets, placeholders, executable paths, fixture
  references, aliases and nonempty selections. Check paths on a case-sensitive
  host. Permit explicit reviewed ownership for dynamically selected data.
- [x] Report unregistered runnable scripts, unowned fixtures, stale exceptions,
  missing consumers and historical cases in default selections. Start
  ambiguous findings as review items. Fail on confirmed broken references
  and new unclassified files once the initial inventory is reconciled.
- [x] Add negative controls using disposable trees with a missing fixture,
  renamed script, duplicate ID, unknown placeholder, invalid filter,
  forbidden default selection and failing child process. Prove the checker
  catches each defect and accepts a valid indirect fixture.
- [x] Write `tests/README.md` with a subject index, common commands, placement
  rules, prerequisites, evidence locations and how to add a project regression.
  Update the verification guide, contributor links, CI and the roadmap.
  Explain the manual tier and the difference between archived comparisons
  and active platform reference data.

**Exit:** Adding a test has one documented workflow. The quick tier detects
broken registrations without requiring a historical compiler or live service.

## 37.9 Verify and close

Run each applicable group sequentially on Windows x64 and then Linux x64
through WSL. Use the [installation guide](../docs/getting-started/installation.md)
and [platform matrix](../docs/internals/platforms.md#current-platform-matrix).
Use matching installed host paths on Linux. These are the current entry
points for the baseline and compatibility checks.

```text
python -B tests/run.py --list
python -B tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/infrastructure/check_architecture.py
python -B tests/language/variables/final_tests.py --compiler dist/meo.exe
python -B tests/language/semantic_rules.py --compiler dist/meo.exe
python -B tests/language/nullable/promotion.py --compiler dist/meo.exe
python -B tests/language/generics/collection_arguments.py --compiler dist/meo.exe
python -B tests/language/ownership/arguments.py --compiler dist/meo.exe
python -B tests/interop/practical.py --compiler dist/meo.exe
python -B scripts/check_docs.py
python -B tests/documentation/handbook.py
```

- [x] Run the new checker, runner controls, affected suites and every
  migrated current command under its applicable prerequisites. Compare
  actual case selections and assertions, including tests nested in other
  commands. Explain all deltas. Run example checks for changed examples.
- [x] Verify zero tracked live allocations on success, rejection and
  allocation failure. Confirm release/debug rollback, first diagnostics,
  no stale execution and later successful rebuilds.
- [x] For host-specific moves, run affected host checks and portable
  controls on the other host. Use the designated macOS host when applicable.
  Keep unavailable hardware, SDKs, editor sessions and historical compilers
  visible as unverified. Leave dependent migrations open when evidence is
  missing. Exclude stress, live TCP and the 10.10 rerun without explicit
  user authorization.
- [x] Publish before-and-after counts, ownership gaps, retained exceptions,
  repairs, replacements, retirements, elapsed quick time and per-host
  outcomes. Identify the first failing command and recovery action for any
  remaining issue. Update this work order, the plans index and roadmap.

**Completion:** Every tracked test asset has a documented purpose or a
reviewed disposition. Every current suite is discoverable. No unexplained
coverage loss, broken active entry point or unverified changed host is
reported as complete.
