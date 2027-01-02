# Meow outlook

> **Status:** approved product direction; implementation incomplete · **Authority:** product outlook · **Owner:** Meow maintainers

## Purpose

Make users' lives better by helping them deliver useful applications. Meow is
Meo's application framework and development experience: useful libraries,
scaffolding, defaults, build tooling and a coherent application lifecycle.
Its roadmap should be measured by complete user journeys and working apps.

## Application families

| Family | Product direction |
| --- | --- |
| CLI applications | Create, develop, build, test, run, debug and distribute ordinary command-line programs with useful defaults. |
| Desktop and mobile applications | Provide Nuklear as the default GUI, Meo-facing APIs, C-library interoperability, platform adapters, packaging, deployment and source debugging. |
| REST server applications | Provide server scaffolding and a useful HTTP/JSON development experience, including reviewed routing, validation, middleware, errors, configuration, testing and lifecycle support. Concrete APIs and production support still require design and qualification. |
| Microcontroller applications, later | Extend the framework through explicit board/runtime capabilities, toolchains, deployment and debugging adapters. Provide Nuklear where suitable display/input/rendering ports exist. Hardware support must be implemented and verified. |

## Default GUI and interoperability

Nuklear is the deliberate default GUI choice. Concentrating limited resources
on one supported foundation is part of the product strategy. Nuklear's C
implementation fits Meo's C backend and C-library interoperability. Existing
Meo bindings provide the starting point; any additional higher-level
widget/layout API requires its own design decision.

The [Meo GUI library proposal](native-gui.md) explores an opt-in alternative
with shared retained and immediate controls. A change of default requires a
separate review of compatibility, hardware evidence and maintenance cost.

Nuklear still needs platform display, rendering, input and lifecycle integration.
Those ports, SDK recipes and framework libraries belong to Meow. A metadata
entry alone does not establish portability or supported hardware.

Meow is not a game engine. There is no game-engine or game-specific subsystem
roadmap. Outside developers may use ordinary Meo CLI/Nuklear applications and
C libraries to build their own games.

## AI experiments

AI remains a goal for applications written in Meo. AI experiments are ordinary
CLI applications; AI framework development is outside Meow's focus. They use
the same general scaffolding, build, package, test and debug facilities as other
CLI programs. Meow does not acquire AI model/training/inference dependencies by
default or require them to prepare ordinary application packages.

The experimental `dense` and `genann` packages are preserved outside
`meow/packages/`, under
[experiments/cli/ai/packages](../../experiments/cli/ai/packages/).
Their existing CLI examples remain experiments rather than framework features.
The [experiment guide](../../experiments/cli/ai/README.md) owns their preparation.
Meow's package tree retains `notes`, `nuklear`, `nuklear_sdl`, `sdl`, `sqlite`
and `typography`; Meo continues to own only stdlib among these package families.

## Product and rule ownership

Meo owns language semantics, ownership, diagnostics, compilation, runtime and
the shared analysis/debugger machinery. Meow remains a separate executable,
written in Meo, with its own framework libraries, README, roadmap, plans,
templates, profiles, SDK adapters and product tests under `meow/`.

Meow delegates compilation and language/debug rules to Meo's shared pipeline.
It owns application policy and orchestration. Reusable OS facilities belong in
appropriate library APIs; narrow C host adapters supply mechanisms that need
native bindings. Platform/SDK choices should live in versioned data and
providers without placing application-platform recipes in the language core.

The [bootstrap contract](phase-44-cli-bootstrap.md) owns qualified compiler-pin
refresh and bounded active/rollback/transient cleanup. Framework development and
language development remain separate. Optional application packages do not all
become CLI dependencies.

## Delivery and qualification

An application workflow includes create, check, build, test, run, debug, package
and applicable deploy/stop/recovery operations, integrated with LSP and VS Code.
Validate real projects, source edits, failure diagnostics, cleanup and previous
artifact preservation. GUI, SDK, hardware and server claims require their own
evidence. REST application development must respect the existing networking and
release holds; this outlook grants no release or security clearance.

The [roadmap](../docs/roadmap.md) records current work. The
[mobile workflow](mobile-workflow.md) remains in progress; its foundation tests
do not establish complete Android/iOS application acceptance. This outlook
defines the framework's purpose and scope, rather than claiming those families
are already complete.
