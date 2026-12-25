# Language server architecture

> **Status:** current · **Authority:** LSP implementation architecture · **Owner:** driver and editor tooling

This document records the implemented shared foundation for the Meo language
server. The delivery plan and remaining phases are in the
[LSP roadmap](lsp-roadmap.md).

The language server is a read-only consumer of compiler analysis. It does not
parse, resolve or type-check source independently, and it never emits C,
launches the linker or runs the program.

## Implemented foundation (Phases L0–L1)

```text
compiler/include/compiler.h
  MeoAnalysisResult / MeoAnalysisSymbol / MeoAnalysisOccurrence

driver/common/json.c/.h
  shared generic JSON value, parser and serializer (moved from driver/debug)

driver/analysis/analysis_service.c/.h
  owns the compiler analysis context and source overrides

driver/analysis/analysis_snapshot.c/.h
  owns an immutable adopted MeoAnalysisResult
```

`driver/common/json` was extracted from the debugger so LSP protocol code will
not depend on `driver/debug`. Debugger behavior and tests remain unchanged.

## Analysis service contract

`meo_analysis_service_create` owns a compiler analysis context.
`meo_analysis_service_override_source` and
`meo_analysis_service_reset_overrides` manage in-memory editor text without
changing project files.

`meo_analysis_service_analyze` runs one check-only analysis and returns a
snapshot through an output parameter. A snapshot:

- is immutable and owns its copied diagnostics, symbols and occurrences;
- remains valid after the service or its compiler context is destroyed;
- is released only by `meo_analysis_snapshot_destroy`.

The service retains no source text, compiler arena or callback pointer after a
query finishes.

## Semantic snapshot

`MeoAnalysisResult` carries an occurrence table owned by the result. Every
source-backed declaration has one `MEO_ANALYSIS_OCCURRENCE_DECLARATION` record;
`MEO_ANALYSIS_OCCURRENCE_REFERENCE` records point at the symbol resolved by
semantic analysis. Each occurrence carries:

- source ID and path;
- byte begin/end range;
- target symbol index;
- occurrence role;
- the resolved Meo type for that occurrence.

The symbol snapshot includes functions, methods, constructors, classes,
structs, enums, flags, enum members, fields and source locals/parameters. Field
and local symbols use their declaration spans, not the enclosing type span.

Reference targets are recorded at the compiler's resolution points rather than
by matching source text: local lookup, field resolution, function/method call
resolution and class/struct type resolution. This covers direct references,
method receivers, field paths, type uses, local references and same-scope
shadowing. `this` is not emitted as a local symbol/reference; it remains the
receiver type of its function.

Builtin or synthetic symbols without a source path are not emitted as
occurrences. Declaration self-references from type interning are suppressed.
Occurrences are deterministically ordered by path and range.

## Project and check service (Phase L2)

`driver/analysis/analysis_project.c/.h` opens a real package graph through the
existing `driver/common` package loader. It resolves the package entry module
and exposes package resolver, scoped module loader, readiness, native-source,
inline-provider and default-binding callbacks to the compiler check query.
No second project model is used.

`meo_analysis_service_analyze_project` loads the project's entry sources,
wraps module sources so active in-memory overrides apply to both entry files
and lazily loaded modules, and returns the same immutable snapshot type as raw
source analysis. `meo_analysis_override_text` is the read-only override lookup
used by that loader. The project and service retain no compiler arena after a
query.

`driver/check/check_command.c/.h` is the `meo check [path]` CLI adapter. It
resolves a project root by walking to the nearest `meo.toml`, accepts a source
path inside a project (checks that project), or checks a standalone `.meo`
source without a project. It reports compiler diagnostics on stderr, returns 0
only for an accepted program, and never creates build output.

## Server core (Phase L3)

`driver/lsp` now contains the first LSP server slice:

- `lsp_protocol.c/.h` handles `Content-Length` framing, JSON-RPC success/error
  envelopes and notification writing.
- `lsp_documents.c/.h` owns the full-document store, URI decoding/encoding,
  document versions and UTF-16 position conversion.
- `lsp_analysis.c/.h` bridges the shared analysis service and project loader,
  syncing open document text into the service's in-memory overrides.
- `lsp_server.c/.h` dispatches `initialize`, `initialized`, `shutdown`, `exit`,
  full-sync `didOpen`/`didChange`/`didSave`/`didClose`, cancellation
  notifications and versioned `textDocument/publishDiagnostics`.
- `lsp_command.c/.h` implements `meo lsp --stdio`; host `lsp_session` modules
  prepare binary stdio on Windows. Stdout is protocol-only and logs go to
  stderr.

