# Meo CLI implementation and compiler bootstrap

> **Status:** proposed · **Authority:** implementation contract · **Owner:** CLI toolchain and compiler integration maintainers

Recorded: **2026-12-31**. This contract extends
[Phase 44](phase-44.md) and its [toolchain plan](phase-44-toolchain.md).
The user-approved direction is a CLI toolchain written in Meo, with the compiler
and language runtime kept in C. This is not a compiler self-hosting project or
an alternative backend: Meo continues to emit C through the approved Clang/LLD path.

## Implementation boundary

The proposed `toolchain/` Meo project owns command registration/parsing, help,
completion, templates, project/package/build planning, profiles, settings,
provider protocols, artifacts and application sessions. User commands and
first-party providers should also be authored as ordinary Meo host tools.
LSP/DAP orchestration can migrate to Meo behind their current contracts, preserving
compiler-owned semantic facts and source maps. Editor integration remains VS Code
JavaScript; existing SDK tools may retain their native implementation languages.

`compiler/` and `runtime/` remain readable C sources and runtime fragments.
`stdlib/` retains its existing Meo/native package model. A small C bridge under
`driver/` exposes the approved compiler integration and genuinely necessary host
operations. Preserve the public compiler API/ABI and reviewed private bridges;
new FFI shapes require explicit review. Meo CLI code cannot access private ASTs
or reimplement semantic checks. OS handles and callbacks retain explicit owners,
lifetimes and deterministic cleanup across the bridge.

The existing C driver is a migration baseline and recovery/build aid, not the
permanent owner of a parallel CLI grammar or package planner. Move each behavior
to its Meo owner once, switch consumers and retire its old implementation after
parity gates. Do not leave two authoritative parsers/resolvers or create a second
application build/publication path during migration.

## Pin identity and ownership

Commit a versioned `toolchain/bootstrap/compiler-pin.json` once the first seed
is qualified. Record the compiler build/source identity, stdlib/runtime revision,
compiler bridge ABI/protocol requirements, host-specific artifact identities,
approved Clang/LLD requirements and qualification receipt references. Use existing
integrity tooling; no new cryptographic scheme is needed.

The pin is a build-tool provenance record, not another project dependency lock.
`toolchain/meo.toml` and `toolchain/meo.lock` remain the CLI project's ordinary
declaration/resolution record. Installed toolchain artifacts and local absolute
paths stay in host-local cache/inventory; do not commit compiler binaries or
developer paths. Acquire missing artifacts explicitly. Offline builds verify the
selected artifacts and fail clearly if they are absent or mismatched.

Separate the **bootstrap compiler** used to build the Meo CLI from the
**compiler under development**. A developer can test an explicit candidate
without rewriting the committed pin or replacing the known-good installation.
Every build receipt identifies which compiler actually built which CLI.

### Local artifact storage

The committed pin is `toolchain/bootstrap/compiler-pin.json`; actual seed
bundles are immutable, versioned local installations outside Git:

```text
Windows:   %LOCALAPPDATA%\Meo\bootstrap\windows-x64\<build-id>\
Linux/WSL: $XDG_CACHE_HOME/meo/bootstrap/linux-x64/<build-id>/
```

If `XDG_CACHE_HOME` is unset or empty, use `~/.cache` as the Linux cache root.
Host IDs above describe initial qualified hosts; additional hosts are registered
through generic host metadata rather than new platform branches in CLI policy.
WSL uses its Linux bundle, not the Windows executable. A bundle contains the
compiler and matching installed stdlib/runtime/bridge inputs with their receipts;
record external Clang/LLD requirements explicitly when not bundled.

Resolve cache location through host adapters and verify contents against the pin
before use. Stage and verify a new bundle before atomic installation; never mutate
an existing build-ID directory. Retain the previous known-good bundle and matching
CLI source identity for recovery. Normal clean must not remove bootstrap bundles,
and automatic cache cleanup must preserve active and rollback pins. Acquisition
is explicit; a missing offline seed reports an error instead of downloading one.
No initial seed bundle has been selected or installed by this planning update.

### Bounded retention and temporary-file cleanup

Keep exactly the active seed and at most one previous known-good rollback seed
per host in the managed bootstrap cache. Retain at most one transient candidate
staging bundle during serialized qualification. On promotion, the old active seed
becomes rollback and the superseded rollback bundle is removed. Successful
repeated updates must not accumulate compiler installations.

Never use the system temp directory as persistent compiler storage. Scratch
build/link outputs and candidate staging are invocation-owned and removed on
success, rejection, allocation failure and cancellation. After a crash, the next
bootstrap operation recovers its transaction and removes abandoned owned staging
before creating another candidate. Keep compact failure receipts separately;
diagnostic retention is not permission to retain compiler binaries.

