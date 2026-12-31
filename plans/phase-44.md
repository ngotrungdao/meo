# Phase 44 — Qualify Meo for dependable use

> **Status:** implementation started; qualification incomplete · **Authority:** implementation plan · **Owner:** language, compiler, runtime, tools, packages and release maintainers

## Implementation progress

Command-module extraction is recorded in the [layout progress](../meow/plans/phase-44-toolchain-layout.md#current-repository-layout).
VSIX packaging now fixes entry timestamps, permissions, host metadata and ordering.
The editor asset regression checks repeated archive identity and real-project
create/build/run behavior. This addresses the bounded archive-metadata observation,
not compiler-binary reproducibility, delivery authenticity or overall M09 closure.
External clearance, pristine-host and independent-user gates remain outstanding.

The separate [Meo-written Meow foundation](../meow/README.md) now provides
data-driven command discovery/help, typed external commands, target/template
catalogues, CLI/package/C-library creation, and delegation to the existing Meo
build pipeline. Compiler bundles are pinned and verified, locked, retained as
active plus one rollback, and cleaned through an owned staged/journaled path.
Non-stdlib packages now live under `meow/packages/`. The small native host adapter provides only locking
and host identity; the compiler/runtime remain C and independent.

Focused real-project and memory regressions cover Unicode paths/arguments,
failed-build publication, C/C++ consumers, data-only additions, compiler
tampering, promotions/rollback and zero tracked live bytes. These are bounded
foundation tests. Project source-map debugging, Meow-aware VS Code integration,
external project dependencies/native settings, interactive process transport,
SDK/device/app providers and the wider maturity gates below are not complete.

## Foundation verification record

Windows x64: all 45 lightweight-tier entries passed, including existing CLI,
LSP, debug-map, editor-asset, distribution and failed-publication controls.
Meow real-project tests passed CLI/package/C-library creation, actual C and C++
consumers, typed external commands, Unicode arguments/cwd, tamper rejection and
bounded seed promotions/recovery. Managed/native cleanup tests report zero live
tracked resources. The locked bootstrap self-rebuild is tested separately.

The quick-tier pin check also has source-edit, added-stdlib-source, documentation
scope and CRLF/LF controls. Compiler source freshness is normalized across Git
checkouts; installed artifacts continue to require exact byte hashes.

The first WSL run exposed DrvFS rejection of atomic no-replace directory rename
(host error 22), confirmed against a successful native-filesystem control. Linux
fixtures now use owned native temporary trees; persistent bootstrap caches use
the native user cache. Meow retains strict publication and reports host error
codes. A standalone native-probe build also exposed missing POSIX feature macros;
those declarations are now explicit in the host adapter/probe. The unoptimized
ASan/UBSan runtime probe exceeded its 120-second seed-copy deadline; the probe
now builds at O1 with the same deadline, runtime validation, ledgers and sanitizers.

Linux x64 through Ubuntu WSL: all 45 lightweight-tier entries, the final Meow
project suite, ASan/UBSan managed/native cleanup suite and locked pinned
bootstrap self-rebuild passed sequentially. Development receipts and quick-tier
results are retained under ignored `dist/meow/`; exact host compiler identities
are in `meow/bootstrap/compiler-pin.json`. Native clean-host Linux,
macOS, installed Meow/editor integration, GUI/mobile/embedded, stress, live TCP,
10.10, publication, external security clearance and independent user sessions
remain unrun or gated as described below. Existing editor-asset tests are not an
installed VS Code session.

## Goal and maturity claim

Make a bounded Meo product dependable to install, use, upgrade and maintain.
Phase 43 established shared owners for audited rules; it did not establish
release approval, universal correctness, stable public contracts or independent
adoption. This phase closes those gaps through explicit contracts and evidence.

The subsequent user-directed toolchain requirement adds data-driven project
creation, builds and device workflows. See the completed
[Dart/Flutter research](../meow/plans/phase-44-toolchain-research.md) and proposed
[toolchain contract](../meow/plans/phase-44-toolchain.md), with a broader
[CLI capability register](../meow/plans/phase-44-cli-parity.md). Platform packages supply profiles,
SDK behavior and adapters; generic commands and compiler semantics remain
independent of specific application platforms. This extends 44.5 without
retroactively changing the original twelve-gap audit or support claims.
The [Meo/Meow product boundary](../meow/plans/phase-44-toolchain.md#meo-and-meow-product-boundary)
now governs this work. Meow is a separate executable and Meo-written project
under `meow/`, with its own version and lifecycle. Existing `meo.exe` tooling
stays under `driver/`; compiler/runtime stay in C. Meow delegates supported
source/package/build operations to Meo rather than replacing or copying them.
The earlier single-CLI rewrite and top-level `toolchain/` proposal are superseded.
The [package migration](../meow/plans/phase-44-toolchain-layout.md#ownership-and-dependencies)
places framework packages under `meow/packages/`; AI CLI experiment packages stay
outside the framework under the [Meow outlook](../meow/plans/outlook.md). The future public Meo
project surface is CLI only; meow/packages/libraries and every other application project
belong to Meow. Existing paths/commands remain until explicit migration qualifies.

Language/compiler/runtime, Meo driver and Meow development remain
[separate tracks](../meow/plans/phase-44-toolchain.md#separate-language-and-cli-toolchain-development).
The [bootstrap contract](../meow/plans/phase-44-cli-bootstrap.md) requires tracked compatibility
qualification and pin refresh when Meo changes, promoting only qualified compilers.
Meow retains active/rollback seeds and cleans owned staging/scratch. Meo can
integrate independently; failed Meow qualification records drift and blocks the
applicable Meow release instead of silently promoting an invalid seed.

The first qualification target is the CLI/library language and toolchain on
Windows x64 and a specifically identified Linux x64 baseline. Test WSL separately;
WSL results alone do not establish general Linux support. Keep macOS, other
architectures, desktop/mobile and hardware experimental unless their own complete
acceptance gates pass and their support promotion is explicitly approved.

There are three distinct outcomes:

| Outcome | Required evidence |
| --- | --- |
| Engineering-qualified candidate | Frozen contracts, conformance, resource cleanup, robustness, package verification, tool responsiveness and clean-install/upgrade gates pass for the declared scope. |
| Release-qualified candidate | Engineering evidence plus security/provider clearance, authenticated artifact delivery, source/notices review and an explicit release decision bound to those artifacts. |
| Dependable-use claim | Release qualification plus independent onboarding and sustained real-project change/upgrade evidence; named maintenance and compatibility commitments. |

An engineering pass cannot substitute for an external clearance or real usage.
If either remains blocked, record that state and retain the experimental/public
release restriction. Do not call the overall phase complete by waiving a gate.
No specific version number or public publication is authorized by this plan.

Preserve [AGENTS.md](../AGENTS.md), the [rule hierarchy](../docs/language/principles.md),
the [Phase 43 owner contracts](../docs/internals/rule-ownership.md), deterministic
cleanup, explicit ownership, Clang/LLD, serialized compilation, package locking,
atomic publication and the existing public compiler API/ABI. New public commands,
schema changes or stability promises need their contract reviewed before coding.

## Audit baseline and method

The inspected tree is commit `21c64fb5366e7640fd74b7e22135ad2ed489f1dd` plus
the existing, uncommitted Phase 43 implementation. HEAD alone does not identify
that implementation. Freeze its source manifest before implementation begins.
The [Phase 43 record](phase-43.md#implementation-record) supplies inherited
verification, including 772 unchanged diagnostics and installed VS Code hosts.
Those passes are historical baseline evidence, not Phase 44 qualification.

This audit traced compiler/API diagnostics and generic checking; runtime budgets
and cleanup tests; package planning/locking; LSP snapshots and VS Code forwarding;
debugger contracts; distribution/archive code; CI/release workflow dependencies;
platform claims, notices and existing application integration harnesses.
The [gap ledger](phase-44-gaps.json) records owners, evidence and closure rules.

Bounded offline probes created real CLI and library projects on Windows and then
Linux WSL. Each exercised ordinary check/build/run paths. No production source
changed. Compiler identities:

- Windows: `2a54671229d074d952c42d9308b6fe9ffef24d2e27b9f2c0237826c944d53619`.
- Linux: `0171c8eb5d0d1bda28dc915abf5e6bf2e25517c8ede83122efcfc1e218f9b536`.

Both report `meo development (stdlib revision 70)`. Local probe sources, complete
command receipts and artifact hashes are retained in `dist/phase44`.
The audit source manifest covers 3,231 code/test/application inputs with digest
`7dcfdbd2f5a461e59af44a0db3e29084ab68e394f3f9639a039e0840f30cf86f`;
it identifies this working-tree snapshot, not a clean published commit.

| Probe | Windows and Linux observation | Interpretation |
| --- | --- | --- |
| Compiler identity | `--version` reports development and stdlib 70; LSP separately hardcodes server version `0.1.0`. | Insufficient user-visible identity for support and compatibility decisions. |
| Locked path dependency | Initial program prints `42`; edit the library multiplier from two to three; `build --locked --offline` still succeeds and `run` prints `63`; lock bytes are unchanged. | Documented graph-lock contract, not a compiler bug. Distributed content verification remains a separate manual step. |
| Targeted update | Help advertises `update [dependency.path]`; targeting the library fails with “targeted dependency updates are not yet supported”. | Concrete CLI contract/discoverability gap. |
| Unused generic | An unused generic body referencing `missing_value` passes check; specializing it rejects. | Matches the documented language rule. Freeze and explain it; do not silently change generics in a maturity refactor. |
| Repeat VSIX packaging | Two builds from unchanged inputs have equal extracted payload bytes and different archive hashes. | Archive reproducibility is not yet established; ZIP metadata uses packaging time. This is separate from payload verification and authenticity. |

Static findings are not runtime failures. In particular:

- The release publish job excludes only `v0.1.0`; another matching version is
  not stopped by that literal condition. The hold regression intentionally checks
  the same literal. This is not a version-independent release approval system.
- CI and release run the quick tier, analysis probes and installed workflows.
  The inventory has 213 entries: 44 quick, 67 manual, 73 matrix, 14 engine and
  additional tiers. Full fault/semantic/native qualification is not automatically
  required by the publish dependency graph. Existing manual suites are valuable;
  their mere presence does not make them release gates.
- Parser expression/interpolation limits, JSON depth bounds, LSP message limits,
  cancellation tests and randomized lifetime/native fixtures already exist.
  The remaining gap is systematic compiler/protocol robustness qualification,
  not an assertion that all inputs are unbounded or testing is absent.
- LSP correctly uses full-document synchronization and copied-result caching.
  Edits invalidate the server's snapshot cache. The small matched Phase 43
  probes do not establish responsiveness for large projects or rapid edit bursts.
- Current release documentation says macOS release archives bundle Clang/SDK;
  `release_archive.py:payload` omits `llvm` for macOS, and the current release job
  uses host Xcode. The source-notice page also says Apple tools are not shipped.
  Reconcile these current claims; do not rewrite historical measurements.
- Existing application harnesses cover database, numerical, GUI and mobile
  workflows. Release documentation still defers publication/external feedback;
  those harnesses do not demonstrate independent sustained adoption.

## Gap and ownership ledger

P0 blocks release qualification. P1 blocks the dependable-use claim within
the selected scope. An accepted limitation needs a clear contract and tests;
it must not be mistaken for a defect or an unimplemented universal feature.

| ID | Priority | Remaining gap | Single accountable owner | Work |
| --- | --- | --- | --- | --- |
| M01 | P0 | No frozen product/stability and compatibility contract; diagnostic IDs currently follow format text. | Language/API maintainer; compiler diagnostic definitions own code identity. | 44.0, 44.2 |
| M02 | P0 | Publication hold is version-specific; external Windows security clearance is outstanding. | Release policy and authorized security reviewer. | 44.1 |
| M03 | P0 | Full qualification is not a mandatory artifact-bound CI/release gate. | Test inventory/qualification coordinator. | 44.3 |
| M04 | P0 | Compiler/protocol robustness and cross-profile invariant evidence are incomplete as a systematic program. | Compiler conformance coordinator; feature owners fix each failure. | 44.4 |
| M05 | P0 | Distributed dependency content verification is separate from the normal locked workflow. | Shared package planner; author tools own snapshot preparation. | 44.5 |
| M06 | P1 | Help promises an unsupported targeted update; dependency inspection and recovery need a cohesive workflow. | Shared CLI command contracts. | 44.5 |
| M07 | P1 | User-visible compiler/stdlib/tool/editor identity is fragmented. | Shared build/release identity manifest. | 44.2 |
| M08 | P1 | Large-project and rapid-edit LSP/debugger performance and recovery budgets are not qualified. | Analysis service and debugger snapshot owners, respectively. | 44.6 |
| M09 | P0 | Authentic delivery, deterministic packaging and fresh source/notices review are not release-qualified. | Release artifact manifest and delivery pipeline. | 44.7 |
| M10 | P0 | Pristine-host/minimum-OS and upgrade evidence does not cover a frozen current support promise; platform documents disagree. | Platform support manifest and installed-candidate verifier. | 44.7 |
| M11 | P0 | Provider/network release clearance and fresh platform-specific lifecycle evidence remain outstanding. | Each provider's host adapter owner; release reviewer owns clearance. | 44.8 |
| M12 | P1 | No completed independent onboarding, sustained application qualification and maintenance commitment for this candidate. | Application acceptance coordinator and named release maintainer. | 44.9 |

## 44.0 — Freeze the scope before changing behavior

Deliver a reviewed stability/compatibility document, support matrix and mandatory
qualification manifest. Declare the language subset, stdlib APIs, CLI contracts,
compiler C API, native ABI, debug-map format, LSP/DAP capabilities and platforms
to which the promise applies. Distinguish implementation details from supported
contracts. Define patch/minor/major changes and migration/deprecation handling.

Retain used-specialization generic checking for this phase. Add the unused/used
counterexample to CLI, API and editor conformance so its behavior is intentional
and discoverable. Declaration-time generic checking is a separate design order,
not a prerequisite for every language to be dependable.

Keep direct Git dependencies, a hosted registry, alternative backends,
self-hosting of the compiler, mutable debugger evaluation and unsupported ABI shapes outside
this work order. An offline, source-vendored ecosystem is a valid initial scope.
Do not equate more syntax or more platforms with maturity.

Exit: named owners approve the scope and compatibility rules; every M-row has
an executable closure gate or a specific external decision/evidence requirement.
Record the source-tree manifest and baseline binaries before the first code edit.

## 44.1 — Make publication fail closed for every version

Put release eligibility in one reviewed policy/verifier consumed by archive
qualification and publication. The policy is blocked by default and records
scope, source revision, target set, expiration and required review identities.
Final qualification binds it to exact artifact/VSIX/source-companion hashes.
Keep reviewer intent, build evidence and publisher authorization distinct.
Local staging of a blocked candidate remains possible; staging never grants
publication eligibility. Final approval is bound after exact assets exist.

Replace reliance on a version literal only after the reviewed gate is in place;
preserve the existing hold throughout the transition. A version bump, changed
tag, missing approval, stale approval, substituted artifact, skipped mandatory
suite, wrong target or changed source must reject. Negative workflow mutations
must also catch a publish path that bypasses the verifier or gets write permission
before eligibility. Do not add an unrestricted force/override escape hatch.

Security-review clearance must come from the authorized external process.
Keep host protections enabled; do not bypass quarantine, alter exclusions or
claim a clean scan is clearance. Running this audit or implementing the plan
does not authorize uploading artifacts or publishing a release.

Exit: gate tests cover a hypothetical later version as well as 0.1.0; all
unauthorized paths fail and the actual candidate remains blocked until approved.

## 44.2 — Give compatibility and identity explicit owners

Derive installed version/build identity from one manifest: source revision or
explicit dirty-tree identity, compiler build, stdlib set, target, toolchain,
author and relevant protocol/ABI versions. CLI version/doctor, LSP server info,
editor troubleshooting and archive receipts consume it. Keep host detection in
host adapters and policy in shared code. Missing/mismatched components must be
actionable; optional debugger absence must not falsely certify debug readiness.

Freeze current diagnostic IDs and public API layouts. Specify whether wording
is compatible independently of code identity; introduce an explicit diagnostic
catalogue/migration mapping without silently renumbering existing IDs or changing
public structs. Test messages, byte/UTF-16 spans, related origins, truncation flags
and actionable guidance together. Ownership hints must retain explicit owners;
an editor fix must not insert an implicit lifetime/ownership conversion.

Use frozen C API/native ABI clients and old debug maps to test the documented
compatibility direction. Qualify actual package API changes, not just the numeric
ABI version. New fields or commands require the reviewed additive contract.

Exit: one support report identifies a mixed installation; identity agrees across
CLI/LSP/VSIX/archives; approved historical clients work or reject with the promised
version error; diagnostics retain their frozen identities.

## 44.3 — Turn the existing evidence into mandatory qualification

Add a durable, versioned qualification selection over the existing inventory.
Keep the quick tier useful. Select required semantic/ownership/final/generic,
native/stdlib/package, allocation-fault, engine/editor and extracted-install
groups explicitly; encode prerequisites such as `context-leaks` before effect
probes. Do not pretend one broad tier includes manual entries automatically.

Run required groups before release staging/publication, with Windows and Linux
groups sequential and no concurrent compilation within a package. A change-aware
PR selection may supplement a periodic full offline run; release qualification
always requires the complete declared set. Restricted live/stress work remains
an explicitly approved lane, never silently enabled by scheduling.

Retain raw first failures and a portable summary with source/build/artifact
identity, exact command, tool versions, result, elapsed time, cleanup ledger,
skip reason and owner. `pass`, `fail`, `blocked`, `unrun`, `unsupported` and
`not applicable` are different states. Missing required evidence must fail.
Export the Phase 43 ad hoc probe/measurement methods into maintained harnesses
where needed; ignored `dist/phase43` files cannot become a CI dependency.

Exit: a clean checkout runs the qualification selection without a developer
cache; stale, missing, skipped and mixed-artifact evidence is rejected by negative
controls. Publish depends on its result, not merely on quick/desktop success.

## 44.4 — Qualify compiler and runtime invariants systematically

Extend the existing conformance and fault suites with deterministic generated
inputs, fixed seeds and minimization/replay. Cover feature intersections:
generics/dispatch/nullable flow, ownership/captures/exceptions/finally, native
copyback/transfers and cancellation/shutdown. Keep expected source legality with
the Phase 43 owner; do not add separate acceptance rules to writers or editors.

For valid cases compare check/API/LSP, release/debug builds and actual project
execution. Compare checked arithmetic, float widths/rounding, Unicode, indexing,
evaluation order and once-only cleanup across folded/unfolded expressions and
build profiles. Use independent operation-level expected results and event
ledgers; do not introduce another compiler/backend or copy the implementation
into its test oracle. Compare process-wide native resources separately from
tracked managed bytes and OS/provider-private caches.

Add bounded malformed-source/compiler, JSON/LSP/DAP and debug-map robustness
corpora. Existing depth/message/specialization limits must reject predictably,
report the real failure and recover on the next invocation/request. Test invalid
UTF-8, truncation, cancellation and allocation denial within declared bounds.
Compiler/protocol sanitizer jobs are distinct from runtime sanitizer jobs.
Run seeded replay in normal qualification; longer fuzzing/stress campaigns need
separate authorization. Promote every minimized failure to a real-project
regression plus low-level coverage where applicable.

Exit: reviewed corpus/seed/budget manifest is complete, all promoted regressions
pass every applicable consumer, ledgers end at zero and no unresolved correctness,
crash, stale-execution or cleanup defect remains in the declared scope.

## 44.5 — Finish the offline package/developer workflow

Deliver the [Meow work packages 44.5a–h](../meow/plans/phase-44-toolchain.md#delivery-inside-445)
alongside the package workflow below. Preserve CLI creation and explicitly plan
legacy Meo library-project migration to Meow; separate
Meo packages from C ABI libraries, and provide versioned optional app components with
Nuklear defaults selected through target/device profiles. Delegate the existing serialized Meo
build/publication path and keep Meow packaging transactional. Prove external registration with unchanged compiler,
generic CLI and VS Code binaries; qualify real platforms separately.
Cover Meow extensions, its shared registry/help/completion, typed settings, SDK
artifact lifecycle, test/device/app sessions and machine events through C01–C18.
Use the [recorded folder layout](../meow/plans/phase-44-toolchain-layout.md) for incremental
extractions while retaining separate language and CLI development owners.
Record later SDK and runtime-specific features explicitly; the initial desktop
slice cannot be described as complete Flutter parity.

Preserve editable local path dependencies and graph-lock format compatibility.
Design a separately identifiable verified-distribution mode for reviewed vendored
sources, manifests, native inputs and provider/tool pins. Reuse the snapshot
tool's content contract; ordinary builds must not require Python or Git at run
time. Keep acquisition/preparation in author tools and verification in the shared
package plan. Approve the metadata and CLI contract before implementing it.

Verify distributed inputs before compile, LSP project analysis and debug launch;
report stale content consistently. Repair, relocation, upgrade, offline operation
and rollback must work without silently rewriting a pin. A hash proves input
identity, not that native code is trustworthy. Explicitly identify editable
dependencies for which content stability is not promised.

Make command help match implemented behavior. Either finish a reviewed targeted
update contract or stop advertising it while retaining an explicit rejection for
unsupported invocations. Add read-only dependency/selection explanations and
mixed-installation recovery through the shared command planner; the host and
VS Code must not develop another command grammar or dependency verifier.

Exit: created multi-package projects run/test/debug from paths with spaces and
Unicode. Verified source/native tampering rejects before publication or stale
launch; an intentional editable change still works. CLI and installed editor
agree, and the repaired project uses the reviewed pin with the previous artifacts
preserved after rejection.

## 44.6 — Measure and qualify the editing/debugging experience

Publish maintained small, 10k-line and 50k-line workspace fixtures with multiple
modules/dependencies, generic instantiations and overlays. Record actual source
sizes and dependency shapes; line count alone is not a cost model. Measure cold
open, edits, completion/signatures, diagnostics, rename, cancellation, restart,
project changes and close/reopen memory. Include rapid ordinary edit sequences
and a request arriving while the old revision is being invalidated.

Freeze benchmark machine/tool versions and budgets in 44.0. Proposed initial
interactive targets are p95 at most 250 ms for warm completion/signature and
1 second for diagnostics in the 10k-line workspace; review these against the
minimum supported machine before changes, not after seeing results. Set explicit
cold-open and 50k-line budgets then. Use at least five alternating baseline/
candidate batches; evaluate absolute latency, peak/final bytes and work counts,
not a percentage on a sub-millisecond microbenchmark alone.

Profile before optimizing. Full-text synchronization is a valid protocol choice;
incremental sync or cross-invocation AST caching is not automatically required.
Any cache must own copied results, have revision/dependency/option/toolchain
invalidation and preserve serialized compilation. Keep semantic decisions with
the compiler. Verify latest-revision results and protocol cancellation rather
than making wrong/stale answers pass by increasing sleeps or retrying forever.

Debugging retains read-only evaluation and unavailable native pointers. Bound
stop/stack/Variables/task-page reads, stale handles, disconnect and teardown.
Compare target allocation ledgers with inspection off/on. Installed VS Code
tests must exercise Problems, save/check/build, Undo, completion/signatures,
breakpoints, Watch, stepping, Test Explorer and failed launch/repair. Preserve
the first failing trace in separate stage deadlines, with bounded synchronization
that still asserts the exact final result.

Exit: committed budgets pass on both required hosts; no retained callback/AST or
unbounded memory growth; installed clients recover from incomplete edits and
errors without accepting stale decisions or adding target side effects.

## 44.7 — Qualify delivery, installation and upgrades

Make archive metadata deterministic for fixed inputs: entry ordering, timestamps,
permissions and gzip/ZIP headers. Compare extracted payload identity separately
from archive bytes and compiler-binary reproducibility. Pin/record toolchain and
environment inputs; rebuild the compiler twice in isolated roots and explain
remaining differences. Do not claim universal reproducible builds from a
deterministic VSIX alone.

Use established artifact signing/attestation and verification tooling under the
approved publisher identity. Verify before extraction/use; test corruption,
untrusted signer, substitution, stale identity and revoked/expired approval.
Separate binary/VSIX/checksum signing, OS code signing/notarization and build
provenance. Do not design new cryptography or embed publisher secrets in tests.
Refresh and deliver the matching source companion and notices after the real
redistribution review. Checksums alone do not authenticate a publisher.

Extend existing extracted-candidate and minimal-PATH tests to pristine Windows
and a clean native Linux VM/image at the declared minimum OS/libc. Keep WSL as
an additional result. Archives are a valid installation method; MSI, Marketplace
publication and a package registry are not mandatory features for this scope.
Exercise installation, relocation, missing components, interrupted replacement,
upgrade from the frozen Phase 43 development baseline and rollback. There is no
older public release here; do not label that test public-version compatibility.

Give platform claims one owner and check current documentation/workflow/archive
agreement, including macOS host-Xcode versus bundled-toolchain behavior. Existing
macOS release/installed jobs must retain their strict checks; changing which
targets are mandatory requires an explicit support/release decision, not a skip
to make publication green. Requalify promoted Mac support with an unlocked real
session, including native Undo and desktop prerequisites.

Exit: clean-host receipts and authenticated exact assets pass recovery and
upgrade controls; licenses/delivery are approved; all advertised platform claims
match the selected archive and actual evidence.

## 44.8 — Close provider and networking release holds explicitly

Create a provider contract matrix for filesystem/process, native libraries,
TCP/TLS/HTTP and supported async backends: success, EOF/timeout/error, allocation
failure, cancellation, shutdown and resource accounting. Reuse installed-package,
native and offline gated-provider suites before asking for any live run.
Record OS handles, native leases, borrowed buffers and pending work separately.

The existing Windows security hold remains P0. After authorized clearance and
separate live-test permission, run bounded localhost TCP/TLS/HTTP/WebSocket
checks with exact provider/tool versions, normal host protections, valid and
invalid certificate/hostname controls, disconnect/reconnect, cancellation and
cleanup/retry. No external service or unrestricted load is necessary. Keep prior
baseline comparisons and report anything not measured inside OS providers.
Review the macOS system-framework curl observation as a deployment claim, not a
reason to replace an approved backend speculatively.

GUI/mobile/device qualification stays a separate supported-scope lane. Missing
device, framework or live-network evidence must leave those claims experimental;
it cannot be inferred from offline rendering or a successful library link.

Exit: required provider/platform rows have current receipts and authorized
clearance; unresolved platform/security restrictions still block the relevant
release instead of disappearing from the matrix.

## 44.9 — Prove dependable use and maintenance

Use existing applications and integration harnesses rather than inventing only
new toy programs. Required offline workflows: a Unicode file-search/data tool,
a multi-package JSON/TOML/ZIP pipeline, a pinned native SQLite application and
a C/C++ library consumer with an application example. Add the notes-service
network lifecycle only in the separately authorized provider lane.

For each, start from `meo create cli`/library example, install outside the source
tree, edit a public API, add a test, introduce/repair a failure, debug a real
problem, upgrade the dependency/toolchain and roll back. Exercise both profiles
and the installed editor. Record missing APIs and manual steps; fix workflow
blockers through their owners instead of expanding language syntax by default.

Run at least two candidate change/upgrade cycles. Obtain at least two independent
developers' recorded onboarding and change/debug sessions using only the shipped
documentation. User-session evidence cannot be replaced by scripted fixtures or
invented elapsed soak time. Approval to contact testers is separate; no outreach
or public preview is authorized by this planning task.

Publish a maintainer/triage/compatibility policy, minimal reproducer template,
supported-version policy, private security reporting route and rollback/release
procedure. Assign responsibility for each public package and required gate.
Measure time to diagnose and fix failures; keep unresolved serious reports visible.

Exit: application cycles and independent sessions have reviewed reports; required
workflow defects are resolved; a named maintainer accepts the support promise.

## Sequencing and verification

Order: 44.0 → 44.1/44.2/44.3 → 44.4/44.5/44.6 → 44.7/44.8 → 44.9 → final
qualification. Independent planning/review can proceed while an external gate
waits; actual compiler/build/test execution remains serialized. Feed every
implementation-discovered failure back to its owner and smallest real-project
regression. Do not regenerate architecture exceptions or baseline diagnostics
to make an unexplained change pass.

Start implementation with the current [installation](../docs/getting-started/installation.md)
and [verification guide](../docs/internals/verification.md). Retain Phase 43
check/build/API/LSP/DAP parity, all 772 diagnostic controls, the 58 factoring
cases, full allocation/retry suites, frozen native clients and both installed
VS Code hosts. Re-run affected portable tests on the other host for any fix.
Report passed, failed, skipped, unsupported, blocked and unrun separately.

Required final evidence: one source/artifact identity, complete mandatory matrix,
owner/architecture/inventory negative controls, compiler/runtime/provider ledgers,
compatibility and performance comparisons, clean installs/upgrades, installed
editor traces, application/tester reports and authorized release decisions.
`scripts/check_docs.py` must pass; changed examples also require the example
checker. CI definitions are audited locally, not claimed to have run remotely.

Planning verification: the five bounded workflow observations above were
reproduced sequentially on Windows x64 and Linux WSL. Production implementation,
new full regression/fault campaigns, pristine VMs, remote macOS, stress, live TCP,
10.10, signing, publication and tester outreach were not performed in this audit.
No new correctness or security failure is asserted solely from absent evidence.

## Meow SDK/session implementation record

The separate [Meow toolkit](../meow/README.md) implements the requested SDK/device
adapter interpreter, inherited binary transport, transactional bundle outputs,
Nuklear app scaffolding, original-source debugging and VS Code integration.
The [toolchain record](../meow/plans/phase-44-toolchain.md#sdk-and-session-integration-implementation-record)
describes rule owners and qualified host operations. Meo remains independent C
compiler/runtime code; framework packages have migrated to `meow/packages/`, with
AI CLI experiment packages outside that tree. Bootstrap
staging uses bounded open handles, including on macOS's default descriptor limit.

This implementation record does not close unrelated maturity gates above:
external security clearance, artifact-bound release qualification, clean-host and
independent developer sessions still need their specified evidence. Mobile app
build/deploy/debug and physical hardware are not qualified by SDK enumeration.
