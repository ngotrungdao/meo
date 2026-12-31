# Meow roadmap

> **Status:** current · **Authority:** roadmap · **Owner:** Meow maintainers

Meow has its own implementation and qualification roadmap. Meo's language and
compiler roadmap remains [with Meo](../../docs/roadmap.md).
The [approved outlook](../plans/outlook.md) owns product scope: CLI applications,
Nuklear desktop/mobile applications, REST servers and later microcontrollers.
AI remains an ordinary CLI experiment, and Meow does not develop a game engine.

| Area | Current state and next work |
| --- | --- |
| Product boundary | Packages, application examples, toolkit guides, plans, scripts and Meow-only tests now live under `meow/`. See the [migration record](../plans/product-migration.md). |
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