Cleanup operates only on verified, manifest-owned paths beneath the resolved
bootstrap cache/staging root, checking canonical containment and rejecting links
or junction escapes. Do not scan or recursively clean unrelated temp files.
Never delete an active/in-use seed. If an in-use superseded bundle cannot be
reclaimed, wait or fail the next promotion with an actionable diagnostic instead
of silently growing the cache. Preserve the active and rollback pair through
interrupted promotion using the transaction receipt and existing package guard.

Acceptance must perform repeated promotions beyond two versions, failed
qualification, cancellation and crash recovery: stable storage contains no more
than two seed bundles per host, no abandoned scratch/staging remains after
recovery, and active/rollback builds still work. Test locked/in-use files and
path-escape rejection without touching unrelated files.

## Updating the pin when the language changes

Yes: an integrated language/compiler/runtime update must include bootstrap
compatibility qualification and a pin update to the corresponding qualified
compiler build. Updating the pin is a required part of that change's integration
workflow, not an optional later housekeeping task. No silent tracking of a branch,
`latest` compiler or untested local build is allowed.

Use this promotion sequence, serialized on Windows and then Linux/WSL:

1. Retain the previous compiler pin, artifacts and matching CLI source/dependency
   identities. Verify the known-good baseline can still be rebuilt offline.
2. Build the candidate C compiler/runtime directly with the approved C build
   tools. This path must work without the new Meo-written CLI or app providers.
3. Use that explicitly selected candidate to build the current Meo CLI from
   source. Run compiler/API/stdlib compatibility, CLI/provider and boundary
   integration tests, including real create/build/run/test/debug and installed
   LSP/DAP/editor workflows appropriate to the change.
4. Verify clean rebuilds and component identities. If the CLI starts using newly
   added syntax/APIs, first qualify the compiler that supports them; never expect
   the old seed to compile source requiring the new feature. Preserve its matching
   older CLI source for recovery.
5. Promote the candidate's exact pin and receipts together with the language
   change through reviewed atomic repository updates. Retain the previous seed
   for rollback. Pin advancement alone does not authorize release/publication.
6. Reclaim the superseded rollback and all owned candidate/scratch output under
   the bounded retention contract. Fail qualification if cleanup evidence is
   missing; do not hide leftover compiler installations.

An unqualified or failed candidate does not become the bootstrap compiler.
Development may continue against it explicitly, but the integrated change remains
blocked until qualification succeeds or an explicit compatibility/design decision
is recorded. Compiler-affecting fixes/revisions are covered even if syntax does
not change. Documentation-only and CLI-only changes need not advance the pin.

Build the candidate compiler independently of the CLI to avoid a bootstrap cycle.
Bootstrap scripts may coordinate explicit C compilation and invoke the selected
compiler for the CLI project; they must not grow another command grammar,
dependency resolver or target application build system. A pin refresh cannot
depend on successfully running a broken candidate CLI.

## Migration sequence and acceptance

1. Inventory Meo filesystem, process, JSON/TOML, strings, collections and C-interop
   needs. Missing facilities become separately scoped stdlib/compiler work with
   existing ownership and API review; do not bypass cleanup or introduce hidden
   copies to make the CLI easier to write.
2. Qualify the initial compiler pin and independent C compiler build. Create the
   Meo CLI project with a real project manifest and explicit bridge dependencies.
3. Migrate command descriptors/parser/help and template workflows first, then
   the shared package/build transaction, settings/profiles/providers and sessions.
   Existing behavior, locks, diagnostics and failed-output preservation remain
   acceptance requirements at each switch.
4. Migrate LSP/DAP orchestration only with installed-client parity; keep their
   C implementations authoritative until the replacement is qualified and switched.
   Preserve existing source-map placement and compiler-owned language decisions.
5. Package one user-facing `meo` command with compatible C compiler/runtime and
   optional components. Internal binaries are implementation details, not another
   user-facing language or framework toolchain.

Required negative controls include missing/wrong-host/stale pin artifacts,
compiler/stdlib/bridge mismatch, a candidate unable to compile the CLI, failed
tests, interrupted promotion and rollback. None may overwrite the known-good
pin/installation or run a stale application after failed compilation. Test two
successive pin promotions and rollback with recorded source/artifact identities.
Compiler build/tests must work without the Meo CLI; CLI development must work
against the pinned compiler without rebuilding compiler sources.

The C command-folder extraction already performed is preparatory work, not proof
that the CLI has been rewritten. This document changes the plan and qualification
requirements; it does not supply an initial pin or claim migration completion.
