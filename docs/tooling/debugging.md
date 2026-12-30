# Debug a Meo project

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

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

The extension communicates over standard input and output using DAP.
Run commands and diagnostic logs in a separate terminal. Debug artifacts
live under `build/debug`, separate from the release executable. For the
source map and host boundaries, see [debugger architecture](../internals/debugger.md).

---

[Developer tools](README.md) · [Documentation index](../README.md)
