# Flutter CLI capability coverage for Meo and Meow

> **Status:** research completed; foundation implemented; parity incomplete · **Authority:** capability register · **Owner:** compiler/tooling team

This register broadens the [initial research](phase-44-toolchain-research.md)
and defines coverage for the [toolchain contract](phase-44-toolchain.md).
Audit date: 2026-12-31. Official documentation identifies Flutter 3.50 and Dart
3.14; upstream source is separately identified as implementation evidence.
Neither SDK was installed or executed. Documentation and upstream registration
can differ; this is not a captured `flutter --help` from a qualified release.

## Corrections to the initial design

Current implementation is described in the [Meow development guide](../README.md).
C01/C02 have metadata-driven nested commands, typed options, generated help and
transactional basic templates; aliases, completion and legacy migration remain.
C03 has basic target metadata/selection, not SDK/board/device capability resolution.
C05/C06/C16 have verified bounded compiler-cache lifecycle and doctor, not general
SDK/provider management. C07/C11 delegate existing supported Meo operations, with
small projected projects and noninteractive transport limits. C12 has one-shot
command/target/bootstrap JSON, not a persistent event protocol. C15 preserves the
product boundary and defers package migration. C17 has explicit trusted command
registration, collisions and safe mode, not a complete extension lifecycle.
Other capabilities and the broader acceptance rows remain planned. This register
must not be read as a completed Flutter-equivalent toolkit.

The first design concentrated on create/build/target providers. Full workflow
parity also needs command registration, settings, SDK artifacts, device and app
sessions, testing, variants and generated assets. These need explicit contracts
before the first implementation; they do not all need to ship in its first slice.

Meo currently shares option spellings, not its complete parser. The comment in
[cli_options.h](../../driver/common/cli_options.h) explicitly leaves acceptance and
application to the hosts. [Windows](../../driver/cli/main.c),
[Linux](../../driver/cli/main_linux.c) and [macOS](../../driver/cli/main_macos.c)
still parse options separately. The destination is one registry-backed parser,
with built-in and installed command descriptors using the same representation.

The earlier conversational implication that Flutter already offers unrestricted
user-defined top-level commands was not established by the cited safe-mode flag.
Tool-extension loading alone does not prove that capability. Meo user-defined
commands are an explicit design requirement regardless of the upstream boundary.
Keep that requirement separate from verified Flutter features.

## Verified upstream extension boundary

The follow-up source audit identified upstream revision
`27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97` through GitHub's tree API and
inspected its extension API and registration. This identifies the extension
evidence; it does not pin earlier moving-branch reads or qualify a released SDK.

