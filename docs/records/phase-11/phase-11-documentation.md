# Phase 11.19 — Consolidate documentation

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Status — complete.**

## One current installation guide

[Installation and builds](../../guides/installation.md) is now the authoritative guide
for current commands: prerequisites, Windows/WSL/macOS setup, clean-copy and
separate-installation builds, distribution verification, standard-library
layout and the quick test entry point.

The root [README](../../README.md) no longer carries a second set of build
instructions. Its outdated implementation-status essay and per-platform build
sections were replaced by pointers to [implementation status](../../guides/status.md)
and the installation guide. The README retains the project overview, agent
information and current example table.

All `docs/design/phase-*.md` revision records now carry a historical-record
banner pointing to the current installation guide. The superseded driver
layout/migration narrative was preserved in
[history/compiler-layout-migration.md](../../history/compiler-layout-migration.md)
instead of being presented as current architecture.

## Current status, architecture and platform matrix

Updated together:

- [implementation status](../../guides/status.md) records the implemented language and
  tooling surface, experimental host limits and links to evidence;
- [compiler implementation](../../architecture/compiler.md) now shows the
  current top-level `compiler/`, `driver/`, `runtime/`, `scripts/` layout and
  the analysis/context boundary;
- [platform support](../../architecture/platform-support.md#current-platform-matrix)
  has a current target status matrix before the historical platform records;
- [V1 specification guide](../../language/specification.md) points to installation,
  current status, the platform matrix and verification inventory;
- [documentation index](../../README.md) includes installation, status and
  verification entry points.

## History and evidence

Historical decision logs, phase measurements, ABI/platform records and
limitation identifiers remain in place. Their banners distinguish past
revision-specific commands from current setup. Current design topics link to
their evidence; current status points to platform limits; and historical
layout notes remain available for provenance rather than being deleted.

## Active instructions

[AGENTS.md](../../../AGENTS.md) was shortened to active constraints and links:
language design precedence, WSL/macOS testing requirements, serialized
compilation, no-leak rules, roadmap/work-order synchronization, and the
small set of current verification entry points. Detailed phase procedures
remain in their design records rather than being duplicated as ordinary
agent instructions.

## Verification

- Root README contains a single current installation/build pointer and no
  stale per-platform build command blocks.
- All historical phase records carry the current-guide banner.
- Current docs contain no stale `compiler/runtime` or `compiler/src/driver`
  paths.
- Documentation links checked by `scripts/check_docs.py`.
- Quick verification tier still passes.
