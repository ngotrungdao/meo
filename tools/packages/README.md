# Shared Meo package tool

> **Status:** current · **Authority:** tool contract · **Owner:** shared developer tools

The package manager is a Meo application under `tools/packages/`. Both
`meo package` and `meow package` invoke this same executable. Git, locks,
cache policy and manifest dependency editing live here. Compiler analysis and
the C writer contain no downloader or package-manager command implementation.

## Build and install

Use a qualified installed compiler and its shared pin metadata. From the
repository root on Windows:

```text
python tools/packages/bootstrap.py --compiler dist/meo.exe --pin meow/bootstrap/compiler-pin.json --output dist/meo-package.exe
```

On Linux/macOS use the qualified host compiler and an output named
`meo-package`. The pin argument is data, not a dependency on the Meow
executable or its implementation. The common seed verifier and source
fingerprint live under `scripts/`. They verify the compiler, stdlib and
external Clang/LLD inputs. No compiler is downloaded or separately cached by
this tool. `--candidate` is an explicit development qualification mode.

Meo locates the tool beside its executable or on PATH. Windows also checks
`MEO_TOOLCHAIN_ROOT`. `MEO_PACKAGE_TOOL` selects an explicit absolute executable
path, useful when Meow's compiler is in its immutable bootstrap cache. Do not
install extra files inside a compiler bootstrap bundle. Install the shared tool
in the SDK's ordinary bin directory instead.

The subprocess interface is protocol 1: the driver prepends
`--compiler <absolute-executable>` and forwards the remaining arguments, cwd,
stdio and exit status. The tool can operate with Meo and stdlib alone.
Meow prepares its existing owned project context before forwarding; framework
and SDK projection rules remain with Meow.

## Add and restore dependencies

```text
meo package add helpers --git https://github.com/your-org/helpers --tag v1.0.0
meo package add helpers --git https://github.com/your-org/collection --rev <full-commit> --subdir packages/helpers
meo package add utility --path ../utility
meo package get --locked --offline
meo run
```

Use a real repository containing a `kind = "package"` manifest. These example
GitHub addresses are placeholders. Omit `--subdir` when its manifest is at the
repository root. Tags and full commit IDs are supported; floating branch
selection and version-range solving are not part of this increment.

The equivalent Meow commands use `meow package` with exactly the same arguments.
There is one command parser and one source-lock/cache implementation.
`meo create package` creates source scaffolding; `create lib` continues to
create a native shared-library project.

An added Git dependency stays declarative:

```toml
[dependencies]
helpers = { git = "https://github.com/your-org/collection", tag = "v1.0.0", subdir = "packages/helpers" }
```

`add` normalizes TOML formatting while preserving unrelated values; review the
manifest diff before committing it. Duplicate names are rejected. Edit an
existing declaration and run `get` to change its URL, tag or path.
`upgrade helpers` deliberately re-resolves that one Git request. Ordinary
`get` reuses its locked commit, even if an upstream tag moves.
`--locked` rejects source-selection changes; `--offline` forbids acquisition
from the network. No build, run, check, LSP or DAP command fetches implicitly.

Git uses the user's normal configuration, credential helpers and SSH agent.
The capture transport is noninteractive: configure authentication through Git
before acquisition. Terminal prompts are disabled and a failing provider exits
clearly. Credential URLs, repository-local environment overrides, install
hooks, checkout filters, automatic submodule recursion and LFS hydration are not
supported. Captured Git failure output is not echoed because helpers can expose
credentials; the exit status and acquisition failure are reported.

## Source locks and generated inputs

Commit the project manifest and `meo.sources.lock`, plus the existing
`meo.lock` graph record for ordinary Meo projects. The shared tool alone writes
source selections, resolved commits, repository-relative package locations and
canonical per-file SHA-256 inventories. The Meo driver produces the derived
compiler graph record and checks its source-selection fingerprint.
Meow's existing `meow.lock` remains an SDK content lock.

Ignore `.meo/` in existing projects; new scaffolds include it. Prepared sources
live in `.meo/packages/<snapshot-id>/`, copied from immutable shared cache
entries. Repo-local sibling dependencies retain their relative paths.
Additional Git dependencies use the same source lock. Exported files are exact
committed blobs, without checkout line-ending conversion.

