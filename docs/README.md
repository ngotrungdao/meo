# Documentation index

> **Status:** current · **Authority:** navigation · **Owner:** documentation navigation

This is the single entry point to current documentation. Start with the
installation guide for commands, the language specification for rule
precedence, and the implementation status for current platform scope.

## Start here

- [Installation and builds](guides/installation.md) — prerequisites, Windows/WSL/macOS builds, verification and tests
- [Current implementation status](guides/status.md) — implemented surface, limits and platform scope
- [Language specification](language/specification.md) — V1 rule hierarchy and source audit
- [Documentation maintenance work order](../urgent_refactor.md) — current documentation-refactor progress

## Guides

- [Installation and builds](guides/installation.md)
- [Implementation status](guides/status.md)
- [Verification tiers and test inventory](guides/verification.md)
- [Concurrency audit and package guidance](guides/concurrency-audit.md)
- [Bounded concurrency examples and verification](guides/phase-28.md)
- [Concurrency hardening and scaling checks](guides/phase-28b.md)
- [Native state and shutdown across isolates](guides/phase-31-native.md)
- [Why V1 keeps accepted TCP streams local](guides/socket-handoff.md)
- [Stabilization candidate verification](guides/stabilization.md)
- [Example catalogue](guides/examples.md)
- [Contributing and repository workflow](guides/contributing.md)
- [CI/CD and releases](guides/ci-cd.md)
- [Testing Meo projects](guides/testing.md)
- [Roadmap](roadmap.md)
- [Pre-release readiness assessment](pre_release_preparing.md) — library gaps, language priorities and release criteria
- [Phase 23 usability decisions](guides/phase-23.md) — literals, diagnostics, output ownership and prototypes
- [Wave C standard packages](guides/wave-c.md) — generic value algorithms and buffered I/O
- [Wave B standard packages](guides/wave-b.md) — text, formatting, documents, CLI, testing and logging
- [Wave A standard packages](guides/wave-a.md) — math, time, randomness, encoding and API conventions

## Language reference

- [V1 specification guide](language/specification.md)
- [Foundational decisions](language/master-specification.md)
- [Syntax](language/syntax.md)
- [Types and values](language/types.md)
- [Migrating structs and standard package calls](guides/class-migration.md)
- [Type capabilities](language/type-capabilities.md)
- [Ownership and lifetime](language/ownership.md)
- [Class copying](language/class-copy-and-field-prefixes.md)
- [Classes and modules](language/classes-and-modules.md)
- [Functions and closures](language/functions-and-closures.md)
- [Control flow](language/control-flow.md)
- [Collections](language/collections.md)
- [Iteration](language/iteration.md)
- [Concurrency](language/concurrency.md)
- [Asynchronous runtime](language/async-runtime.md)
- [I/O and native interop](language/io-and-native.md)
- [Native packages](language/native-packages.md)
- [Native results](language/native-results.md)
- [Core library boundary](language/core-library-boundary.md)
- [Core packages](language/core-packages.md)
- [String call resolution](language/string-call-resolution.md)
- [String primitives](language/string-primitives.md)
- [Callable contracts](language/callable-contracts.md)
- [Design boundaries and improvements](language/improvements.md)

## Architecture

- [Compiler](architecture/compiler.md)
- [C interoperability review](architecture/c-interop-review.md), [Phase 14 interoperability](roadmap.md#phase-14--c-interoperability) and [Phase 15 binding generation](roadmap.md#phase-15--generating-c-bindings-for-third-party-packages)
- [Runtime](architecture/runtime.md)
- [Platform support](architecture/platform-support.md)
- [Filesystem adapters](architecture/filesystem-adapters.md)
- [CLI, project workflow and debugger integration](architecture/cli-and-project-workflow.md) — implemented create/run commands and debugger design
- [Source debugger roadmap](architecture/debugger-roadmap.md) — proposed LLDB DAP and source-location implementation sequence
- [Language server architecture and implementation plan](architecture/lsp-roadmap.md) — proposed LSP boundaries, scope and delivery phases
- [Language server architecture](architecture/lsp.md) — implemented shared JSON, analysis service and snapshot foundation

## Verification

- [Verification tiers](guides/verification.md)
- [Stabilization verification](guides/stabilization.md)
- [Test inventory](../tests/test_inventory.json)
- [Phase records and evidence](records/README.md)

## Records

- [Phase 9 records](records/phase-9/)
- [Phase 10 records](records/phase-10/)
- [Phase 11 records](records/phase-11/)
- [Audits and research](records/audits/)
- [Platform evidence](records/platform/)

Records preserve historical instructions, measurements, audits and limitation
IDs. They are not current setup or language instructions.

## History

- [Decision register](history/decisions.md)
- [Original conversation export](history/Programming%20Memory%20Model.md)
- [Legacy roadmap](history/legacy-roadmap.md)
- [Historical compiler-layout migration](history/compiler-layout-migration.md)
- [Historical strong/weak/embedded overview](history/strong-weak-embedded.md)
- [Historical limitation-ID landings](history/urgent-refactor-limitations.md)

## How to interpret these documents

1. For intended language design start with the [V1 specification guide](language/specification.md)
   and its [foundational decisions](language/master-specification.md#0-the-foundational-decisions--read-these-first).
   Design includes planned behavior; not every rule is implemented.
2. For current setup use only the [installation guide](guides/installation.md).
   Historical phase records and the old README sections are evidence, not
   instructions.
3. Use the [decision register](history/decisions.md) and
   [original conversation export](history/Programming%20Memory%20Model.md) for
   provenance, not as current behavior.
4. When sources disagree, the explicit supersession notes in the current
   specification govern. The compiler and tests establish what is currently
   exercised; a passing test does not approve a design change.
5. When a rule or its status changes, update its authoritative page and the
   affected links. Do not copy detailed rules into multiple current guides.
