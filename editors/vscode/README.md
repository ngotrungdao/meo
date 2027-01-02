# Meo for Visual Studio Code

[Phase 48](../../plans/phase-48.md) keeps diagnostics in the compiler. Validate unsaved edits, guarded access, embedded initialization and stopped values against the same compiler used for project builds.

This extension provides the Meo language identity, comments/brackets
configuration and generated `source.meo` TextMate grammar.

The grammar is generated from `compiler/src/frontend/lexer_vocabulary.h`:

```text
python scripts/generate_meo_textmate.py
python scripts/generate_meo_textmate.py --check
```

## Test Explorer

Open a trusted project folder and select **Testing** to discover top-level
`bool test_*()` functions in `src/*_test/`. Use the tree or gutter to run,
rerun, cancel or debug tests. Discovery reads unsaved edits to existing files
without executing them. Save before running. Set breakpoints in the test or
the application code it calls. The application entry point stays inactive.

Test Explorer uses `meo test --json` with a fresh process per test. The
**Meo: Run Tests** command keeps the terminal-style reports and one
process per module. Use the matching Meo compiler for these features.

## Project commands

Use **Meo: Create CLI Project** to scaffold an application. Open a file in
the project before running a command. The nearest enclosing `meo.toml`
selects the root. With no active editor, a single workspace project can
supply the root. An active file outside a project cannot launch a different
project. Set `meo.compilerPath` if `meo` is unavailable on `PATH`.

**Check Project**, **Build** and **Run Tests** run `meo check`, `meo build`
and `meo test`. Follow output in **Meo** and use the progress notification
to cancel. Source diagnostics link to the reported line in Problems. Check,
Build, Run, Run Tests and Debug offer Save or Cancel for dirty files belonging
to that root. A cancelled or unsuccessful save prevents launch.

**Meo: Run** starts `meo run` directly in an integrated terminal with stdin.
**Meo: Debug Current Project** launches `meo debug --dap` using the `meo`
debug type. Set program arguments as a string array in VS Code settings.

```json
{
  "meo.programArgs": ["two words", "Bình", ""]
}
```

A launch configuration can override the setting with `args`. Use `[]` to
omit arguments. Both commands pass nonempty arrays after `--` without shell
parsing. Project commands use the project root as their working directory.
Run inherits the integrated terminal environment. CLI checks and the debug
adapter inherit the extension host environment. The debug configuration
uses `program` and `cwd` to locate a project and runs from its root.
Use `meo debug --adapter-path` in the project directory to see the LLDB
executable chosen by the compiler. The extension logs the compiler and
adapter paths in **Meo** and checks for `--no-lldbinit` before launch.
Use the matching compiler and extension. A nonempty `MEO_LLDB_DAP` overrides
automatic discovery. Windows full packages include LLDB. Linux uses host
LLDB and macOS checks active Xcode first.
See the [debugger architecture](../../docs/internals/debugger.md)
for LLDB requirements.

While paused, select a frame in **Call Stack** and compare **Variables**
with a hover or **Watch** expression. Try `boxValue.pairValue.yValue`,
`counterOwner.childData.numberValue` or `items[1]` for a local `List<int64>`.
The debugger checks each parent and accepts at most six fields or a
single decimal index from 0 through 4095 within the list's count.
String previews show up to 4,096 UTF-8 bytes and mark truncation.
Calls and assignments are unavailable.

Enable `"meo.debugTasks": true` in VS Code settings and start a new
session to inspect a task program. At a source breakpoint, expand
**Variables → Meo tasks**. A row shows the task and isolate IDs, parent
and wait state. Expand a parked task to find its last mapped statement.
Expand a mapped frame to inspect live local values, strong and weak
objects, embedded fields and nested collections. Use **[more]** for the
next page of 16 entries. Expand a map row for `key` and `value` or a long
string for the next UTF-8 chunk, labeled by byte offset. A live closure
can show its captured values. A native resource shows its state, owner,
provider, dependent count and view epoch. Its handle and foreign memory
stay private. These expansions also work on mapped running frames.

An expired weak reference shows `<expired>`. Unverified values remain
unavailable. A child isolate exposes only its proxy until you stop in the
child. Continue or detach discards these references. Ordinary Watch and
Locals retain their own limits.
The equivalent CLI environment setting is `MEO_DEBUG_TASKS=1`.

