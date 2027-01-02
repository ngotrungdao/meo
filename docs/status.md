# Implementation status

> **Status:** current · **Authority:** implementation status · **Owner:** project

[Phase 52](../plans/phase-52.md) adds integer masks, shifts and octal
literals in the source checkout. Host qualification is in progress.
The existing development pin still targets Phase 51.

[Phase 51](../plans/phase-51.md#verification-record) updates the three-host
development pin with stdlib 73. Windows x64, Linux x64 and experimental
macOS arm64 passed the installed CLI, Meow, LSP, debugger and VS Code
checks. See the [migration guide](guides/migration.md#phase-51-migration)
before updating projects.

Meo is an experimental systems language. Windows x64 is the primary
verified host. WSL Linux x64 is tested separately. See the
[platform matrix](internals/platforms.md#current-platform-matrix) for
experimental targets, prerequisites and limits. Passing one host does
not establish support on another.

## What you can use

| Area | Current behavior | Boundary |
| --- | --- | --- |
| [Projects](getting-started/projects.md) | CLI, source-package and native-library projects, local packages and standard imports | The [shared package tool](tooling/dependencies.md#git-source-packages) explicitly acquires Git source packages; builds and analysis only consume prepared local inputs. |
| [Ownership](memory/ownership.md) | Deterministic single-owner trees and weak views. Guarded reads observe embedded children. Direct observations use `&box.child` or `&items[i]`. | A weak view cannot become an owner. |
| [Classes](language/classes.md) | Inheritance, interfaces, construction and explicit copying | Ordinary struct declarations are rejected. Use [records](language/records.md) at eligible boundaries. |
| [Values](language/nullable.md) | Nullable storage, flow-sensitive reads and checked conversions | A presence proof can be invalidated. |
| [Generics](language/generics.md) | Concrete specialization, bounds and inference | Bodies are checked as specializations are used. |
| [Collections](language/collections.md) | Lists, maps, sets, nested storage and identity lookup | Storing literal null in weak entries is rejected. Dynamic expiry still needs runtime checks. |
| [Concurrency](concurrency/README.md) | Cooperative tasks, isolates and typed channels | Isolate state is independent. [Receive payloads](concurrency/channels.md) require a successful status check on the same local. |
| [Interop](interop/README.md) | C imports, exports and native packages | Native code remains an explicit trust boundary. |
| [Tooling](tooling/README.md) | Project checks, tests, formatting, language server and debugger | Debugging requires host tools and a matching editor setup. |

Compiler analysis and builds share the audited
[rule owners](internals/rule-ownership.md). LSP completion and signature help
consume compiler eligibility facts; VS Code forwards those results. Debugger
type facts share their compiler definitions, with native pointer values kept
unavailable in both ordinary and ownership inspection. The
[Phase 43 record](../plans/phase-43.md#implementation-record) covers Windows x64,
Linux WSL and both installed VS Code hosts.

## Separate Meow toolkit

[Meow](../meow/README.md) is an experimental Meo-written executable under
`meow/`, with a byte-verified pinned compiler and bounded active/rollback cache.
It supplies project templates, explicit local SDK registration, device operations,
transactional bundles and binary interactive sessions. The VS Code extension
routes Meow projects through its verified compiler while retaining Meo LSP/DAP.
The compiler/runtime remain independent C code, and optional packages live under `meow/packages/`.
Actual SDK/hardware and release qualification are separate from adapter metadata.

## Installation and release limits

Use `meo --version` and `meo doctor` to inspect an installation. Keep the
compiler, [standard packages](stdlib/packages.md) and toolchain together.
The local candidate is unsigned. Public release remains blocked pending
[release review](internals/releases.md). Do not disable host protections.
See the [migration guide](guides/migration.md) for older source.

The [roadmap](roadmap.md) tracks open work. The
[verification guide](internals/verification.md) describes evidence and
test scope.
