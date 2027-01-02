# Phase 48 — Explicit absence and initialized embedded children

**Development checkpoint with stdlib 73.** Windows x64, WSL Linux x64 and
experimental macOS arm64 passed targeted initialized-child, final, LSP,
debugger, distribution and Meow checks. Installed VS Code was exercised on
Windows. This checkpoint covers development workflows. Release gates remain separate.

## Qualification progress

The final Windows and WSL Linux pins each passed 544 runtime cases and
15 debugger groups, including shared-package debugging. The 48 quick groups
passed on Linux and across Windows reruns after refreshing the pin.
The installed-package tests, CLI promotion matrix and rejection diagnostics
also passed on both hosts. Windows exercised console and process adapters,
the CLI fault tier and the installed VSIX. Linux exercised the C and C++
export consumers and sanitizer checks. The macOS arm64 run covered the
compiler build, parser regressions, initialized children, final values,
LSP cursor checks, LLDB evaluation and tasks, source maps, bootstrap,
shared package and binding tools, Meow sessions and distribution verification.

The runtime runs excluded 16 stress and five TCP/socket-related cases.
The separate Windows process harness ran its bundled child-exit race
stress case. It passed. Live TCP and the 10.10 rerun were excluded.
Installed editor sessions on Linux and macOS, physical devices and release
qualification are outside these results.

