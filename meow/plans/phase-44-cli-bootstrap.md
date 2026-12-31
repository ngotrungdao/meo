# Meow implementation and pinned Meo compiler

> **Status:** foundation implemented; qualification incomplete · **Authority:** implementation contract · **Owner:** Meow maintainers and Meo integration owners

Revised **2026-12-31** for Meow, the separate application toolkit under
`meow/`, written in Meo. This supersedes the proposal to rewrite `meo.exe`.
See [Phase 44](../../plans/phase-44.md), the [product contract](phase-44-toolchain.md)
and [folder layout](phase-44-toolchain-layout.md). Meo compiler/runtime stay in C;
C emission through Clang/LLD remains the approved backend.

## Implementation boundary

`meow/` owns its command registry/parser/help, application templates, profiles,
settings, component/provider selection, SDK packaging and device/app sessions.
Its executable is `meow` (`meow.exe` on Windows), with its own version and lifecycle.
First-party command/provider tools should be ordinary Meo host projects.

`compiler/`, `runtime/`, `stdlib/` and the existing `driver/` retain their Meo
owners. `meo.exe` continues to own language commands, source package resolution,
locking, compilation, verification and publication. Meow initially calls supported
Meo subprocess interfaces with exact argv, explicit compiler selection and preserved
cwd/stdio/exit status/cancellation. It does not reimplement those operations.
Missing interface capabilities require separately scoped integration work; no
private AST access, new FFI shapes or compiler/manifest changes are implied.
The initial foundation used bounded UTF-8, noninteractive capture. The current
integration adds binary inherited stdio, original-source debugging and editor routing.
The [development guide](../README.md) owns these implemented limits.

Meo's LSP, DAP, source-map and editor contracts remain authoritative. Meow may
prepare a toolkit/device launch and offer editor actions, but does not replace
them. Existing C driver commands are not retired or migrated into Meow.
Meo must build/test without Meow; Meow builds against its qualified pinned compiler
without needing compiler-source edits. Preserve Meo ownership and cleanup rules
in every Meow process/provider/native interaction.

## Pin identity and ownership

Commit a versioned `meow/bootstrap/compiler-pin.json` once the first seed
is qualified. Record the compiler build/source identity, stdlib/runtime revision,
supported Meo command/artifact/protocol requirements, host-specific identities,
approved Clang/LLD requirements and qualification receipt references. Meow does
not add a compiler bridge merely to bootstrap. Use existing
integrity tooling; no new cryptographic scheme is needed.

The pin is a build-tool provenance record, not another project dependency lock.
`meow/meo.toml` and `meow/meo.lock` remain the Meow project's ordinary
declaration/resolution record. Installed toolchain artifacts and local absolute
paths stay in host-local cache/inventory; do not commit compiler binaries or
developer paths. Acquire missing artifacts explicitly. Offline builds verify the
selected artifacts and fail clearly if they are absent or mismatched.

Separate the **bootstrap compiler** used to build the Meow from the
**compiler under development**. A developer can test an explicit candidate
without rewriting the committed pin or replacing the known-good installation.
Every build receipt identifies which compiler actually built which CLI.

### Local artifact storage

The committed pin is `meow/bootstrap/compiler-pin.json`; actual seed
bundles are immutable, versioned local installations outside Git:

```text
Windows:   %LOCALAPPDATA%\Meow\bootstrap\windows-x64\<build-id>\
Linux/WSL: $XDG_CACHE_HOME/meow/bootstrap/linux-x64/<build-id>/
```

If `XDG_CACHE_HOME` is unset or empty, use `~/.cache` as the Linux cache root.
Host IDs above describe initial qualified hosts; additional hosts are registered
through generic host metadata rather than new platform branches in CLI policy.
WSL uses its Linux bundle, not the Windows executable. A bundle contains the
compiler and matching installed stdlib/runtime inputs and any required native tools with their receipts;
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
interrupted promotion using a transaction receipt and dedicated bootstrap-cache
lock. Preserve Meo's existing package guard for compiler/build operations; avoid
conflicting lock acquisition when delegating to Meo.

Acceptance must perform repeated promotions beyond two versions, failed
qualification, cancellation and crash recovery: stable storage contains no more
than two seed bundles per host, no abandoned scratch/staging remains after
recovery, and active/rollback builds still work. Test locked/in-use files and
path-escape rejection without touching unrelated files.

## Updating the pin when the language changes

Each integrated Meo language/compiler/runtime update must trigger Meow
compatibility qualification and a tracked bootstrap-pin refresh. Meow promotes
the corresponding exact candidate only after its gates pass. This is required
integration work, not optional housekeeping or silent tracking of a branch,
`latest` binary or untested local build.

The products have independent development/release cycles. A Meo change does not
have to rewrite Meow's pin before Meo can integrate. A failed Meow qualification
preserves the previous pin and records visible drift/incompatibility; Meow's
next applicable release is blocked until resolved or an explicit compatibility
decision is recorded. Candidate testing is explicit and never changes the known-good
installation implicitly. Documentation-only and Meow-only edits need no new seed.

Use this promotion sequence, serialized on Windows and then Linux/WSL:

1. Retain the previous compiler pin, artifacts and matching CLI source/dependency
   identities. Verify the known-good baseline can still be rebuilt offline.
2. Build the candidate C compiler/runtime directly with the approved C build
   tools. This path must work without the Meow toolkit or app providers.
