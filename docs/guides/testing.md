# Testing Meo projects

> **Status:** current · **Authority:** project test workflow · **Owner:** driver and tooling

`meo test [path]` discovers test modules in a Meo project, builds one generated
runner per module through the normal package build pipeline, and executes each
runner.

## Test module layout

Tests are ordinary Meo modules under `src/` whose directory name ends in
`_test`:

```text
my_app/
  meo.toml
  src/
    my_app/
      main.meo
    my_app_test/
      main.meo
```

The test module name must match its directory:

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

Test functions are top-level functions named `test_...` that return `bool`.
They are discovered from the compiler's semantic snapshot. A test module must
not define its own `void main()`; `meo test` generates the runner and its entry
point.

The test runner imports `std.console` and `std.process` with private aliases,
prints one `PASS <module>::<function>` or `FAIL <module>::<function>` line for
each function, and uses the process exit code to report failure. After each
module runs, the command prints `PASS <module>` or `FAIL <module>`.

## Command contract

```text
meo test [path]
```

- With no path, the nearest `meo.toml` is found from the current directory.
- A path may select a project directory or a source path inside the project;
  the discovered project root determines which test modules run.
- Every `src/*_test` module is compiled as an application test entry. Application
  modules may still contain their normal `main`; it is not executed during a
  test run.
- Test executables are published as separate `build/__meo_test_<module>`
  artifacts (`.exe` on Windows) and do not replace `build/<application>`.
- Exit status is `0` when test modules build and all test functions pass, `1`
  for an analysis/build failure, a false test or a runner failure, and `2` for
  invalid command syntax.
- Test source and build diagnostics go to stderr; test output and progress go
  to stdout.

The current first slice supports `bool`-returning tests only. It has no
filtering, test arguments, per-test process isolation or `std.test` assertion
package yet; a crashed runner fails that module and prevents its remaining
test functions from running. It also requires an application package; library
package tests are not enabled in this slice.

## Architecture

`driver/test/test_command.c` owns discovery and runner generation.
`PackageBuild` accepts an optional test entry and extra generated runner
source, while still using the shared package lock, build plan, publication and
host backend. `MeoAnalysisQuery` and `MeoSourceBuild` have a test-only
`allow_non_entry_main` option so importing an application module with its
normal `main` remains valid during test analysis and compilation; C entry
selection is still limited to the real entry module.

The real-project regression is
[test_command_tests.py](../../tests/harness/test_command_tests.py), registered
as `test-command` in the quick tier.
