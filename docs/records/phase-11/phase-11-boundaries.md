# 11.3 — Architecture and extraction order

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Decision.** Keep the current physical layout. Start 11.4 behind the public
compiler API. The largest cycle crosses compilation, parsing, semantic
analysis and emission. Moving those files first would preserve the cycle
and change build paths at the same time.

The [11.1 candidate](phase-11-baseline.md) and [11.2 rule index](phase-11-rules.md)
remain the behavioral reference. This review changes tooling only. It adopts
no new syntax, ownership model, IR, ABI or package mechanism.

## 11.3.1 — Owners

Use the [master decisions](../../language/master-specification.md), [V1 precedence](../../language/specification.md#which-rule-governs)
and [native contracts](../../language/native-packages.md). The table assigns decision authority
even when the current implementation still lives in a different layer.
The [state inventory](phase-11-baseline.md#state-and-cleanup) covers individual
registries, borrowed callbacks, temporary streams and reset functions.

| Rules and data | Responsible owner | Current source and handoff |
| --- | --- | --- |
| Public compiler API, source descriptors and callback signatures | Embedding API | [compiler.h](../../../compiler/include/compiler.h). Driver and embedding caller supply source buffers and destinations. |
| Build lifetime, diagnostic recovery, arena, feature mask, scratch output | Compiler context, 11.4–6 | [compiler.c](../../../compiler/src/core/compiler.c). Hold the recovery frame through cleanup and detach borrowed driver data before freeing blocks. |
| Lexical rules, paths, tokens, declarations and syntax | Source manager and frontend, 11.5–7 | [lexer](../../../compiler/src/frontend/lexer.c), [parser](../../../compiler/src/frontend). Parser cursors are temporary. Token text, source origins, Expression and Statement nodes live through analysis and emission. |
| Package identity, Module, SourceUnit, import edges, provider and method bindings | Module resolver | [compiler_modules.c](../../../compiler/src/core/compiler_modules.c). Cache resolved identity per compilation. The driver owns underlying package bytes. |
| Values, nullable proofs, casts, constraints, inference, aliases, dispatch, visibility and classes | Symbols and types, 11.8–9 | [shared declarations](../../../compiler/src/core/compiler_internal.h) include Type, TypeArgument, Binding, Function, Class and StructType. Semantic analysis owns lookup, layout and substitution decisions. |
| Strong roots, weak and embedded access, captures, borrows, transfer and resource flow | Ownership analysis, 11.10 | [resource flow](../../../compiler/src/ownership/sema_resource_flow.c) currently consumes lowered statements. Runtime owns actual invalidation, release and destruction. |
| Effects, suspension, isolation, atomic restrictions and static cycles | Effects analysis, 11.11 | [suspension](../../../compiler/src/lowering/emit_c_suspension.c) and [static cycles](../../../compiler/src/effects/sema_initialization.c) consume dispatch and initializer edges. |
| Evaluation order, branches, exceptions, return values and cleanup | Lowering, 11.12 | [EmitBody and EmitCContext](../../../compiler/src/codegen/c/emit_c_lowering.h) currently mix temporary IDs, resource bodies, active scopes and C stream offsets. Separate decisions from formatting. |
| C symbols, representation, ABI, runtime feature selection and declarations | C backend, 11.13 | [emit_program](../../../compiler/src/codegen/c/emit_c.c). Own rendering and native use lists. Preserve source sites and checked arithmetic. |
| Storage, weak identity, task scheduling, isolate heaps, channels, pending work and acknowledgement | Runtime, 11.14 | [runtime fragments](../../../runtime). Runtime objects have no need for compiler AST pointers. Respect [single ownership](../../language/ownership.md) and [final access](../../language/async-runtime.md#cancellation-and-shutdown-785). |
| CLI, manifests, graph, lockfiles, targets, toolchains, native inputs and publication | Driver, 11.15 | [driver](../../../driver). Own PackageGraph storage, native path arrays and staged files. Host callbacks return status to the publishing layer. |
| Public algorithms and native adapters | Each [standard package](../../../stdlib) | Keep text operations in std.text, socket policy in std.net and host services with their declared providers. The compiler consumes declarations and resolved capabilities. |
| Queries, diagnostics presentation and future editor integration | Analysis API and tools, 11.16 onward | Keep immutable results independent of mutable parser state. No editor dependencies in the compiler or runtime. |

## 11.3.2 — Dependency map

Run from the repository root with a fresh report path.

```sh
python3 -B scripts/check_architecture.py --report graph.txt
python3 -B tests/harness/check_architecture.py
```

Use Python 3 on Windows with the same arguments. The [checker](../../../scripts/check_architecture.py)
assigns owners to 243 C sources and headers across all host branches. The
report contains one owner per file, 4,823 distinct observations and file
cycles. Paths are repository-relative. A call row identifies both files and
the caller and callee. Repeated occurrences within the same function collapse.

| Observation | Count | Interpretation |
| --- | ---: | --- |
| Includes | 471 | Resolved project headers. System headers and external tomlc17 are outside this graph. |
| Calls | 4,045 | Named direct calls between files, including decoded runtime fragments. |
| State | 263 | Function and shared-name pairs, including possible lexical shadows. |
| Package imports | 7 | Console, filesystem and process import native and text. Text imports native. |
| Native inputs | 31 | Ordered declarations before target substitution. Keep all eleven net inputs. |
| Generated fingerprints | 6 | Two Unicode generators and four generated tables. |

Use the [exact inventory](../../../scripts/architecture.edges) for the reviewed
edges. The 583 entries comprise six includes, 270 calls, all 263 state
observations, seven imports, 31 native slots and six fingerprints.
These include required interfaces as well as migration work.

- The six includes are two core users and one emitter user of source_build.h,
  the driver's standard_packages.h, the resolver's embedded_basic.h and
  the runtime's public string sink declaration.
- The 270 calls comprise 98 frontend to sema, 55 sema to frontend, 30 frontend
  to core, 32 sema to core, 35 backend to core, six driver calls, three
  shared-header helpers, one entry to emission and ten package runtime calls.
  The last ten include counted string views, Unicode scalar encoding, failure
  handling and process exit. Preserve those contracts while moving internals.
- The scanner records possible uses of shared names even when shadowed.
  For example emit_c_throw takes a parameter named line, and the driver's
  object readers have local names matching compiler globals. These are review
  triggers. Do not introduce context parameters solely because a name matched.

## 11.3.3 — Cycles and crossing data

The include graph alone has no multi-file cycle. The direct-call graph has
three strongly connected components of 63, eight and five files. The combined
graph has four of 92, eight, five and four files. See the report's cycle rows
for every member. A cycle in the union of platform branches need not occur in
one binary. These numbers describe file dependencies, not runtime recursion.

| Cycle | Data crossing the boundary | First cut |
| --- | --- | --- |
| Compiler, frontend, sema and backend, 63 files or 92 including headers | compiler_generate_source_build invokes emit_program. The emitter uses first_module, compiler_select_sources and open_function_output. Parsing interns structs and finds classes. Semantic validation calls generic_signature, generic export lookup and specialization in the parser. Shared lists and current bindings carry results implicitly. | Put per-build lists, counters and recovery under a context. Then separate declarations from generic instantiation and retain resolved call information for later checks. |
| Runtime, eight fragments | Object cleanup, embedded children, strings, tasks, channels, isolate shutdown, async operations and the socket pilot share owner links, waits and pending charges. The pilot appears in the source union even when omitted from a program. | Preserve invalidation before reclamation. Separate only a leaf fragment after comparing generated C. Never equate timeout with final access. |
| Driver packages, five files | package_run_build requests platform entry sources. Graph resolution and platform loading exchange package identities, source vectors and paths. | Keep graph ownership with the driver. Remove compiler dependence on the host build descriptor before reorganizing package loaders. |
| Driver targets, four files with includes | target.h and elf64_object.h combine target selection and object inspection with Linux and Windows target implementations. | Pass selected target metadata to inspection. Verify each target separately before concluding both platform definitions coexist. |

A second, indirect dependency runs through [MeoSourceBuild](../../../driver/common/source_build.h).
The host supplies prepare, readiness, default binding, validation and publication
callbacks. The compiler invokes a subset during generation. Direct-call counts
cannot infer their targets. Preserve [the existing lifecycle](phase-11-baseline.md#build-path)
when splitting these responsibilities.

## 11.3.4 — Interface contracts

These are migration constraints on existing interfaces. Introduce an internal
record only when its first consumer moves.

| Interface | Borrowed input and duration | Result owner and failure path |
| --- | --- | --- |
| Caller to compiler | Source arrays, paths, module contexts, descriptors and streams through the synchronous call | Caller retains its buffers and streams. Compiler owns scratch and arena. Both success and recovery release them once. No retained caller pointers. |
| Driver to resolver | Graph-scoped package keys, manifests, module bytes, provider callbacks and native source until generation ends | Context owns module and binding records. Detach loaders and identity references before freeing arena and graph. Never cache identities across runs. |
| Frontend to symbols and types | Source-backed tokens, syntax and type patterns in one context | Context owns interned types, specializations, diagnostics and source origins. Freeze resolved identities before consumers read them. |
| Analysis to lowering | Resolved receivers, argument order, effects, cleanup obligations and locations | Build owns these decisions. Lowering owns temporary order and exits. Preserve single evaluation, late weak checks and exceptional cleanup. |
| Lowering to C and driver | Typed bodies, reachable symbols, ABI metadata, temporary streams and native-use selections | Backend writes to supplied streams. Driver validates and publishes only successful output. Restore link-unit state and release merged arrays on failure. |
| Runtime to package and provider | Synchronous views expire at return. Pending native access requires owned operation storage and stable IDs. | Keep one release obligation. A conditional transfer changes it only on the declared result. Disarm and receive final acknowledgement before release. |

## 11.3.5 — Enforcement

The [push and pull request workflow](../../../.github/workflows/driver-regression.yml)
runs the production checker and its controls in an independent job. Local builds
retain the existing embedded-header check. Run the two commands above before
reviewing architectural changes.

The default policy allows dependencies within an owner. The core coordinates
frontend and sema. These components use the public API and shared declarations.
The backend consumes semantic results and runtime fragments. Driver code uses
the public API. The compiler layers can call allocate, equal, fail and locate.
The remaining cross-owner edges require exact entries. Unclassified compiler
directories, unlisted compiler units, unapproved edges, stale entries and
stale embedded declarations fail. Remove an entry when eliminating its use.
Review any addition with the producing owner, consumer, borrowed lifetime and
a focused test. Never replace the policy from an unreviewed report.

The [failing controls](../../../tests/harness/check_architecture.py) change only
temporary copies. They introduce a frontend driver include, an emission call,
a shared-state access, a shell launch, a runtime-to-emitter call inside a C
string and a package import. Further controls leave an obsolete exception,
change a Unicode table and stale the embedded header. The harness requires
the specific failures and removes its temporary directory on exit.

**Limits.** This is a lexical check of project-style C definitions at column
zero, literal includes, direct calls to known definitions, shared identifiers,
selected process-launch names and standard package imports. It does not expand
arbitrary macros, resolve shadowing, analyze all static variables, follow
function pointers or prove behavior of emitted C. Review indirect handoffs
and private state using the ownership tables above. Existing ABI, package
selection and memory tests remain necessary.

## 11.3.6 — Canonical inputs and freshness

| Artifact | Canonical source and owner | Regeneration and verification |
| --- | --- | --- |
| compiler/src/embedded_basic.h | [embed_basic.py](../../../scripts/embed_basic.py), stdlib/providers.toml, default-bindings.toml, package manifests, native/conversions.toml and provider module declarations | Run `python3 -B scripts/embed_basic.py`. Both the checker and build compare the checked-in header to render(). Keep the generated fallback separate from installed resolution. |
| unicode_case_data.h, combining.h, word_data.h, normalization_data.h | std.text and [Unicode 17.0.0 inputs](../phase-10/phase-10-unicode.md) including the license | Run `python3 scripts/generate_unicode_case.py UCD` then `python3 scripts/generate_unicode_extensions.py UCD`. Verify with `python3 tests/harness/run_unicode_conformance.py COMPILER CC UCD --verify-generated`. Review six LF-normalized fingerprints after a deliberate update. Fingerprints detect changes but cannot reproduce external data. |
| Compiler binary and installed stdlib | [source lists](../../../scripts/compiler_sources.py), host lists and staging in [build.py](../../../scripts/build.py), package sources and native input order | Follow [clean builds](phase-11-baseline.md#reproduction). Check revision, executable and complete installed manifest separately. The staging marker belongs to build.py. |
| Runtime C, generated declarations and executable | Runtime fragment headers, meo_string_sink.h, C emitter and selected package sources | Runtime string headers are currently edited directly. Use the [11.1 comparison](phase-11-baseline.md#observations) for emission, linking, runtime counters and preserved output. No new generator in 11.3. |
| Dependency report and historical evidence | Checker and current sources produce the report. The exception file is a reviewed policy. Historical results belong to their pinned installations. | Use --report with a new path. Compare edges and source changes. Never overwrite historical measurements to match a new candidate. |

## Verification and next steps

Windows x64, Linux x64 on WSL and Apple Silicon macOS passed sequentially.
All three produced the same LF report SHA-256
`2240625129f286eed9ffb3931c15af9a1c3bb703a8b42a9f1952bf70d205d11f`
and rejected all nine controls. The retained 11.1 sequence.exe on each host
compiled phase9_resolution_compiler.meo, rejected bad.meo and repeated the
original in one process. Both C outputs matched. Each return balanced tracked
allocations. Peak was 327,680 bytes and final live bytes were zero. macOS
leaks --atExit reported zero leaks for this sequence. The GitHub-hosted job,
external UCD regeneration, stress workloads, live TCP and 10.10 did not run.
No compiler or runtime implementation changed.

1. Start 11.4 with an internal lifetime boundary behind compiler.h. Include
   the [closure counter reproducer](phase-11-baseline.md#closure-reproducer)
   and repeat success, failure and cleanup checks after each migration.
2. Keep 11.5–8 in order. Establish source identities and diagnostics before
   splitting syntax, symbols and generics. Resolve [identifier policy](phase-11-rules.md#findings)
   independently of source movement.
3. For 11.9–13 extract the minimum resolved facts required by ownership,
   suspension and static checks before removing their C dependencies. Keep
   a single decision path until parity is demonstrated.
4. Revisit physical moves in 11.14–15 with a fresh graph. Keep 11.16–20
   downstream of reusable analysis and packaging evidence. No directory
   move is justified by the include graph alone.
