# GitHub package installation research

> **Status:** implemented; development workflows qualified · **Authority:** package-management plan · **Owner:** shared tool maintainers and Meo/Meow integration owners

This plan follows the [approved outlook](outlook.md) and the subsequent approved
Dart/Pub and Flutter-style division: one shared package-management tool serves
both Meo and Meow, outside the compiler core. This supersedes the earlier
Meow-only acquisition proposal. The shared Meo-written implementation now lives
under [tools/packages](../../tools/packages/README.md); the driver consumes its
prepared inputs without network access. Language rules remain unchanged.

## What works today

Meo now distinguishes reusable source packages from native shared libraries.
Create a source package inside a CLI project:

```text
meo create cli app
cd app
meo create package helpers
```

Add this to the parent's `meo.toml` yourself:

```toml
[dependencies]
helpers = { path = "helpers" }
```

The package command creates a separate package with its own manifest and sources.
It does not modify the parent manifest. The manifest uses `kind = "package"`;
this source package has no standalone DLL or other native artifact.
`meo create lib` remains the native shared-library command (DLL on Windows),
using `kind = "library"`. Existing library dependencies remain compatible.
For a group such as `packages/helpers`, enter `packages` before creating
`helpers`; the create argument is a module name, not a destination path.
An internal source module is a different concept and needs no separate package
manifest. These explicit Meo commands do not change the planned
Meo/Meow product separation.

Windows and Linux verification created this actual project, checked that the
parent manifest remained unchanged, added the dependency, imported the generated
package's `doubleValue`, and built and ran the application with output `42`.
The [command regression](../../tests/tooling/cli/driver_commands_tests.py) also
checks package analysis, example tests, debug consumers, artifact rejection and
continued native-library output. Targeted experimental macOS checks passed too.
Dependency DAP sessions and installed Windows/Linux VS Code LSP checks consume
packages created by the new command. Compiler pins and bounded active/rollback
caches were refreshed for all three qualified hosts.

Current implementation:

- `meo package` and `meow package` delegate to the same standalone Meo
  executable. Add/get/upgrade, local-path addition, verify/vendor/gc and schema-1
  JSON output are implemented there.
- `meo.sources.lock` is its source-selection authority. The driver retains
  ownership of the derived `meo.lock` compiler graph and materialized source
  validation. Existing local graph locks remain compatible.
- Git requests stay in the manifest. The tool resolves full commits or tags,
  exports committed blobs, verifies immutable project copies and preserves
  repo-local sibling dependencies.
- Source acquisition uses installed Git and trusted user authentication.
  Source packages are supported; native recipes, registries, publication,
  automatic submodules, LFS and executable tree entries remain outside scope.
- The [older snapshot tool](../../scripts/package_snapshot.py) remains an
  independent offline author workflow for its reviewed catalogue.

## Lessons from existing tools