Diagnostics are converted from compiler byte spans to LSP line/UTF-16 positions
using the open document text. The compiler's 16-entry diagnostic bound is
preserved and truncation is surfaced explicitly. Related declaration/origin
spans are emitted as `relatedInformation` when their source text is available.
Diagnostic publication is guarded by the analyzed document version, so a stale
result cannot replace a newer document version. Incremental text changes and
navigation features remain later phases.

`driver/lsp` and the VS Code client are in place; the remaining work is
Phase L6 hardening and documentation.

## Navigation features (Phase L4)

`driver/lsp` now advertises and serves `definitionProvider`, `hoverProvider`
and `documentSymbolProvider`. LSP UTF-16 positions are converted to compiler
byte offsets using the open document text, so CRLF input and non-ASCII
identifiers resolve correctly.

- `textDocument/definition` finds the resolved occurrence at the requested
  position and returns the target symbol's declaration location, including
  cross-file local-module declarations.
- `textDocument/hover` returns Markdown MarkupContent with the resolved type,
  name, symbol kind, owner when present and a one-based declaration location,
  plus the hovered occurrence range.
- `textDocument/documentSymbol` returns flat `SymbolInformation` records for
  declarations in the requested file, with mapped LSP symbol kinds and
  container names.
- `$/cancelRequest` is accepted as a notification; the synchronous server
  keeps the latest document state authoritative and still guards diagnostic
  publication by document version.

The server still does not implement completions, find-references, rename or
workspace-wide indexing; those remain later work.

## Hardening (Phase L6)

Analysis occurrence and diagnostic span paths, along with symbol paths and
occurrence resolved types, are owned dynamic strings released by the result
snapshot destructor; fixed buffers are no longer used for source paths.
Compiler state is invocation-local: every analysis query creates a fresh
compiler context, snapshots own their copied data, and the service retains only
the source-override list between queries.

Tests now cover Unicode project paths, percent-encoded Windows drive colons and
lowercase drive letters, CRLF text, non-ASCII identifiers, repeated diagnostic
edits, multi-root clients, compiler-path restart recovery and repeated project
analysis after snapshot destruction. WSL/Linux scripted LSP tests and macOS
package/quick validation are part of the release checks.

## VS Code LSP client (Phase L5)

The extension launches `meo lsp --stdio` with the resolved
`meo.compilerPath` and manages one language-server process per project root:

- `editors/vscode/src/lsp/rpc.js` is a dependency-free Content-Length/JSON
  JSON-RPC connection with request correlation, notifications and timeouts;
- `editors/vscode/src/lsp/providers.js` converts LSP locations, hover contents
  and diagnostics to VS Code APIs;
- `editors/vscode/src/lsp/client.js` owns document synchronization, diagnostic
  collection updates, definition/hover providers and restart/disposal;
- `onLanguage:meo` activates the extension when a Meo document is opened.

Full document text is sent on `didOpen`/`didChange`/`didSave`/`didClose`.
Published diagnostics are version-checked on both server and client, so stale
messages cannot overwrite a newer document state. Changing
`meo.compilerPath` stops active servers, clears diagnostics and restarts for
open Meo documents. Missing compilers and server-start failures are reported
through the existing Meo output channel/actions. The VSIX packager includes
every `src/**/*.js` file.

## Dependency direction

```text
driver/lsp
  -> driver/analysis
     -> compiler public analysis API

driver/check
  -> driver/analysis

driver/debug -> driver/common/json
driver/host/* -> filesystem, process and stdio mechanics
editors/vscode -> editor presentation only
```

## Verification

`tests/fixtures/analysis_probe.c` checks declaration/reference occurrence
ownership and declaration coverage of source-backed symbols.
`tests/fixtures/analysis_service_probe.c` checks service overrides, snapshot
lifetime after service destruction and zero-final-allocation cleanup.
`tests/fixtures/semantic_analysis_probe.c` checks locals, parameters, enum
members, fields, function/method/type references, resolved types, function/local
shadowing and two source files in one module. All run through
`tests/harness/phase11_context.py`. `tests/harness/check_command_tests.py`
creates a real `meo create cli` project, checks success/rejection parity with
the normal build first diagnostic, checks path variants and reports, and
verifies that no build directory or project file is created. Existing debugger
tests cover the JSON move. `tests/harness/lsp_protocol_tests.py` drives the
stdio server with a scripted client: initialize/lifecycle, full-sync edits,
UTF-16 diagnostic positions, versioned publication/clearing, close, shutdown
and malformed input. `tests/harness/lsp_feature_tests.py` covers local,
parameter, member, cross-file function and type navigation, typed hover,
document symbols, CRLF plus non-ASCII identifiers, cancellation notifications
and diagnostics after invalid/restored edits.
`tests/harness/check_meo_lsp_extension_host.py` installs the VSIX in a real
Windows VS Code extension host and verifies inline diagnostics, cross-file
definition, typed hover, edit clearing and compiler-path restart recovery.
