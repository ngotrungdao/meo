# CLI, project workflow and debugger integration

> **Status:** partially implemented · **Authority:** developer tooling design · **Owner:** driver and CLI

## Implementation status

- The compiler and project CLI executable is `meo` (`meo.exe` on Windows);
  `meoc` is not a current alias or separate compiler command.
- `meo create cli <name>` is implemented.
- `meo run [--] [program arguments...]` is implemented over the existing
  package build and atomic publication path.
- Shared command classification and help are implemented.
- `meo debug --dap` and `meo check [path]` are implemented. Build profiles and
  source locations are implemented; LSP remains proposed.

This document defines the user-facing project commands, build profiles,
debugger integration contract and implementation boundaries. It builds on the
existing compiler driver, package system and reusable analysis API. It does not
change language rules, ownership semantics or the public compiler API.

## Goals

- Give a new user one obvious workflow:
  `create` → edit → `run` → `debug`.
- Keep the existing raw compiler interface and existing `build` / `update`
  package commands working.
- Use one project, package and build pipeline for every command.
- Make debug builds reproducible and separate from normal/release artifacts.
- Keep platform-specific process, path, console and debugger operations in
  host code, not in shared command policy.
- Leave room for `check`, `lsp`, `test`, `fmt`, `doctor` and optional C
  backends without changing the command grammar.

## Non-goals for the first implementation

- No new package registry, dependency solver or version model.
- No new language syntax or ownership rule.
- No TCC/GCC backend in this command milestone; the existing Clang/LLD path is
  the only backend for `--debug`.
- No terminal debugger UI in the first debugger milestone.
- No source-level debugging of stackful tasks/isolates, optimized code,
  expression evaluation or ownership graph inspection yet.
- No automatic installation of a C compiler from `create` or `run`.

## Command surface

The first user-facing surface is:

```text
meo create cli <name>
meo run [--] [program arguments...]
meo debug --dap [--] [program arguments...]
meo build [--debug]
meo update [dependency.path]
meo check [path]
meo lsp --stdio
meo test [path] [--list] [--json] [--module name | --test module::test_name]
```

The existing forms remain:

```text
meo source.meo
meo --emit-c source.meo [output.c]
meo build [existing package options]
meo update [dependency.path]
```

`create`, `run`, `debug`, `check`, `test` and `lsp` are reserved only as the first argument
of a command. A normal filename argument is still handled by the existing
compile path. `--` ends command-option parsing; everything after it is passed
to the program without shell interpretation.

### Help and usage

- `meo help` and `meo <command> --help` print concise command help.
- `-h`/`--help` must not create files or start a program/debugger.
- Unknown commands, invalid options and missing required operands exit with
  status 2 and print usage on stderr.
- Compiler/build failures exit nonzero and print diagnostics before any
  program starts.
- A successful `run` returns the program's exit status unchanged.
- On POSIX, signal termination should be reported using the conventional
  `128 + signal` status; on Windows the process exit code is propagated.
- Diagnostics and command status go to stderr. Program stdout/stderr remain
  untouched by the runner.

## Project discovery

Project commands resolve the nearest `meo.toml` by walking from the current
working directory to its parents. The package root is the directory containing
that manifest. The manifest and package graph remain authoritative for the
package name, kind, module roots, dependencies and provider identity.

The initial contract is:

| Command | Project requirement |
| --- | --- |
| `create` | Creates a new directory; no existing manifest required |
| `run` | Must resolve an application package |
| `debug` | Must resolve an application package and a debug-capable backend |
| `test` | Must resolve an application package; test modules live in `src/*_test/` |
| `build` | Uses existing package behavior; optional debug profile |
| `update` | Uses existing dependency lockfile behavior |
| `check` | Project or explicit source path; never compiles or runs |

A nested project uses its nearest manifest. There is no implicit merging of
parent projects. An explicit `--manifest` selector can be added later if real
use requires it.

## Create a CLI project

### Syntax

```text
meo create cli cli_app
```

The first positional argument after `create` is a template name; the second
is the target directory/name. For the MVP, the target name must be one safe
path component, use characters valid for a module/package name, and not be
absolute or contain `..`.

Creation must:

