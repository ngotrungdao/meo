# Meo commands

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

Run project commands from the directory containing `meo.toml`.
Use `meo --help` or `meo help build` to see the installed command surface.

| Task | Command |
| --- | --- |
| Check the installation | `meo doctor` |
| Display the compiler and library revision | `meo --version` |
| Create a project | `meo create cli hello` |
| Create a reusable source package with an example | `meo create package helpers` |
| Create a native shared library (DLL on Windows) | `meo create lib native_api` |
| Manage source dependencies through the shared tool | `meo package <operation>` (see [dependencies](dependencies.md)) |
| Check source or a project | `meo check [path]` |
| Build a release or debug image | `meo build` or `meo build --debug` |
| Run with program arguments | `meo run -- Ada` |
| Discover and execute tests | [`meo test`](testing.md) |
| Inspect formatting options | [`meo help fmt`](formatting.md) |
| Inspect debugger options | [`meo help debug`](debugging.md) |
| Start the language server | `meo lsp --stdio` |

Use [dependencies](dependencies.md) for lock and snapshot workflows.
The driver keeps a previous successful build when a later build fails.

## Publication and failure

Use `meo check [path]` for analysis without publishing an executable.
`meo check --manifest-only <manifest>` validates package grammar without loading
its source graph; the shared package tool uses that same driver-owned validation.
`meo build` publishes on success. A failed rebuild preserves the previous
executable. `meo run` rebuilds first and returns failure without launching
that stale executable. See [driver tests](../../tests/tooling/cli/driver_commands_tests.py).

## Test selection

`meo test --list` discovers without executing. An empty unfiltered listing
succeeds. Use `meo test --test my_app_test::test_addition` for one test
or `meo test --module my_app_test` for a module. A missing selection exits
1. Ordinary `meo test` builds and runs tests and fails if there are none.
See [project testing](testing.md).

## Run

### Contract

```text
meo run
meo run -- --verbose "file with spaces.txt"
```

`meo run`:

1. Resolves the application project.
2. Runs the normal package build through the existing plan/compile/publish
   pipeline.
3. Starts the published executable directly, without a shell.
4. Forwards arguments after `--` as an exact argument vector.
5. Inherits the caller's stdin/stdout/stderr and environment.
6. Waits for the program and returns its exit status.
7. Does not delete the built executable.

The program's working directory is the caller's current working directory,
not necessarily the manifest directory. This preserves normal CLI path
semantics for commands run from subdirectories. Project paths are resolved
from the manifest independently.

No string joining, shell expansion, globbing or quoting transformation is
allowed. Windows uses wide arguments/process creation; POSIX uses direct
argument vectors.

If the build fails, the previously published executable is not run and the
command returns the build failure. Existing failed-build output preservation
remains required.

---

[Developer tools](README.md) · [Documentation index](../README.md)
