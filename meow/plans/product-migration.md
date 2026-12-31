# Meow product ownership migration

> **Status:** implemented; qualification recorded · **Authority:** approved migration · **Owner:** Meow maintainers

Approved 2026-12-31: make Meow an independent product inside the Meo repository.

Subsequent [product outlook](outlook.md): the AI packages `dense` and `genann`
were moved intact to `experiments/cli/ai/packages/`. The eight-package migration
and its verification below remain a historical record of that migration.

| Owner | Paths |
| --- | --- |
| Meow | `meow/packages/`, `meow/applications/`, `meow/docs/`, `meow/plans/`, `meow/scripts/`, `meow/tests/`, CLI source, SDK metadata and bootstrap policy |
| Meo | C compiler/runtime, `stdlib/`, language handbook, compiler/language/runtime tests, shared native author tools and language editor/protocol implementations |
| Shared integration | Root tests that exercise compiler ABI and mobile/runtime conformance; shared verification engine and protocol/installed-editor harnesses |

Package names, sibling dependency paths, native ABI and runtime behavior remain
unchanged. There are no compatibility symlinks or duplicate package trees. A
checkout using the old root-relative package paths must update them to
`meow/packages/`. Vendored projects remain self-contained and unchanged.

The compiler pin remains `meow/bootstrap/compiler-pin.json`; cache locations,
leases, exact membership checks and bounded retention keep their existing rules.
Moving toolkit files does not silently promote a different compiler.

Acceptance: path/manifest checks and a real CLI project importing migrated
packages; Windows and Linux project/build/run, LSP, DAP and installed VS Code;
package/distribution, architecture, documentation and inventory checks. Record
SDK and experimental macOS checks separately. Stress/live TCP/10.10 and public
release remain outside this migration.

## Verification record

Windows x64 and Linux WSL passed all 46 lightweight commands, migrated package
and numerical-example build/run, Meow project/retention tests, zero-live-allocation
checks, standard-library distribution and pinned self-rebuild. Both installed
VS Code hosts passed original-source LSP and DAP breakpoint/watch/termination.
Windows also passed the Nuklear GUI workflow and relocated API coverage review.
A stale shared bindgen fixture reference found during migration was corrected;
its parity/rejection checks and the remaining quick selections passed on rerun.

All 45 production package source/manifest files retain their content (allowing
checkout line endings), and all eight package identities are unchanged. No
compiler/runtime/stdlib source change or compiler-pin promotion was needed.
The source remains under the existing development pin. Historical phase records
retain their original context, while live links and setup commands use the new
paths. Meow owns its application/package integration suites; ABI/mobile-runtime
conformance and common protocol/editor harnesses remain shared.

Experimental macOS checks and unavailable GUI/mobile prerequisites are reported
separately. Local receipts live under ignored `dist/meow-migration/`; they do not
constitute release clearance.

Experimental macOS arm64 also passed the migrated package/numerical consumer,
Meow project and C/C++ consumer/retention suite, binary terminal/SDK sessions,
original-source LSP/DAP and pin-freshness check. The relocated mobile preparation
helper entry point loads correctly; actual SDK/CMake mobile app builds were not
rerun. The installed macOS editor remains skipped because Node/VS Code is absent.
