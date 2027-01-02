# Language server and analysis API

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Return the resolved payload type and fallback requirement from compiler facts. Invalidate completion and hover caches after edits to storage roles and initialization. The earlier examples below describe the Phase 47 baseline.

For planned editor work see the [roadmap](../roadmap.md).

The language server is a read-only consumer of compiler analysis. It scans
editor text to locate incomplete cursor expressions. The compiler parses
source, resolves symbols and checks types. The server never emits C,
launches the linker or runs the program.

## Compiler analysis API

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
records, C struct declarations, aliases, exceptions, enums, flags,
enum members, fields and source locals/parameters. Field
and local symbols use their declaration spans, not the enclosing type span.

The compiler records reference targets during local lookup, field resolution,
call binding, selective import checking and type resolution. Hover labels
a Meo record as `record`. The standard LSP `struct` category represents
it in semantic tokens and document symbols.
A named argument label points to its declared parameter. A selective import
can refer to several overloads at the same byte range. `this` is not emitted as a local symbol/reference; it remains the
receiver type of its function.

Builtin or synthetic symbols without a source path are not emitted as
occurrences. Declaration self-references from type interning are suppressed.
Occurrences are deterministically ordered by path and range.

## Project and check service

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

For [native packages](../interop/native-packages.md),
the CLI and editor use the same semantic query for inline, independent,
prebuilt and mixed providers. A query can check the Meo declaration, argument
count, scalar inputs, explicit `unsafe` access and resource flow without a
C toolchain. Its effect graph belongs to the current compiler invocation.
The build still has to validate the actual headers, native units and selected
libraries. A clean editor view cannot establish binary compatibility.

## Server core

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
The server checks the triggering version and publishes one snapshot's
diagnostics to each open document in the same analysis context, using each
document's own version. An empty list clears repaired errors. Standalone
sources are isolated. A diagnostic in a closed source is shown at the start
of the affected open buffer with the original location as related information
when readable. Analysis and manifest failures produce explicit diagnostics.
The server retries the package loader on open, save, close and
`workspace/didChangeWatchedFiles`. It swaps in a successfully loaded graph
before releasing the previous one. A failed refresh blocks stale navigation
until a later refresh succeeds. Open buffers take precedence over disk text.

The server checks each open module once per update, including tests that
depend on changed application sources. The application entry follows the
manifest. Library and unimported modules use check-only library mode through
an internal compiler entry point. The public query still requires a runnable
entry by default. Test modules share discovery and in-memory entry preparation
with `meo test`. Opening a test never builds or executes its runner.

The VS Code client watches `.meo`, `meo.toml` and `meo.lock` under each project.
It opts into dependency notifications with
`initializationOptions.dependencyRoots = "watch"`. The server sends
`meo/dependencyRoots` with an array of local package directories after graph
refresh. The client reconciles its watchers on receipt and disposes them on
shutdown. File moves produce delete and create events. Unsaved editor text
survives an external deletion while the document is dirty.

## Navigation features

`driver/lsp` now advertises and serves `definitionProvider`, `hoverProvider`, `documentSymbolProvider`, `referencesProvider`,
`documentHighlightProvider` and `workspaceSymbolProvider`. LSP UTF-16 positions are converted to compiler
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
- `$/cancelRequest` matches numeric or string request IDs. The serialized
  dispatcher checks for cancellation before navigation and again before
  sending a result. It returns `-32800` for cancellation or `-32801` for a
  superseded revision. Compiler calls finish normally, including cleanup.

## Snapshot reuse and cancellation

Each initialized server owns one root and up to eight immutable snapshots,
indexed by copied module name or standalone URI. Every accepted document or
watched-file update starts a new project revision by clearing all slots.
Readers borrow only during dispatch. Round-robin eviction, revision changes
and teardown destroy both key and snapshot. Compiler arenas and project
graph pointers never enter the cache. A failed insertion frees the candidate
and reports the error. A later query can retry.

The host reads available pipe bytes without waiting for a complete next
frame. Lookahead stops at 32 messages or after crossing 1 MiB of payload,
with the existing 64 MiB limit per frame. Edits apply in order, skipping
redundant analyses when a newer update is already queued. Version numbers
are per open document and can restart after close. The editor checks client
identity, root revision and document version, forwards cancellation tokens,
and ignores late responses after removing pending requests.

