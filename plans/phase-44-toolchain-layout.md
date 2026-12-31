# Meo language and CLI folder layout

> **Status:** proposed · **Authority:** implementation layout · **Owner:** compiler and CLI toolchain maintainers

Recorded and revised for a Meo-written CLI: **2026-12-31**. This is the folder-placement companion to the
[Phase 44 toolchain contract](phase-44-toolchain.md), governed by its
[separate development tracks](phase-44-toolchain.md#separate-language-and-cli-toolchain-development).
It records the agreed direction. Implementation started with the command-module
extraction described below; the rest of the tree remains proposed.

## Implementation progress

The command implementation and option/header contracts now reside under
`driver/common/commands`. Compatibility headers retain existing include paths.
Windows, Linux and macOS build source lists point to the extracted implementation;
the two existing architecture edges were moved with their owner, without adding
a dependency. Compiler/runtime sources were not changed by this extraction.
Dynamic registration, external templates and provider services remain unimplemented.

## Proposed repository layout

Keep the existing repository, adding a separate `toolchain/` Meo project.
The [implementation/bootstrap contract](phase-44-cli-bootstrap.md) owns the C/Meo
boundary and compiler-pin promotion rules. Proposed folders below are not yet
created; current C driver sources remain until their reviewed migration.

```text
compiler/                   # Language implementation, kept in C
  include/                  # Public compiler contract
  src/                      # Parsing, semantics, ownership, lowering, C output
  rules/                    # Rule ownership records

runtime/                    # Language runtime, kept in readable C/fragments
stdlib/                     # Language standard packages

toolchain/                  # Proposed CLI implementation, written in Meo
  meo.toml                  # Ordinary CLI project manifest
  meo.lock                  # CLI project dependency resolution
  bootstrap/
    compiler-pin.json       # Qualified seed identities; not another graph lock
  src/                      # Immediate Meo modules; no new module discovery rule
    meo_cli/                # CLI entry module/main.meo
    commands/               # Registry, parser, help, completion
    projects/               # Creation and shared package/build transaction
    profiles/               # Generic profile resolution
    providers/              # Provider discovery and process protocol
    artifacts/              # Identities and cache management
    settings/               # Typed settings resolution
    sessions/               # Device/application orchestration
    lsp/                    # Proposed protocol migration, semantic facts via bridge
    debug/                  # Proposed DAP migration, maps via compiler contract
    project_tests/          # Explicit project-test orchestration

driver/                     # C integration boundary and migration baseline
  bridge/                   # Proposed narrow compiler integration
  host/                     # Necessary OS adapters
  target/                   # Reviewed target/ABI validation adapters
  toolchain/                # Existing approved Clang/LLD integration
  common/commands/          # Current extracted C commands, migrate then retire
  lsp/                      # Current C owner until qualified Meo replacement
  debug/                    # Current C owner until qualified Meo replacement

packages/
  nuklear/                  # Existing optional libraries
  nuklear_sdl/
  sdl/
  tooling/                  # Templates, catalogue and Meo-authored command packages
  platforms/                # Profiles and Meo host providers/native SDK adapters

editors/vscode/             # Editor frontend

tests/
  compiler/                 # Compiler/API regressions
  language/                 # Source-rule conformance
  runtime/                  # Runtime behavior
  tooling/                  # CLI/planner/provider/LSP/DAP behavior
  integration/              # Cross-component workflows

docs/                       # Shipped contracts and guides
plans/                      # Proposals, work orders and evidence
```

The tree shows relevant areas, not an exhaustive directory listing or a request
to remove other folders. Existing test groups such as memory, concurrency,
interop, stdlib and distribution keep their current placement and inventory.

## Placement rules

Language rules stay under their existing compiler/runtime/stdlib owners. The
Meo toolchain consumes reviewed compiler contracts through the C bridge;
compiler semantic code does not
depend on command registration, SDK providers, UI packages or editor code.
Preserve the public compiler API and explicitly reviewed internal bridges.

`toolchain/src` owns generic CLI mechanisms after migration; `driver/common`
is the existing C baseline, not a second permanent implementation. Platform names, default adapter
bindings, templates and SDK requirements belong to installed package metadata;
SDK/device operations belong to provider implementations. New runtime/ABI work
still needs language/runtime review. Existing runtime port fragments remain
readable sources under their reviewed owners until deliberately migrated.

Grouping directories such as `packages/platforms` are not themselves packages.
Each installable leaf has its own package root and reviewed component metadata.
Host tooling and target libraries use distinct scopes in the same Meo planner;
grouping them must not create a second resolver, project manifest or lock.

Keep compiler debug facts/maps under `compiler/src/debug` and `compiler/src/codegen/c`,
DAP sessions currently under `driver/debug`, host process control under
`driver/host`, and editor presentation under `editors/vscode`. Moving protocol
orchestration to `toolchain/src/debug` or `toolchain/src/lsp` requires a reviewed
layout/architecture transition and installed-client parity; the current owners
remain authoritative until that switch. Semantic rules and compiler source-map
ownership do not migrate into the CLI.

## Migration and acceptance

Introduce modules gradually. Do not move files merely to match the drawing.
Refresh the qualified bootstrap pin as part of each integrated compiler/language
update, following the [promotion gates](phase-44-cli-bootstrap.md#updating-the-pin-when-the-language-changes).
Retain only active/rollback bootstrap bundles per host and clean invocation scratch
through the [bounded retention contract](phase-44-cli-bootstrap.md#bounded-retention-and-temporary-file-cleanup).
For each extraction, identify the owner, callers and build/test inventory first;
preserve command behavior, include contracts and diagnostic paths. Edit readable
sources and regenerate outputs where required.

Language and toolchain components remain independently buildable/testable while
the distribution composes one user-facing `meo` executable. Retain the one package
build/publication pipeline and serialized compilation. Prove optional providers
can be added/removed without making language development depend on an app SDK.

Actual dependency/file moves require architecture checks and individually reviewed
policy edges. Run applicable Windows and WSL checks sequentially. A documentation
pass verifies this proposal's navigation; it does not establish that the source
tree has been reorganized or the proposed CLI has been implemented.
