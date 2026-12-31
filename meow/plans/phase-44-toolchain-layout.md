# Meo and Meow folder layout

> **Status:** implemented product boundary · **Authority:** implementation layout · **Owner:** Meo and Meow maintainers

Revised **2026-12-31** for the approved product migration. Meow is an independent
product inside the repository. It remains a Meo-written application, separate
from the C implementation of `meo.exe`.

## Current repository layout

```text
compiler/                   # Meo C compiler
runtime/                    # Meo C runtime
stdlib/                     # Meo standard library only
driver/                     # Meo CLI, package pipeline, LSP and DAP
scripts/                    # Core/shared build, release and native author tools
tools/bind/                 # Shared language/native binding author tool
tools/packages/             # Shared Meo-written package manager, bootstrap and owned tests
experiments/cli/ai/          # Optional AI CLI experiments and their packages
docs/                       # Meo language and compiler handbook
plans/                      # Meo language/maturity plans
tests/                      # Meo conformance and shared integration/harnesses
editors/vscode/             # Language extension with optional Meow integration

meow/
  README.md                 # Product entry point and development guide
  LICENSE
  meo.toml                  # Ordinary Meo project; compiler is not rewritten
  meo.lock
  src/                      # Meo-written CLI, policy and orchestration
  host/                     # Native filesystem/process/lock mechanisms
  bootstrap/                # Qualified compiler pin and stage-zero coordinator
  catalogue/                # Commands, templates and host profile data
  adapters/                 # SDK/device operation descriptors
  templates/                # CLI, package, C-library and GUI templates
  packages/                 # Optional application packages, independently versioned
  applications/             # Package-consuming examples and preparation scripts
  scripts/                  # Meow pin and GUI SDK author helpers
  docs/                     # Meow handbook and roadmap
  plans/                    # Toolkit contracts, research and migration records
  tests/                    # Product suites, fixtures and command inventory
  build/                    # Ignored generated artifacts
```

## Ownership and dependencies

The framework packages `notes`, `nuklear`, `nuklear_sdl`, `sdl`, `sqlite` and
`typography` live under `meow/packages/`. The AI packages `dense` and `genann`
now live under `experiments/cli/ai/packages/`, as ordinary CLI experiments under
the [approved outlook](outlook.md).
Package names and sibling references stay stable. Their presence does not make
all packages CLI dependencies. There is no root package mirror or compatibility
symlink. New root-relative consumers use `meow/packages/`.

Meow-only application guides, CLI plans and tests move with the product.
Language rules, compiler/runtime conformance and shared cross-product integration
remain with Meo. Meow's test inventory is included by the shared runner; commands
have one metadata owner. Shared protocol/editor harnesses stay at the root.

The [migration record](product-migration.md) owns verification evidence. Meow's
[roadmap](../docs/roadmap.md) owns future toolkit work; Meo's
[roadmap](../../docs/roadmap.md) owns language development.

## Compiler bootstrap and cleanup

The only selected development compiler pin is
`meow/bootstrap/compiler-pin.json`. Moving toolkit packages does not change
compiler/runtime/stdlib identities. Language input changes still require an
explicitly qualified pin refresh. The [bootstrap contract](phase-44-cli-bootstrap.md)
owns exact membership checks, shared read/exclusive update leases, promotion,
recovery and bounded active/rollback/transient retention. Compiler installations
are not retained in system temporary directories.

## Public workflows

Meo retains its approved compiler, CLI compatibility, standard library, LSP and
DAP. Meow owns optional packages and application workflows and delegates to those
contracts. Existing Meo library commands are not removed by a directory migration.
Source/ABI/ownership decisions stay with the compiler, and no GUI or mobile
platform rule is moved into the language. Package relocation does not establish
new target, hardware or release support.