The [Python harness](../../tests/tooling/lsp/lsp_reuse_tests.py) creates and
builds a two-file `lsp_features` CLI project. It opens the main file, then
performs four full-text edits, each followed by three hovers, one definition
and one symbol query. `MEO_LSP_TRACE_ANALYSIS` counts calls on stderr.
These are single-run medians in milliseconds before and after reuse. RSS
samples in KiB show the server working set before close and after shutdown
acknowledgement, before process exit.

| Host and Clang | Calls | Diagnostics | Hover | RSS before (open / closed) | RSS after (open / closed) |
| --- | --- | --- | --- | --- | --- |
| Windows x64 23.1.5 | 25 to 5 | 2.639 to 2.646 | 3.043 to 0.232 | 7300 / 7260 | 8196 / 8040 |
| WSL Linux x64 21.1.8 | 25 to 5 | 2.282 to 2.476 | 2.302 to 0.195 | 4820 / 4820 | 4860 / 4860 |

Keep full-text sync for this workload. Navigation improved while edit times
remained around 2 to 3 ms. Measure larger files before deciding on incremental
sync. Windows retained a higher working set after close. RSS includes allocator
and OS pages, so verify lifetime separately. Build with `-DMEO_LSP_TEST`
and `-fsanitize=leak` on Linux and pass `--fail-key` to the reuse harness
to exercise allocation failure and deterministic in-flight checkpoints.
The production build omits those hooks.

## References, highlights and workspace symbols

One server owns one root. The first search in a revision walks the package
module list, including closed files, unimported modules and tests. It reuses
cached analysis where possible and destroys temporary snapshots after copying
their rows. Raw mode covers open files. Each module contributes only its own
source occurrences. Dependencies can resolve a target but external files and
synthetic test runners are outside the searchable project.

The compiler resolves locals, parameters, fields, methods, functions and types
before the server indexes them. A snapshot index is valid only in that
snapshot. Cross-module matching uses the resolved declaration path, byte span,
kind and name within the same revision. This keeps private declarations and
same-named members separate, including the V1 field/parameter overlap via
`this`. V1 forbids redeclaring a local within the same function. Generic calls
sharing a declaration share results. Implicit module qualifiers, implicit receivers, generated operations and
source-free builtins have no independent results. A call through a module
alias still resolves to the callee.

- `textDocument/references` honors `context.includeDeclaration`.
  `textDocument/documentHighlight` includes declarations and uses in just
  the requested document. Highlights are neutral because the compiler does
  not classify reads and writes. Results are sorted by path and span,
  deduplicated and converted to UTF-16 against open overrides or disk text.
- `workspace/symbol` matches case-sensitive substrings, including an empty
  query, and excludes locals and parameters. Private declarations remain
  discoverable without changing visibility. VS Code combines project roots
  for this query only. Folder removal retires the corresponding servers.
- The index holds up to 16,384 rows and 4 MiB of copied strings per root.
  Replies contain at most 1,024 items per server. Incomplete analysis,
  unavailable sources and limits produce a `window/logMessage` warning
  surfaced in VS Code's status bar and language server log.
- Open, edit, save, close and watched changes discard the index with the
  snapshot cache. Search checks for cancellation between module analyses,
  while collecting results and before replying. A cancelled build discards
  its temporary index. Shutdown releases the remaining index.

## Completion and signature help

[Cursor queries](../../driver/lsp/lsp_cursor.c) require an open document and
a UTF-16 position. The server masks comments and literals without moving byte
offsets. It finds the identifier or innermost unfinished argument list and
replaces the current statement in a **private override** with a probe call.
The probe retains the receiver path and earlier declarations. A second
attempt can close unfinished scopes or probe an explicit generic constructor.
Import selections use a temporary qualified import. An unrecoverable prefix,
an unresolved receiver or a cursor inside a literal or comment can yield an
empty result. Recovery has no effect on ordinary rejection or source ranges.

The [compiler observer](../../compiler/src/core/analysis.c) matches the probe
by path, byte offset and name. At that expression it reads live bindings,
module visibility, actual receiver types, ownership, member access and
callable declarations. The compiler enumerates standard modules and methods
from its generated package catalog. A synchronous callback copies candidate
data into response JSON. The driver clears the callback before destroying
scratch data, resets overrides and destroys the temporary snapshot. The
ordinary snapshot cache, reference index and published diagnostics remain
unchanged. The private query leaves the public analysis ABI unchanged.

