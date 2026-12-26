# Language server architecture and implementation plan

> **Status:** current · **Authority:** current architecture · **Owner:** architecture

This document defines the boundary between Meo's existing tools and the planned
language server. It complements the
[CLI and project workflow design](cli-and-project-workflow.md) and the
[reusable analysis API](../records/phase-11/phase-11-analysis.md).

The compiler remains the only source of language truth. The language server is
another read-only adapter over compiler analysis, in the same repository as the
compiler, debugger and VS Code extension.

## Current state

- `compiler/include/compiler.h` exposes `meo_analysis_create`,
  `meo_analysis_override_source`, `meo_analysis_analyze`, immutable
  diagnostic/symbol results and occurrence tables with resolved types.
- `driver/common/json` is the shared generic JSON implementation.
- `driver/analysis` provides the analysis service and immutable snapshot
  ownership boundary.
- The snapshot exposes locals, parameters, enum members, fields, functions,
  methods, type declarations and resolved reference occurrences.
- `meo check [path]` is implemented over the reusable analysis service.
- The VS Code extension covers language basics, CLI workflow commands, the
  debugger and the dependency-free LSP client (diagnostics, definition, hover).
- `driver/lsp` now implements the Phase L3 stdio server core (framing,
  lifecycle, document sync and versioned diagnostics) and the Phase L4
  navigation feature layer. The Phase L5 VS Code client is implemented; the
  Phase L6 hardening and documentation pass is complete. The implemented
  layers are documented in [lsp.md](lsp.md).

## Repository decision

Meo uses one repository for the compiler, runtime, driver, language server,
debug adapter and VS Code extension. Shared versioning, one test suite and
cross-component changes are more valuable during this experimental stage than
independent repository release cycles.

One repository does **not** mean one monolith:

- `driver/debug` owns DAP transport and debugger presentation.
- `driver/lsp` owns LSP transport, document state and LSP features.
- `driver/analysis` owns the shared read-only analysis service and snapshots.
- `driver/common` owns reusable host-independent policy and generic JSON.
- `driver/host/*` owns filesystem, process and stdio mechanics.
- `editors/vscode` owns editor presentation only.

Do not create a single combined debug-plus-LSP server. They use separate
protocols, lifetimes and failure domains. Share foundational primitives only.

## Dependency direction

```text
VS Code extension (LSP client / debug client)
                  │
                  ▼
driver/lsp ──► driver/analysis ──► compiler public analysis API
                  │
                  ▼
driver/check ────► same analysis service

driver/host/* owns stdin/stdout, paths, files and process setup for the server.
driver/debug remains a sibling DAP adapter and does not depend on driver/lsp.
```

Rules:

- `driver/lsp` includes the compiler's public API through `driver/analysis`,
  never `compiler/src` internals.
- Protocol framing, document state, analysis bridging and feature formatting
  are separate modules.
- Host code owns stdio/filesystem/process behavior; it contains no language
  policy.
- The VS Code extension contains no compiler analysis or build policy.
- Package policy, source loading and project discovery are shared by `check`
  and LSP where practical; do not create a second project model.
- A feature that the compiler cannot resolve reliably returns no result rather
  than matching identifier spelling heuristically.

## Planned folder structure

The following is the intended shape, not a claim that these files exist today:

```text
compiler/include/compiler.h
compiler/src/core/
  analysis.c
  analysis_occurrences.c/.h

driver/common/
  json.c/.h                    generic JSON moved from debug
  check_plan.c/.h              host-independent check request policy

driver/analysis/
  analysis_service.c/.h        source bundles, overrides, result lifetime
  analysis_snapshot.c/.h       immutable snapshots for consumers

driver/check/
  check_command.c/.h           `meo check` CLI adapter

driver/lsp/
  lsp_command.c/.h
  lsp_protocol.c/.h            Content-Length framing and JSON-RPC
  lsp_server.c/.h              lifecycle and request dispatch
  lsp_documents.c/.h           document store, versions, URI and UTF-16 positions
  lsp_analysis.c/.h            analysis invalidation and snapshot bridge
  lsp_features/
    diagnostics.c/.h
    definition.c/.h
    hover.c/.h
    document_symbols.c/.h

driver/host/windows/lsp_session.c/.h
driver/host/linux/lsp_session.c/.h
driver/host/macos/lsp_session.c/.h

editors/vscode/src/lsp/
  rpc.js                      JSON-RPC framing and request correlation
  client.js                   server lifecycle, configuration and document sync
  providers.js                diagnostics, definition and hover registration

tests/fixtures/lsp/
tests/harness/lsp_client.py
tests/harness/check_command_tests.py
tests/harness/lsp_protocol_tests.py
tests/harness/lsp_feature_tests.py
tests/vscode/lsp_extension_host_test.js
```

Generic JSON was extracted from the debugger to `driver/common/json` in Phase
L0. Keep the DAP behavior and tests unchanged. Do not split the existing debug
view as part of the LSP project; that is a separate cleanup.

## LSP scope

### First usable version

- Lifecycle: `initialize`, `initialized`, `shutdown`, `exit`.
- JSON-RPC over stdio with `Content-Length` framing, UTF-8 JSON and UTF-16
  LSP positions.
- Full-document synchronization: `didOpen`, `didChange`, `didClose`, `didSave`.
- Versioned `publishDiagnostics` with primary, declaration and origin related
  information where available.
- Go-to-definition from resolved occurrences, including locals, parameters,
  members, functions and types.
