# Roadmap

> **Status:** current · **Authority:** planning · **Owner:** project

See [implementation status](status.md) for current behavior. This page
tracks work and decisions. A proposal changes no language rule until approved.

## Documentation consolidation

The [handbook](README.md) now groups current rules, usage and implementation
by topic. The [Phase 35 report](../plans/phase-35.md#implementation-record)
records verification, exclusions and the original scope.

## Open work and approval gates

### Phase 52 — Bit shifts and octal literals

The [Phase 52 audit and plan](../plans/phase-52.md) covers integer and flags
operations, radix scanning, shared rule ownership and tool parity. The plan
requires compile-time rejection of invalid constant shift counts even in
unreachable code. Integer masks on all eight integer types are approved. Implementation is in progress.

### Phase 51 — Syntax consistency and rule ownership

The [Phase 51 implementation](../plans/phase-51.md) preserves V1
Unicode identifiers and requires contiguous `as?`. It reserves all keywords
including `final`, keeps `value` and `object` contextual, and rejects trailing
commas in every Meo list, including imports. See the [migration guide](guides/migration.md#phase-51-migration).

### Phase 50 — Single ownership of compiler rules

The [Phase 50 verification record](../plans/phase-50.md#verification-record)
covers shared operation selection and tests for duplicated checks even when
a consumer retains the shared call. Linux and experimental macOS have
candidate results. The [Phase 51 verification record](../plans/phase-51.md#verification-record) covers the subsequent three-host pin.

### Phase 49 — Compiler rule consolidation

[Phase 49](../plans/phase-49.md#verification-record) consolidated checked
writes, lifetime proofs, resource checks, literals, formatting and debugger
delivery decoding without changing the Phase 48 language contract. The
[initial inventory](../plans/phase-49-audit.md) records the starting evidence.
The ownership checker verifies declared adapters and reviews new lowering
diagnostics. Semantic equivalence still needs project tests and review.

### Phase 48 — Explicit absence and initialized children

[Phase 48](../plans/phase-48.md) removes nullable value declarations,
requires explicit handling of skipped value reads and preserves weak
observations. Follow the [migration guide](guides/migration.md#phase-48-migration)
and [Meow adoption plan](../meow/plans/phase-48-adoption.md). The stdlib 73 development
pin passed the Windows and Linux offline runtime and debugger suites and
targeted checks on experimental macOS. See the [qualification record](../plans/phase-48.md#qualification-progress)
for coverage and exclusions. Release qualification remains separate.

### Phase 47 — Channel delivery proofs and argument ownership

[Phase 47](../plans/phase-47.md) enforces checked channel payload reads,
rejects receive wrappers as generic arguments and applies the ordinary weak
argument rule to both Set operands. Guarded traversal such as
`sets[0]?.count()` stays valid. Completion uses the compiler's delivery proof.
The debugger checks stopped channel status before showing a payload.

### Phase 46 — Ownership and access

[Phase 46](../plans/phase-46.md) implements consistent observation of
embedded fields and indexed children. It distinguishes ownership from
presence, preserves checked bounds failures and covers migration, LSP,
debugging and VS Code. The [comparison cases](../plans/phase-46-cases.json)
separate verified Phase 45 behavior from approved changes. The
[development checks](../plans/phase-46.md#development-verification) cover
stdlib 72, Windows x64, Linux x64 through WSL, experimental macOS arm64
and installed VS Code on Windows.

### Phase 45 — Ownership syntax

The [Phase 45](../plans/phase-45.md) development compiler uses
`own`, `weak`, `embed` and plain value declarations. Identifier spelling
no longer sets ownership. Prefix `&` forms a weak observation of an eligible owner. The
[case review](../plans/ownership-syntax-review.md) records the existing
rules and known discrepancies. The work includes source migration, stdlib,
tooling, [Meow adoption](../meow/plans/phase-45-adoption.md), LSP, debugging
and VS Code. See the [ownership rules](memory/ownership.md) for the new declarations.
The development pin covers Windows x64, Linux x64 and experimental macOS
arm64 with stdlib 71. The repository migration removed the remaining
prefix spellings from Meo sources. See the [migration guide](guides/migration.md)
for field changes. External project conversion and release qualification remain open.

### Other open work

| Area | Remaining work |
| --- | --- |
| Future project scope | Meo exposes CLI projects with stdlib; Meow owns packages, reusable/C ABI libraries and other application projects. The [package migration](../meow/plans/phase-44-toolchain-layout.md#ownership-and-dependencies) places framework packages in meow/packages/ with explicit legacy command/manifest transitions. The [Meow outlook](../meow/plans/outlook.md) puts AI dependencies with ordinary CLI experiments outside that framework tree; package identities remain unchanged. |
| Meow application toolkit | The [Meow plan](../meow/plans/phase-44-toolchain.md) defines a separate Meo-written executable under [meow/](../meow/plans/phase-44-toolchain-layout.md), leaving meo.exe and the C compiler/runtime independent. The [bootstrap contract](../meow/plans/phase-44-cli-bootstrap.md) requires qualified pin refresh and bounded active/rollback cleanup. The [Meo-written foundation](../meow/README.md) now implements metadata-driven commands/templates, basic project delegation and a verified bounded compiler cache. SDK/device adapters, binary interactive transport, transactional bundling, Nuklear app scaffolding and original-source LSP/DAP/VS Code integration are implemented. The [mobile workflow](../meow/plans/mobile-workflow.md) now has generic project C artifacts and ordered SDK steps; complete mobile app recipes and external-target debugging remain in progress. Hardware, clean-host and release qualification remain separate gates; packages and toolkit documentation/tests now live with Meow. |
| Maturity qualification | [Phase 44](../plans/phase-44.md) retains compatibility, release/conformance/robustness gates, verified offline dependencies, responsive tools, clean-host upgrades and independent-use evidence. Its [Flutter capability register](../meow/plans/phase-44-cli-parity.md) now maps responsibilities across [separate Meo and Meow products](../meow/plans/phase-44-toolchain.md#meo-and-meow-product-boundary). It does not approve publication or retire holds. |
| Language | Evaluate declaration-time checking of unused generic bodies against constraint guarantees and existing package compatibility. Retain used-specialization checking meanwhile. |
| Packages and CLI | `meo create package` now distinguishes reusable source packages from `create lib` native libraries. The [shared package-tool plan](../meow/plans/github-packages-research.md) places acquisition, source locking and caching outside the compiler core, with Meo and Meow delegating to one implementation. The Meo-written shared tool now implements Git source acquisition, source locks, offline/vendor restoration and explicit upgrades; native recipes, registries and broader release qualification remain open. Preserve offline reproducibility and atomic publication. Finish outstanding CLI ergonomics and editor integration. |
| Native safety | Keep transfer, cleanup, callback and lifetime restrictions until replacements have evidence. Review new ABI shapes separately. |
| Networking | Retain the Windows release hold. Resolve the earlier quarantine through platform review. Preserve baseline comparisons for HTTP behavior, TLS trust and cancellation, leak and fault checks, clean installs and performance before retiring adapters. Verify whether macOS system frameworks still load libcurl. |
| UI and mobile | Verify a focused macOS desktop session, mobile cancellation, timers, TLS and HTTP cleanup. Require tested public workflows for GUI operations. Keep device and simulator claims separate. |
| Distribution | Verify clean-machine installation and resource and memory gates on each target. Review redistribution and signing before any public publication. The current candidate remains local. |

## Recently completed

[Phase 43](../plans/phase-43.md#implementation-record) assigns the remaining
audited compiler rules concrete owners and fact-stage contracts. Analysis,
builds and LSP share source eligibility; debugging consumes common type facts
and a bounded presentation policy. Selected C-library namespaces are planned
before output. Windows x64 and Linux WSL verification includes both installed
VS Code hosts, baseline diagnostic comparisons, cleanup and performance checks.
The [owner registry](../compiler/rules/owners.json) and its negative controls
guard the reviewed consumer boundaries.

[Phase 42](../plans/phase-42.md#implementation-record) shares constructor,
writable-place, runtime method, native argument and interpolation checks,
and runs source resource flow before analysis or emission completes.
Imported non-generic callable aliases now follow local alias ownership
rules. Windows x64 and Linux WSL verification includes the actual installed
VS Code LSP and debugger suites, rollback, cleanup and performance evidence.

[Phase 41](../plans/phase-41.md#implementation-record) enforces expression
ownership and native validation, with live closure inspection and
rollback/cleanup verification on Windows x64 and Linux WSL. Capturing call
arguments require an explicit owner and handle.

The [binding author](../tools/bind/README.md) now builds exclusively
from Meo sources. [Bindgen](../tools/bindgen/README.md) generates its Unicode, sample and template data in Meo. Historical comparisons use a separately retained binary.

| Phase | Result | Current reference |
| --- | --- | --- |
| 40 | [Expression compatibility and cast lifetime tracking](internals/semantic-analysis.md#following-an-expression-through-analysis) | [Regression matrix and host results](../plans/phase-40.md#implementation-record) |
| 39 | [Shared semantic decisions](internals/semantic-analysis.md#rule-and-test-map), check-only diagnostics and dispatch analysis | [Migration and verification](../plans/phase-39.md#implementation-record) |
| 38 | [Feature-owned suites and placement guide](../tests/README.md), repaired probes and inventory checks | [Migration and host verification](../plans/phase-38.md#implementation-record) |
| 37 | [Test selection by topic](../tests/README.md), shared test support and native fixture repairs | [Results and remaining ownership review](../plans/phase-37.md#implementation-record) |
| 36 | [Call arguments](language/type-capabilities.md#passing-arguments), native pointer checks and [symbol lookup](language/symbols.md) | [Verification and navigation review](../plans/phase-36.md#implementation-record) |
| 35 | Handbook consolidation, native baseline relocation and tested CLI examples | [Maintenance](internals/documentation.md) |
| 34 | Generic calls and collection operands checked consistently, literal null rejected in weak storage | [Collections](language/collections.md) |
| 33 | Nullable promotion, fallback analysis and constant equality | [Nullable values](language/nullable.md) |
| 32 | Language rules, static access, constructor and effect checks | [Language](language/README.md) |
| 31 | Ownership, native workers, atomic and isolate lifetime checks | [Memory](memory/README.md) |
| 30 | Class ownership, record boundaries and language consistency | [Records](language/records.md) |

## Finding earlier evidence

The pre-migration tree is available in Git at
`18c6e071a86a24057ab77c024a98a3b8d7775b12`. Use
`git show 18c6e071:docs/roadmap.md` for the previous milestone list,
`git show 18c6e071:docs/history/decisions.md` for original reasoning and
`git show 18c6e071:docs/records/phase-11/phase-11-rules.md` for the
historical review. Use `git show 18c6e071:docs/history/urgent-refactor-limitations.md`
for the original limitation IDs. Preserve those IDs when citing prior
evidence. Past commands and measurements apply to their original versions.

Meow now has its own [roadmap](../meow/docs/roadmap.md),
[plans](../meow/plans/README.md) and [tests](../meow/tests/README.md).
The [product migration](../meow/plans/product-migration.md) records ownership and
verification; Meo retains language and shared integration responsibilities.