- `textDocument/completion` returns a `CompletionList` with UTF-16 edits
  replacing the whole identifier, including any suffix after the cursor.
  The dot triggers member completion. Suggestions insert names only. The
  developer supplies ownership prefixes, arguments, copies and conversions.
- `textDocument/signatureHelp` triggers on `(`, `,` and `=`. It tracks nested
  calls, skips punctuation inside comments and strings, uses V1 overload
  arity, maps named arguments to declaration slots and shows simple explicit
  generic substitutions. The shortest applicable signature is active while
  the call is incomplete. An incomplete signature is advisory. Full type
  inference, constraints and argument validation still run on the real call.
- Both requests share the navigation cancellation checks and the VS Code
  revision guard. Each query uses at most two serialized check-only probes.
  Cursor-specific limits are 256 candidates, 256 open parentheses, 48
  parameters, 127 bytes per explicit type argument and a 4095-byte signature
  label. These limits do not change accepted Meo programs.

[Real-project tests](../../tests/tooling/lsp/lsp_cursor_tests.py) cover the
providers, changed scopes, weak access, private members, module aliases,
standard calls and preserved output after a rejected build. With
`MEO_LSP_TEST` enabled, the reuse harness also injects a symbol capture
failure before adoption to exercise partial-result cleanup.

## Safe rename