3. Use that explicitly selected candidate to build the current Meow from
   source. Run compiler/API/stdlib compatibility, CLI/provider and boundary
   integration tests, including real create/build/run/test/debug and installed
   LSP/DAP/editor workflows appropriate to the change.
4. Verify clean rebuilds and component identities. If the CLI starts using newly
   added syntax/APIs, first qualify the compiler that supports them; never expect
   the old seed to compile source requiring the new feature. Preserve its matching
   older CLI source for recovery.
5. Promote the candidate's exact pin and receipts through a reviewed Meow
   update tied to the tested Meo source/artifact identity. Retain the previous seed
   for rollback. Pin advancement alone does not authorize release/publication.
6. Reclaim the superseded rollback and all owned candidate/scratch output under
   the bounded retention contract. Fail qualification if cleanup evidence is
   missing; do not hide leftover compiler installations.

An unqualified or failed candidate cannot become Meow's bootstrap compiler.
Track required refreshes for compiler fixes, runtime and relevant stdlib/build-tool
changes even without syntax changes. CI must check the declared input/change scope
and required receipts; prose alone does not enforce pin freshness. Qualification
never authorizes publishing either product.

Build the candidate compiler independently of the CLI to avoid a bootstrap cycle.
Bootstrap scripts may coordinate explicit C compilation and invoke the selected
compiler for the CLI project; they must not grow another command grammar,
dependency resolver or target application build system. A pin refresh cannot
depend on successfully running a broken candidate CLI.

## Implementation sequence and acceptance

1. Prove Meo's process/filesystem/JSON/TOML/collection/interop facilities with a
   small Meow vertical slice. Missing language/stdlib features become separately
   scoped Meo work, not implicit compiler modifications in this toolkit phase.
2. Qualify the initial compiler pin and independent C compiler build. Create
   `meow/meo.toml`, ordinary source modules and explicit source dependencies.
   In the later package migration, resolve non-stdlib dependencies from the
   Meow package ecosystem; never assume bootstrap extras are bundled with Meo.
3. Implement Meow descriptors/parser/help/templates, then delegation to Meo's
   existing transaction, followed by profiles/providers/settings and sessions.
   Keep Meo's grammar/resolver/LSP/DAP in place; do not copy or migrate them.
4. Qualify exact subprocess/diagnostic/artifact contracts and installed editor
   integration. Distinguish the compiler that builds Meow from the project compiler
   Meow invokes; either must match its own runtime/stdlib/native requirements.
5. Deliver independent Meow and Meo executables/versions. Removing Meow must leave
   Meo working. No Meow provider is needed to build or recover the C compiler.

Required negative controls cover missing/wrong-host/corrupt seed inputs,
compiler/stdlib/interface mismatch, inability to build Meow, failed tests,
interrupted promotion, disk-full/access-denied cleanup and rollback. Test repeated
promotions beyond two versions, then rollback, with compact source/artifact receipts.
Do not overwrite known-good bundles or execute stale applications after failure.

Before implementation freeze, settle initial seed provenance/trust, the public
Meo subprocess/artifact contract, bounded switching for multiple checkout pins,
interprocess leases, compiler-input identity without pin/hash self-reference,
resumable Git-pin versus local-cache transactions, and CI refresh triggers. The
retention contract remains binding; multiple checkouts cannot silently add extra
permanent seeds. An incompatible/in-use switch blocks or reports the required
explicit transition. No false cross-filesystem atomicity or missing capability
proof may be hidden behind a successful metadata update.

## Implemented development foundation

The [Meow project](../README.md) now implements seed verification, cache
locking, owned staging, journal recovery and active/rollback retention in Meo.
`meow/bootstrap/compiler-pin.json` records exact development compiler/stdlib
inputs per qualified test host. The Python stage-zero coordinator verifies those
bytes before building and then proves a rebuild through the cached compiler.
Candidate metadata recording never promotes or deletes a compiler.

The quick tier checks compiler-input freshness, requiring an explicit qualified
pin refresh after declared Meo inputs change. External Clang/LLD executables and
Windows LLVM DLLs are separately verified rather than copied per seed. Windows
uses an explicit absolute `MEO_TOOLCHAIN_ROOT`; Linux uses `MEO_CLANG`. This is
not full SDK/sysroot provenance or authenticated release delivery.

The focused project and memory regressions cover real Meo and Meow projects,
tampering, three candidate promotions, rollback, orphan-stage recovery, unknown
cache files, native lock release and zero managed live bytes. Focused session
cancellation and source-map/editor integration are covered below. Full disk-full
and process-kill/recovery campaigns, clean-host and release qualification remain
outstanding. Existing C command extraction remains separate Meo work.

## Session integration implementation

Normal invocations hold a shared compiler-cache lease; bootstrap mutation holds
an exclusive lease. Builds may run beside an LSP session, while updates reject
an in-use compiler. Native inherited/configured process transport forwards exact
binary stdio and owns child cleanup; Meo LSP/DAP remain protocol owners.
Original-source and native-directory projection plus explicit debug cwd avoid
source copying. The installed VS Code Meow acceptance covers LSP and an original
source breakpoint/watch/continue/termination. This closes the earlier source-map
and editor implementation gap, without closing clean-host or release gates.

The same Meo-written bundle verifier now validates listed bytes and complete
stdlib/cache membership, including before retiring a seed using its retained pin
receipt. Promotion preflights the superseded rollback; unknown files preserve the
prior state instead of being deleted. Regressions inject extra root/stdlib files
and a foreign file into a seed awaiting retirement, then verify rejection,
preservation, bounded retention and successful recovery after explicit repair.
