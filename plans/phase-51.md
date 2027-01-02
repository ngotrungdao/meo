# Phase 51 — Syntax consistency and rule ownership

**Status** — All four design decisions approved and implemented. See the
[verification record](#verification-record) for host coverage.
Follow the [rule hierarchy](../docs/language/principles.md#which-rule-governs)
and extend [Phase 50](phase-50.md) enforcement.

## Design decisions

The observed behavior is the pre-Phase 51 baseline. The approved column
defines the target for implementation, migration and regression tests.

| ID | Observed behavior | Direction and approval |
| --- | --- | --- |
| D1 | Exception words can be identifiers. At statement start `try`, `throw` and `rethrow` intercept calls or assignments. | Approved. Reserve all Meo keywords, including `final`, `own`, `weak`, `embed`, `alias` and all six exception keywords. Keep `value` and `object` contextual. |
| D2 | V1 accepts symbols and combining marks, with no normalization, and rejects leading Unicode decimal digits. | Approved. Preserve V1 exactly. Document and test it across all consumers. |
| D3 | Calls and ordinary parameters accept a final comma. Lambda lookahead and callable signatures reject it. | Approved. Every comma in a Meo list requires another item. Reject trailing commas everywhere, including imports and multiline lists. |
| D4 | Both `a as ? A` and `a as/*c*/? A` compile alongside `a as? A`. | Approved. Require contiguous `as?`. Reject intervening whitespace and comments. |

### Compatibility evidence

* D1 changes the name policy for `final` and the other reserved keywords. Preserve its
  value-only semantics and all write checks. Update the working guide and
  variables handbook during implementation. Split the [final-value tests](../tests/language/variables/final_tests.py)
  into reserved-name rejections for `int64 final()` and renamed positive
  fixtures retaining the original behavioral coverage. Report reserved
  names at their declaration, including module names. Test `value` and
  `object` as ordinary identifiers and generic bounds. Preserve the public
  [SQLite](../meow/packages/sqlite/src/sqlite/api.meo) result fields named
  `value`. Distinguish keywords from built-in members, tooling labels and
  the C keyword table.
* D3 affects the [selective import fixture](../tests/language/modules/projects/import_styles/main.meo)
  and the modules handbook. Accept `import geometry { Point };` and reject
  `import geometry { Point, };`. Keep positive coverage for multiple names.
  Point to the offending comma even across comments and newlines. Ignore commas
  inside comments, regular expressions and string text. Parse interpolation
  expressions normally. Never mass-edit source with a punctuation regex.
* D4 compares the end of the original `as` token to the start of `?` in
  the same source. Test spaces, tabs, CRLF, block and line comments,
  templates and multibyte prefixes. Preserve ordinary `as`, import aliases
  and space after `as?`. Point the diagnostic at the gap and show the
  contiguous spelling. Never discard comments through an automatic edit.

Keep braced bodies, named arguments with `=`, adjacent generic calls, non-nesting
block comments, switch arms without implicit fallthrough, and current import
rights. No new operators, nullable types, exceptions, evaluation order,
ownership conversions, ABI, public compiler API, source-map or protocol changes.
Escalate additional compatibility changes separately.

## 51.1 Reproduce and inventory before editing

The initial review compared current sources with temporary Linux ZIP probes
under WSL. These observations are baselines, not qualification of Phase 51.

* The [lexical sample](../docs/language/lexical.md#sample-program) fails at
  the top-level assignment. A module final and a template passed to `print`
  inside `main` produced `Có 23 đôi mắt.`. A bare template with a semicolon
  still failed. Test each failure independently so the first cannot hide others.
* Functions and methods rejected arrow bodies. Lambda recognition requires
  a block. Switch expressions accepted arrows. A three-arm statement printed
  only the matching arm without a break. Test explicit early break separately.
* `try();` failed while `int64 n = try();` worked with the same declaration.
  Reproduce with `throw`, `rethrow`, and a successful `catch` control.
  `int64 try = 1; try = 2;` failed at the write. Assignments to locals named
  `own`, `weak`, `embed`, `alias`, `final`, `finally`, `exception` and `do` worked.
* An unnamed file imported `std.console` but rejected `builtin.console`.
  A named module imported the legacy spelling successfully. Preserve all three.
* A trailing comma in `(int64 x,) { return x; }` failed before lambda body
  parsing. A call with a named argument and a trailing comma succeeded.
  A same-named caller local retained its value. A spaced generic call failed.
* Capture original error locations and text for `1 << 2`, `0o7`, `n += 1`,
  `do {} while (false);`, a nested comment and invalid expression bodies.
  Keep positive controls including a function named `do`.

Create one table of regression inputs and independent expected outcomes
keyed by decision and context. Include accepted, rejected and incomplete
forms. Share these inputs across CLI, LSP and editor tests. Do not derive
expected results from the implementation under test.

Before any restriction, compare baseline and candidate on tracked Meo files,
stdlib, examples, Meow packages, scaffolds, package and binding tools, generated
project outputs and negative fixtures. Inventory declarations, references,
module directories, manifests and public exports. Separate intended rejections
from migrations. Report external source breaks and ask before renaming public
APIs. Regenerate generated outputs from their owners.

## 51.2 Assign one owner per decision

Paths in the first column are relative to `compiler/src/frontend/` unless
specified. Keep lexical facts, contextual grammar and semantic checks distinct.

| Authoritative implementation | Contract and consumers |
| --- | --- |
| `lexer_vocabulary.h` | Extend the existing compiler data with spelling, role, reservation, context, supported status and handbook topic. Keep editor grouping separate from reservation. Derive consumers from these facts. Reference existing type and native metadata rather than restating type names. |
| `lexer.c` and its generated Unicode data | Own UTF-8 identifier boundaries, digits, comments, numeric prefixes, punctuation widths and binding powers. Expose the punctuation facts to tooling through the shared data. Remove any second operator inventory. Keep source ranges and longest match intact. |
| `parser_names.c` | Apply the reservation policy once to the lexer result. Route `parser_symbol`, module validity, package/project names and rename through it. Keep path restrictions and visibility rules with their existing owners. |
| `parser_statements.c` and declaration entry points | One classifier per ambiguous production, shared with lookahead. Preserve real exception syntax including parenthesized thrown expressions, handlers, cleanup and rethrow. Never retry a failed statement as a different successful construct. |
| Shared frontend list helper | Enforce one rule across parsing, probes and generic replay. A comma requires a following item. No per-list opt-outs. Individual productions retain delimiters, element types, role, arity and named-parameter rules. |
| `parser_expressions.c` | Own named labels, cast suffix consumption and explicit generic call adjacency. Share the adjacency predicate between bare and qualified names. Preserve source offsets inside templates. |
| `parser_headers.c`, `parser_switch.c` | Own unnamed import eligibility and arm syntax respectively. Preserve existing module resolution, switch flow, exhaustiveness, lowering and cleanup. No independent editor interpretation. |

Audit grammar-specific exceptions including native C names in
`parser_external.c`, reserved `final`, `Function`, flags `none` and `all`,
native annotations and ownership modifiers. An editor category is insufficient
evidence for reserving a spelling. Keep C keywords separate from Meo names.

## 51.3 Handbook and diagnostic work

Update primary pages first after decisions. Link related pages to the
authoritative section using the [documentation guide](../docs/internals/documentation.md).

| Primary page under docs/language | Required coverage |
| --- | --- |
| `lexical.md` | Runnable Unicode program with explicit console import, final, function and entry point. Mark expected stdout for the example runner. Describe identifier starts and continuations, contextual names, first comment close and semicolons. |
| `symbols.md` | Generate or validate links by supported spelling **and context**. Remove `do` as a loop and point `=>` to switch expressions. Keep `alias` and `Function` under closures. |
| `control-flow.md` | State that reaching the end of an arm exits the switch. Contrast explicit early break, loop continue and expression results. Link enum examples here. |
| `modules.md` | Show named and unnamed import matrix and link legacy spelling guidance. |
| `functions.md`, `closures.md`, `generics.md` | Link to the universal comma rule in `lexical.md` from these pages and from modules, types and control flow. Show label evaluation without assignment and adjacency versus comparison. |
| `interfaces.md`, `exceptions.md` | Define cast spelling and exception contexts respectively. Cross-link weak absence, migration and keyword rules without restating them. |

Replace manual additions in `scripts/check_docs.py` with compiler-backed
inventory and topic checks. Today a word on the wrong linked row can pass.
Extend `scripts/check_doc_examples.py` to catch unmarked complete samples,
with explicit fragment and fixture handling. Exercise negative controls in
`tests/documentation/handbook.py` for wrong targets, missing examples, stale
commands, invalid samples and misleading unsupported spellings.

Report the first real error with path, line and source span. Diagnose octal
prefixes in numeric scanning. Diagnose shift and compound assignment attempts
where the grammar knows the context. Recognize unsupported loop and arrow
body shapes without rejecting calls named `do` or switch arrows. Suggest
simple reassignment only for safe simple names. Never duplicate a receiver
or index with side effects. For spaced generics give a hint only on a failed,
unambiguous call shape. Preserve comparisons, nested generic closers, native
pointer annotations, `?.`, `??`, `??=`, comments and strings. Update rejection
expectations and the diagnostic source map together.

## 51.4 Parser and tool parity

* **Lists.** Trace `parser_arguments`, ordinary/method/constructor parameters,
  named groups and both sides of their closing brace, `parser_starts_lambda`,
  task lambdas, and callable signatures in `parser_declarations.c`,
  `parser_generics.c` and `parser_constraints.c`. Test empty, singleton,
  multiple, trailing, doubled and missing separators. Include generic
  instantiation, imports, enum members, switch expressions, native declarations
  and type arguments. Reject trailing commas before every closing delimiter,
  including both `f({int64 x,})` and `f({int64 x},)` in declarations.
  Check multiline forms and trivia. Keep valid separators between items.
* **Names.** Test declarations, reads, writes, calls in both positions,
  fields, methods, parameters, labels, aliases, imports and project names.
  Test Unicode decimal starts, Vietnamese composed and decomposed forms,
  supplementary characters, malformed UTF-8, symbols and combining marks.
  Keep spelling identity, private-name behavior and the existing Unicode
  decimal data version. Check regeneration is reproducible.
* **LSP.** Keep compiler analysis authoritative. `driver/lsp/lsp_rename.c`
  already calls `meo_valid_module_name` and validates a trial edit. Preserve
  collision checks, privacy, scope, labels and safe rejection of ambiguous edits.
  Check diagnostic parity, UTF-16 ranges after multibyte text, completion,
  hover, definition, references, rename, repair and cancellation on unsaved
  documents. Exclude URI encoding logic from identifier policy.
* **Debugging.** `driver/debug/debug_evaluate.c` currently treats every high
  byte as a possible identifier start. Reuse the bounded source-name scanner
  for watch roots and fields. Keep ASCII generated C names, length limits,
  safe watch grammar and map lookup separate. Never pass arbitrary Meo
  expressions through to LLDB. Test breakpoints, stepping, locals, hover,
  watches and invalid names via native DAP. Compare mapped lines for Unicode,
  templates, switches, closures and thrown exceptions. Verify failed rebuilds
  preserve the prior executable and matching map.
* **VS Code.** Regenerate TextMate from `scripts/generate_meo_textmate.py`.
  Replace hand-maintained word and identifier approximations where the
  compiler data can express them. Test keyword boundaries, contextual words,
  templates, comments, casts, generic comparisons and supported arrows.
  Keep highlighting advisory. Route diagnostics, rename and debugging through
  LSP and DAP. Check snippets, packaged VSIX and both extension hosts.

## 51.5 Enforcement and acceptance

1. Extend `compiler/rules/owners.json` and `tests/infrastructure/check_rule_owners.py`.
   Record producers and allowed consumers. Mutation tests must detect shadow
   keyword lists, a local override after calling the owner, divergent lambda
   lookahead, changed operator width, a stale grammar and a wrong handbook
   topic. Run architecture checks and review new edges individually.
2. Add real `meo create cli` projects under existing CLI and syntax harnesses.
   Build and run from the project directory, assert output and status, inject
   each invalid edit, verify rollback, repair and rerun. Compare debug and
   release. Include allocation-failure, rejection and cancellation cleanup,
   zero live tracked allocations and unchanged ownership and final checks.
3. Run the quick tier first, then focused syntax, full rejection, generics,
   exception, ownership, final, stdlib, Meow create/build/run, package,
   LSP, debugger, editor and distribution tests. Run Windows x64 and WSL
   Linux sequentially. Record experimental macOS arm64 separately before
   any shared pin update. Stop on alarms. Exclude stress, live TCP and
   10.10 unless explicitly requested.
4. Require the following checks in addition to the host suites. Use the
   qualified host compiler in place of the Windows path on other hosts.

```text
python tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/infrastructure/check_architecture.py
python -B tests/infrastructure/check_rule_owners.py
python scripts/check_docs.py
python -B tests/documentation/handbook.py
python -B scripts/check_doc_examples.py --compiler dist/meo.exe
python tests/language/variables/final_tests.py --compiler dist/meo.exe
python tests/stdlib/packages/installed_packages_tests.py --compiler dist/meo.exe
```

5. Record per-host commands, versions, passed, failed, skipped and unsupported
   groups, decision approvals, corpus differences and migration notes here.
   Close only with no unexplained acceptance changes, no duplicate rule
   owners and matching tool results. Update status and roadmap from evidence.
   Keep Meow separate. Refresh its development pin only through the existing
   qualified three-host process with rollback and cleanup.

## Verification record

The Phase 51 branch implements D1–D4. The original observations above
describe the earlier grammar. Follow the [migration guide](../docs/guides/migration.md#phase-51-migration).
The compiler, editor and fixtures were tested at `b71760e8`.
The verification notes and combined pin are recorded separately from the
host builds that produced those binaries.

* The vocabulary header supplies reserved categories and punctuation widths
  and precedence. `parser_names.c` consumes the word categories. Module and
  project checks and LSP trial renames reuse name validation. Native C symbol
  strings and generated C identifiers retain their separate contracts.
* The shared `take` helper rejects a consumed comma before a closing
  delimiter, including during lookahead and replay. The expression parser
  checks cast token ranges and generic adjacency. A spacing hint requires
  a scalar type and a call shape, preserving ambiguous comparisons.
* The source identifier header serves both the lexer and safe debugger
  paths. TextMate and VS Code word selection share a generator that reads
  the same Unicode digit data. The editor never grants syntax acceptance.
* Renamed colliding declarations, including generic `copy` helpers, the
  package tool's file-copy helper, and the C export and alias fixtures.
  Updated their consumers. Retained `new Type.copy(...)`, flags members,
  and the public SQLite `value` fields. The import fixture now has a
  separate rejection test. There were no stdlib source edits.
* Structural negative controls check reserved vocabulary use, comma
  bypasses, independent rename restrictions and debugger scanner drift.
  The [quick project](../tests/language/syntax/syntax_contract.py) checks
  output, rejected edits through check and build, rollback and repair.

### Linux through WSL

Built with `scripts/build.py --clang /usr/bin/clang` in an isolated LF
checkout and used a candidate `MEOW_PIN`. Ran the checks listed above
with host paths. Passed 49 quick groups, nine frontend analysis probes,
772 rejection cases, 517 accepted and 1,378 rejected generic cases,
final-value and allocation checks, installed stdlib, class copying, buffer
borrows, runtime owners, native conversion and resource alias cleanup.
A library created with `meo create lib opt` built and ran its migrated C
consumer. UTF-8 streaming and the ownership factoring project passed.
Meow bootstrapped and rebuilt from its verified cache. The shared package
tool built successfully.

LSP rename, navigation, cursor and presentation passed. LLDB evaluation,
maps and source locations passed. The paused allocator ledger was unchanged.
VS Code asset and command checks passed with a local Node 22.14.0 runtime.
The example runner passed 49 stdout and six diagnostic cases, classified
97 fragments and skipped 25 explicitly marked prerequisites.

### Hosted qualification and shared pin

[CI run 53261034313](https://github.com/ngotrungdao/meo/actions/runs/53261034313)
passed all six quick and installed jobs. Windows x64, Linux x64 and
experimental macOS arm64 built the compiler, package tool, binding author
and Meow. The installed jobs exercised clean ZIPs with one PATH entry,
project creation and execution, rollback, LSP including rename, bundled
LLDB DAP and both installed VS Code hosts. The first macOS editor attempt
timed out restoring text after formatting. A rerun of that job passed
with the same binaries and unchanged Undo assertion. The cause of the
intermittent failure remains unknown.

Each host record was taken from its qualified ZIP. Verified the source
fingerprint, seed identity, 147 compiler and stdlib file hashes per host
and the recorded toolchain hashes. The combined pin rebuilt Meow in WSL
from the extracted Linux compiler and again from its cache with one rollback.
Use the matching bundled toolchain when bootstrapping from these seeds.

Windows verification used clean hosted runners. The previously quarantined
local candidate was never executed. No stress, live TCP or historical 10.10
rerun was performed. No release was published.