At that revision, [feature settings](https://github.com/flutter/flutter/blob/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/lib/src/features.dart)
make tool extensions available on master and disabled by default; beta/stable
inherit unavailable settings. Safe mode disables loading. The
[command registration](https://github.com/flutter/flutter/blob/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/lib/executable.dart)
constructs a fixed command list. The
[extension exports](https://github.com/flutter/flutter/blob/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/packages/flutter_tools_extension/lib/flutter_tools_extension.dart)
expose seven service areas, without a generic command service.

The [service definitions](https://github.com/flutter/flutter/tree/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/packages/flutter_tools_extension/lib/src)
cover templates, diagnostics, configuration, artifacts, build/assemble, cleanup
and devices. Device services include emulators, app installation/lifecycle, logs
and capture. Configuration actions update extension-owned settings; they do not
demonstrate arbitrary top-level commands. Thus broad platform extensibility is
verified, while unrestricted command extensibility is not established here.

[Discovery](https://github.com/flutter/flutter/blob/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/lib/src/experimental/project_extension_finder.dart)
finds package entrypoints using resolved project dependencies and workspace
membership, checks containment and orders results deterministically. The
[manager](https://github.com/flutter/flutter/blob/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/lib/src/experimental/extension_manager.dart)
prepares extensions and filters host/service compatibility. The
[connection implementation](https://github.com/flutter/flutter/blob/27a5b50c6cc7e0150c5ee63e62bf2bf8c7e80a97/packages/flutter_tools/lib/src/experimental/extension_discovery.dart)
uses isolates and structured messages, with exit handling and bounded shutdown.
Meo adopts versioning, deterministic discovery and lifecycle handling through
host processes; it does not adopt Dart isolates or automatic workspace execution.

## Documented command coverage

The [official Flutter CLI reference](https://docs.flutter.dev/reference/flutter-cli)
lists the following 25 commands. Each has a Meo disposition below. This is a
workflow mapping, not a promise to copy exact spellings or Flutter internals.
Existing Meo commands and their behavior take precedence for compatibility.
The [Meo/Meow product boundary](phase-44-toolchain.md#meo-and-meow-product-boundary)
governs every row. Meow owns toolkit commands, settings, providers and application
sessions; Meo retains CLI projects, language commands, shared compiler build contracts,
LSP and DAP; Meow owns public package/library and non-CLI project management. Meow delegates those existing operations through supported interfaces.
Toolkit configuration belongs to Meow and must not extend Meo's strict manifest
schema implicitly. The [bootstrap contract](phase-44-cli-bootstrap.md) places
Meow under `meow/`, written in Meo with a qualified compiler pin; compiler/runtime
stay in C. These are separate products, not a migration of Meo driver code.

Delivery slices refer to the contract's 44.5a–h work packages. **Foundation**
means the contract and first implementation must support that kind of extension;
**provider** means the operation ships only when a selected provider is qualified;
**later** means explicitly deferred functionality, not a hidden completeness claim.

| Flutter command | Proposed Meo/Meow disposition | Delivery |
| --- | --- | --- |
| `analyze` | Delegate to `meo check`; retain compiler/LSP ownership. | Existing workflow, 44.5b/c |
| `assemble` | Expose read-only plan/step diagnostics; internal steps reuse the package transaction. | Foundation, 44.5a/d |
| `attach` | Qualified DAP attach/session operation; retain process/artifact identity. | Provider, 44.5e/g |
| `bash-completion` | Generate Meow completion from its registry, including installed Meow commands. | Foundation, 44.5a/b |
| `build` | Select artifact/profile/variant through metadata, then use the existing transaction. | Foundation, 44.5c/d |
| `channel` | SDK catalogue/release-track selection, separate from project pins. | Later SDK manager, 44.5h |
| `clean` | Remove declared generated outputs only; preserve source, locks and unrelated files. | Foundation, 44.5d |
| `config` | Typed provider settings with scope, origin and explicit mutation. | Foundation, 44.5a/e |
| `create` | Versioned templates; CLI, Meo package, C ABI library and app remain distinct intents. | Foundation, 44.5b |
| `custom-devices` | Validated local device definitions referencing installed profiles/transports. | Provider, 44.5e |
| `devices` | Discovery, readiness and supported-operation facts, including unavailable reasons. | Foundation, 44.5e |
| `doctor` | Aggregate core and provider checks; report fixes without applying them implicitly. | Foundation, 44.5e |
| `downgrade` | Transactional SDK/provider rollback with compatibility checks. | Later SDK manager, 44.5h |
| `drive` | Device integration-test runner capability; avoid a second compile path. | Provider, 44.5e/g |
| `emulators` | Provider-owned list/create/start/stop operations with declared prerequisites. | Provider, 44.5e/g |
| `gen-l10n` | Installed generation command with declared inputs/outputs. | Extension proof, 44.5f |
| `install` | Explicit device application deployment; distinguish tool/package installation. | Provider, 44.5e/g |
| `logs` | Cancellable app/device log stream with structured machine events. | Provider, 44.5e |
| `precache` | Explicit SDK-artifact preparation from pinned metadata; offline readiness inspection. | Foundation, 44.5a/e |
| `pub` | Map dependency operations to Meo's existing planner/lock; no parallel framework package manager. | Preserve now; extend 44.5h |
| `run` | Existing argv/cwd/stdio/exit behavior plus qualified device sessions. | Foundation, 44.5d/e |
| `screenshot` | Optional provider capture operation; unsupported devices report its absence. | Provider, 44.5e/g |
| `symbolize` | Artifact-bound native stack symbolication/source-map service. | Provider, 44.5e/g |
| `test` | Preserve discovery/selection/JSON; add runner and device capabilities explicitly. | Foundation, 44.5d/e |
| `upgrade` | Explicit staged SDK/provider upgrade with repair and rollback. | Later SDK manager, 44.5h |

This accounts for every command in that documentation table. Full SDK manager
and real device completion remain separate deliverables; a schema entry or fake
provider does not mark them implemented.

### Source-level additions and adjacent Dart tools

Flutter's [registration source](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/executable.dart)
also contains daemon, debug-adapter, generation and preview tooling, with some
development-only commands. These are source-level observations, not an additional
stable public API promise. Meo needs machine sessions and DAP integration; it
does not need to expose every internal assembly or SDK-maintainer command.

### Nested workflows that affect the architecture

The [build registration](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/build.dart)
covers mobile meow/packages/archives, desktop applications, web bundles and native
embedding formats such as AARs, frameworks and Swift packages. Dynamic extension
targets supplement built-ins. For Meo, **artifact kind is a separate registered
concept from platform**: the same target can produce an app, shared library,
archive or SDK-specific bundle. Optional signing/export stages belong to a
provider and require explicit action; web and native embedding are not qualified
merely by supporting this schema.

[Pub's subcommand reference](https://dart.dev/tools/pub/cmd) includes add/remove,
resolution/update/downgrade, dependency/outdated inspection, cache, unpack,
publication and credentials. Meo should plan dependency explanations, pin-aware
updates and explicit cache/installation lifecycle. A public registry, credential
store and publication service remain later reviewed work. Existing direct-Git
rejection and offline package semantics stay intact until deliberately changed.

[Assets](https://docs.flutter.dev/ui/assets/assets-and-images) include declared
resources, platform selection, variants and build-time transformations. Meo needs
declared asset inputs, transformations and generated outputs in its plan, plus a
qualified runtime loading contract. Copying files at create time alone cannot
provide asset build parity. Fonts, icons and localization remain SDK resources;
their selection cannot become special cases in compiler semantics.

The registry also needs cross-cutting option rules: help/verbosity/color,
project directory, noninteractive operation, output format, device/target
selection, build mode, variant and exact argument forwarding. Define precedence,
conflicts, exit status and unsupported-operation diagnostics once. Capture a
complete help/options snapshot from an installed pinned Flutter SDK before any
claim of flag-level parity. The present audit covers command/workflow breadth,
not every flag in every platform command.

The [Dart command reference](https://dart.dev/tools/dart-tool) adds formatting,
documentation, fixes/migration, tooling diagnostics and installed CLI tools.
Preserve Meo `fmt`, `lsp` and `debug`; leave room for generators, docs and migration
extensions. Source rewriting needs preview, explicit application and regressions.
No extension can weaken language ownership or silently rewrite project intent.

## Requirements beyond command names

| ID | Capability contract | Owner and evidence required |
| --- | --- | --- |
| C01 | Registered commands, nested subcommands, typed arguments/options, aliases, help and completion. | Meow registry/parser; extension proof without Meo/Meow/editor rebuild. |
| C02 | Versioned templates and explicit migration. | Catalogue/renderer; transactional create and Meo CLI workflows and explicit legacy-library migration. |
| C03 | Host/target/board/device resolution and operation availability. | Generic resolver plus providers; deterministic selection and actionable missing-capability results. |
| C04 | Typed settings, scopes, defaults and origin inspection. | Shared settings resolver; identical CLI/editor values and explicit writes. |
| C05 | Tool/SDK artifact requirements, preparation, offline caches and repair. | Artifact manager plus providers; missing/tampered inputs fail before build publication. |
| C06 | Doctor checks, structured readiness reasons and suggested fixes. | Shared aggregator plus provider probes; inspection never performs a repair implicitly. |
| C07 | Incremental planning, assets, native inputs, packaging and atomic artifact sets. | Existing transaction plus typed steps; invalidation and failure preservation across providers. |
| C08 | Build modes and application variants independent of target/device. | Shared plan; configuration/assets affect identity without changing V1 arithmetic or ownership. |
| C09 | Physical/custom devices and emulator lifecycle. | Transport providers; no SDK/hardware capability inferred from a label. |
| C10 | App install/uninstall, start/stop, attach/detach, logs and capture. | Provider services plus DAP owner; bounded cancellable sessions and no stale executable launch. |
| C11 | Test discovery, selection, runner requirements and structured results. | Shared test planner; host and device runners reuse compile/publication. |
| C12 | One-shot machine results and persistent progress/device/app events. | Tool protocol owner; versioning, cancellation, backpressure and process cleanup; LSP/DAP retain their roles. |
| C13 | Generated resources/localization and project-defined recipes. | Command/step registries; declared dependencies/outputs, cycle rejection and explicit execution. |
| C14 | Symbols, crash mapping, size/profiling reports and debugger preparation. | Existing source-map/DAP owners plus optional inspection providers; exact artifact association. |
| C15 | Distinct Meo source dependencies, Meow components/cache and device-app lifecycles. | Meow owns public package/non-CLI project configuration; Meo retains compiler semantics and backend integration, with explicit legacy migration. |
| C16 | SDK/provider installation, upgrade, rollback and distribution compatibility. | Distribution manager; side-by-side staging, atomic selection and honest support matrix. |
| C17 | Extension disable/recovery, compatibility and deterministic collisions. | Registry/provider manager; core help/doctor/recovery usable with extensions disabled. |
| C18 | Rapid edit/build/relaunch workflow. | Shared pipeline; watch/relaunch may be added after qualification, state-preserving reload needs separate runtime design. |

C01–C18 are coverage IDs, not new compiler rule owners. Each implementation PR
must name its capability IDs, actual supported operations and qualification
evidence. The contracts must be coherent before implementation starts; later
features remain visibly deferred.

### Settings, artifacts and variants

Upstream [config](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/config.dart)
integrates extension settings groups and checks name collisions. Upstream
[precache](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/precache.dart)
includes extension artifact preparation. Meo therefore needs settings and
artifact contribution schemas alongside commands, rather than modeling all
integration as opaque shell commands.

For Meo, declare setting type, scope, default, allowed values, sensitivity and
whether it affects build identity. Resolve invocation overrides, project values,
user values and SDK defaults explicitly; locked requirements remain constraints.
Keep machine-local tool paths and secret references outside portable locks.
Record effective origins, and require explicit mutation/migration.

Flutter [flavors](https://docs.flutter.dev/deployment/flavors) illustrate app
variants affecting identity, assets and settings. Meo's project variant should
be distinct from compile target, device and debug/release mode. Providers map a
resolved variant to native packaging without inventing platform-specific core
flags. Variants cannot alter observable arithmetic or ownership semantics.

### Testing and sessions

Flutter's [test implementation](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/test.dart)
separates host UI/unit runners from device integration runners and exposes
selection, reporting, coverage and ordering controls. Meo should preserve its
current test selection and [JSON event contract](../../docs/tooling/testing.md),
then add explicit runner capabilities. UI testing requires a real UI test adapter.
Coverage, sharding and tags stay separately qualified; Flutter's concurrent
execution is not permission to parallelize Meo compilation.

The [Flutter daemon protocol](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/doc/daemon.md)
offers stdio requests/events for devices and applications, including availability
reasons. For Meo, one-shot JSON is insufficient for long builds, device changes
and app sessions. Define progress/log/result events with session IDs, bounded
buffers, cancellation and one terminal result. Keep human output separate and
reuse tooling services behind CLI, LSP and DAP rather than competing servers.

Flutter [hot reload](https://docs.flutter.dev/tools/hot-reload) depends on runtime
code updates and framework behavior. Meo can first offer rebuild/relaunch. Neither
a command registry nor a Nuklear adapter provides state-preserving code reload,
VM services or a widget inspector. Those require separate reviewed designs.

## Proof that the architecture is broad enough

The proposed `lab-kiosk` target fixture must prove target registration. Add a
second extension fixture with a nested command, typed settings, a doctor check,
an artifact requirement and a declared generation step. Its help, completion,
machine description and VS Code action must agree without rebuilding consumers.
Also add a project recipe using the same command/step model, with no SDK provider.

Use offline fake devices to cover install/start/log/stop and optional capture,
emulator operations, attach readiness and device removal during a session.
Distinguish this from actual mobile SDK, simulator and physical hardware evidence.
Exercise safe mode, removed providers, malformed metadata, conflicts, cancellation,
lock rejection and recovery. Meow delegates one supported `meo build` operation
without holding a conflicting Meo package lock or recursively nesting builds.

## Delivery interpretation

Replicate the workflow coverage and extensibility architecture, retaining Meo's
command compatibility and language/runtime contracts. First ship registry and
protocol foundations in Meow, supported Meo delegation and one independent command plus
target provider. Follow with artifact/settings/readiness services and qualified
device sessions. Track every later row explicitly; do not advertise full Flutter
parity when only project creation and desktop builds exist.

Research-only verification uses documentation/link checks and inspection of the
coverage table. No SDK acquisition, emulator launch, physical device access,
signing, distribution mutation or production CLI implementation occurred here.