| Source | Relevant behavior | Shared-tool implication |
| --- | --- | --- |
| [Dart dependencies](https://dart.dev/tools/pub/dependencies) | Git sources support a repository URL, a ref and a package path inside the repository; Pub uses Git and existing authentication. | Explicit repository and subdirectory fit Meo packages without making GitHub special. |
| [Cargo dependencies](https://doc.rust-lang.org/cargo/reference/specifying-dependencies.html) | Git selections are locked to commits; Cargo can locate packages within repositories and supports submodules. | Lock commits, but require explicit package selection and defer recursive submodules. |
| [Cargo fetch](https://doc.rust-lang.org/cargo/commands/cargo-fetch.html) | Fetch prepares dependencies; locked and offline controls have different meanings, and frozen combines them. | Separate acquisition from build and expose both lock preservation and network prohibition. |
| [GitHub archives](https://docs.github.com/en/repositories/working-with-files/using-files/downloading-source-code-archives) | Branches and tags can move; even a commit archive's compression bytes can change while file contents remain stable. | Prefer Git objects and canonical file manifests over assuming archive-byte stability. |
| [Git credentials](https://git-scm.com/docs/gitcredentials) | Git has established credential helpers. | Reuse trusted user authentication instead of creating a token store. |
| [Git LFS](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-git-large-file-storage) | Repository files may be pointers to separately stored content. | Detect unsupported required LFS inputs and report them instead of treating pointers as source. |

## Approved ownership and tool boundary

One shared package tool owns dependency add/get/upgrade commands, source
selection, Git acquisition, authentication interaction, source locks, immutable
source storage, verification, vendoring and cache cleanup. Meo and Meow delegate
to this same implementation. Neither front end owns a second resolver, cache
format, lock writer or set of acquisition rules.

[Dart's Pub command documentation](https://dart.dev/tools/pub/cmd) exposes the
same package manager through `dart pub` and `flutter pub`, with the latter used
for Flutter projects. Follow that division while adapting to Meo's manifests
and existing build contracts; do not copy Flutter-specific framework behavior.

| Component | Responsibility |
| --- | --- |
| Shared package tool | Dependency selection, acquisition, source-lock transactions, verification, cache and vendor lifecycle. |
| Meo command driver | Expose package commands and invoke the shared tool for ordinary Meo projects; pass prepared local inputs to the existing compiler pipeline. |
| Meow | Delegate package commands to that tool; supply Meow manifest/project context and framework/SDK requirements through its supported interface. |
| Meo compiler and shared build/analysis services | Validate materialized package identities and visibility, detect compiler-graph errors, analyze language rules, compile and publish artifacts, and provide LSP/DAP source facts. |

Source ownership is `tools/packages/`, alongside `compiler/`, `driver/` and
`meow/`. Its sources, tests and documentation are independent of Meow.
The tool builds and runs with Meo and stdlib alone. Bootstrap consumers share
`scripts/bootstrap_seed.py` and `scripts/compiler_fingerprint.py`, the existing
qualified pin metadata and the bounded compiler-cache lifecycle; the package
tool neither downloads nor caches an additional compiler.
Meow remains independently organized under `meow/`.

Use one versioned subprocess contract with structured argv, explicit project
root, manifest kind, working directory, lock/offline policy, cancellation and
preserved exit status. Human and machine-readable output must identify the first
failure. The front ends locate the installed tool and report a missing or
incompatible tool clearly. Loading it must not introduce a compiler-core
dependency on the tool or on Meow.

Manifest adapters belong to the shared tool: ordinary `meo.toml` and Meow's
`meow.toml` project context feed the same dependency operations. Meow supplies
framework context, not a private manifest resolver. Reuse the existing Meo
manifest/package planning contract for compiler graph facts; expose reviewed
generic planning interfaces where needed instead of copying its validation.
Dependency source selection belongs to the tool; compiler graph validity remains
with the existing Meo services. Do not change ownership, ABI, version-resolution
or visibility rules as an acquisition side effect.

Host adapters supply process, filesystem, locking and transport mechanisms.
Use installed Git initially, through structured argv rather than shell
interpolation. Package-management policy stays outside compiler analysis,
the C writer and runtime.

Use a generic Git provider first, with convenient GitHub documentation. Keep
registry support and other providers behind the same acquisition boundary.
GitHub repository installation does not make arbitrary C repositories into Meo
packages: Nuklear and similar libraries still need explicit native bindings,
target build recipes, ABI checks and license handling.

## Source and lock contract

1. An added dependency identifies a repository, package subdirectory and exact
   commit or tag. Resolve a tag once and lock the full commit object ID. Do not
   silently follow moved tags or a repository's default branch on later builds.
2. Record repository identity, selected package, commit, snapshot format,
   required compatibility information and a canonical file inventory with
   per-file SHA-256 digests. A hash proves consistency, not publisher identity.
3. The tool writes one versioned `meo.sources.lock` for both front ends.
   Existing local-only `meo.lock` records remain valid for local projects.
   Git graphs additionally record the source-selection fingerprint in the
   driver-generated graph lock. Meow projects project the same source records
   into their owned backend; `meow.lock` retains its separate SDK-content role.
   These records do not implement competing dependency resolvers.
4. Preserve repository-relative sibling dependencies, such as a package using
   `../common`. Materialize the required repository closure, not merely a folder
   whose relative imports will break. Reject paths escaping the repository.
5. Let the shared Meo graph diagnose cycles, collisions and unsupported package
   combinations. Multiple versions, package aliases and new resolution rules
   require a separate design decision rather than installer workarounds.

Use [Git tree listings](https://git-scm.com/docs/git-ls-tree) and
[blob reads](https://git-scm.com/docs/git-cat-file) to export exact committed
bytes without worktree line-ending or checkout-filter transformations. Validate
every path before writing: reject traversal, absolute paths, symlinks, special
files, case collisions, reserved host names and unsupported modes. Define
portable executable-file policy before supporting tools distributed in packages.

The first increment should support reusable Meo source packages (`kind = "package"`). Do not execute
installation hooks, automatically recurse submodules or silently download LFS
content. Native package support needs its own explicit input/build contract;
compiling untrusted native code is not sandboxed by a package installer.

## Acquisition and failure behavior

Allow only reviewed HTTPS and SSH Git transports, with normal certificate and
host verification. Reject embedded credentials and unsupported remote helpers.
Reuse credential helpers and SSH agents. Never persist tokens in project
manifests, locks, diagnostics or process transcripts. Interactive acquisition
may use normal authentication; machine-readable/noninteractive requests must
fail clearly when credentials are missing.

Fetch into owned staging storage, validate commit and package facts, export and
verify the snapshot, then publish it atomically. Bound process duration, captured
output, file counts and bytes; support cancellation throughout. Use project and
cache leases. Preserve existing manifests, locks, source snapshots and artifacts
on failure, including interrupted publication. Define recovery for multi-file
manifest/lock updates rather than relying on a sequence of overwrites.

Immutable source snapshots should be shared independently of compiler bootstrap
storage. Cache cleanup follows explicit project/vendor roots and leases; remove
only recognized unreferenced entries and owned staging. Preserve unknown files.
Offer independent vendored copies for archival and offline use. Never retain
every old compiler while implementing a package cache.

## User and editor workflow

Both front ends expose the implemented shared command family:

```text
meo package add helpers --git <repository> --rev <full-commit> --subdir packages/helpers
meow package add helpers --git <repository> --rev <full-commit> --subdir packages/helpers
meo package get --locked --offline
meow package get --locked --offline
meo package upgrade helpers
meow package upgrade helpers
meo package verify --json
meo package vendor
meo package gc
```

Verification, vendoring and cache cleanup use that same shared command family.
`meo create package` remains source scaffolding; `meow create package` delegates
to it and adds Meow project configuration. `create lib` remains the native
shared-library path. Acquisition does not create another compiler or build path.

Local-path addition and remote addition should share manifest editing and graph
validation. Adding a dependency must show useful manifest/path diagnostics and
leave the old project usable if acquisition fails. Updates are explicit and
scoped, with a reviewable lock change.

Build, run, check, LSP and DAP should consume already materialized sources through
the same Meo package pipeline. They must not unexpectedly fetch, prompt for
credentials or resolve a new tag. A missing dependency should name the source
and acquisition action. Locked offline operation must reject missing or corrupt
inputs without changing the lock.

LSP and debugging must use the same immutable dependency paths and source
identities as compilation. VS Code may offer an explicit acquisition action,
but must not contain a separate resolver. Verify diagnostics, navigation,
breakpoints and dependency source mapping after acquisition, update and repair.

## Delivery and qualification

1. Implemented: shared command/protocol 1, explicit seed verification and installation,
   manifest adapters, source-lock migration, generic planning boundary and path
   closure rules.
2. Implemented: local Git fixture acquisition and transactional materialization in
   the shared tool, with no network requirement for the normal regression suite.
3. Implemented: explicit Git transport, authentication failure handling and
   cache/vendor lifecycle. Live GitHub evidence is recorded separately from
   deterministic local fixtures.
4. Qualified development workflows: both front ends use the same fixtures,
   selected commits, lock records and cache, including Meo operating with no
   Meow installation. Project, editor and debugger results are recorded below.
   Native packages, registries, LFS and submodules remain separate increments.

Acceptance must create a real application with `meo create cli`, acquire a
source package and build/run it through the public project commands. Cover nested
source-package creation and unchanged parent manifests; transitive sibling packages;
cycles and duplicate names; moved tags; exact commit reuse; locked offline
operation; cache corruption; canceled fetch/publication; concurrent leases;
equivalent Meo/Meow manifests; front-end forwarding and first-error propagation;
missing or incompatible shared-tool installations; malformed manifests; hostile paths and filename collisions; credential failure
without secret disclosure; and preservation of previous executables.

Run Windows and Linux qualification sequentially, plus dependency LSP/DAP and
installed VS Code scenarios. Report macOS experimental results separately.
Live-network qualification is separate from deterministic local tests. The
development qualification below does not establish a published release.
The original source-package scaffolding checks alone do not qualify fetching.
The shared-tool suite now exercises acquisition, moved tags, exact locked
commits, offline/vendor restore, sibling closures, malformed inputs, source
protection, rollback and both front ends. Dedicated DAP, allocation-ledger and
installed-editor cases qualify source breakpoints, cleanup, navigation and
source-lock refresh. See the tool-owned test inventory for exact entry points.

Cache GC currently reclaims verified unreferenced shared-cache entries. Project
materializations remain available to preserved artifacts and active source debug
sessions; explicit project cleanup follows the existing close-session rules.
Stale project references conservatively stop cache reclamation. Process and
export limits are not a hard network-transfer disk quota. These limits and
remaining provider/release gates are explicit in the tool contract.

## Development qualification — 2026-12-31

| Host | Package workflow, builds and both front ends | Dependency LSP and DAP | Installed VS Code |
| --- | --- | --- | --- |
| Windows x64 | Passed, including the installed SDK/tool | Passed, including an acquired-source breakpoint | Passed, including source-lock refresh after upgrade |
| Linux x64 through WSL | Passed | Passed, including an acquired-source breakpoint | Passed with native Linux VS Code |
| macOS arm64, experimental | Targeted workflows passed | Passed, including an acquired-source breakpoint | Unsupported in this host setup: Node/VS Code are not configured |

The Windows-selected source snapshot, `meo.sources.lock` and derived `meo.lock`
were built and run unchanged offline on Linux and macOS. Both SHA-1 and SHA-256
Git repositories, annotated tags, exact commits, moved tags, local sibling
closures, cache/vendor restoration, rejection preservation and competing
operation leases are covered by deterministic fixtures. Cancellation stops
transport descendants and preserves or recovers project records; captured SSH
credential-provider errors cannot disclose their secret output. Allocation-ledger
checks finish with zero live bytes on acquisition success and rejection, with
sampled allocation-denial controls.

Live HTTPS retrieval from `octocat/Hello-World` at
`7fd1a60b01f91b314f59955a4e4d4e80d8edf11d` passed. That repository has no Meo
package: the tool rejected it after retrieval and preserved the previous
application. Positive package installation uses local Git fixtures through
trusted HTTPS URL rewrites. A published positive GitHub Meo-package fixture and
real private-account authentication are not claimed by this check.

Windows and Linux completed the lightweight tier, including deferred pin-freshness
checks after all three compiler records were refreshed. Windows passed all
installed-stdlib groups. Linux passed the applicable portable groups; its source-only
SDK lacks the contained LLVM prerequisite for native-author inspection and the
native-author profile measurements. The profile application itself built and ran.
macOS passed selected values, document, lifetime, host, tree, deadline and stream
groups. These prerequisites are separate from Git source-package support.

The common seed verifier built Meow and rebuilt it from its selected immutable
compiler cache on all three hosts. Each selected cache retains exactly the new
active compiler and one verified rollback. The shared package tool is installed
in the ordinary SDK directory, outside those compiler bundles. Windows publication
verified the previous SDK against its rollback record before replacing the
compiler and matching stdlib, then verified the installed distribution and
package workflow again.

Qualification fixed owned Windows Git-object cleanup, native lock release-status
handling and Windows forwarded-process containment. Standalone native probes now
select the proper POSIX/Darwin feature declarations. Installed-editor tests retain
explicit provider-cancellation assertions and tolerate only bounded VS Code
presentation-query cancellation; backend errors still fail immediately.

Native package recipes, registries, semantic-version solving, submodules, LFS,
executable tree entries, clean-host packaging and broader Phase 44 release/mobile
gates remain separate work. No registry, GitHub publication or Marketplace upload
was performed.