`textDocument/prepareRename` and `textDocument/rename` share the
[rename planner](../../driver/lsp/lsp_rename.c). Each request requires a
complete, current project index. The planner uses the full occurrence set,
independent of the search reply limit. The selected declaration and all
its references must be editable source spans inside this project. It rejects
unaliased external names, source-free, ambiguous and overlapping locations, the entry point,
unresolved projects and partial or truncated results. A selector shared by overloads is ambiguous.
An [explicit C alias](../interop/c-import.md#explicit-c-binding-names) makes
the local record or function name editable. Rename preserves the quoted
C spelling, the vendor header and the native package selection rules.

With `import helpers as lib;` and `lib.add()`, selecting `add` renames the
function across the project. Selecting either `lib` renames the explicit
alias and its uses in this file only (13.8A). The compiler identifies the
binding by its import entry, so two aliases for one module and identical
aliases in different files remain independent. The module path and the
implicit qualifier of `import helpers;` have no rename target.

The parser records qualified expressions and types, including deferred
generic signatures and bodies. While skipping a body it checks tokens for
a leading qualifier followed by a dot and scans template expressions with
the lexer. Comments, literal text and member names after a dot are excluded.
Speculative type lookahead records no uses. Alias definitions, references
and highlights share this identity. Workspace symbol search omits these
file-local bindings.

Loop labels (13.9A.7) use the declaration token selected by the compiler
when it resolves the enclosing loop. The parser records the jump token
before replacing it with the target. Analysis copies both source spans into
the snapshot. Definition, references, highlights and rename use this identity
so sibling loops and similarly named variables remain independent. The
server excludes labels from workspace symbol search. Missing targets and
duplicate active labels use compiler diagnostics. A rename that would create
a duplicate active label fails trial analysis.

Preparation tries a temporary identifier with the same visibility.
It returns a UTF-16 range and placeholder only on success. The requested
name goes through the compiler's UTF-8, identifier and reserved-word checks.
Rename preserves the leading privacy marker. Ownership stays on the
declaration, so adding or removing letters such as `s_` cannot change it.
Loop labels have no visibility or ownership role. A change to the workspace after preparation
invalidates the pending rename.

The server reloads the project and compares module membership and source
bytes with the indexed project before and after validation. It copies the
current unsaved buffers into an isolated analysis service. Each affected file
receives a temporary override with its edits in source order. Validation
reanalyzes every module, including tests, without reusing pre-edit snapshots.
It compares every occurrence and declaration after translating old byte
offsets through the edits. A newly captured reference fails this check even
when the compiler accepts the candidate. Cancellation and revision checks
also run before returning the result.

The server returns a `WorkspaceEdit` with `documentChanges`. Open files carry
their document versions and closed files use `null`. The VS Code provider
checks versions and requests confirmation using edit metadata. The editor
owns application and undo. The server writes no files. Closed files have no
editor version, so clients must still handle disk changes after delivery.
Temporary project state, snapshots, replacement buffers, index and JSON
are request-owned and released on rejection, cancellation or completion.

[Project tests](../../tests/tooling/lsp/lsp_rename_tests.py) exercise UTF-16 edits,
closed files, named arguments, aliases, collisions, stale sources and rebuilds.
With `MEO_LSP_TEST` enabled, `--inject` also tests index truncation and failed
verification allocation. The installed extension test previews a multi-file
rename across a single root and applies and undoes a local rename.

## Semantic highlighting, hints and edits

Full-document tokens and range-scoped type hints use resolved compiler
occurrences. The server sorts exact source matches, drops overlaps and
encodes UTF-16 positions. Failed or incomplete snapshots return no
semantic overlay, leaving TextMate available. Hints annotate local and
parameter references.

For unknown callable diagnostic `2771956789` the server checks the selected
range, diagnostic and document version. It tries explicit named imports
from project modules and `std.console.print` after a first-line module
declaration. Each candidate gets a fresh compiler check with open buffers.
Ambiguity, cancellation or exceeding 32 trials suppresses the action.
Only a unique successful candidate gets a versioned edit for preview.
The action adds no conversions or ownership changes.

Document formatting shares the [CLI formatter](../tooling/formatting.md#source-formatting-contract).
The server checks the proposed source and returns a whole-document edit
only for a changed buffer. The client discards stale replies. Applying
edits and undo remain editor operations.

## Hardening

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

## VS Code LSP client

The extension launches `meo lsp --stdio` with the resolved
`meo.compilerPath` and manages one language-server process per project root:

- `editors/vscode/src/lsp/rpc.js` is a dependency-free Content-Length/JSON
  JSON-RPC connection with request correlation, notifications and timeouts;
- `editors/vscode/src/lsp/providers.js` converts LSP locations, hover contents
  and diagnostics to VS Code APIs;
- `editors/vscode/src/lsp/client.js` owns document synchronization, diagnostic
  collection updates, navigation, completion, signature help and restart/disposal;
- `onLanguage:meo` activates the extension when a Meo document is opened.

Opening, changing and saving send full text. Closing sends the URI.
Published diagnostics are version-checked on both server and client, so stale
messages cannot overwrite a newer document state. Changing
`meo.compilerPath` stops active servers, clears diagnostics and restarts for
open Meo documents. Missing compilers and server-start failures are reported
through the Meo Language Server output channel and status bar. The VSIX packager includes
every `src/**/*.js` file.

The document-symbol provider maps one-based LSP kinds to zero-based VS Code
kinds and preserves owner names and UTF-16 declaration ranges. Providers
register once per activation. On unexpected exit the manager removes that
root's diagnostics and watchers, rejects pending requests and retries once.
Manual restart resets the retry allowance for the active root. Compiler-path
changes restart all roots. Clean closed tabs are excluded from replay even
when VS Code retains their document models. Closing the last document retires
its client. Deactivation waits for outstanding server shutdowns.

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

`tests/compiler/analysis/providers/analysis_probe.c` checks declaration/reference occurrence
ownership and declaration coverage of source-backed symbols.
`tests/compiler/analysis/providers/analysis_service_probe.c` checks service overrides, snapshot
lifetime after service destruction and zero-final-allocation cleanup.
`tests/compiler/analysis/providers/semantic_analysis_probe.c` checks locals, parameters, enum
members, fields, function/method/type references, resolved types, function/local
shadowing and two source files in one module. All run through
`tests/compiler/analysis/frontend_context.py`. `tests/tooling/cli/check_command_tests.py`
creates a real `meo create cli` project, checks success/rejection parity with
the normal build first diagnostic, checks path variants and reports, and
verifies that no build directory or project file is created. Existing debugger
tests cover the JSON move. `tests/tooling/lsp/lsp_protocol_tests.py` drives the
stdio server with a scripted client: initialize/lifecycle, full-sync edits,
UTF-16 diagnostic positions, versioned publication/clearing, close, shutdown
and malformed input. `tests/tooling/lsp/lsp_feature_tests.py` covers local,
parameter, member, cross-file function and type navigation, typed hover,
document symbols, CRLF plus non-ASCII identifiers, cancellation notifications
and diagnostics after invalid/restored edits.
`tests/tooling/lsp/check_meo_lsp_extension_host.py` installs the VSIX in a real
desktop VS Code extension host on Windows, Linux or experimental macOS and verifies inline diagnostics, cross-file
definition, typed hover, edit clearing and compiler-path restart recovery.
The [installed workflow](verification.md#tests) also checks
rename, formatting, terminal input, tests and preservation of the previous
build on rejection. It uses the supplied VSIX and extracted compiler.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
