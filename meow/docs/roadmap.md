# Meow roadmap

> **Status:** current · **Authority:** roadmap · **Owner:** Meow maintainers

Meow has its own implementation and qualification roadmap. Meo's language and
compiler roadmap remains [with Meo](../../docs/roadmap.md).
The [approved outlook](../plans/outlook.md) owns product scope: CLI applications,
Nuklear desktop/mobile applications, REST servers and later microcontrollers.
AI remains an ordinary CLI experiment, and Meow does not develop a game engine.

| Area | Current state and next work |
| --- | --- |
| Phase 52 adoption | The [stdlib 74 development pin](../bootstrap/compiler-pin.json) uses the [qualified Phase 52 compilers](../../plans/phase-52.md#verification-record) for Windows x64, Linux x64 and experimental macOS arm64. |
| Phase 48 adoption | [Application and package migration](../plans/phase-48-adoption.md) established the guarded-access contract with stdlib 73. |
| Phase 47 adoption | The previous checkpoint covered the [receive and ownership checks](../../plans/phase-47.md#development-verification) on Windows x64, Linux x64 and experimental macOS arm64 with stdlib 72. Meow consumes compiler diagnostics through the original project sources. |
| Phase 46 adoption | Meow and its packages use guarded observations and explicit direct element projections. That checkpoint covered stdlib 72 on Windows, Linux and experimental macOS. See the [host results](../../plans/phase-46.md#development-verification). |
| Phase 45 adoption | [Meow](../plans/phase-45-adoption.md) and the shared package tool use explicit roles. Windows x64, Linux x64 through WSL and experimental macOS arm64 passed pinned rebuilds, recovery, LSP and debugger launch checks with stdlib 71. The [development pin](../bootstrap/compiler-pin.json) includes all three hosts. Extracted release bundles, device workflows and remaining editor checks are still open in the [language work order](../../plans/phase-45.md). |
| Product boundary | Packages, application examples, toolkit guides, plans, scripts and Meow-only tests now live under `meow/`. See the [migration record](../plans/product-migration.md). |
| GUI library in Meo | [Proposed plan](../plans/native-gui.md) and [LVGL research](../plans/lvgl-research.md). Prove retained, immediate and mixed versions of one instrument panel before expanding to mobile, boards and GPU surfaces. Nuklear remains the default. |
| GUI animation | One [Meo animation engine](../plans/native-gui.md#shared-animation-engine) for both APIs. Start with bounded transitions and a timed replay. Qualify gesture physics, small-display budgets and GPU composition separately. |
| Bootstrap | Meo-written verification and bounded active/rollback cache; qualified compiler pins must track declared language inputs. Publisher authentication and clean-host qualification remain separate gates. |
| SDK workflows | Local data-driven SDK registration, ordered operation steps, device operations, interactive transport and transactional packaging are implemented. The [mobile workflow](../plans/mobile-workflow.md) is in progress; complete app build/deploy/debug and physical hardware remain open. |
| Editor workflows | Meow delegates language analysis and debugging to Meo; installed VS Code acceptance exists on Windows and Linux. |
| Application packages | Optional dependencies under `packages/` retain their identities; the CLI does not acquire every application dependency. [GitHub acquisition research](../plans/github-packages-research.md) defines one shared package tool used by Meo and Meow, outside the compiler core; Git source acquisition is implemented under `tools/packages/`; qualification and remaining provider limits are recorded there. |
| AI experiments | `dense` and `genann` live under `experiments/cli/ai/packages/`, outside framework packages. SQLite preparation has no AI dependency. |
| REST applications | Framework/server scaffolding and a useful HTTP/JSON lifecycle are product goals; public APIs, implementation and production qualification remain open. |
| Microcontrollers | Later work needs real runtime/board ports and SDK/device qualification; no hardware support follows from catalogue data alone. |
| Delivery | Independent toolkit distribution, broader lifecycle UX and full Flutter-like coverage remain planned; no release clearance is implied. |

The [toolchain plan](../plans/phase-44-toolchain.md) retains the detailed contracts
and per-operation limits. Current commands and verification instructions live in
the [development guide](../README.md).
