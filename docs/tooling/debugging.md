# Debug a Meo project

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Inspect ordinary values and explicit status fields. Watch weak expiry and replacement separately from an unavailable channel payload. The earlier examples below describe the Phase 47 baseline.

Build the [debug profile](cli.md) with `meo build --debug`. Check
`meo debug --adapter-path` and the [debugger prerequisites](../getting-started/installation.md#debugger-prerequisites).
For interactive use, open the project in [VS Code](vscode.md), set a
breakpoint on an executable line and start the Meo debug configuration.
`meo debug --dap` speaks the Debug Adapter Protocol to an editor.

## A first debugging session

1. Open the package root in VS Code. Check the compiler path and select
   the Meo launch configuration supplied by the extension.
2. Set a breakpoint on a statement inside `main`. Start the debugger and
   verify that the editor stops on the Meo file.
3. Inspect a local, step over the statement, then continue to program exit.
   Use the debug console for supported read-only evaluations. Do not use
   it to invoke an application method or change an owner.
4. If launch fails, run `meo check` and `meo build --debug` in a terminal.
   Check the [platform matrix](../internals/platforms.md) before diagnosing
   an adapter issue. Preserve the first diagnostic.

## Adapter boundary

Watch expressions can read fixed-width scalar elements of a strong local
list using a decimal index from 0 through 4095. The debugger checks the
live count and storage width. Strings have a separate
layout and cannot be read through this scalar shortcut. For an embedded
object list, continue through the element to a mapped field, for example
`display.badges?.[0]?.numberValue`. Watches cannot invoke custom getters
or evaluate arbitrary index expressions.

With ownership inspection enabled (`MEO_DEBUG_OWNERSHIP=1`), a strong
closure local exposes its environment owner and captured snapshots.
Copied callable handles expose a `target` child that observes the closure
environment or bound receiver weakly and reports expiry after cleanup.
The callable binding itself remains a value. Inspection does not invoke the callback or keep
its environment alive. Captures inside a callback are also ordinary
read-only debugger locals; unavailable adapter data stays unavailable.

The extension communicates over standard input and output using DAP.
Run commands and diagnostic logs in a separate terminal. Debug artifacts
live under `build/debug`, separate from the release executable. For the
source map and host boundaries, see [debugger architecture](../internals/debugger.md).

---

[Developer tools](README.md) · [Documentation index](../README.md)