The initial record adapters caught `ConversionError` and failed the zero-allocation gate.
The replacement adapters consume the native parser status directly. Both
`string_parse_int64` and `conversion_parse_noalloc` passed with zero allocations on Windows x64,
WSL Linux x64 and experimental macOS arm64. Windows and Linux also passed
all nine context probes. A separate heap-backed input test verified that only
input construction allocates. The caught-conversion regression verifies
cleanup after a handler falls through, including single and persistent
allocation failures. The flow analysis keeps package method exceptions open
so that lowering cannot discard a reachable cleanup path. The CLI regression covers successful zero, malformed text,
signed and unsigned overflow, and the signed lower bound. The pin identifies a development
checkpoint only. Do not promote it to a release. See the [language contract](../docs/language/nullable.md#phase-48-contract)
and [Meow adoption](../meow/plans/phase-48-adoption.md). Prefer fewer rules
over fewer keystrokes. Keep the compiler, runtime, Meow and editor separate.

## Documentation gate

Before changing executables, sources, tests or generators, update the language
reference, ownership, concurrency, interop, library, tooling and migration
guides, product roadmaps and plans. Distinguish the target contract from
runnable baseline examples. Check navigation and examples against the baseline.
At cutover promote the target rules, migrate examples and run the checks again.
Keep past phase records and their observed results intact.

## Decisions and non-regressions

1. Remove user-declared nullable value types recursively. Include every scalar
   width, bool, char4, string, enums, flags, records, callable signatures,
   generic patterns, aliases, fields, finals, parameters, results, collections,
   tasks, isolates and channel payloads. Preserve native pointer contracts.
2. A potentially skipped value expression must resolve via `??` or `?? throw`
   before ordinary use. No silent default, implicit promotion or conversion
   to a generic argument. Evaluate the left once and the fallback lazily.
   A skipped void call or guarded store has no effect. Explicitly discarding
   a method result as a statement does not manufacture a value.
3. Use ordinary operation-specific non-generic records. No out parameter,
   generic record, Option type, compiler-generated success proof for ordinary
   records or exception swallowing. Keep ReceiveResult's separate proof.
4. Require every embedded class field to hold a real child on every normal
   constructor exit. Allow explicit declaration construction and constructor
   initialization. Reject clearing and ownership cycles. Replacement preserves
   the old tree until the new tree can commit. Removal from a collection
   removes the entry. It cannot create an empty field or hole.
5. Keep `this` weak in ordinary methods. Preserve constructor initialization
   access and existing checked receiver rules. No new keyword, hidden lifetime
   extension, retain across suspension or implicit expiry exception.
6. Require `&` only for a direct owned or embedded observation. Guarded
   traversal, weak getters and weak slots already provide observations.
   Never project twice. Retain argument, return, capture and temporary
   restrictions including Set operands, switches and generics.

### Receiver identity and records

Keep guarded traversal for embedded children, including `sets[0]?.count()`.
Even a permanently occupied slot can change identity after selection. Stage
the original weak receiver, run each argument once, then skip dispatch on
expiry. Never retarget a replacement or retain a strong alias.
Keep record construction and consumption in top-level adapters. Methods
use ordinary statuses or throwing APIs. Embedded native resource descriptors
retain their own open/close protocol. A closed descriptor is distinct from
a missing managed child.

## Implementation sequence and rule owners

| Stage | Decision owner | Consumers and tests |
| --- | --- | --- |
| 1. Type spelling | Shared frontend type parser | Route declarations, delayed generic bodies, aliases, signatures, collection shapes and nested positions through one suffix check. Keep `?.`, `?.[`, `?.(`, `??`, weak `??=`, `as?` and native contracts distinct. Point at the suffix. |
| 2. Construction | Class semantic validation and existing control-flow analysis | Lower declaration initialization through the existing constructor assignment path. Check base before derived, each overload, branches, returns, loops, exceptions, finally, implicit constructors, specialization, early reads and escape of partial objects. Reject unconditional recursive construction. Test recursive data via a list of children or weak back-links. |
| 3. Expression use | Resolved semantic expression analysis | Classify result as ordinary, possibly skipped value, weak observation or statement. Validate at every consumption site before lowering, including inferred calls, interpolation, conditions and switch arms. Reuse ownership, projection, final-write and channel-proof owners. No second decision in C emission. |
| 4. Storage and runtime | Type layout and existing cleanup planners | Remove public nullable storage and its generic eligibility. Keep transient presence separate from storage. Stage managed strings, records and weak handles once. Preserve failure cleanup, weak revalidation, native release contracts and checked arithmetic. Exercise nested callbacks, cancellation, copy and replacement failure. |
| 5. Packages | Each package owns its result contract | Migrate stdlib, tools, Meow, packages, examples, templates, fixtures and generated source inputs together. Regenerate embedded sources, update revision, providers, package manifests and distribution. Never patch generated C by hand. |
| 6. Consumers | Compiler analysis and debug metadata | LSP and VS Code consume semantic facts. DAP consumes stopped values and compiler layouts. Verify original source spans and type presentation before publication. |

Record new decisions and their consumers in `compiler/rules/owners.json`.
Review architecture edges separately. Do not remove generic, ownership,
native, task, channel or record restrictions as a side effect of dropping
nullable storage. Never leave a permissive compiler mode in a published build.

## Migration and verification

- Inventory production sources and generated fixtures separately. Replace
  absent business data with explicit flags/statuses, preserving valid zero,
  false, empty text, empty JSON keys, SQL NULL and missing map keys. Never
  rewrite an unknown default to zero or an empty string automatically.
- Keep the last qualified compiler and package set available until candidate
  seeds can build Meow and the shared package tool. Test old binaries only
  against their matching stdlib. Publish matching pins with bounded rollback
  and cleanup. Installed Meow uses its bundled compiler directly.
- Create real projects with `meo create cli`. For each negative edit verify
  `check`, release and debug build, run rejection, debug launch rejection,
  first span, prior executable preservation and repair. Cover stored and
  inline expressions, nested generic aliases, specialization reuse, imports,
  custom indexing and named arguments. Retain all Phase 47 proof/role
  regressions. Derive new expectations for `int64?` and `Channel<T?>` cases
  without editing historical observations.
- Test successful delivery of zero, false, empty text and explicit missing
  data versus Empty, Closed, Expired and cancellation. Verify channel snapshot
  isolation, loop and branch proof identity, atomic, unsafe, async and isolate
  restrictions. Include managed cleanup on allocation failure at each point,
  zero tracked allocations and immediate stop on alarms.
- LSP must handle unsaved invalid, repaired and reopened documents, Unicode
  ranges, hover, completion, rename, definitions and warm cache invalidation.
  DAP checks live, replaced and expired targets, task pages, stale handles,
  failure before launch and no evaluation of effectful watches.
  Install the VSIX and repeat CLI and Meow workflows on actual supported hosts.
- Run documentation, architecture, ownership registry, final values,
  quick, affected full suites, installed packages, binding and package tools,
  distribution and pinned rebuilds. Windows x64 then WSL Linux x64, separately
  qualify experimental macOS arm64. Record failures, exclusions and skipped
  editor hosts. No stress, live TCP or 10.10 without explicit authorization.
  Stable status and pin publication require actual candidate evidence.
