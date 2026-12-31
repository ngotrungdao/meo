# Dart and Flutter toolchain research for Meo

> **Status:** research completed; recommendations proposed · **Authority:** design input · **Owner:** compiler/tooling team

This research supports [Phase 44](../../plans/phase-44.md), its proposed
[toolchain contract](phase-44-toolchain.md) and the broader
[CLI capability register](phase-44-cli-parity.md). It does not claim that the proposed
commands or platforms are implemented. Research date: 2026-12-31. Official
documentation and upstream source were inspected; neither SDK was installed or
executed. Flutter documentation identifies version 3.50 and Dart documentation
identifies 3.14. Source links below use moving upstream branches, not a pinned
release or a guaranteed extension ABI. The follow-up extension audit pins its
source evidence separately in the capability register.

## Recommendation

Adapt the findings to the [Meo/Meow product boundary](phase-44-toolchain.md#meo-and-meow-product-boundary):
Meo is the existing language toolchain; Meow is a separate Meo-written application
toolkit under `meow/`. This replaces the earlier single-CLI adaptation, not the
historical upstream observations below. Meow has its own commands/version and
qualified compiler pin while delegating Meo source/package/build behavior.

Give Meow coherent create/build/run/test/device workflows resembling the reference.
Keep metadata and SDK operations in replaceable packages, preserve existing Meo
commands, and keep language semantics independent. The products have separate
development cycles; compiler/runtime remain C. See the [bootstrap contract](phase-44-cli-bootstrap.md).

The useful model is **generic commands + declarative profiles + executable
providers + target runtime ports**. A manifest can describe a supported port;
it cannot implement a missing ABI, scheduler, graphics driver or flashing tool.
New platforms must not require adding cases to the generic command planner,
compiler language rules or VS Code extension.

## What Dart and Flutter actually provide

| Area | Upstream finding | Transfer to Meo |
| --- | --- | --- |
| Command experience | Dart and Flutter offer coherent language/application tooling. The follow-up register maps all 25 documented Flutter commands. | Meow has one registry/parser for its built-ins and contributed commands; Meo keeps its own language commands. |
| Templates | Dart exposes named project templates; Flutter renders template files using project context. Flutter's creation command still contains platform-specific selection logic. | Versioned template assets and constrained substitution; platform selection belongs in catalogue metadata. |
| Project state | Pub separates project declarations, resolved dependency versions and generated package configuration. | Keep user intent, portable locks and disposable host state distinct. |
| Native builds | Dart build/link hooks communicate structured inputs and outputs for native assets. | A versioned provider protocol with declared inputs and outputs, cancellation and failure handling. |
| Device experience | Flutter exposes doctor, devices, run, install and debugging workflows. | Resolve a device instance to a target profile and reuse the same build plan. |
| Extensibility | Flutter upstream has feature-gated services spanning templates, settings, diagnostics, artifacts, build, cleanup and devices. General user top-level commands were not verified. | Register common services and explicitly support namespaced Meo user commands. |
| Runtime integration | Flutter separates framework, engine and platform embedder; federated plugins separate a public interface from platform implementations. | Separate app API, target runtime/UI ports and host-executed build providers. |
| IDE integration | Flutter's daemon uses structured requests and device/app events. | Stable machine-readable discovery and plan results; preserve Meo's existing LSP and DAP owners. |

Sources for the command experience are the official
[Dart tool overview](https://dart.dev/tools/dart-tool),
[Dart create reference](https://dart.dev/tools/dart-create) and
[Flutter CLI reference](https://docs.flutter.dev/reference/flutter-cli).
These describe the UX benchmark, not a requirement to reproduce every command.

### Creation is partly data, partly tool code

Flutter's [template renderer](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/template.dart)
consumes template assets, but its
[create command](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/create.dart)
also knows individual platforms. Copying that implementation literally would
preserve the central platform switches the user wants to avoid. Meo should take
the template approach and move selection, prerequisites and defaults into
validated package metadata.

Project creation should be transactional and work offline from installed
templates. It should not silently acquire SDKs, overwrite a project or execute
arbitrary template hooks. A template version belongs in the project lock so
later migration can identify the original inputs.

### Dynamic extensions are a relevant, qualified precedent

Flutter's current
[build command](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/build.dart)
registers built-in platform subcommands and can add targets discovered through
extensions. Its
[experimental extension manager](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/experimental/extension_build_manager.dart)
gates discovery behind a feature flag and routes structured build/assemble
requests to providers. This is evidence for the architecture, not a stable
released protocol Meo can depend upon.

Meo should have one registration and planning path for bundled and separately
installed providers. Provider identity, protocol compatibility, collision
handling and capability validation must be explicit. Add bounded liveness and
cancellation rather than inheriting indefinite provider waits.

The follow-up audit establishes that the feature is master-only and disabled by
default in the inspected source. Safe-mode support does not establish arbitrary
command registration. See the register's [verified extension boundary](phase-44-cli-parity.md#verified-upstream-extension-boundary)
for pinned sources, the actual service surface and the correction to the earlier
conversational claim. Meo user commands remain a separate explicit requirement.

### Locks and hooks solve different problems

Pub's [get command](https://dart.dev/tools/pub/cmd/pub-get) distinguishes the
manifest, lock and generated configuration. Its offline and enforced-lockfile
modes are useful references. A resolution lock must not be presented as freezing
editable local path contents. Meo's existing editable-path behavior remains;
verified distributed inputs need a separate, explicit content contract.

[Dart hooks](https://dart.dev/tools/hooks) provide structured native build/link
integration. Meo should borrow declared inputs, outputs and versioned messages,
while preserving serialized compilation and explicit acquisition. A hook's
ability to run a process does not make it a sandbox or authorize network access.

Flutter's [build system](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/build_system/build_system.dart)
models dependencies and invalidation. Meo needs cache identities covering the
compiler, providers, tools, target/profile, declared environment and all actual
inputs. A cached artifact must pass the same publication and verification rules
as a fresh one.

### Devices, runtime plugins and build providers are separate

Flutter's [custom device configuration](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/custom_devices/custom_device_config.dart)
supports command-based remote-device operations. The inspected configuration
also restricts supported platform kinds. It is not evidence that arbitrary
microcontrollers can run Flutter or that deployment configuration supplies a
compiler/runtime port.

The [architectural overview](https://docs.flutter.dev/resources/architectural-overview)
assigns windowing, rendering, input and lifecycle integration to platform
embedders. The [package/plugin guide](https://docs.flutter.dev/packages-and-plugins/developing-packages)
describes federated implementations and endorsed defaults. These are useful
patterns for Meo's default UI API and replaceable target adapters; runtime
plugins must remain distinct from host-side SDK/build providers.

The [daemon implementation](https://raw.githubusercontent.com/flutter/flutter/master/packages/flutter_tools/lib/src/commands/daemon.dart)
provides a structured IDE/device interface. Meo can expose discovery and plan
data without teaching VS Code Android, iOS or board-specific commands. An
additional persistent daemon is optional; LSP and DAP continue to own their
existing protocols.

## Gaps in the current Meo structure

These are extension-boundary observations, not claims that every current branch
is a bug. The original twelve maturity findings remain in the
[Phase 44 ledger](../../plans/phase-44-gaps.json).

| Current owner | Observation | Proposed destination |
| --- | --- | --- |
| [CLI commands](../../driver/common/commands/cli_commands.c) | Template contents and paths are compiled into command code. | Meow catalogue/assets and renderer for toolkit templates; existing Meo templates remain supported. |
| [CLI option table](../../driver/common/cli_options.h) | Shared spellings exist, but host drivers still parse and accept options separately. | Retain Meo parsing; implement a separate Meow registry for toolkit descriptors, delegating supported Meo commands. |
| [Package plan](../../driver/common/package_plan.h) | Existing lock/build/publication workflow is the integration point. | Delegate the existing plan; review missing public integration separately, never copy the compiler pipeline. |
| [Target interface](../../driver/target/target.h), [Linux targets](../../driver/target/linux.c) | Enumerated targets, named selection and static target state constrain extension. | Meow profiles select supported targets; new Meo ABI/runtime adapters require separate reviewed work. |
| [Source build](../../driver/common/source_build.c) | An iOS simulator name is checked directly for a native-library restriction. | Keep the Meo rejection; Meow reports this capability limit instead of bypassing it. |
| [Task runtime](../../runtime/concurrency/task_runtime/00_meo_task_runtime.inc) | Real OS-specific scheduler/runtime implementation exists. | Readable, reviewed runtime port sources; profiles select qualified ports. |
| [Mobile workbench build](../applications/workbench/mobile/build.py) | Application-specific emission, SDK preparation and packaging orchestration. | Meow providers reuse qualified packaging behavior around the existing Meo transaction. |
| [Nuklear/SDL preparation](../packages/nuklear_sdl/prepare.py) | Existing pinned preparation and staged publication offer reusable experience. | Author-time package preparation; no implicit acquisition during normal builds. |

## What should feel familiar, and what stays Meo

Users should create a project, inspect prerequisites, choose a device and run it
through one tool. A GUI project gets Nuklear as the ordinary SDK default and a
qualified adapter selected by the target/device profile. Desktop and mobile can
share an SDL adapter where qualified. Embedded profiles may select board-specific
display/input adapters. Different boards using the same CPU can require different
adapters; architecture alone is insufficient.

The minimal compiler and CLI/library workflow must remain usable without optional
Meow and its optional application components. Meow is independently installed
and invokes Meo; ordinary Meo workflows do not depend on the toolkit. Defaults belong to the versioned
component catalogue and project lock, so an update cannot silently replace an
existing project's UI or adapter. Dear
ImGui or another UI can be an explicit alternative package.

Meo retains its ownership rules, deterministic cleanup and Clang/LLD backend.
This research does not propose a Dart VM, Flutter engine, hot reload, web target
or automatic managed-memory model. Android/iOS/MCU support requires its own real
runtime, SDK, hardware and debugger qualification.

## Decision and evidence boundary

Adopt Flutter-like workflow consistency and the separation of declared project
intent from generated state. Go further toward external target registration than
Flutter's built-in platform command implementation. Use structured providers
where behavior is required rather than turning manifests into an unrestricted
scripting language.

The implementation acceptance tests include both an installed fictional target
for an already qualified ABI/runtime and an independent command/settings/artifact
extension. They must integrate without rebuilding the compiler, generic CLI or
VS Code extension. This proves extensibility; it does not qualify new hardware or
complete every Flutter workflow. Full work packages and ownership rules are in the
[proposed toolchain contract](phase-44-toolchain.md).
