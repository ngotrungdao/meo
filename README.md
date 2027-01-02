# MEO

> **Status:** current entry point · **Owner:** project

The [Phase 48 work order](plans/phase-48.md) tracks the upcoming value and ownership changes. See the [migration guide](docs/guides/migration.md#phase-48-migration) before updating projects.

MEO is an experimental programming language. Its compiler is written in C and
translates MEO source to C99; a host Clang compiles and links the generated C.
Windows x64 is the primary verified host. Linux and macOS driver paths are
experimental; Android and embedded targets have feasibility evidence only.

## Meow application toolkit

[Meow](meow/README.md) owns framework packages, application examples, SDK tooling,
documentation, roadmap, plans and product tests under `meow/`. Meo retains its
C compiler/runtime and standard library.

## Start here

- [Documentation index](docs/README.md)
- [Current implementation status](docs/status.md)
- [Installation and builds](docs/getting-started/installation.md)
- [Example catalogue](docs/getting-started/examples.md)
- [Contributing and repository workflow](docs/internals/contributing.md)
- [CI/CD and releases](docs/internals/releases.md)
- [Testing Meo projects](docs/tooling/testing.md)
- [Language specification](docs/language/principles.md)
- [Where to add and run compiler tests](tests/README.md#where-to-add-a-regression)
- [Verification tiers and test inventory](docs/internals/verification.md)

See the [topic index](docs/README.md#find-a-topic) for language rules,
ownership and native integration. [The roadmap](docs/roadmap.md) tracks open work.
Contributors should start with [AGENTS.md](AGENTS.md).

Licensed under the [Apache License 2.0](LICENSE).
