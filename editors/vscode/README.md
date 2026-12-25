# Meo for Visual Studio Code

This extension provides the Meo language identity, comments/brackets
configuration and generated `source.meo` TextMate grammar.

The grammar is generated from `compiler/src/frontend/lexer_vocabulary.h`:

```text
python scripts/generate_meo_textmate.py
python scripts/generate_meo_textmate.py --check
```

Commands contributed by the extension:

- `Meo: Create CLI Project`
- `Meo: Build`
- `Meo: Run`
- `Meo: Debug Current Project`

The commands find the nearest `meo.toml` from the active `.meo` file and
invoke the `meo` CLI in that project root. Set `meo.compilerPath` when the
compiler is not available as `meo` on `PATH`. Build/run output and exit status
are reported in the **Meo** output channel.

The debug command starts the existing `meo debug --dap` adapter; the launch
configuration type is `meo`. `program` and `cwd` resolve the nearest
`meo.toml` project root, and `meo.compilerPath` (or `meo` on `PATH`) selects
the compiler. A missing compiler is reported before launch; a missing LLDB is
reported by the CLI adapter. See the current
[debugger roadmap](../../docs/architecture/debugger-roadmap.md).

Failure notifications include actions to show the **Meo** output, open the
`meo.compilerPath` setting, or create a CLI project when the active file is
outside a project. The first CLI error line is shown directly; unsupported
target diagnostics reported by the CLI are surfaced in the same notification.

Opening a `.meo` file activates a dependency-free LSP client. It spawns
`meo lsp --stdio` using the resolved `meo.compilerPath`, publishes compiler
diagnostics inline, and provides go-to-definition and typed hover over the
compiler's semantic snapshot. Editing rebuilds diagnostics and hover for the
new document version. Each project root has its own language server; changing
`meo.compilerPath` restarts all active roots. Missing compilers and
server-start failures use the same **Meo** output actions. The VSIX includes
all JavaScript under `src/`.
