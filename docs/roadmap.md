# Roadmap

> **Status:** current · **Authority:** planning · **Owner:** project

See [implementation status](status.md) for current behavior. This page
tracks work and decisions. A proposal changes no language rule until approved.

## Documentation consolidation

The [handbook](README.md) now groups current rules, usage and implementation
by topic. The [Phase 35 report](../plans/phase-35.md#implementation-record)
records verification, exclusions and the original scope.

## Open work and approval gates

| Area | Remaining work |
| --- | --- |
| CLI development separation | The [Meo-written CLI and bootstrap plan](../plans/phase-44-cli-bootstrap.md) keeps compiler/runtime in C and requires qualified pin promotion with compiler updates. The [folder layout](../plans/phase-44-toolchain-layout.md) separates Meo tooling from C integration. C command extraction and VSIX reproducibility work have started; the registry, templates, providers and Meo migration remain incomplete. |
| Maturity qualification | [Phase 44](../plans/phase-44.md) proposes a frozen support/compatibility scope, artifact-bound release gates, conformance and robustness qualification, verified offline dependencies, responsive tools, clean-host upgrades and independent application evidence. Its [data-driven toolchain plan](../plans/phase-44-toolchain.md), grounded in [Dart/Flutter research](../plans/phase-44-toolchain-research.md) and [CLI capability parity](../plans/phase-44-cli-parity.md), covers user commands, shared parsing, settings/artifacts and generic build/device workflows under [one Meo frontend](../plans/phase-44-toolchain.md#one-meo-product), with [separate language/compiler and CLI development](../plans/phase-44-toolchain.md#separate-language-and-cli-toolchain-development). It does not approve publication or retire existing holds. |
| Language | Evaluate declaration-time checking of unused generic bodies against constraint guarantees and existing package compatibility. Retain used-specialization checking meanwhile. |
| Packages and CLI | Review dependency editing, graph inspection and direct Git support separately. Preserve offline reproducibility and atomic publication. Finish outstanding CLI ergonomics and editor integration. |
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