1. Validate the template, name and destination first.
2. Refuse to overwrite any existing destination path, including an empty
   directory.
3. Create files without using a shell.
4. Roll back files created by this command if creation fails partway through.
5. Print the created directory and the next command to run.

### Generated layout

```text
cli_app/
  meo.toml
  .gitignore
  README.md
  src/cli_app/main.meo
```

The template uses only currently supported manifest fields:

```toml
[package]
name = "cli_app"
kind = "application"
```

The module path and source module name both use `cli_app`. The starter source
should stay deliberately small: import `std.console`, print a greeting and
exit successfully. It must compile with the normal build profile immediately
after creation. A later template revision may demonstrate safe
`std.process.argumentCount()`/`argumentAt()` usage once that API is stable
enough for a starter.

`README.md` should contain only current instructions:

```text
meo run
meo debug --dap
```

The generated `.gitignore` excludes the package `build/` directory.

Future templates can be added as `lib`, `native-lib` and similar named
profiles without changing `meo create <template> <name>`.

## Build profiles and artifacts

The default `meo build` and raw compiler path keep their existing behavior.
The first profile addition is:

```text
meo build --debug
meo run
meo debug --dap
```

### Debug profile

The debug profile must:

- select debug C-compiler flags, initially `-g -O0` for Clang
- request compiler-generated Meo source-map metadata
- compile the same package graph and source set as the normal build
- publish to a distinct artifact path so a debug build never replaces the
  normal executable
- leave the original source and standard-library files untouched
- fail clearly when the selected backend cannot provide debug information

The proposed Windows/Unix artifact layout is:

```text
build/<name>[.exe]          # normal build, existing location
build/debug/<name>[.exe]    # debug build
```

The lockfile and package lock remain shared build-root state so package
mutation is still serialized. Build profiles may later add a release directory;
they must not silently change the meaning of the existing normal path.

`meo run` uses the normal build profile. `meo debug` always uses the debug
profile. There is no implicit profile switch based on whether a debugger is
attached.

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

## Debug

### Entry point

The first supported form is:

```text
meo debug --dap [--] [program arguments...]
```

`--dap` makes the command a DAP server over stdin/stdout for the VS Code
extension. All diagnostic/build chatter goes to stderr or a separate log, never
to the DAP stdout stream. The process must not start until the debug build
and launch configuration are ready.

Without `--dap`, `meo debug` should not hang or silently produce a session:
the MVP prints a short usage pointing to `--dap` until a terminal frontend
exists. A future `--tui` mode can wrap LLDB/GDB without changing `--dap`.

### Debug build contract

The compiler must produce a debug-location contract before this command is
enabled:

- Clang/LLD emits DWARF debug information for generated C.
- Meo statements are mapped to original files and lines with `#line`
  directives around generated user-code regions; generated helpers and
  runtime code are explicitly reset to their real generated origins.
- A versioned sidecar map records source ranges, generated C line ranges,
  function/specialization identity, local storage names and Meo types.
- The debugger uses compiler-owned location metadata; it does not rely on
  guessing from C names or runtime exception strings.

`#line` maps line-level breakpoints and stack locations. The sidecar map is
the source of truth for readable names, generic specialization origin,
ownership roles and future variable views. Both must be deterministic and
cover the same statement boundaries.

The debugger path is:

```text
Meo -> C with debug locations + sidecar map
    -> Clang -g -O0 -> DWARF
    -> bundled lldb-dap -> DAP -> VS Code
```

The first target is WSL/Linux x64 for headless DAP validation, then Windows x64
with the bundled LLVM toolchain. GCC support preserves the same compiler-owned
sidecar and DWARF contract later.

### Debugger MVP scope

Support:

- ordinary synchronous functions
- source-line breakpoints
- step over, step into, step out
- native/ordinary call stack
- scalar, boolean and simple string arguments/locals

Defer:

- optimized builds
- coroutine/isolate logical stacks
- weak-reference promotion or mutation
- expression evaluation and function calls
- ownership graph display
- generic type-argument reconstruction beyond source-origin mapping
- native resource handle inspection

The debugger must be read-only: it must never create a strong reference, keep
a weak target alive, release a resource or execute destructors on the user's
behalf. Pausing at a breakpoint must not change ownership state.