For ownership inspection, start VS Code with `MEO_DEBUG_OWNERSHIP=1` in
its environment and launch a new debug session. Variables shows object
IDs, parent IDs, weak status and an `[isolate]` count summary. Try
`this?.xValue` or `leafView?.xValue` in Watch. An expired weak reference cannot
be followed. Above 32 objects or weak controls, stacks and counts stay
lightweight. The first managed Variables, Watch or hover request checks the
larger registry. An open Variables pane can trigger that work at a stop. Locals
and Watch also use compiler mappings for exception-frame values. Unset the variable and restart to return to the default.

Failure notifications include actions to show the **Meo** output, open the
`meo.compilerPath` setting, or create a CLI project when the active file is
outside a project. The first CLI error line is shown directly; unsupported
target diagnostics reported by the CLI are surfaced in the same notification.

Use **Rename Symbol** (F2) on a project declaration or resolved reference.
Review the proposed edits before applying them. Meo checks the project again
in memory, including closed files and unsaved changes. Keep the ownership
prefix and leading privacy marker unchanged. Fix project errors first.
With a Phase 13.8A compiler, press **F2** on `lib` in `import helpers as lib;`
or `lib.add()` to rename the alias in this file. Press **F2** on `add` to
rename the function across the project. The module path stays unchanged.

For `outer: while` and `outer: for`, use **F12** on `break outer;` or
`continue outer;` to find the loop. **F2** renames that loop and its jumps.
Sibling loops may reuse the same label. Set a breakpoint on a named jump
and press **F10** to follow cleanup through intervening `finally` blocks.

Type `.` after a receiver for member suggestions or use **Trigger Suggest**
for visible names and imports. **Trigger Parameter Hints** shows signatures.
Typing `(`, `,` or `=` requests hints for the innermost call, including named
arguments. Completion replaces the identifier only. Use a matching Meo
compiler with Phase 13.7 support for both features.

Opening a `.meo` file activates a dependency-free LSP client. It spawns
`meo lsp --stdio` using the resolved `meo.compilerPath`, publishes compiler
diagnostics inline, and provides Outline, Go to Symbol in File, definition,
typed hover, Find All References, document highlights and Go to Symbol in
Workspace. Workspace search matches case-sensitive substrings in project
declarations, including closed files. Partial results appear in the language
server log and status bar. Editing rebuilds diagnostics and hover for the
new document version. Each project root has its own language server; changing
`meo.compilerPath` restarts all active roots. Missing compilers and
server-start failures use the same **Meo** output actions. The VSIX includes
all JavaScript under `src/`.

Click **Meo LSP** in the status bar or use **Meo: Show Language Server Log**
to view startup, errors and recovery. After an unexpected exit the extension
tries once to recover the affected root and replay its open buffers.
**Meo: Restart Language Server** retries the active project manually.
Closing the last clean tab releases that root's server.

The extension watches project sources, manifests, lockfiles and local package
dependencies. Editing an imported module refreshes diagnostics in open callers
and tests. Opening a test performs analysis only. A failed project refresh
reports an error until the project can be loaded again.

## Highlighting, hints and formatting

Enable semantic highlighting and inlay hints in VS Code to see resolved
symbols and types at local and parameter uses. Syntax coloring remains
available during errors. Use **Quick Fix** on a missing function call to
preview an unambiguous import from a project module or `std.console` for
`print`. Put the module declaration on the first line.

**Format Document** uses the same four-space brace indentation as
`meo fmt file.meo` and requires valid source. You can undo the edit before
saving. The CLI previews by default. Use `--check` to detect differences
and `--write` to replace a single file.

## Verify an installed build

Use the compiler archive for your host and the matching `meo-0.1.0.vsix`
from the same release. Check their SHA-256 digests against `SHA256SUMS`.
Extract into a fresh directory and install the VSIX with **Extensions →
Install from VSIX**. Add the extraction root to PATH and restart VS Code.
The default `meo.compilerPath` and `meow.executablePath` resolve both
commands from this directory. Override either setting for a development
build. Run `meo debug --adapter-path` to verify the bundled LLDB adapter.
macOS also requires Xcode Command Line Tools. Editor checks require a
graphical session.

Create a CLI project, open its folder and add a helper file. Try Go to
Definition, completion, Rename Symbol and Format Document. Check and build
the saved project. A rejected build preserves the last executable. Fix
the diagnostic, then run the project and its tests. Set a breakpoint and
use Step Over, Variables and Watch. Test Explorer can cancel and rerun a
test. Keep the previous compiler directory and VSIX together for rollback.
