# Driver responsibilities and project discovery

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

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

## From command to published binary

| Responsibility | Shared implementation |
| --- | --- |
| Command grammar, options and argument separator | [CLI commands](../../driver/common/commands/cli_commands.c) |
| Manifest and dependency resolution | [Manifest](../../driver/common/package_manifest.c) and [graph](../../driver/common/package_graph.c) |
| Package guard and locking | [Locks](../../driver/common/package_lock.c) |
| Build profiles and target selection | [Plan](../../driver/common/package_plan.c) |
| Compilation and publication | [Package compiler](../../driver/common/package_compile.c) |
| Debug launch | [Debug plan](../../driver/common/debug_plan.c) and [adapter](../../driver/debug/dap_server.c) |

Keep filesystem, path, signal, process and console handling in
[host adapters](../../driver/host). Reuse the package plan for run and
debug. Preserve published artifacts when a replacement fails.
[Driver command tests](../../tests/tooling/cli/driver_commands_tests.py)
exercise the public workflow.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