## Check

`meo check` uses the reusable analysis API from
[analysis.c](../../compiler/src/core/analysis.c) and
[compiler.h](../../compiler/include/compiler.h), not a new parser path. It:

- accepts a project root or source path
- reports structured diagnostics with file/line/span
- performs no C emission, native compile, link, package publication or program
  execution
- never leaves compiler state alive between queries
- returns success only when the language check accepts the program

The project/source loader and in-memory overrides live in
[driver/analysis/analysis_project.c](../../driver/analysis/analysis_project.c)
and [analysis_service.c](../../driver/analysis/analysis_service.c), shared by
`check` and the future LSP. The host CLI adapter is
[driver/check/check_command.c](../../driver/check/check_command.c). Successful
checks are silent and exit 0; rejected programs print the compiler's first
diagnostic on stderr and exit 1; invalid command arguments exit 2. Check does
not create a `build` directory or a lockfile, and it does not emit C, run a
native compiler/linker or execute a program.

`check` is the validation command that the future LSP will call; it is not a
hidden native build check. Target-header and linking failures remain in
`build/run/debug`, as required by the 11.16 boundary.

## Test

`meo test [path]` uses the same project discovery and package build pipeline as
`build` and `run`. Test modules are ordinary application modules under
`src/<name>_test/`; the generated runner calls top-level
`bool test_*()` functions discovered from the analysis snapshot and prints
`PASS <module>::<function>` or `FAIL <module>::<function>`.

The command publishes `build/__meo_test_<module>` (`.exe` on Windows)
through the existing host backend and lock. For an application name starting
with two underscores, the runner uses a single leading underscore to keep
the basenames distinct. Build profile selection and output separation are
checked in the shared plan under the package lock. Exit status is 0 for passing tests, 1 for a test/build failure and
2 for invalid arguments. Test analysis and compilation use a scoped
`allow_non_entry_main` option so an application module may keep its normal
`main` when imported by a test module; only the true entry module is emitted
as the C entry point. Discovery checks calls without executing the runner.
Machine runs isolate cases in separate children. `meo debug --dap --test`
builds one selected case with the debug profile. See the
[testing guide](../guides/testing.md) for the user-facing contract.

## Architecture and file placement

### Shared command policy

| File | Responsibility |
| --- | --- |
| [driver/cli/main.c](../../driver/cli/main.c) | Windows wide-argv top-level dispatch |
| [driver/cli/main_linux.c](../../driver/cli/main_linux.c) | Linux top-level dispatch |
| [driver/cli/main_macos.c](../../driver/cli/main_macos.c) | macOS top-level dispatch |
| [driver/common/cli_options.h](../../driver/common/cli_options.h) | Shared option spellings and command-kind enum; extend command kinds |
| new `driver/common/cli_commands.h/.c` | Host-independent command grammar, option/profile validation and `--` split |
| [driver/common/package_plan.h](../../driver/common/package_plan.h) | Add build profile and artifact-selection policy, not process operations |

The three hosts keep `main` as the entry point but should call one shared
command-classification API. They must not independently duplicate `create`,
`run` or `debug` rules.

### Project and create

| File | Responsibility |
| --- | --- |
| [driver/common/package_manifest.c](../../driver/common/package_manifest.c) | Existing manifest parser; reuse its validation |
| new `driver/common/project_plan.h/.c` | Host-independent project-root/name/template selection |
| new `driver/common/project_template.h/.c` | Template identifiers and file content |
| new `driver/host/windows/project_create.c` | Windows wide path/directory creation |
| new `driver/host/linux/project_create.c` | Linux safe path/directory creation |
| new `driver/host/macos/project_create.c` | macOS safe path/directory creation |

### Run and process launch

| File | Responsibility |
| --- | --- |
| new `driver/common/run_plan.h/.c` | Resolve executable path, argument vector and environment policy |
| new `driver/host/windows/driver_run.c` | `CreateProcessW`/wait/exit-code translation |
| new `driver/host/linux/driver_run.c` | direct `exec`/wait/signal-status translation |
| new `driver/host/macos/driver_run.c` | macOS equivalent |
| [driver/common/package_compile.c](../../driver/common/package_compile.c) | Existing build pipeline; no duplicate run build path |
| [driver/host/linux/package_linux.c](../../driver/host/linux/package_linux.c), [package_build.c](../../driver/host/windows/package_build.c), [package_macos.c](../../driver/host/macos/package_macos.c) | Existing publication and lock ownership |

