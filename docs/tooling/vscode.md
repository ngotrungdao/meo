# VS Code setup and editing

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Show compiler diagnostics for obsolete suffixes and missing fallbacks. Keep guarded access and native pointer tokens. Do not infer ownership in the extension. The earlier examples below describe the Phase 47 baseline.

## VS Code extension

The Meo extension source is under `editors/vscode`. CI uploads the installable
VSIX as the `meo-vscode` artifact. Build the same package from a repository
checkout:

```text
python scripts/package_vscode_extension.py
python scripts/package_vscode_extension.py --verify dist/meo-0.1.0.vsix
code --install-extension dist/meo-0.1.0.vsix
```

Open a project created with `meo create cli <name>`, then use the command
palette:

- `Meo: Create CLI Project`
- `Meo: Check Project`
- `Meo: Build`
- `Meo: Run Tests`
- `Meo: Run`
- `Meo: Debug Current Project`

The extension finds the nearest `meo.toml` from the active `.meo` file. Set
`meo.compilerPath` when `meo` is not on `PATH`. The debug configuration type is
`meo`; it starts `meo debug --dap` in the resolved project directory, so set a
breakpoint in the `.meo` editor and launch it without editing generated C.
Failure notifications link to the Meo output channel, compiler setting or
project creation command.

The extension also starts `meo lsp --stdio` for `.meo` files in the project
root and provides inline diagnostics, go-to-definition and typed hover. It
restarts after a `meo.compilerPath` change and reports server-start failures
through the same **Meo** output actions.

The editor asset and command-provider checks run without VS Code:

```text
python tests/tooling/editor/check_meo_editor.py --compiler dist/meo.exe
python tests/tooling/editor/check_meo_vscode_commands.py --compiler dist/meo.exe
```

The LSP and debugger each have a desktop acceptance test. Both install
the supplied VSIX into a fresh profile, compare installed files and run
the installed code. Use a graphical desktop and the native VS Code CLI.
The debugger also needs LLDB DAP and permission to launch a local process.
See the [candidate checks](../internals/verification.md#tests) below.

## Editor

Install the matching VSIX into a clean profile and open a trusted project
folder. Choose the executable through `meo.compilerPath` if discovery fails.
Introduce a type error, check the Problems panel, undo the edit and request
completion. Open the example folder, run the library test in Testing, set a breakpoint at the call and run **Meo: Debug Current Project**.
Check the adapter with `meo debug --adapter-path` if launch fails. See
[extension instructions](../../editors/vscode/README.md) for host requirements.

## Test Explorer

Run `python tests/tooling/debugger/debug_test_explorer_tests.py --compiler dist/meo.exe`
and `python tests/tooling/editor/check_meo_extension_host.py --compiler dist/meo.exe`
sequentially, substituting the native compiler path on each platform. The
first harness accepts `--lldb-dap` and the second accepts `--code`. Both
create application projects. The first checks selection, interrupted runners
and breakpoints in test and application code. The second installs the VSIX
in an isolated profile, opens the project folder, runs the registered test
profiles and checks discovery updates. See the [CLI contract](testing.md).

---

[Developer tools](README.md) · [Documentation index](../README.md)
