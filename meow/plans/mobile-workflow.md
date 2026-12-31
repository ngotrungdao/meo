# Mobile application workflow

> **Status:** implementation in progress · **Authority:** approved work order · **Owner:** Meow workflow and Meo driver maintainers

The approved scope extends the generic Meo project artifact and external-target
debug interfaces. Android/iOS project templates, SDK selections, packaging,
installation, application launch and device lifecycle belong to Meow. Language
syntax, ownership and the runtime contract remain unchanged.

## Dependency order

1. Export a project through the existing Meo package graph, lock, verification,
   compiler and atomic artifact publication path. Retain generated C, public C
   declarations and the compiler debug map as one immutable artifact. Never
   discover source files and invoke the raw compiler from a mobile build script.
2. Add bounded Meo-written workflow interpretation in Meow. Descriptors select
   pinned SDK tools, exact argument vectors, inputs, outputs and dependencies.
   Each failed step stops the workflow and preserves the previous publication.
3. Supply mobile app templates and actual platform recipes. Package application
   identity, launch identity, ABI, build mode and selected device are distinct
   plan facts. Keep the default UI selection in Meow's catalogue.
4. Integrate external-target debugging through Meo's source-map and DAP owners.
   Meow providers establish the simulator/device transport; Meo presents source
   breakpoints, frames, locals and watches. Launching LLDB alone is insufficient.
5. Route VS Code build/run/debug through the same resolved workflow. Keep LSP
   on the original editable source and verified project inputs.

## Acceptance and evidence

For each Android emulator and iOS simulator lane, create a fresh project through
Meow, check it, build it, package it, install it, launch it, observe application
behavior, stop at an original Meo source breakpoint, inspect a local/watch,
continue, terminate and uninstall. Exercise an ordinary source edit and rebuild.
Record exact source, compiler, tool, runtime, artifact and device identities.

Negative controls cover a failed compile/package step, changed pinned inputs,
invalid/missing device selection, cancellation, concurrent builds and cleanup.
Previous working artifacts survive rejection. Allocation ledgers must balance;
test-owned simulator/AVD and app resources must be removed even on failure.
Portable workflow controls run sequentially on Windows and Linux. Simulator
evidence and installed macOS editor evidence are separate receipts.

Real SDK tools and runtimes are present on the experimental macOS host. Existing
adapter enumeration and simulator boot receipts do not satisfy this acceptance.
No mobile end-to-end pass or release qualification is claimed by this plan.

## Current implementation checkpoint

The generic Meo library artifact selector `package.artifact = "c-source"`
publishes `program.c`, the public C header and, in debug builds, the compiler
map together. Meow projects project their artifact selection into that shared
manifest. Real CLI-project/C-consumer and failed-build preservation checks pass
on Windows, Linux WSL and experimental macOS. The initial source artifact rejects
native provider inputs; exporting their verified closure remains necessary for
the default Nuklear mobile application.

Meow's SDK interpreter now accepts up to 32 ordered steps, preflights all provider
argv before starting provider actions, verifies pinned tools before each step,
stops at the first failure and allows only the final step to stream. Android and
iOS descriptors supply install-and-launch operations through `app deploy`.
Real-project fixture regressions pass on all three hosts, including binary stream
integrity, cancellation and existing original-source LSP/DAP. These are workflow
engine checks, not emulator/simulator application-debug acceptance.

Mobile templates/build recipes, native provider closure, external-target Meo DAP
sessions and editor target routing remain unfinished. Compiler candidates and
qualification records use one named candidate directory per host; the normal
bootstrap cache continues to own active/rollback retention.

## Verification record

Windows x64 and Linux WSL passed 47 lightweight selections across the preserved
initial, regression-rerun and pin-freshness receipts. Both passed installed VS
Code original-source LSP/DAP acceptance and the expanded zero-live-allocation
suite. Experimental macOS passed project C artifacts, Meow artifact projection,
compiler retention/recovery, allocation accounting, SDK sessions and source
LSP/DAP. Its installed editor remains unqualified because Node/VS Code is absent.

The shipped Android deploy descriptor is exercised with a test-owned executable
on all three hosts: reinstall arguments, install-before-launch and failed-install
short-circuiting pass. This is explicitly a descriptor fixture, not Android app
execution. Native Linux source publication passes; WSL mounted-filesystem atomic
publication rejection removes staged C/maps without the native-library fallback.

All three compiler pins were refreshed and rebuilt Meow from their bounded
caches. Windows retains one active and one rollback seed. The qualified Windows
compiler and matching distribution were also installed after explicit user
authorization and checked against the pin. Receipts are under ignored
`dist/meow-mobile/`; initial failures remain recorded with their resolving runs.

The mobile create/build/package/deploy/debug acceptance above has not run.
Default Nuklear mobile provider closure, complete platform recipes, external
target debugging and editor target routing remain implementation work. Broader
Phase 44 hardware, clean-host and release gates remain open.

See the [toolchain contract](phase-44-toolchain.md),
[bootstrap contract](phase-44-cli-bootstrap.md) and
[broader Phase 44 gates](../../plans/phase-44.md).