### Debug location and DAP

| File | Responsibility |
| --- | --- |
| [compiler/src/codegen/c/emit_c_lowering.h](../../compiler/src/codegen/c/emit_c_lowering.h) | Existing statement/context location state |
| new `compiler/src/codegen/c/emit_c_debug.h/.c` | Source-range-to-C-location emission and map records |
| [compiler/src/lowering/emit_c_statements.c](../../compiler/src/lowering/emit_c_statements.c) | Call debug begin/end at statement boundaries |
| new `driver/common/debug_plan.h/.c` | Debug profile, artifact path, DAP launch request and argument policy |
| new `driver/host/windows/debug_session.c` | Spawn bundled `lldb-dap.exe` and own Windows pipes/processes |
| new `driver/host/linux/debug_session.c` | Spawn Linux `lldb-dap` or host debugger and own pipes/signals |
| new `driver/host/macos/debug_session.c` | Spawn macOS `lldb-dap` and own pipes/signals |

The debugger engine is the bundled LLDB DAP on the initial Clang/LLD path.
The design keeps the compiler-owned map independent from LLDB so a later GCC
backend can use DWARF through GDB DAP without changing the `debug` command
contract.

### Test placement

New tests should live under:

- `tests/harness/driver_commands_tests.py` — create/run/help/exit/argument
  behavior;
- `tests/harness/debug_locations_tests.py` — C-line/source-map and DWARF line
  table checks;
- `tests/harness/debug_dap_tests.py` — DAP initialize/launch/breakpoint/stack/
  continue/terminate behavior;
- `tests/harness/check_command_tests.py` — no-emission, no-link, no-execution
  and diagnostic parity.
- `tests/harness/test_command_tests.py` — test discovery, generated runner,
  failure reports, path handling and normal build isolation.

Every new command must retain first-failure/cleanup evidence through the
existing verification conventions.

## Implementation order

1. **Shared command model and help.**
   Extend the shared command enum and add a parser-independent command
   request model. Preserve all existing raw compile and package command tests.
2. **`create cli`.**
   Add template content, safe name validation and host filesystem creation.
   Test generated projects by taking them through `run`.
3. **Project discovery and `run`.**
   Resolve the nearest manifest, reuse the package build plan, execute directly
   without a shell, propagate arguments/status and test stdout/stderr.
4. **Build profiles and debug flags.**
   Add the debug profile to the package build plan and C toolchain; verify the
   artifact path is separate from the normal build.
5. **Source locations in generated C.**
   Add statement-level debug emission and a deterministic sidecar map; test
   DWARF line entries and reset around generated helpers.
6. **`debug --dap`.**
   Wire LLDB DAP first on WSL/Linux x64, then Windows x64 with the bundled
   toolchain. Add a minimal VS Code DAP launch configuration.
7. **`check`.**
   Expose the existing analysis API through the CLI and add side-effect checks.
8. **LSP, syntax highlighting, test/fmt/doctor.**
   Build the LSP over `check`/analysis. TextMate syntax highlighting can be
   generated from the lexer token vocabulary in parallel.

## Acceptance gates

Before `run` is considered usable:

- a generated `create cli` project builds and runs from its root and a
  subdirectory;
- arguments after `--`, spaces, Unicode and exit status are preserved;
- a failed build never runs an old executable and preserves prior artifacts;
- Windows, WSL/Linux and macOS command tests pass sequentially.

Before `debug --dap` is considered usable:

- every executable statement in the supported subset maps to the expected
  `.meo` line in DWARF and the sidecar map;
- `lldb-dap` can set a breakpoint, stop, step, show the call stack and continue;
- generated/runtime helper lines never masquerade as user source;
- the debugger remains read-only and does not alter ownership or cleanup;
- unsupported features fail with a clear command error instead of an
  undebuggable build.

No implementation should begin with a VS Code UI-only shortcut. The command
policy, project model, build profile and compiler-owned debug-location
contract are the dependencies.
