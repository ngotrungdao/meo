# Testing Meo projects

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

`meo test [path]` discovers test modules in a Meo project, builds one generated
runner per module through the normal package build pipeline, and executes each
runner.

## Test module layout

Store tests in ordinary Meo modules directly under `src/` with a directory name ending in `_test`.

```text
my_app/
  meo.toml
  src/
    my_app/
      main.meo
    my_app_test/
      main.meo
```

Use the directory name as the module name.

```meo
module my_app_test;

import my_app { add };

public bool test_addition() {
    return add(2, 3) == 5;
}

public bool test_commutativity() {
    return add(4, 5) == add(5, 4);
}
```

A test is a top-level `bool` function named `test_...` callable without arguments.
They are discovered from the compiler's semantic snapshot. A test module must
not define its own `void main()`; `meo test` generates the runner and its entry
point.

The test runner imports `std.console` and `std.process` with private aliases,
prints one `PASS <module>::<function>` or `FAIL <module>::<function>` line for
each function, and uses the process exit code to report failure. After each
module runs, the command prints `PASS <module>` or `FAIL <module>`.

## Command contract

```text
meo test [path] [--list] [--json] [--module name | --test module::test_name]
meo debug --dap --test module::test_name
```

- With no path, the nearest `meo.toml` is found from the current directory.
- A path may select a project directory or a source path inside the project;
  the discovered project root determines which test modules run.
- By default each `src/*_test` module is compiled as an application test entry.
  The generated runner never calls the application's `main`. Only application
  packages and bool tests are supported. There is no `std.test` assertion package.
- Test executables are published as separate `build/__meo_test_<module>`
  artifacts (`.exe` on Windows). For an application name starting with `__`,
  the runner starts with `_meo_test_` to avoid collisions even on a
  case-insensitive volume. Normal and debug application artifacts stay intact.
- Exit status is `0` when test modules build and all test functions pass, `1`
  for an analysis/build failure, a false test or a runner failure, and `2` for
  invalid command syntax.
- Test source and build diagnostics go to stderr; test output and progress go
  to stdout.

## Discovery and selection

```text
meo test --list
meo test --module my_app_test
meo test --test my_app_test::test_addition
meo test --list --json
meo test --json --module my_app_test
```

`--list` analyzes modules and checks calls in an in-memory entry without
emitting C, linking or running user code. An empty project lists successfully.
An invalid module, missing selection or failed analysis exits with status 1.
The ordinary run command retains its no-tests error. A selector matches an
exact module or a single qualified name. Only selected calls appear in the
runner. Human output and the shared process per module remain the default.

## JSON event stream, version 1

`--json` reserves stdout for one UTF-8 JSON object per line. The driver
sends diagnostics and user output to stderr. Every row has `version: 1` and
an `event` field. Use the canonical project path, module and function name
as the identity tuple. Source positions can change without changing identity.

| Event | Fields and meaning |
| --- | --- |
| `project` | `project` is the canonical absolute project directory. |
| `test` | Discovery returns `module`, `name`, absolute `path` and half-open UTF-8 byte offsets `begin` and `end` for the identifier. |
| `started` | A case is about to launch. Carries the same case fields as `test`. |
| `result` | Case fields and `status` of `passed`, `failed` (returned false), `crashed` (abnormal exit), `error` (launch failure), `skipped` or `cancelled`. |
| `module` | `module` and `status` of `listed`, `passed`, `failed`, `error` (analysis or build) or `cancelled`. |
| `complete` | Final `status` is `ok`, `failed` or `cancelled`. A missing final event indicates an interrupted or invalid stream. |

A project open failure can produce only a failed completion plus diagnostics.
Consumers must check both completion and process status. A failed module
can coexist with successfully discovered tests in other modules.

Machine runs build once per selected module and start one child per case.
Each child gets an internal numeric case index as its first argument.
Globals and static initialization therefore start fresh per case. The runner
reserves exit status 97 for a false return. Tests should return a bool and
avoid setting a process exit status themselves. A crash skips the remaining
cases in that module. A false return allows subsequent cases to run.

The editor uses `--list --json --overlays` with a JSON array of
`{"path":"absolute filename","text":"current source"}` objects on stdin.
These replace existing files in the analysis context only. For execution,
`--json --cancel-stdin` reserves a pipe on stdin. Data or EOF requests
cancellation. The driver finishes an in-progress build, stops the active
runner if necessary, waits for it and returns status 1. Forced process
termination cannot run user finalizers.

## VS Code Test Explorer

Open the project folder in a trusted workspace and select **Testing**.
Refresh, run or debug a test from the tree or gutter. Discovery tracks
edits to existing source files, file creation and removal, renames and
manifest changes. Save changes before execution. Test Explorer can rerun
a selection, exclude cases or cancel a run. Cancelled cases show as
skipped with a cancellation message. Compiler errors appear separately
from false returns and abnormal exits.

The Debug profile starts `meo debug --dap --test module::test_name` with
the project as its working directory. It ignores application arguments.
Set breakpoints in tests or imported application code. The generated
entry frame is hidden in Meo mode. Debug executables and maps are
published under `build/debug/` with the test basename.

## Architecture

`driver/analysis/analysis_project.c` shares test discovery and the in-memory
analysis entry with the language server. `driver/test/test_command.c` selects
test functions and generates the executable runner.
`PackageBuild` accepts an optional test entry and extra generated runner
source, while still using the shared package lock, build plan, publication and
host backend. `MeoAnalysisQuery` and `MeoSourceBuild` have a test-only
`allow_non_entry_main` option so importing an application module with its
normal `main` remains valid during test analysis and compilation; C entry
selection is still limited to the real entry module.

The real-project regression is
[test_command_tests.py](../../tests/tooling/cli/test_command_tests.py), registered
as `test-command` in the quick tier. The
[Test Explorer regression](../../tests/tooling/debugger/debug_test_explorer_tests.py)
checks the CLI, cancellation, artifact preservation and real DAP breakpoints.
The [installed extension test](../../tests/vscode/extension_host_test.js)
exercises the editor profiles and refresh behavior.

---

[Developer tools](README.md) · [Documentation index](../README.md)
