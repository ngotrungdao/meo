# Meow data-driven application toolkit

> **Status:** foundation implemented; qualification incomplete · **Authority:** implementation plan · **Owner:** Meow maintainers; Meo integration owners

Revised **2026-12-31**: Meow is a separate executable under `meow/`, written in
Meo. This supersedes the single-CLI/rewrite proposal; existing `meo.exe` tooling
stays in C under `driver/`. See the [folder layout](phase-44-toolchain-layout.md),
[bootstrap contract](phase-44-cli-bootstrap.md), [research](phase-44-toolchain-research.md)
and [C01–C18 capability register](phase-44-cli-parity.md).
This remains part of [Phase 44 work package 44.5](../../plans/phase-44.md#445--finish-the-offline-packagedeveloper-workflow).
The implementation record distinguishes delivered commands from future platform and release gates.
The [approved outlook](outlook.md) governs framework scope, its default Nuklear
GUI, CLI/REST application families, later microcontrollers and AI/game boundaries.

## Foundation implementation

### Source and native input integration contract

The remaining-work integration adds optional Meo driver manifest fields
`package.source_directory`, `package.native_directory` and
`package.debug_directory`. Each is a nonempty relative forward-slash directory;
defaults preserve existing projects. The shared manifest reader owns validation,
the shared graph owns canonical source/native input roots, and the shared debug
plan owns launch-directory selection. Standard packages cannot redirect source
or native roots. Native files remain confined to their explicitly selected
native root; no include/library traversal check is weakened. Meow projects
select their original source/native directories from an owned generated backend
manifest, preserving original LSP/debug source identity without copied semantics
or a second build pipeline. Compiler APIs, ownership, arithmetic and ABI stay
unchanged. Packages now live under `meow/packages/`; stdlib stays with Meo.

The generic Meo manifest verification contract is `[verified] format = 1` with
`[verified.inputs]` mapping native-root-relative paths to lowercase SHA-256
digests. Editable projects may omit it. The shared package verifier checks disk
bytes and analysis overlays; CLI, LSP and DAP reuse it. Meow projects project
their SDK content lock and project metadata into this contract. The mechanism knows no SDK/device or
Meow policy and does not authenticate publishers. Bounds are 4,096 inputs,
256 MiB per file and 512 MiB per verification. Hashing reuses the existing
standard hash provider, with filesystem access in the host layer.

The [development guide](../README.md) owns current setup and limitations.
The Meo-written registry/templates/project delegation and pinned compiler cache
are implemented under `meow/`, with focused project/native-consumer and memory
regressions. Metadata-only discovery, nested typed external commands, extra
target profiles and templates work without rebuilding the executables. The SDK/session implementation record below extends this foundation; the
C01-C18 register and broader acceptance gates remain explicit. No packages were moved, and no Meow editor/debug/app-platform support
is inferred from the compiler's existing support.

## Meo and Meow product boundary

| Product | Implementation and ownership |
| --- | --- |
| Meo / `meo.exe` | Future public project surface: CLI projects only, with stdlib. C compiler/runtime, check/fmt/test, LSP/DAP and shared compilation contracts remain Meo-owned. |
| Meow / `meow.exe` | Packages, reusable libraries, C ABI libraries and all non-CLI application projects, plus templates, SDKs, devices, packaging and deployment. Written in Meo. |

Meow has its own version, installation and release cycle, and a qualified pinned
Meo compiler. Meo must build and function without Meow. Meow consumes supported
Meo interfaces; it does not replace the compiler, migrate the existing driver or
introduce new source grammar/ownership/ABI rules. The approved backend remains
C emission through Clang/LLD. The approved future public split is **Meo CLI
projects only; Meow owns every other project type**. Existing non-CLI Meo commands
such as `create lib` require an explicit compatibility/deprecation and project
migration plan; this documentation update does not remove them today.
The subsequently approved current Meo surface also includes `create package`
for reusable source packages (`kind = "package"`), distinct from `create lib`
native shared libraries (`kind = "library"`). Their common manifest and graph
rules remain in Meo. See the [package acquisition research](github-packages-research.md).
The [package migration](phase-44-toolchain-layout.md#ownership-and-dependencies) places
framework packages in `meow/packages/`, leaving stdlib with Meo. AI experiment
packages live outside the framework under the [outlook](outlook.md). The approved
[package-management plan](github-packages-research.md) gives one shared tool
acquisition, source locking and caching, outside the compiler core. Meo exposes
it and Meow delegates to it; Meow retains framework and SDK workflows. Any future retirement of the current Meo creation commands
requires a separately approved compatibility and migration change.

Start with exact-argument subprocess calls to existing Meo commands. Preserve
working directory, stdio, cancellation, diagnostics and exit status. If a needed
artifact or machine interface is missing, document that integration gap and review
a narrowly scoped Meo driver contract separately. Do not use private ASTs, add an
unreviewed FFI bridge or bypass the existing package/publication pipeline.

Meow package/library/application projects are Meow projects, not additional
public Meo project kinds. Their project/dependency/asset/provider configuration
belongs to a reviewed Meow manifest/lock contract, provisionally `meow.toml`.
Do not require users to maintain a second Meo project as the application's public
authority. Existing Meo manifest/lock forms are migration inputs, not the permanent
model for every Meow project. Do not silently rewrite projects or pins.

Meow owns project/package orchestration; Meo retains compiler source semantics
and the shared compile/verify/publication implementation. Backend ability to
compile/link library artifacts does not expose a public Meo library-project type.
Define the supported integration adapter without copying semantic resolution or
creating a second compiler path; review any necessary driver-interface change.
The Meo compiler must remain buildable without loading/running Meow.

Meow's own source project uses `meow/meo.toml` and `meow/meo.lock`.
`meow/bootstrap/compiler-pin.json` identifies its build compiler and compatible
inputs, not another source dependency graph. Reports distinguish Meow version,
bootstrap compiler, selected project compiler and provider/SDK versions. A single
installation identity is not assumed across these separate products.

## Separate language and CLI toolchain development

Language/compiler/runtime development remains under `compiler/`, `runtime/`
and its existing standard-library owners. Meo driver development stays under
`driver/`. Meow development lives under `meow/`, with independent tests and a
pinned compiler. Meow and its providers cannot redefine source legality,
arithmetic, ownership, diagnostics or cleanup. New target ABI/runtime/stdlib
facilities require separately scoped Meo work, not incidental toolkit changes.

No reverse dependency from compiler semantics/runtime to Meow commands,
catalogues, providers or editor actions is permitted. Preserve existing public
compiler API/ABI and reviewed bridges/Phase 43 shared kernels. Meow uses copied
results and stable interfaces, never compiler invocation pointers. Language
conformance and Meow orchestration tests remain independently selectable, with
focused cross-product integration gates. Build/test execution stays serialized
and retains the existing Windows package guard.

## Single owners

| Concern | Accountable owner |
| --- | --- |
| Source semantics, ownership, diagnostics and code generation | Existing Meo compiler/runtime rule owners. |
| Meo CLI grammar and shared compiler build/verify/publication | Existing Meo driver owners; Meow delegates. |
| Meow command grammar/help/completion | One Meow descriptor registry/parser, used by bundled and installed commands. |
| Toolkit settings/profile/component selection | Meow resolver, producing copied immutable plan facts. |
| SDK/device/app operations | Versioned host providers and Meow session coordinator. |
| Runtime/UI implementation | Ordinary target libraries and reviewed native ports, outside compiler semantics. |
| LSP/DAP and debug maps | Existing Meo server/debug/source-map owners. |
| Meow editor actions | Frontend over Meow machine data; no duplicate source analysis/build policy. |
| Bootstrap promotion and bounded cleanup | Meow bootstrap manager using the separate qualification/retention contract. |

## Data-driven components and defaults

Register versioned templates, target profiles, board/device profiles, commands,
settings, SDK artifacts, provider services and UI/runtime bindings. A catalogue
supplies reviewed compatible defaults. Host, compile target, board/device,
artifact kind, build mode and application variant remain distinct axes.

Meow's app defaults select Nuklear. A qualified profile chooses an SDL or
board-specific display/input adapter automatically. Explicit alternatives remain
possible. Meo CLI projects acquire no UI dependency. Profiles
select real supported implementations; metadata cannot create missing ABI,
scheduler, graphics or debugger support or weaken V1 language rules.

Resolve locked toolkit selections first, then compatible installed defaults.
Reject ambiguity, duplicate IDs and incompatible schema/protocol versions.
Generic Meow policy contains no application-platform switches; executable SDK
behavior belongs in providers and OS effects in host facilities. New runtime
ports remain explicit implementation/qualification work.

## Command and extension contract

Illustrative proposed commands, not executable documentation:

```text
meo create cli hello
meow create package utilities
meow create app notebook
meow create c-library calculator
meow targets --json
meow devices --json
meow doctor --target <profile-id>
meow build --target <profile-id>
meow run --device <instance-id>
meow debug --device <instance-id>
meow acme assets generate --format binary
```

Meo creates CLI projects; Meow creates all other project types and invokes
the compiler through the shared integration contract. A reusable Meo package and C ABI shared library remain distinct
intents. Generated projects use visible imports/entrypoint code and ordinary
Meo ownership. Creation is staged/transactional and rejects unintended overwrite.

One descriptor schema declares namespace, nested path, help, positional arguments,
typed options/defaults/cardinality/conflicts/aliases, context requirements,
completion, effects and execution endpoint. Meow built-ins and installed commands
use that representation; provider behavior receives validated arguments rather
than reparsing them. Reserve Meow core names and reject namespace collisions.
Namespaced Meow commands do not inject commands into `meo.exe`.

Help/completion/discovery reads metadata without executing providers. Recipes use
typed declared steps, reject cycles and execute only on explicit invocation.
A recipe invokes the one delegated Meo build operation; it must not recursively
spawn Meow/Meo builds that deadlock or evade package locking. Provide extension
inspection/disable and safe mode. Noninteractive calls report input-required
instead of hanging on prompts. Executable providers require explicit trust;
a process boundary is not a sandbox.

## Settings, artifacts and services

Define separate versioned contracts for templates, configuration, diagnostics,
SDK artifacts, build/cleanup, devices/emulators, test runners and app sessions.
Settings declare type, scope, origin, default, allowed values, sensitivity and
cache relevance. Invocation overrides precede project/user/catalogue defaults,
subject to locked compatibility. Writes are explicit and validated.

Separate Meow project/package dependencies, provider installation, SDK caches and
apps deployed to devices. Preserve offline/local dependency semantics. Missing
SDK inputs are actionable errors; create/build/doctor/editor-open do not download,
update pins, repair installations or execute acquisition hooks implicitly.

Providers advertise qualified operations: discovery/readiness, emulator lifecycle,
bundle resolution, install/uninstall/status, start/stop, logs and optional capture.
Debug launch/attach/detach and symbolication delegate to existing Meo/DAP/native
tool contracts. Unsupported operations reject clearly. UI/device testing,
coverage, tags/sharding and profiling need their own evidence, not a schema flag.

## Plans, protocol and one compiler pipeline

Use versioned structured process messages with request/session IDs, capability
negotiation, bounded messages, progress/heartbeat, separate logs, cancellation,
child cleanup and one terminal result. Support one-shot JSON and streamed device,
app and progress events with bounded queues/backpressure. Start with stdio;
no TCP daemon is required. Existing Meo test/LSP/DAP protocols retain their owners.

The Meow plan declares tools, argv, cwd/environment, input identities, outputs
and artifact roles. Stages include assets/native SDK work and packaging around
verified Meo outputs. Meo retains source-semantic resolution, compilation, verification and atomic
compiler-artifact publication; Meow supplies its reviewed project/build inputs. Meow owns packaging output
transactions; a failure preserves the previous package and never launches an old
executable after a failed rebuild. Build does not deploy; clean removes only
owned generated paths and never evicts bootstrap seeds.

Cache identities cover Meow/provider/compiler/tool versions, selected profiles,
variants, inputs and relevant environment. Keep secrets/local SDK paths out of
portable records. Do not persist borrowed compiler data or mask the first error.

## LSP, debugging and editor integration

Retain Meo's LSP and DAP under `driver/lsp` and `driver/debug`, with source maps
under the current compiler owners. Meow may discover/select a device and prepare
a launch, but does not own a second language server, semantic checker or debugger.
VS Code uses Meow discovery/settings/actions for toolkit UX and Meo for language
features. Report each selected product/compiler identity and reject incompatible
launch artifacts. Missing device SDKs must not disable ordinary source analysis.

## Delivery inside 44.5

| Work package | Concrete output and acceptance |
| --- | --- |
| 44.5a — Contracts and seed | Review separate-product/config/interface contracts, C01–C18 and schemas; qualify the initial Meow compiler pin and independent Meo C build. |
| 44.5b — Meow project and catalogue | Create `meow/` as an ordinary Meo project; implement its registry/parser/help/templates. Preserve Meo CLI behavior; migrate legacy library/package UX explicitly to Meow. |
| 44.5c — Profiles | Generic metadata registration/selection with qualified capability facts; no platform switches or changed compiler semantics. |
| 44.5d — Integration | Delegate existing Meo build/lock/verify/publication and add transactional SDK packaging, cancellation and cleanup. |
| 44.5e — Services | Meow settings, doctor, artifacts, test/device/app sessions and machine events; integrate existing LSP/DAP/editor contracts. |
| 44.5f — Extension proof | Install independent command and target fixtures without rebuilding Meo, Meow or VS Code. |
| 44.5g — Real adapters | Qualify existing desktop workflows first; separate mobile SDK/device and future runtime/board gates. |
| 44.5h — Lifecycle | Meow/provider install/repair/upgrade/rollback, bounded bootstrap promotion/cleanup and honest per-operation support evidence. |

## Required acceptance evidence

- Meo builds/tests without Meow; Meow builds against its pin without rebuilding
  Meo; removing Meow leaves Meo CLI projects and language/LSP/DAP behavior intact.
- Real projects start with `meo create cli` or a corresponding Meow template,
  then build/run/test/debug through the relevant actual CLI path. Exercise paths
  with spaces/Unicode, exact argv, cwd, stdio, exit status and failed-output preservation.
- Prove an independent `lab-kiosk` profile for an already qualified runtime and
  a nested `acme assets generate` extension with settings, doctor/artifact needs
  and declared outputs. Discovery/help/completion/editor actions agree without
  rebuilding consumers. Removal reports missing components, never stale execution.
- Fake SDK/device providers cover malformed data, conflicts, timeout/crash,
  cancellation, slow streams, device removal, allocation denial and recovery.
  Managed allocations end at zero; inspect native/OS resource counters separately.
- Exercise A/B/A profile switching and distinct boards sharing one CPU. Source
  decisions remain compiler-owned; capability differences remain explicit.
- Qualify bootstrap trust/initial seed, component compatibility, independent pin
  refresh, rollback and bounded two-seed retention with crash/cleanup controls.
  Resolve the previously identified bootstrap integration gaps before claiming completion.
- Architecture checks reject new compiler-to-Meow dependencies and unreviewed
  private access. Run Windows and WSL groups sequentially, applicable quick,
  distribution and installed-client gates. Record macOS and actual hardware
  qualification separately. No signing/publication or unrequested live/stress runs.

No new platform support follows from a catalogue entry. ESP32/Pico runtime/board
ports and state-preserving reload remain separate work. Full Flutter-like
workflow coverage must not be claimed from fixture providers or desktop builds.

## SDK and session integration implementation record

The Meo-written services and artifacts modules now register and byte-verify local
SDK descriptors/tools, interpret host-specific tool tables, parameter constraints,
argv/environment and operations, stream inherited binary transport, and package
Meo outputs transactionally. Android adb/emulator and Apple simctl adapters are
TOML data. Unsupported SDK operations fail explicitly; acquisition remains manual.
Nuklear app scaffolding consumes a prepared GUI SDK and portable content lock.
The package migration is recorded in [product migration](product-migration.md). Meo's shared manifest/package layer owns optional
source/native/debug directory projection and generic verified inputs. LSP checks
saved and unsaved protected inputs before returning cached semantic results.
Meow supplies policy metadata; no second analyzer, debugger or compiler is added.

The VS Code extension selects Meow independently, discovers toolkit commands and
routes project builds/tests/LSP/DAP through the verified compiler. Focused session
and GUI regressions record actual host qualification separately from descriptors.
The broader maturity/release/hardware gates retain their explicit requirements.

Real SDK qualification: the experimental macOS host passed Android adb device
enumeration and Apple simctl enumeration plus creation, boot, shutdown and deletion
of a test-owned simulator. These results do not qualify Android/iOS application
builds, deployment, remote debugging or physical-device behavior. Windows passed
the installed VSIX Meow LSP/DAP workflow and offline Nuklear desktop app regression.
Linux WSL passed POSIX terminal handoff/cancellation and original-source LSP/DAP.
Installed native VS Code Meow LSP/DAP acceptance also passed under Linux WSLg.
The macOS editor lane is skipped because Node/VS Code is not installed. Linux GUI
SDK preparation is unrun because CMake is unavailable; no Linux GUI qualification
is inferred from Windows results.

Packaging holds one Meow project lease across the delegated Meo build and SDK
publication. A gated real-project regression rejects a concurrent Meow build,
allows read-only SDK enumeration and rejects removal of the in-use SDK. Failed
SDK tools preserve the previous bundle; repeated success retains active/rollback
artifacts only. Shared runtime-environment validation rejects case-insensitive
`MEO_` tool-selection overrides. These are Meow policies, not host or editor rules.