- Hover with kind, name, resolved type, owner and declaration location.
- Document symbols from compiler declarations.
- Best-effort `$/cancelRequest`; ignore analysis results older than the current
  document version.
- stderr logging only; stdout is protocol-only.

Incremental text synchronization is deliberately deferred. Start with full
document text because it is simpler and cannot drift from edit ranges.

### Explicitly later

Completion, signature help, find-all-references, document highlights, rename,
code actions, formatting, semantic tokens, inlay hints and workspace-wide
indexing were outside the first slice. See the [current LSP implementation](lsp.md) for shipped features through 13.12.

## Analysis API plan

Definition and hover require resolved occurrences. Add an additive semantic
snapshot rather than changing existing `meo_analysis_*` behavior:

- declaration records for locals and parameters as well as types, fields and
  top-level symbols;
- occurrence records with source ID/path, begin/end byte range, target symbol
  identity and role;
- resolved type information for hover;
- deterministic ordering and explicit bounds;
- copied data owned by the snapshot after compiler state is destroyed.

Occurrence capture belongs in the existing compiler check pass. The language
server must never re-resolve names by text matching.

The existing diagnostic result is bounded to 16 entries. Preserve the explicit
bound and expose truncation; do not silently claim a diagnostic list is
complete.

## Delivery order

### Phase L0 — Shared foundation (complete)

- [x] Extract generic JSON to `driver/common`.
- [x] Define the `driver/analysis` service boundary and snapshot ownership.
- [x] Add the additive occurrence/declaration API.
- [x] Create `docs/architecture/lsp.md` for the implemented architecture once
  the interfaces exist.

**Gate passed:** existing analysis and debugger tests pass after the JSON
move; the new declaration-occurrence/service probes pass; architecture and
docs checks pass.

### Phase L1 — Semantic snapshot (complete)

- [x] Capture locals, parameters, fields, members, types and resolved
  occurrences.
- [x] Capture resolved types needed by hover.
- [x] Add analysis probes for local/function/method/field/type references,
  shadowing and cross-file resolution.

**Gate passed:** occurrences point to the correct symbol and type without
heuristic lookup; final tracked allocations are zero.

### Phase L2 — `meo check` and shared analysis service (complete)

- [x] Implement `meo check [path]` over the existing check-only compiler path.
- [x] Share project/source loading and in-memory overrides with LSP.
- [x] Perform no C emission, native validation, linking, publication or
  execution.
- [x] Add real `meo create cli` acceptance and rejection regressions.

**Gate passed:** check agrees with compiler acceptance and the first
diagnostic, and leaves no build artifacts behind.

### Phase L3 — LSP server core (complete)

- [x] JSON-RPC framing, dispatch, lifecycle and stdio command.
- [x] Document store, full sync, version tracking and diagnostic publishing.
- [x] Scripted stdio client tests.

**Gate passed:** open, edit, close and shutdown have correct versioned
diagnostics; stale responses cannot replace newer document state.

### Phase L4 — Navigation features (complete)

- [x] Definition, hover and document symbols over the semantic snapshot.
- [x] URI/path normalization, UTF-16 positions, CRLF and non-ASCII identifiers.
- [x] Cancellation and stale-version handling.

**Gate passed:** local/member/cross-file definition and typed hover are correct;
invalid edits replace or clear diagnostics.

### Phase L5 — VS Code client (complete)

- [x] Dependency-free LSP client; no npm runtime dependency.
- [x] Spawn `meo lsp --stdio` using resolved `meo.compilerPath`.
- [x] Register diagnostics, definition and hover providers.
- [x] Restart on compiler path changes; report server-start errors through the
  existing Meo output channel/actions.
- [x] Update VSIX packaging to include all `src/**/*.js`.

**Gate passed:** in a real VS Code extension host, a broken `.meo` file shows
an inline diagnostic, definition reaches the declaration and hover shows
kind/type; edits update results.

### Phase L6 — Hardening and documentation (complete)

- [x] Windows path casing and URI decoding coverage.
- [x] WSL/Linux scripted LSP tests.
- [x] macOS package and quick validation.
- [x] Repeated edits, restart and multi-root behavior.
- [x] Zero retained compiler state between queries.
- [x] Reviewed architecture edges, installation/editor docs and roadmap status.

**Gate passed:** snapshot and diagnostic paths are dynamically owned, repeated
including rapid edits and multi-root restarts pass, and all supported-host
scripted and package validations pass.

## Clean-code rules

- Keep modules small and single-purpose; do not repeat the large stateful view
  pattern from the debugger.
- Use explicit server/session state; no global analysis context.
- Every owned result has a documented destroy path.
- Feature functions take an immutable snapshot and position, and return data;
  they do not read stdio, touch files or mutate compiler state.
- Fixed buffers are for bounded display fields only; paths and source text use
  owned dynamic storage.
- One analysis context belongs to one server session. Do not run concurrent
  analyses over shared compiler state.
- No hidden caches that can disagree with compiler semantics.
- Tests cover each layer: compiler analysis, analysis service, protocol,
  features, VS Code extension host.
- Every user-facing change includes a real `meo create cli` project regression.
- Keep unrelated refactors out of LSP changes.

## Validation

Run Windows then WSL/Linux tests sequentially. For applicable changes, also run
remote macOS checks, architecture, documentation and distribution checks.
Scripted LSP tests should not require VS Code; the extension-host test is an
additional acceptance layer, not a replacement for protocol tests.
