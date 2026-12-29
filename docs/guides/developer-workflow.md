# First hour with Meo

> **Status:** current · **Authority:** developer workflows · **Owner:** language implementation

## Install and run

Follow the [installation guide](installation.md). Keep the extracted tree together.
From an empty working directory run these commands one at a time.

```text
meo --version
meo doctor
meo --help
meo help build
meo create cli hello
cd hello
meo check
meo run -- Ada
```

Expect `Hello, Ada!`. Edit the greeting in `src/hello/main.meo`, save and run again.
The first `--` separates program arguments, so `meo run -- --help` passes a
literal argument. Compare `meo run --help`. Help and version succeed with 0.
An unknown help topic returns 2. Doctor returns 1 when a required probe fails.
The development version and stdlib revision identify the development series.
Keep the distribution manifest for exact artifact identities.

Doctor checks files and tool discovery. An optional debugger, binding author
tool or Git may be missing on a working application installation. Restore the
matching distribution for missing required files. On macOS check the active
developer tools and SDK. A green result still needs a real build and run.
For mismatched packages follow the distribution verification procedure in the
installation guide. Never bypass a protection alert to make a build pass.

## Write a library and try the consumer

```text
cd ..
meo create lib arithmetic
cd arithmetic/example
meo test
meo run
```

Expect one passing test and then 42. Tests require an application package. Read the parent library's public
`doubleValue`, the example's test module and the example's relative path in
`meo.toml`. Change the test's expected result, check that the failure names
the test, then restore it. Keep source, tests, manifests and reviewed locks
under version control. To clean, stop builds and debug sessions, confirm each
project root and inspect its own generated `build/` directory. Remove only that
directory after verifying its resolved location, contents and absence of links
or junctions. Keep dependencies, user files, locks and other projects intact.
Rebuild from source. There is no recursive workspace clean command.

## Ownership recipes

- Keep plain data in `v_` values. The arithmetic example passes and returns
  integers by value. Checked multiplication can fail on overflow.
- Create an `s_` owner in the smallest scope that covers each use. Pass a
  `w_` observation to code that does not own it. Handle expiry with the
  language's checked nullable access. See the
  [generic consumer](../../examples/97_generic_catalog/app/src/app/main.meo)
  for a map, a caller-owned book and expiry after scope exit.
- Use an `e_` embedded child when the enclosing object owns the lifetime.
  Keep independent objects under separate owners. Never cache a borrowed
  address or rely on a weak reference to extend a lifetime.
- For native integrations document who releases each handle, failed
  initialization and cancellation. Exercise success and rejection with
  tracked allocations and check external resource counters separately.
  Follow the [language rules](../language/specification.md).

## Editor

Install the matching VSIX into a clean profile and open a trusted project
folder. Choose the executable through `meo.compilerPath` if discovery fails.
Introduce a type error, check the Problems panel, undo the edit and request
completion. Open the example folder, run the library test in Testing, set a breakpoint at the call and run **Meo: Debug Current Project**.
Check the adapter with `meo debug --adapter-path` if launch fails. See
[extension instructions](../../editors/vscode/README.md) for host requirements.

## Package author workflow

The repository tools below use Python 3 and an installed Meo. Substitute
absolute paths. From a library root produce a Markdown page for one module.

```text
python /repo/scripts/package_api.py --compiler /install/meo src/arithmetic/main.meo
```

The tool opens a checked LSP document, reads document symbols and hover,
and preserves declaration spelling including constraints and role prefixes.
Uninstantiated generics may be absent from the symbol list. For simple
generic declarations the tool also reads the checked declaration line.
Start a public declaration on its own line with the name on that line.
Use adjacent `///` lines with `Example:`, `Throws:` and `See: doubleValue`.
References must resolve on the page. Examples and exception notes are author
statements. Test examples in the consumer and verify error paths in tests.
Review Markdown before publishing. This is a source checkout tool.

## Reviewed package catalogue and offline builds

The [catalogue](../../scripts/catalogue.json) pins two source-only teaching
libraries maintained by the Meo project. `mathlib` doubles an integer.
`catalog` demonstrates constrained generic values and weak observation.
The shared Git commit is the version. Both target stdlib revision 64 and have
no native dependencies. Use a complete trusted local Git checkout containing
that commit. No registry account is required. From the repository root run

```text
python scripts/package_snapshot.py seed mathlib --repo . --cache /cache
python scripts/package_snapshot.py seed catalog --repo . --cache /cache
python scripts/package_snapshot.py vendor mathlib --cache /cache --out /work/hello/vendor/mathlib
python scripts/package_snapshot.py verify mathlib /work/hello/vendor/mathlib
```

Copy the cache with its version directories to an offline machine. Keep
the reviewed catalogue independently trusted. Seeding checks Git tree
identity and regular blobs. Verification checks the exact layout and SHA-256
of every file. Preserve raw bytes across checkout and transfer. Vendor to a
new directory only. To evict an entry remove only its verified
`<cache>/<version>/<name>` when idle. Recover a damaged entry by seeding
a fresh cache. A vendored copy is independent of cache eviction.

In the app add this table, or add the entry to the existing table once.

```toml
[dependencies]
mathlib = { path = "vendor/mathlib" }
```

Replace `src/hello/main.meo` with this consumer.

```meo
module hello;
import std.console { print };
import mathlib { doubleValue };

void main() { print(doubleValue(21)); }
```

Run `meo update`, review and commit `meo.lock`.
On a clean copy verify each vendored directory again, then run
`meo build --locked --offline` and `meo run`. Expect 42. The lock checks the
graph. Content verification is a separate required step because path contents
can change without a graph edit. Reproduction here covers the graph, source
and behavior. Toolchain paths and debug metadata may affect binary bytes.

For updates review the upstream diff, package names, licenses, native code,
compatibility and tests before replacing a pin and all corresponding digests.
Build consumers on every supported target. Keep previous pins available for
rollback. Never automatically follow a branch or replace a conflicting pin.

## Dependency command design

These are proposed interfaces. The current resolver accepts relative paths
and rejects direct Git dependencies. Use the snapshot workflow above for Git.

- `meo add NAME --path RELATIVE` validates the library name and root.
  `meo add NAME --git URL --rev COMMIT` would require a full pin, reviewed
  subdirectory and verified materialization before passing a relative path
  to the same resolver. Offline misses fail with the missing pin.
- `meo remove NAME` would remove only a direct edge. Keep shared transitive
  dependencies and cached sources. Reject unknown edges.
- Both edits must stage the manifest and lock under the project guard, reuse
  graph validation and preserve comments, unrelated pins and existing outputs.
  Report both dependency chains and source locations on a cycle, duplicate
  module or conflicting revision. Restore both files on failure.
- `meo tree` would read the verified lock in stable edge order, show origin,
  relative path, pin and repeated nodes, and report stale locks without editing.
  Today inspect `meo.lock` and the catalogue together.

## Measuring changes

Seed both packages first. Run `python -B tests/harness/phase25_tests.py
--compiler /install/meo --cache /cache`. Timings are single observations in
milliseconds. Cold documentation includes LSP startup, analysis, requests
and shutdown. DAP measures initialization before launch. No incremental cache
is enabled. Before enabling one, compare clean and reused results across
source, transitive dependency, graph, compiler, stdlib, toolchain, target,
profile and option changes. Include failed and interrupted builds. Never
reuse failed output or skip dependency validation.