The driver consumes this read-only format on every host through its existing
package graph. It verifies recorded files, rejects unlisted compiled sources
and prevents local dependencies and redirected roots escaping a locked
repository. Builds, LSP overlays, cached queries and source debugging share
these inputs. VS Code watches source-lock changes, and Meow refreshes its
owned backend projection. A changed snapshot must be restored, not silently
reaccepted. Use a local path dependency for editable package development.

A journal protects manifest/source-lock/derived-lock updates. Acquisition takes
project, cache and build leases; failure restores previous metadata and leaves
the previous executable untouched. An interrupted journal blocks compilation
and is recovered by the next `package get`. A conflicting user edit is
preserved and requires explicit repair instead of being overwritten.

## Verify, vendor and clean

```text
meo package verify
meo package vendor
meo package gc
meo package get --locked --offline --json
```

All operations accept `--json`: successful stdout is a schema/protocol 1 object
with project and selected-source identities; errors use stderr and nonzero
status. `verify` checks the materialized file set and current declarations.
`vendor` creates independent copies under `vendor/packages/<snapshot-id>/`.
`get --offline` can restore from those copies without a populated shared cache.

The shared source cache defaults to `%LOCALAPPDATA%/Meo/packages` on Windows
and `$XDG_CACHE_HOME/meo/packages` (or `~/.cache/meo/packages`) on POSIX.
`MEO_PACKAGE_CACHE` overrides it. Project references protect selected versions.
GC removes only verified, unreferenced entries with the tool's receipt and
exact owned layout. Unknown entries remain untouched. Stale or malformed
project references stop GC conservatively; inspect those references explicitly
before removing one. Compiler bootstrap active/rollback retention is separate.

GC does not delete project materializations: older source paths can still be
used by existing debug sessions and preserved artifacts. Close those sessions
before explicitly removing a project's generated `.meo/` tree.

Graceful cancellation reaps the transport and removes its scratch tree. Windows
also contains the forwarded tool in a process job, so terminating Meo stops its
descendants. Forced termination can leave private `.stage-*` scratch directories;
GC preserves these unrecognized entries. Inspect and remove an abandoned tree
explicitly after closing related processes. A subsequent `package get` recovers
the journal and prior project records, and refuses conflicting user edits.

## Limits and verification

The initial Git provider supports source packages and repo-local package
closures, with no native provider table or redirected source/native roots.
Native/C ABI packaging, registries, publication, semantic version solving,
submodules, LFS and executable tree entries remain separate work.
Source installation is not a sandbox for code that a developer later builds
or runs. Digests establish content consistency, not publisher identity.

Limits are 64 source requests, 512 visited package directories, dependency
depth 32, 4,096 files per repository, 16 MiB per blob, 64 MiB per exported
repository and a 16 MiB source lock. Driver verification additionally bounds
the aggregate recorded inputs. Combined recovery backups must fit a 16 MiB
journal; oversized backups are rejected before any transaction writes. Processes have a two-minute timeout; a
five-minute operation budget is checked between steps. Export limits do not
constitute a network-transfer disk quota.

```text
python tools/packages/tests/run.py --id shared-packages --compiler dist/meo.exe
python tools/packages/tests/run.py --id shared-package-debug --compiler dist/meo.exe
python tools/packages/tests/run.py --id shared-package-meow --compiler dist/meo.exe
python tools/packages/tests/run.py --id shared-package-memory --compiler dist/meo.exe
python tools/packages/tests/run.py --id shared-package-journal-limit --compiler dist/meo.exe
```

The [GitHub plan](../../meow/plans/github-packages-research.md) owns delivery
scope. The [shared test guide](../../tests/README.md) owns platform sequencing
and the prohibition on unrelated stress/live TCP suites.

Development qualification passed package builds, both front ends, dependency
LSP/DAP, cancellation and allocation checks on Windows x64, WSL Linux x64 and
experimental macOS arm64. Installed VS Code passed on Windows/Linux. The exact
Windows-selected sources and locks also built and ran offline on Linux/macOS.
All three selected compiler caches retain active and rollback only. See the
[qualification record](../../meow/plans/github-packages-research.md#development-qualification--2026-12-31)
for live GitHub evidence, unsupported prerequisites and release limits.
