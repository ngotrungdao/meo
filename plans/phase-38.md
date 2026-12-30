# Phase 38 — Organize tests by feature and maintain their value

> **Status:** implemented with verification notes · **Authority:** work order · **Owner:** compiler and verification

## Goal

A maintainer or AI starting with a bug report should be able to find the
governing rule, nearest regression, place for a new case and smallest useful
command from [tests/README.md](../tests/README.md). They should need no
knowledge of phase numbers. Retire the two catch-all directories, repair
outdated tests, delete tests that no longer serve a purpose and add coverage
where a real regression could escape.

The user authorizes removing confirmed obsolete or redundant tests during
implementation. Make that decision per case using the evidence below.
Follow [AGENTS.md](../AGENTS.md), the [rule hierarchy](../docs/language/principles.md#which-rule-governs)
and [verification requirements](../docs/internals/verification.md). This
work changes tests and their consumers. A change to language behavior,
ownership, ABI or a release obligation needs its own decision.

## Starting point

Use the working tree after [Phase 37](phase-37.md#implementation-record).
Its changes were still pending at planning time. Capture the actual starting
revision and local changes before moving anything. Preserve unrelated edits.

| Observed in the working tree | Count | Consequence |
| --- | ---: | --- |
| Files directly in `tests/fixtures/` | 1,617 | Only three fewer than before Phase 37 |
| Top-level Meo inputs | 1,304 | 708 rejection, 506 runtime, 90 outside those two manifests |
| Python files in that directory | 75 | 74 contain `__main__`. Seven are directly registered. |
| Other top-level inputs | 238 | 159 C, 58 headers, 16 JSON, four C++ and one TOML |
| Files directly in `tests/harness/` | 290 | 286 Python files including seven compatibility wrappers |
| Phase-prefixed Python files there | 85 | Includes active suites, helpers and old drivers |
| Harness scripts inserting import paths | 42 | Establish a package entry point before relocation |
| Inventory commands | 193 | 42 quick commands, including two infrastructure controls |
| Paths in the Phase 37 review list | 325 | Includes 25 explicitly unverified inputs. Review each disposition. |

Counts describe files at one depth. They exclude nested projects and
alternate fixture roots. The previous rejection run exercised 711 individual
cases, a multi-file case and 60 module cases. The runtime manifest had 563
rows. File counts and case counts measure different things.

The checklist tracks migration work. A tilde marks partial evidence. See the [implementation record](#implementation-record) for execution scope and exceptions.

## 38.1 Establish the baseline and resolve ownership

- [~] Run the existing quick tier first on Windows x64, then WSL Linux x64.
  Save a fresh evidence directory for each run. Record compiler, library,
  Clang, host, command expansion, executed IDs, skips, failures and timing.
- [x] Save the current inventory report, runtime and rejection case lists,
  nested module roots, expected outputs, diagnostic locations and fixture
  hashes. Include tests embedded in Python, JSON and generated projects.
  Record which invocation selects each case, including quick subsets.
- [~] Trace paths in CI, release packaging, build tools, editor tasks,
  handbook links, AGENTS instructions, native includes, Python imports,
  subprocess commands and discovery patterns. Check both path separators.
  Exercise dynamic selection by logging actual source and provider paths
  during approved test runs. Do not infer execution from a text match.
- [x] Start with the 25 unverified paths, the 44 older harness entry points
  without a direct or inferred caller in Phase 37, and the 90 loose Meo
  inputs outside the two manifests. These groups can overlap. Inspect
  historical callers and removed features in Git where necessary.
- [~] Generate a migration report keyed by old path and stable case ID.
  Include owner, current rule or historical contract, caller, intended
  failure or success, execution mode, destination, disposition, evidence
  and outstanding prerequisite. Keep the report reproducible from the
  inventory and case manifests. Only maintain decisions that cannot be derived.

**Exit:** Every input and driver has a proposed home, a supported deletion
decision or a specific unresolved question. Each batch has a baseline
against which coverage can be compared.

## 38.2 Publish the placement and selection guide first

Make the test README the front door. Link it from AGENTS, contributor
documentation and the verification guide. Include the following decision
table, with links to actual suites and working commands as they migrate.

| When a change affects… | Put the regression under `tests/` in… | What to exercise |
| --- | --- | --- |
| An ownership argument, optional access or owner return | `language/ownership/` | Accepted weak view, direct owner rejection, call location, expiry |
| Nullable proofs, fallback or final writes | `language/nullable/` or `language/variables/` | Valid proof, invalidation, branch join and rejected write |
| Classes, records, generics, operators or collections | Corresponding `language/<feature>/` | Public rule, nearest boundary, applicable specialization and runtime result |
| Parsing, type resolution, diagnostics or lowering | `compiler/<stage>/` | Small source, first diagnostic and span, consistency across affected interfaces |
| Destruction, weak expiry, allocation or rollback | `memory/<feature>/` | Success, rejection, unwind, denial, retry and final tracked bytes |
| Tasks, async, channels, atomic or isolates | `concurrency/<feature>/` | Delivery or scheduling, forbidden operation, cancellation and cleanup |
| Imports, exports, resources, callbacks or binding tools | `interop/<feature>/` | Matching provider, rejected signature, copyback, release and ABI behavior |
| A library package | `stdlib/<package>/` | Installed package through a real client, failure and recovery |
| Runtime primitives or internal C machinery | `runtime/<component>/` | Low-level probe and public behavior where observable |
| CLI, package manager, debugger, LSP or editor | `tooling/<tool>/` | Actual tool request, result, errors and recovery |
| Several packages or an end-to-end application | `integration/<workflow>/` | User-visible workflow and published artifacts |
| A host-only adapter, SDK or device | `platform/<target>/` | Host contract and portable control, with explicit prerequisites |
| Handbook or test infrastructure | `documentation/` or `infrastructure/` | Positive example and a deliberately broken disposable control |

Choose one primary home by the behavior that would break. Add secondary
inventory tags for cross-cutting rules. An ownership bug exposed through
a map belongs with ownership if the map is only the reproducer. A map
replacement bug belongs with collections. Avoid duplicate copies in both.

- [x] For each subject publish the primary handbook rule, nearest suite,
  supported command IDs, quickest command, full command, host requirements
  and where to place inputs. Generate command listings from the inventory.
  Use short local READMEs only when setup or provider rules need explanation.
- [x] Document a contributor workflow. Find a nearby case, reproduce the
  bug, decide which observable contract is missing, add the smallest
  distinguishing case, run focused tests, then run relevant broader checks.
  Include a worked bug fix and a worked retirement.
- [x] Test the guide with tasks covering a nullable assignment, expired
  map key, cancelled receive, invalid C output, stale executable and broken
  editor diagnostic. From the guide, reach each owner and list a runnable
  command without searching for a phase number. Check the routes in CI.

**Exit:** The starting guide answers where to look, where to add a case,
what it must assert and how to run it. No proposed command appears as
available before it works.

## 38.3 Standardize suite layout and Python imports

Use feature directories as needed. Do not create empty directories to match
a diagram. A representative layout is shown below.

```text
tests/
  README.md
  run.py
  test_inventory.json
  check_inventory.py
  support/
  infrastructure/
  language/
    nullable/
      test_promotion.py
      cases.json
      valid/
      invalid/
      runtime/
  interop/
    resources/
      test_flow.py
      cases.json
      providers/
  compiler/
  memory/
  concurrency/
  stdlib/
  runtime/
  tooling/
  integration/
  platform/
  documentation/
  baselines/
```

- [x] Use descriptive names such as `test_promotion.py` and
  `expired_key_before_insertion.meo`. Keep case IDs stable. Use a local
  manifest when many cases share a driver. A small inline case can stay
  beside its assertion. Avoid one generic data directory for every feature.
- [x] Keep Meo inputs, expected results, headers, provider implementations,
  native consumers and project manifests beside their owning suite.
  Preserve directory-sensitive module trees as a unit. Store executable
  test drivers outside data-only directories. A Python program used as
  input to a test is data and needs an explicit consumer.
- [x] Use `tests/support/` for shared execution mechanics. Keep feature
  expectations in their owner. Share a probe across suites only when it
  has multiple real consumers, with an explicit owner and consumer list.
  Do not create `shared/fixtures/` as a replacement dumping ground.
- [x] Establish package imports and one runner bootstrap. Prefer
  module invocation from the repository root for migrated suites. Resolve
  resource paths from the owning module or declared root. Eliminate
  per-script `sys.path.insert`, fragile parent-depth assumptions and
  imports of unrelated executable suites. Avoid module names that shadow
  Python libraries. Keep module import free of compilation and file writes.
- [x] Preserve [the runner](../tests/run.py), original command IDs, argument
  boundaries, working directory, locks, first failure evidence and tool
  overrides. Accept legacy IDs as aliases where subject names replace
  them. One implementation executes each selected ID once.

**Exit:** A pilot suite loads from a clean checkout without ambient
`PYTHONPATH`, works from an absolute runner path outside the repository,
and finds its data on both required hosts, including a path with spaces.

## 38.4 Repair, remove and add tests during every batch

Review each group before moving it. Keep behavioral repairs, mechanical
moves and deletions separately reviewable.

| Finding | Required disposition |
| --- | --- |
| Valid test with obsolete setup or syntax | Fix setup. Prove it reaches its intended assertion. |
| Current rule with an obsolete expected result | Verify the approved change, reproduce and update the precise expectation. |
| Compiler or runtime disagrees with the approved rule | Retain a minimal reproducer and report the discrepancy. Do not bless the failure as correct. |
| Two tests cover the same contract and failure paths | Keep the clearer one, merge any distinct assertions and delete the redundant case and registration. |
| Retired behavior with no remaining contract or consumer | Delete the driver, exclusive data, registration and stale links together. |
| Test passes without exercising the subject | Replace with a meaningful assertion or delete it if the behavior is already covered. |
| Old comparison still needed for compatibility or release | Keep the smallest reproducible comparison with its required version, reason and explicit selection. |
| Missing host, tool or unclear caller | Trace further and record the blocker. Lack of execution alone is insufficient evidence for deletion. |

### Repair outdated code

- [~] Review ownership, old struct syntax, record eligibility, nullable
  promotion, static and generic calls, collection storage, native transfers,
  async cancellation, ABI layouts and package revisions. Check expected
  failures for the *first* real error. Preserve deliberate invalid syntax.
- [x] Inspect source generators and string replacements. Assert that a
  required substitution matched the intended number of occurrences.
  Replace chains of brittle substitutions with named inputs when useful.
  Use the Phase 37 borrowed-frame and resource-flow failures as examples
  of tests that stopped exercising the intended behavior.
- [x] Check hard-coded paths, stale tool flags, provider names, old working
  directories, OS assumptions, empty discovery, unchecked subprocesses,
  broad exception handling and assertions that only check a nonzero exit.

### Delete useless tests

- [x] Compare exact hashes, normalized cases and observed assertions.
  Check host, API, setup, diagnostic, cleanup, recovery and execution mode.
  A raw compiler check and a CLI rollback test can protect different
  contracts even if their source text is identical.
- [x] Remove confirmed dead or superseded tests during the batch. Do not
  move dead code into an archive. Prefer Git for retired source. Preserve
  rejection tests for removed syntax when rejection remains a public rule.
- [x] Record removed ID, former purpose, rationale, retained replacement
  or retired rule, affected callers and recovery revision. Check for orphan
  inputs after every deletion. Use a verified recovery copy for local work
  that has never been committed. Never auto-delete based on age or a scan.

### Add useful tests

- [x] Map each changed contract to its positive case, nearest negative
  boundary and applicable runtime, cleanup and recovery checks. Add a case
  for each verified gap. Extend the existing suite first. Avoid duplicates
  created solely to satisfy a count.
- [x] For user-facing changes or bug fixes create a real project with
  `meo create cli`, build it and exercise `meo run` or the affected CLI.
  Assert exit code, output, location, arguments and working directory as
  applicable. Retain raw and editor probes for their respective interfaces.
- [x] Pilot the gap review on weak argument eligibility, nullable proof
  invalidation, expiry during collection updates, guarded record receives,
  native callback bounds and rollback. Check current cases before adding
  variants. Include one combined case only when it distinguishes a failure
  that isolated checks miss.
- [x] Demonstrate test sensitivity using a prior failure or disposable
  broken input. For example, force a different earlier error, an empty
  case selection or a missing provider. The test must fail for the correct
  reason. Never weaken memory or diagnostic assertions to obtain a pass.

**Exit:** Every retained case has an explainable purpose. Every repaired
case reaches its intended operation. Deletions have evidence and new cases
demonstrate a specific gap they close.

## 38.5 Move the files in dependency order

| Batch | Scope | Required checks before proceeding |
| --- | --- | --- |
| A | Establish package imports, support helpers and root command resolution. Move test infrastructure controls. | Existing IDs, legacy entry points, clean imports, paths with spaces, first failure and alarm handling |
| B | Finish the Phase 37 pilots. Move remaining semantic case data, split mixed rule groups by subject and retire their wrappers after caller migration. | Preserve nullable, generic, ownership and semantic case IDs, quick subsets, diagnostic spans and both build profiles |
| C | Relocate 708 top-level rejection inputs by rule, then module and multi-file rejection projects. | Resolve every source explicitly. Compare rejection reasons, first locations, raw output preservation and case totals. |
| D | Relocate 506 top-level runtime inputs by subject, then alternate roots, shared probes and module dependencies. | Preserve all runtime rows, including multiple modes per source, compile flags, toolchain settings, expected output, scheduling and memory checks. |
| E | Classify the other 90 Meo files and move all 75 Python files from the fixture root. Pair JSON tables, C, C++, headers and provider data with owners. | Run affected package, resource, ABI, CLI and low-level suites. Verify generated and installed paths. |
| F | Migrate remaining phase, native, compiler, platform, LSP, debugger, package and integration drivers. Review all 61 nested fixture directories. | Verify inventory callers, subprocesses, host requirements, editor assets, packaging and release consumers. |
| G | Remove remaining compatibility redirects, unused helper modules, retired manifests and empty catch-all directories. | Scan active consumers, run negative controls, compare coverage and verify clean checkout operation. |

- [x] Handle overlaps once in the migration report. Start each batch with
  one representative feature. Compare before and after before moving peers.
- [x] Replace filename-derived paths with explicit portable relative paths
  in feature manifests. Preserve IDs as logical names independent of paths.
  Keep a common schema and loader for common case types. Use one source of
  truth for each expected result. Preserve exact source order in multi-file
  cases and avoid flattening provider directories.
- [x] Migrate both the runner and every manifest reader together, including
  subset selectors, sanitizer jobs, historic comparison tools still in use
  and the inventory checker. Preserve package resolution and adjacent-header
  behavior. Review relative paths inside the source programs themselves.
- [~] For each batch compare the selected IDs, skipped cases, expected and
  observed failures, outputs, profile coverage, allocations and runtime.
  Explain every difference. If a move changes behavior, restore the last
  working route for that batch and resolve the cause before continuing.

**Exit:** No loose inputs, executable drivers or redirects remain under
`tests/fixtures/` or `tests/harness/`. Every live suite has a descriptive
implementation name. Phase numbers may remain in historic IDs and provenance.

## 38.6 Update every caller and prevent the mess returning

- [x] Update repository commands, AGENTS, the handbook, test guide,
  contributor maps, CI, release scripts, installed editor tests, smoke
  runners, native tools and generated indexes. Review the six workflows
  identified in the audit individually.

| Workflow | Verify |
| --- | --- |
| [CI](../.github/workflows/ci.yml) | Quick commands, installed roots and portable paths |
| [Release](../.github/workflows/release.yml) | Packaged and extracted toolchains, paths and evidence |
| [Driver regression](../.github/workflows/driver-regression.yml) | Direct harness and fixture invocations, arguments and scratch directories |
| [macOS Clang](../.github/workflows/macos-clang-regression.yml) | Native inputs, Apple toolchain and references |
| [Android feasibility](../.github/workflows/android-feasibility.yml) | Cross-compiler setup and emulator prerequisites |
| [Candidate](../.github/workflows/candidate.yml) | Candidate selection, installation and rollback checks |

- [x] Prefer stable runner IDs in workflows. Retain direct low-level
  commands where their interface is under test. Update links in past work
  orders without changing measured history. Preserve frozen answers,
  historical logs, corpus hashes and source revision references.
- [x] Extend [inventory validation](../tests/check_inventory.py) to reject
  new files under retired roots, unowned inputs, missing or wrongly cased
  paths, duplicate IDs, broken aliases, missing providers, stale review
  entries and phase-named active implementations. Check for orphaned data
  after a command is removed, even if another document mentions the file.
- [x] Validate selection without launching the compiler. Add case listing
  and focused execution by stable case ID where the suite supports it.
  Make unsupported filters, ambiguous selectors and empty runs fail clearly.
  Preserve explicit gates for manual and restricted work.
- [x] Add disposable negative controls for each new rule. Include a harmless
  duplicate basename in two features, a Python input program, an indirect
  module import, a stale workflow path, a renamed case, a broken wrapper,
  a missing native header and a deliberately incorrect expected output.
  Confirm both rejection of broken examples and acceptance of valid ones.
- [x] Run the structural checks in the quick tier. Keep the exception list
  narrow, with a specific reason, owner and next check for each entry.
  Require explicit registration of new inputs. Do not rely on directory
  membership alone or regenerate exceptions to silence failures.

**Exit:** Creating another catch-all directory, losing a case or leaving
a stale active path produces a useful failure with the offending file
and the relevant owner or command.

## 38.7 Verify and close

Use the existing entry points below for the baseline. Confirm the evidence
directory exists before writing the report. Substitute installed host paths
on Linux. Update the documented commands as the migration proceeds.

```text
python -B tests/run.py quick --list
python -B tests/run.py quick --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe --evidence dist/phase38/windows-before
python -B tests/check_inventory.py --report dist/phase38/windows-before/routes.json
python -B tests/runner_tests.py
python -B tests/infrastructure/check_architecture.py
python -B scripts/check_docs.py
python -B tests/documentation/handbook.py
```

- [~] Rerun focused tests after each batch and all migrated current suites
  with their applicable prerequisites. Finish with a clean checkout run
  of the quick tier, inventory controls, full rejection driver, applicable
  runtime groups, language suites, memory audits, native project and
  resource-flow checks, package and distribution verification, editor
  controls, architecture and documentation checks.
- [x] Verify debug and release results, deterministic cleanup and zero
  tracked live allocations on audited success and failure paths. Test
  rollback of binaries, libraries and emitted C, no stale launch and a
  later successful rebuild. Keep the original error and evidence on failure.
- [x] Run Windows x64 and WSL Linux x64 sequentially. Preserve package
  locking, the single Windows guard and alarm handling. Test changed
  host-specific paths on the affected host, including the designated Mac
  when available. Keep unavailable SDK, hardware, historical and editor
  checks visible. Do not run stress, live TCP or the 10.10 rerun without
  explicit authorization. Listing a restricted test is not execution.
- [x] Publish results by host and batch. Include original and final paths,
  case and command counts, repairs, deletions and replacements, new tests
  and the gaps they cover, timings, failures, skips, unsupported targets
  and unresolved dependencies. Update the roadmap and work order.

### Completion criteria

| Measure | Required outcome |
| --- | --- |
| Active files in the two former catch-all directories | Zero. Remove both directories. |
| Phase-named active implementations and obsolete wrappers | Zero |
| Executable test drivers mixed into input-only directories | Zero |
| Broken active paths, duplicate IDs and unexplained coverage losses | Zero |
| Confirmed obsolete tests still parked for later cleanup | Zero |
| New tests and retained cases | Named owner, current purpose and repeatable selection |
| Unverified cases | Explicit reason and next action, with affected migrations left open |
| Maintainer navigation | Each guide exercise reaches a real suite, placement and command |
| Cross-platform evidence | Results reported separately for every required host |

A smaller test count is acceptable when duplicate or obsolete coverage
is removed. A passing run with missing cases is a regression. Close the
phase only when the evidence accounts for the difference.

## Implementation record

Started from c7c2083be069d257255f70e6244a5f8891240fc2 plus the pending
Phase 37 edits. The baseline includes those edits. Keep new placement
instructions in the [test guide](../tests/README.md). Use the
[inventory](../tests/test_inventory.json) for selection and the
[review list](../tests/asset_review.json) for exceptional dependencies.

### Coverage reconciliation

| Measure | Before | After |
| --- | ---: | ---: |
| Assets in the inventory report | 2,477 | 2,471 |
| Commands | 193 | 204 |
| Quick commands | 42 | 42 |
| Runtime rows | 563 | 564 |
| Individual, multi-file and module rejections | 711 + 1 + 60 | 711 + 1 + 60 |
| Paths requiring explicit review | 325 | 133 |

Both old roots were removed. The local migration report in
`dist/phase38/migration.json` compares each original path, hashes, old and
new candidate consumers and disposition. The snapshot, local rename maps
and logs are run evidence outside version control. Compare a fresh
`tests/check_inventory.py --report` with the manifests to audit the current
tree. The original command IDs remain in order. Runtime expectations and
prior source contents were compared separately from the new paths.
The rejection diagnostics, individual sources and module entry files
were checked against the baseline. Static consumer matches alone cannot
demonstrate that a test executed. Full per-process file tracing and
independent before/after timings for each move were unavailable.

| Old location or purpose | Current owner and decision |
| --- | --- |
| Loose runtime and rejection programs | Feature runtime and invalid directories. [Runtime](../tests/runtime/cases/runtime_cases.json) and [diagnostics](../tests/language/diagnostics/rejection_cases.json) own the selection tables. |
| Module projects, C providers and dynamic staging | Keep source trees intact. [Staged inputs](../tests/staged_inputs.json) and [cleanup groups](../tests/compiler/probes/cleanup_groups.json) record indirect consumers. |
| Seven redirects for channels, semantics, nullable, generics, argument rules, documentation and native integration | Use the inventory targets directly. Retired the quick launcher, rollback alias and support re-export as well. No command IDs removed. |
| enums_basic.c | Deleted unreferenced generated output. The enums_basic case compiles the Meo source. |
| phase9_contains_embedded.meo | Deleted redundant unchecked example. text-contains checks the direct operation and its result alongside the qualified spelling. |
| function_index.meo | Activated the previously unselected runtime case with result, allocation failure and retry checks. |
| final_compiler, reject_final_cycle and reject_final_field | [Final values](../tests/language/variables/final_tests.py) now exercises compiler cleanup for acceptance and rejection. Mutations must match once. |
| Old copyability and capture probes | Updated to the current record field and capture APIs. Exercise both a permitted nested collection and a rejected owning element. |
| Unregistered text, compiler and readiness probes | Seven text commands, runtime-emissions, resolved-program, effect-diagnostics and readiness-withdrawal. Select context-leaks with either frontend probe. |
| Linux sanitizer builder | Pass Clang explicitly and check the ASan symbol during build and execution. See the [offline recipe](../tests/README.md#linux-text-cleanup-under-asan). |

Consumer changes cover the six workflows above, build and packaging
scripts, mobile project references, the handbook and binding inventory.
Regeneration also refreshed stale hashes for bindings.render and
resources.byte_adapter. No language, ABI or standard library revisions
were required. Baseline-specific frontend comparisons keep their
historical input paths. The remaining manual checks list prerequisites
rather than acquiring a place in quick automatically.

### Additional repairs found during reruns

- Resolve frontend evidence paths before changing working directory.
  Check qualified Python imports by module path. The offline Windows
  monitor and its mock now import the same module.
- Exercise the emergency stop contract in coroutine controls. Check
  pre-injection peer attribution and exit 125 with no exit callbacks.
- Pass weak buffers explicitly in the resolver-free C host and counted
  UTF-8 test. Use the installed Windows Clang sysroot for the streaming probes.
- In [package independence](../tests/stdlib/packages/package_independence_tests.py),
  select `--replacement-only` with the installed compiler and C compiler.
  Check staged filesystem writes separately from direct writes, exercise
  the console decoder and encoder and prove a renamed text provider can
  change and restore behavior. Each edited target must occur exactly once.
- On the Mac, use the shared allocation ledger and both denial modes,
  verify standalone thin archives relative to their parent and reject
  traversal while preserving previous outputs. Supply the checked SDK
  import table to the mixed-library probe and reuse the shared console import.

### Verification by host

| Check | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Baseline quick | 42 passed, 347.5 s | 42 passed, temporary timing log expired |
| Migrated quick | 42 passed, 312.1 s | 42 passed, 66.0 s |
| Rejection driver | 772 passed | 772 passed |
| Full project checks | 88 semantic, 92 nullable, 163 generic, 24 argument checks passed | Same counts passed |
| Focused runtime | function_index, enums_basic, static_collection_modules, weak_replacement_map passed | Same four passed |
| Class cleanup and native integration | Class cleanup, final values, native projects, practical bindings, resource flow and package foundations passed | Same checks passed |
| Offline readiness, seven text checks and generated runtime fragments | Nine passed | Nine passed |
| Instrumented text cleanup | Linux-only build | Nine passed under ASan |

Quick includes architecture, CLI, LSP, editor assets, distribution manifest,
documentation, debug and release project checks and rollback controls.
The 25 documentation example skips per host require companion inputs,
providers or external configuration. The totals count commands, not
individual snippets. The full language runs include allocation denials,
rollback and retry. The class cleanup ledger finished with zero live bytes
after 1,073 allocation attempts on Windows.

During migration, the enum suite still looked for a sibling input, some
native probes required corrected relative includes and the practical suite
needed the packaged Linux toolchain. These checks passed after correction.
Direct invocation with a relative evidence directory also exposed a
working-directory bug in effect diagnostics. Both frontend probes now
resolve the directory before launching children.

Both required hosts passed all six offline ownership groups, installed
standard library distribution and rollback, the three provider replacement
checks, streaming UTF-8, the coroutine state probe, four deterministic
frontend dumps and 79 effect and cycle diagnostics. WSL also passed the
local readiness prototype with 113 single and persistent failures.
The nine inventory and runner controls passed on both hosts.

The existing Windows VSIX failed file-set verification. It was preserved.
A separate package built from this checkout passed installed LSP and
debugger extension-host tests, including Test Explorer. This does not
certify the pre-existing VSIX.

Windows and Linux passed native integer calls and C struct field limits,
the frozen C and C++ upgrade controls and the shared export checks without
sanitizers. Reserved C aliases now use an external C declaration so the
identifier diagnostic is reached. Signed negative expressions reach the
runtime conversion checks. The export fixture keeps its resizable buffer
local and calls a scalar export. Native lifetime tests retain the forbidden
buffer forwarding check. ABI consumers use the relocated image probe.
The historical comparison defaults to the repository root.

### Native test maintenance and host limits

The Windows and WSL buffer suites each passed 2,853 injected failures in
six sweeps. Views covered 230 allocation failures, 19 fatal cases and 18
rejections. Owner returns and fields covered 450 failures and 56
rejections. List growth during argument evaluation now uses explicit weak
locals. A buffer resize through a Meo call to a C export now has a
compile-time rejection case. The valid native call resizes first.
Generic resource and cancellation checks use a weak class reference to
reach an embedded owner. Separate negative cases cover a direct strong
argument and invalid forwarding of weak parameters.

The designated experimental arm64 Mac passed the source build,
distribution verification, three simulator launcher controls, CLI and
package suites. The CLI exercised 33 single and persistent allocation
failures. The combined native-header invocation passed through resource
release checks before the transfer subprocess hit its 300-second limit.
The transfer subprocess passed separately in 333.5 seconds with the same
1,200-second limit used for the scalar pointer matrix. The remaining
children passed directly, including the repaired buffer, view and owner
return suites with the same counts as Windows and WSL. This is combined evidence from serial
runs, not a single uninterrupted CI job. The Mac SDK warned about the
deprecated posix_spawn_file_actions_addchdir_np adapter in the process
test. That adapter was outside the test migration.

The work did not run stress, live TCP or the 10.10 rerun. Historical
compiler comparisons, full runtime and release matrices, hosted CI,
physical devices and simulator app launches remain outside this evidence.
Use the inventory gates and documented host prerequisites. The desktop
extension results apply to Windows. Host coverage here does not broaden
the supported platform matrix.
