# Data-driven project and target toolchain

> **Status:** proposed · **Authority:** implementation plan · **Owner:** compiler/tooling team

Folder layout recorded **2026-12-31**: [repository layout and migration rules](phase-44-toolchain-layout.md).
Implementation language: [Meo CLI, C compiler/runtime and qualified bootstrap pin](phase-44-cli-bootstrap.md).

This companion extends [Phase 44 work package 44.5](phase-44.md#445--finish-the-offline-packagedeveloper-workflow).
Its rationale is the [Dart/Flutter research](phase-44-toolchain-research.md).
The [CLI capability register](phase-44-cli-parity.md) owns exhaustive command
coverage and C01–C18 acceptance IDs, including explicit deferred capabilities.
Nothing here changes current support claims or authorizes publication. All new
command forms and metadata described below are proposed contracts.

## Required outcome

One CLI creates and builds CLI applications, reusable Meo packages, C ABI shared
libraries and GUI applications. It also hosts user-defined commands and common
settings, artifact, device, test and app-session services. Target and device
packages supply platform knowledge. Adding an ordinary target/profile or command
using existing supported facilities requires no compiler, generic CLI or editor
rebuild. This is a broader tool ecosystem than a target-selection mechanism.

New ABI/runtime facilities still require reviewed implementation and tests.
Operating-system calls and platform SDK integration necessarily remain code;
they belong in host adapters, providers and runtime ports, rather than central
application-platform switches. Clang/LLD remains the approved backend.

## One Meo product

Meo has one public toolchain entry point: `meo`. Language, library, application,
device and extension workflows share its command registry. The Dart/Flutter
comparison supplies workflow ideas; it does not introduce a separate framework
CLI, application-language frontend or app-specific compiler. Internal providers
and approved tools such as Clang/LLD, LLDB and binding tools may remain separate
executables behind that entry point.

Keep one project declaration, `meo.toml`, and one portable project resolution
record, `meo.lock`, under the existing package planner. Extend those contracts
through reviewed schema/version migration rather than adding an app manifest,
framework lock or second package manager. The current manifest rejects unknown
fields; proposed application/tooling metadata is not accepted syntax today.
Existing package kinds, local dependency visibility, import rules, editable-path
behavior and lock compatibility remain intact until explicitly changed.

Runtime/UI libraries are ordinary Meo packages. Host tools/providers and target
code occupy distinct scopes in the same resolution model: a host tool must not
be linked into an app or interpreted as a target module dependency. Provider
descriptors describe extensions, not a second project dependency authority.
Installation inventories and host-local SDK settings remain separate from the
portable project lock because they describe the machine, not another project.

In this plan, **Meo SDK** means the coherent Meo toolchain distribution.
**Application components** are optional installable Meo packages/catalogue entries:
templates, Nuklear, adapters and SDK/device providers. Earlier references to an
application SDK mean these components, not another product a user must invoke.
They use the same Meo configuration, resolution and build path. CLI/library
projects need no UI dependency; adding application components must not replace
the installed compiler or require a second frontend.

Keep `check`, `fmt`, `test`, `build`, `run`, `debug`, `lsp`, `doctor`, `create cli`
and `create lib`. Map Flutter workflows onto these names and review genuinely new
operations in the shared grammar; do not add `pub`, `analyze` or `drive` merely to
copy branding. One selected installation identity is reported by `meo --version`
and machine output, including compiler/build and stdlib revision. Components keep
their own versions with explicit compatibility requirements; they do not all
inherit the compiler version. This extends Phase 44.2 identity work.

All projects use the same Meo language and ownership rules. Templates can emit
explicit imports and application bootstrap code; metadata cannot inject hidden
imports, change entrypoint syntax, hide owners or grant native/unsafe privileges.
Nuklear remains an optional ordinary dependency selected by app defaults, not a
compiler intrinsic or implicit standard-library addition. UI event loops,
callbacks, native handles and cancellation must obey deterministic cleanup and
the existing `v_`/`s_`/`w_`/`e_` contracts. New runtime/ABI rules need their own
reviewed decisions.

Provide first-party Meo templates/APIs for writing command and provider tools as
host executables built through the same approved toolchain. The process protocol
can wrap existing native SDK helpers without requiring Dart, a Flutter engine or
a new interpreted language. The configuration describes workflows; executable
behavior remains explicit provider code.

LSP, DAP and VS Code use the same selected Meo installation, project/lock
resolution and artifact identity for every project intent. There is no second
app-specific language server, compiler identity or build launcher. Internal
compiler, runtime, UI and platform-provider modules retain their separate owners.

## Separate language and CLI toolchain development

One user-facing `meo` command does not merge development ownership. Maintain
separate workstreams, build components, change reviews and test groups:

| Track | Owns | Does not own |
| --- | --- | --- |
| Language/compiler/runtime | Syntax, types, ownership, semantic diagnostics, lowering, code generation, language runtime and ABI contracts under `compiler`/`runtime`, with language standard-library contracts under `stdlib`. | Command registration, project scaffolding, SDK installation, app packaging and device orchestration. |
| CLI toolchain | Meo implementation under `toolchain/src` for registry/parser, templates, package/build planning, settings and providers/sessions; `driver` retains narrow C bridges and legacy owners until migration. | Meo source grammar, type/ownership decisions or changed arithmetic/runtime semantics. |
| Platform/UI components | Qualified SDK integrations, device transports and UI adapters in component packages; host code supplies OS effects. | Compiler language policy or a second project compiler/resolver. |

The driver bridge consumes the [existing compiler contract](../compiler/include/compiler.h)
and deliberately reviewed internal bridges on behalf of the Meo CLI;
compiler/runtime remain C. The [bootstrap contract](phase-44-cli-bootstrap.md)
requires qualification and pin promotion with each integrated compiler update,
retaining the previous known-good seed for rollback. It governs migration from C
without creating a second permanent parser or resolver. Preserve public API/ABI layouts;
this work does not introduce a compiler-plugin ABI or authorize new access to
private semantic structures. Retain Phase 43's AST-free shared kernels and
invocation ownership instead of copying checks into the CLI. Compiler state
belongs in CompilerContext; tool/provider state stays outside it except for
validated invocation inputs through the agreed boundary.

The intended dependency direction is tooling toward compiler contracts. Add no
reverse dependency from compiler semantics or language runtime to the command
registry, provider manager, application catalogue or editor. Audit current private
bridges during 44.5a; their existence is not permission to expand them. Review
[architecture edges](../scripts/architecture.edges) individually and add negative
controls for prohibited edges. This proposal does not claim complete isolation
has already shipped.

CLI configuration describes tool operations; it is not Meo source syntax.
Providers may select already supported target facts, but cannot redefine source
rules or suppress diagnostics. New ABI, runtime, standard-library or language
facilities discovered during platform work become separately scoped work orders
with the corresponding design/review gates, not incidental CLI changes.

Language development uses compiler/API, language conformance and runtime suites
without application components, external SDKs, devices or provider startup.
Toolchain development uses registry/planner/provider tests against an identified
compiler component. Keep those groups distinct in the test inventory, with focused
API/project/LSP/DAP/editor integration tests at their boundary. A language fix
still needs real-project coverage and consumer parity; a registry/provider-only
change should not require editing compiler-core source.

The tracks can develop and qualify independently within compatible contracts.
Relinking the unified CLI may change its executable hash without changing the
compiler component; record both identities. Ordinary language work does not wait
for unrelated mobile/device qualification. Shared-contract changes and a combined
distribution still require applicable cross-component gates on both hosts. This
separation needs no second user CLI or repository, and does not relax serialized
compilation or the existing package guard.

## Single owners

| Concern | Sole owner and boundary |
| --- | --- |
| Language semantics and ownership | Compiler analysis and existing Phase 43 rule owners; providers cannot redefine rules. |
| Command grammar | One shared registry/schema/parser for built-in and installed descriptors; hosts and VS Code consume results. Current spelling tables are only a starting point. |
| Effective settings | Shared typed-settings resolver; providers declare settings, hosts supply local facts, consumers receive effective values and origins. |
| SDK/tool artifacts | Shared identity/cache/installation manager; provider metadata describes requirements and explicit preparation. |
| Project/dependency resolution | Shared package planner and lock verifier. |
| Target/profile resolution | Generic resolver validates registered metadata and produces an immutable invocation snapshot. |
| Compile/link/publication transaction | Existing serialized package/build pipeline, including artifact verification and preservation on failure. |
| SDK preparation and packaging behavior | Versioned host-executed provider; declares inputs, outputs and required tools. |
| Device discovery/deployment | Provider for the selected transport; device instances refer to profiles. |
| App/device lifecycle | Shared session coordinator and provider operations; DAP owns actual debug sessions. |
| Test discovery/selection/results | Shared test planner; qualified runners declare host/device needs and reuse the build transaction. |
| Runtime and UI implementation | Target runtime/adapter packages with readable native/Meo sources. |
| Source diagnostics and debug maps | Existing compiler, LSP and source-map owners. |
| Debug protocol/session | Existing DAP owner delegates qualified transport details to providers. |
| Editor presentation | VS Code renders shared machine-readable capabilities, selections and errors. |

Compilation facts live in CompilerContext or its invocation-owned inputs. No
provider callback, source pointer, graph, selected-target global or borrowed
buffer may survive compilation. Editor caches hold versioned copied facts and
invalidate them when the project/profile/provider changes.

## Package model and selection

Keep these independently versioned, although a distribution may bundle them:

1. **Templates:** files, constrained variables, project kind and prerequisites.
2. **Target profiles:** triple, ABI/image requirements, runtime capabilities,
   artifact kinds and compatible host toolchain requirements.
3. **Board/device profiles:** memory/display/input constraints, adapter bindings
   and transport requirements. Discovered device instances are separate data.
4. **Tool providers:** host programs implementing contributed commands, SDK
   probes, planning, packaging, device/app services and debug preparation.
5. **Runtime/UI ports:** compiled implementations for the target, including
   scheduler, lifecycle, rendering and input behavior.
6. **Meo component catalogue:** reviewed defaults and compatible package
   combinations within the single Meo SDK, including optional app components.

Host, compile target, physical device, debug/release mode and application variant
are separate axes. An SDK provider runs on the host; its runtime port runs on the
target. A desktop OS name is not enough to identify an embedded display or
debugger. A staging/production variant selects assets and application settings;
it is not a new CPU target or a change to language arithmetic semantics.

Resolve explicit project locks first, then compatible installed SDK defaults.
Require an explicit selection when several candidates remain. Reject conflicting
IDs and incompatible protocol/schema versions; never choose the first directory
entry. Default host selection uses profile constraints matched against host
facts. Do not add a host-name switch to generic planning.

The Meo component catalogue supplies Nuklear as the common GUI default. A qualified target
profile chooses its adapter automatically, including SDL where appropriate or a
board-specific display/input implementation. Unsupported combinations fail with
the missing capability and an actionable diagnostic. There is no silent UI
replacement or reduced ownership/arithmetic contract.

## CLI contract to review before implementation

Preserve existing `meo create cli` and `meo create lib`; the latter continues to
mean a reusable Meo library package. A C ABI DLL/shared-library template is a
distinct project intent with exported symbols, headers and a consumer test.

Illustrative proposed usage, not executable documentation:

```text
meo create cli hello
meo create package utilities
meo create c-library calculator
meo create app notebook
meo targets --json
meo devices --json
meo doctor --target <profile-id>
meo build --target <profile-id>
meo run --device <device-instance-id>
meo debug --device <device-instance-id>
```

Template names and profile IDs are registrations, not platform-specific verbs.
Review generic artifact/variant selection, read-only plan output and machine
versions in the same grammar owner. Existing target aliases need an explicit
compatibility mapping. Registered extension options use the same parser and
validation model; do not add handwritten provider parsing in hosts or editors.

Creation stages all output and commits only after validation; reject nonempty
destinations unless an explicit reviewed migration operation applies. Creating,
building, doctor and opening an editor do not download tools or run acquisition
hooks. Installation/acquisition is an explicit separate action.

## User-defined commands and project recipes

Use one versioned command descriptor representation for built-ins and extensions.
Built-ins may initially remain compiled records; installed descriptors supply
additional records without rebuilding the executable. The generic parser owns
syntax and produces typed arguments. Extension behavior belongs to a provider
operation or a declared recipe, not a second parser.

Each descriptor declares its namespace, command/subcommand path, summary,
positional arguments, typed options, cardinality/defaults, aliases, conflicts,
context requirements, completion hints and execution endpoint. It also declares
effects and whether the operation supports one-shot or streaming results. Bounds
and structural validation apply before registration. Never load executable code
merely to print help or complete a command.

Illustrative TOML descriptor, not an implemented package format:

```toml
schema = 1
namespace = "acme"

[[commands]]
path = ["assets", "generate"]
summary = "Generate application assets"
context = "project"
operation = "assets.generate"
effects = ["write-generated-files"]

[[commands.options]]
name = "format"
type = "enum"
values = ["binary", "source"]
default = "binary"
```

This describes `meo acme assets generate --format binary`. Help, completion,
machine descriptions and editor invocation consume that same descriptor. Reserve
core command names; reject collisions deterministically. Package identity owns a
namespace; do not allow several providers to claim it. Extension-defined commands
must work without a target/device when their descriptor does not require one.

Allow explicitly invoked project-local recipes using the same descriptor and
typed step model. Recipes reference registered operations with declared
inputs/outputs; validate dependency cycles and bounded expansion. A recipe can
request the shared build operation, but must not spawn nested `meo build`
processes that bypass or deadlock the package guard. Templates cannot execute
recipes implicitly. Unknown command names must produce command diagnostics
before considering the compatible raw-source interface; a removed extension
must not become a misleading source-file error.

Provide extension listing/inspection/disable and a safe mode that keeps core
help, doctor and recovery available without starting providers. Project discovery
does not grant execution trust. Machine/noninteractive calls never hang on a
provider prompt; return a structured input-required result.

## Settings, artifacts and device services

Provider contributions are typed services, not just custom commands. Define
contracts for template resolution, settings, diagnostics, SDK artifacts, build,
cleanup, devices/emulators and application sessions. Add explicit supported and
unsupported-operation results with actionable reasons and prerequisites.

Settings carry type, scope, default, allowed values, origin, sensitivity and
cache relevance. Invocation overrides precede project settings, user settings and
SDK defaults, subject to locked compatibility requirements. Inspecting settings
is read-only; writes name their scope and validate first. Locks identify selected
portable inputs, while local tool paths/secrets stay host-local. No silent pin
rewrite follows a setting change.

Separate four lifecycles: project dependencies, installed command/provider tools,
SDK artifact caches and applications deployed to devices. Their identities,
installation destinations and removal operations must not be conflated. Retain
the current offline/local-path dependency contract until new acquisition is
reviewed. Explicit artifact preparation can populate a pinned cache; doctor,
build and editor-open report missing prerequisites instead of downloading them.

Device providers can contribute discovery, readiness, custom-device definitions
and emulator list/create/start/stop. App services cover bundle resolution,
install/uninstall/status, start/stop, logs and optional capture. Attach/detach and
symbolication use the existing DAP/source-map owners. Advertising a service does
not qualify it: an MCU may have deployment and logs but no screenshot or attach.

Test runners declare host/device requirements, selection, generated artifacts
and result capabilities. Preserve current listing, module/test selection and
versioned JSON results. UI integration, coverage, seeded ordering and sharding
require separate evidence; none permits parallel compiler invocations.

## Metadata and execution protocol

Define versioned schemas for catalogue, template, profile, command, settings,
artifact and provider records, with reviewed extensions to `meo.toml`/`meo.lock`.
Require IDs, versions, compatibility constraints, capabilities, input identities
and declared outputs. Paths must remain inside declared roots;
reject traversal and ambiguous output ownership. Metadata is descriptive and
validated, not authority to bypass native object/ABI verification.

Use an out-of-process provider protocol with request IDs and structured messages.
Operations cover describe, settings inspection/validation, doctor, artifact
readiness/preparation, plan, cleanup, device/emulator services, app lifecycle,
registered command execution, test runners, debug preparation, cancel and
shutdown. Negotiate supported versions and operations; do not require every
provider to implement every service.
Separate protocol output from human logs. Bound messages, discovery time and
liveness; support long legitimate builds through progress/heartbeat rather than
an unbounded hang. Cancellation must drain/terminate children and preserve cleanup
evidence. Report the first real failure with project and source context.

Define one-shot result envelopes and long-lived tooling sessions. Events include
progress, log, device changes, input-required and terminal results with request,
session and artifact identities. Bound queued events and handle slow consumers,
disconnects and device removal. Reuse existing test-result conventions; do not
assume a global JSON flag makes all command-specific payloads interchangeable.
Transport starts with stdio; no extra TCP service is required. Tooling sessions
coordinate facts and processes while LSP and DAP retain protocol ownership.

A provider is executable trusted code, not a sandboxed manifest. Discover and
validate metadata without executing arbitrary workspace providers during LSP
open. Execute only installed/explicitly trusted pinned providers through the
normal tool policy. Keep secrets in host-local references, not portable locks or
logs. No implicit telemetry, remote execution or signing.

## One build transaction

The resolver produces a validated plan with declared inputs/outputs, working
directories, environment, argument vectors, tools and artifact roles. Prefer
typed steps for rendering, native compilation, Meo compilation, linking,
packaging and publication. Process launches use argument arrays, not shell text.

The existing package plan remains authoritative for dependency resolution,
locking, compiler invocation and atomic publication. Providers can request SDK
packaging around verified outputs; they cannot create a second Meo compilation
path or claim a successful artifact without verification. Migrate useful parts
of the current mobile emit-C/CMake workflow into this transaction rather than
making the application script a permanent second driver.

Preserve the previous executable/library/package on any failure. Publish a
validated artifact set together, with its identity and debug-map relationship.
Build does not deploy. Run/debug first select the same plan and output identity,
then perform an explicit device action. Clean removes only manifest-owned
generated paths. Preserve the single Windows package guard and serialized builds.

Lock selected template/profile/provider/runtime/UI versions and content
identities, plus relevant compiler/toolchain/SDK requirements. Distinguish a
portable lock from host-local SDK paths, discovery state, signing references and
caches. Keep editable path dependencies explicit; do not call them immutable.
Cache invalidation includes all declared inputs, tool identities, target facts
and relevant environment. Ordinary offline use must not rewrite pins.

## Compiler, LSP, debugger and editor consequences

Replace named-platform policy in shared planning with validated capability facts.
For example, preserve the current simulator/native-library rejection until the
selected backend is qualified, but let its capability owner supply that fact.
Audit target enums, selection tables and static target state before migration.
ABI inspection and runtime port implementations remain reviewed code. New
profiles cannot assert away missing scheduler, exception or cleanup support.

CLI compilation and LSP analysis consume the same resolved facts. Analysis must
remain available when device hardware is absent; report SDK/profile readiness
separately from source diagnostics. Profile changes invalidate affected analysis
and debug plans. Never run an old executable after a failed rebuild.

DAP owns launch/attach/session state and source mapping. A provider can supply a
qualified debugger executable, transport and artifact identity. LLDB availability
on desktop does not establish MCU debugging: GDB/JTAG or other transports need
their own adapter and qualification. Unsupported debug operations reject clearly.

VS Code obtains commands, settings, targets, devices, prerequisites and actions
through the versioned machine interface. It contains no list of Android/iOS/board IDs or duplicated
SDK/build policy. Existing task and launch configurations remain compatible or
receive an explicit migration. Extension tests exercise installed providers.

## Delivery inside 44.5

| Work package | Concrete output and acceptance |
| --- | --- |
| 44.5a — Freeze contracts and seed | Qualify the initial compiler pin and independent C compiler build; review bootstrap promotion, C bridge, one-Meo tracks, C01–C18, schemas, compatibility, trust and architecture. |
| 44.5b — Meo registry and catalogue | Create the Meo CLI project, migrate parsing/help to its shared registry and CLI/lib templates into assets. Preserve argv/raw-source compatibility; retire each duplicate C owner after parity. Add distinct C-library/app intents. |
| 44.5c — Resolve profiles | Introduce invocation-owned facts, generic registration and deterministic selection; migrate named-platform policy without weakening checks. |
| 44.5d — Integrate providers | Route planning/SDK work through the existing lock/compile/verify/publish transaction. Include failure/cancellation cleanup. |
| 44.5e — Finish services | Add settings, doctor, artifact readiness/preparation, test/device/app sessions and machine events; integrate LSP/DAP/VS Code through existing owners. |
| 44.5f — Qualify extensions | Install independent command and target fixtures; prove commands, settings, completion, doctor and device services need no core/editor rebuild. |
| 44.5g — Migrate real adapters | Qualify current CLI/library and desktop workflows first; move reusable mobile orchestration into providers with separate SDK/device gates. |
| 44.5h — Lifecycle and readiness | Stage SDK/provider install/repair/upgrade/rollback, record per-host/target/operation evidence and keep deferred capabilities explicit. |

ESP32/Pico and other new runtime/board ports remain explicit future work until
implemented and qualified. Raspberry Pi Linux and bare-metal Pico are different
runtime environments. A catalogue entry alone must never change support claims.

## Required acceptance evidence

- Build/test compiler components and frozen API clients without application SDKs
  or provider discovery. Registry/template/provider-only changes preserve compiler
  component identity, apart from an explicitly reviewed compiler change.
- Architecture negative controls reject new compiler-to-registry/provider/editor
  dependencies and unreviewed private-header bridges. Keep language/runtime and
  CLI/provider regressions separately selectable, with boundary integration gates.
- Valid/invalid source receives the same semantic decision across CLI, LSP and
  debugging regardless of template/provider/project intent. Providers preserve
  the first compiler failure; target capability differences remain explicit.
- Every user-facing path starts with a real `meo create cli` project or a
  corresponding new template, then uses the actual build/run/relevant CLI path.
  Preserve existing CLI/lib creation compatibility and validate C consumers.
- Extend a created CLI project using explicit app source/template changes and
  declared UI/component dependencies. Keep its `meo.toml`, lock owner and normal
  build/run/debug commands; no framework-project conversion or second resolver
  is required. Test strict rejection of unrecognized proposed metadata until its
  schema migration is implemented.
- Install/remove optional application components and verify unrelated CLI/library
  projects still work through the same Meo installation. UI libraries never
  become implicit compiler dependencies; host-tool packages never enter target
  linkage. CLI/LSP/DAP/VS Code report the same installation and resolved pins.
- Reject incompatible compiler/stdlib/component/provider combinations before
  publication and retain the previous artifact set. Component updates do not
  silently replace compiler identity or project pins.
- Install `lab-kiosk`, a fictional provider/profile for an already qualified
  ABI/runtime. With unchanged compiler, generic CLI and VS Code binaries, it
  appears in discovery, creates/builds/runs a project and supplies the existing
  debug path. Remove it and obtain a precise error without stale execution.
- Install an independent extension exposing `acme assets generate` with nested
  commands, typed options/settings, a doctor check, an artifact requirement and
  a declared generation step. Parsing, help, completion, machine descriptions
  and installed VS Code invocation agree on Windows and WSL without rebuilding
  consumers. A project-local recipe works without a target provider.
- Verify provider-disabled help/doctor/recovery, namespace/alias conflicts,
  unknown-command versus raw-source diagnostics, exact `--` forwarding and
  noninteractive input-required results. Registry discovery executes no code.
- Offline fake services exercise emulator lifecycle, device disappearance,
  install/start/log/stop, optional capture, attach readiness, cancelled streams
  and slow consumers. Real SDK/device qualification remains separate evidence.
- Select two board profiles with the same CPU but different display/input data;
  adapter selection changes without central command/editor changes. This is a
  fixture test, not a hardware-support claim.
- Exercise A/B/A profile selection within a persistent tools session, overlays,
  cancellation and restart; source rules and target facts never leak between
  projects or invocations.
- Offline fake SDK/device providers cover malformed messages, incompatible
  versions, duplicate IDs, invalid paths, missing tools, crashes, hangs,
  allocation denial and cancelled children. Previous outputs survive; tracked
  allocations end at zero and the next invocation recovers.
- Real project tests cover spaces/Unicode, arguments, working directory, output,
  exit status, dependency tampering, cache invalidation and read-only discovery.
  The same plan/artifact identity is visible to CLI, LSP, DAP and installed VS Code.
- Run applicable Windows and WSL groups sequentially, architecture checks and
  distribution/quick gates. Distinguish fake-provider evidence from actual SDK,
  simulator, device, transport and clean-host evidence. Physical flashing,
  signing, publication and unrequested stress/live tests are separate work.

Exit: new ordinary target registrations do not change the generic command,
compiler semantic or editor code; qualified workflows share one build path and
one owner per decision. Report unsupported targets honestly.
