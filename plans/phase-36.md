# Phase 36 — Language rule clarity, compiler consistency and handbook navigation

> **Status:** completed · **Authority:** work order · **Owner:** language, compiler and documentation

## Implementation record

The user settled Decision A before implementation. **Only values and weak
references may be passed to ordinary Meo functions and methods.** This
supersedes the preservation recommendation below. The original observations
describe the previous compiler. An embedded field is still a slot even
through `?.`. Bind `Item w_item = this?.e_item;` before `use(w_item);`.
A receiver remains separate. Indexed weak results, construction in fresh
owning slots and explicit native contracts keep their existing semantics.

The [project regression](../tests/language/ownership/arguments.py) covers ordinary,
method, generic, callable and constructor arguments, collection operations,
analysis and lowering, published outputs, LSP edits and allocation failures.
Native report analysis now checks scalar and layout borrows even when the
argument is a field or another expression. Previously the Windows reproducer
returned 0 in check and 1 on build at line 8. A mutable local remains the
supported copyback destination. Existing C signatures, ABI and standard
library revision 70 remain unchanged. Rebuild callers with the updated
packages. This breaks source compatibility for direct embedded arguments.

### Verification results

Windows x64 ran first, followed by a fresh Linux x64 installation under
WSL. Both passed the quick tier, including command projects, the new
navigation checks and the three-case call subset. Full results follow.

| Check | Windows | WSL Linux |
| --- | --- | --- |
| Phase 36 project, 24 rejected forms, output preservation, repair, LSP and cleanup | Pass | Pass |
| Installed library, native types and lifetime, Phase 23, regex, channel and final suites | Pass | Pass |
| Phase 32, 33 and 34 projects plus allocation audits | 88 + 92 + 163 passed | 88 + 92 + 163 passed |
| Selected runtime smoke probes, including weak returns and optional dispatch | 28 passed | 28 passed |
| Architecture, distribution, links, documentation controls and benchmark fixtures | Pass | Pass |
| Executable documentation | 49 output and 6 rejection cases passed | 49 output and 6 rejection cases passed |
| Generated handbook, links, punctuation and selected anchors | 116 pages passed | 116 pages passed |

Two initially failing native fixtures used the wrong boundary. The imported
C array now borrows an owning list local. The lifetime fixture resizes
the buffer at its owner and tests rejection of scoped forwarding to an
export separately. Both suites passed again. The distribution uses the
regenerated embedded sources. No test failure remains in the above groups.

The note service, lettering, Workbench and replay passed source analysis
in temporary projects with current package sources and generated Nuklear
bindings. The first staging attempt lacked those declarations and replay
also needed the companion view. These were source checks only. Existing
app vendor trees were incomplete or stale, so native desktop builds and
interactive sessions remain unverified. Per host, 25 prerequisite-dependent
examples were skipped and 106 excerpts were classified separately. Stress,
live TCP, the 10.10 rerun and macOS were outside this run. Platform support
and release holds are unchanged.


### Navigation review

The [fixtures and protocol](../tests/documentation/navigation/README.md) preserve
the baseline reader, reviewer report, original order, answers, hashes and
logs alongside both new sessions. The source base was
`0574f75b9cc54cfc74ee8fe74ee4fe0e87086755` with a pending roadmap edit.
The two new readers used the same measured snapshot, separate sessions
without prior conversation, the default inherited model and no explicit
sampling overrides. Exact sampling parameters were unavailable. Neither
reader received the key. The reader instructions in the protocol include
the command syntax and scope. Both runs used all questions in order.
The variants are a separate test of transfer to unfamiliar wording.

| Measure | Original baseline | Retest | Variants |
| --- | ---: | ---: | ---: |
| Complete answers to the questions asked | 47/50 | 50/50 | 10/10 |
| Partial / wrong / unanswered | 3 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |
| Resolving citations / unsupported citations | 75 / 0 | 60 / 0 | 13 / 0 |
| First tagged lookup included a cited page | 46 | 40 | 8 |
| First tagged lookup overlapped a cited passage | 38 | 34 | 8 |
| Tagged lookup reached original rubric destination | 49 | 44 | 9 |
| Median lookups / pages retrieved / pages cited | 3 / 2 / 1 | 2 / 1 / 1 | 2 / 1.5 / 1 |
| Lookups including orientation / empty | 131 / 9 | 88 / 5 | 29 / 2 |
| Shared orientation / distinct handbook lines | 2 / 1491 | 3 / 999 | 3 / 568 |
| Returned characters including labels | 134893 | 100696 | 44197 |

Review used the required question parts and cited evidence. Extra examples
in the reference answers were optional. For example, Q19 asked whether null
could be searched or removed and whether resizing could populate weak
slots. The reader answered both but omitted the optional capacity analogy.
Q12 distinguished list mutation from native copyback. Q5 gave both weak
bindings with correct receiver syntax. The earlier partial assessment
concerned the then-accepted direct embedded calls. The variant answers also
covered reservation, mutation after removing `final` and transfer on failure.
Each cited range overlaps retrieved evidence. The counts describe these
readers only. They do not measure tokens, attention or model accuracy.

**Two targets missed.** The first-page count fell six below target and
first-passage count nine below target. The reader shared its first query for
38 questions versus 33 previously. A single headings query across memory
accounts for five passage misses (5, 7–10). Broad combined searches missed
the relevant passages for 15, 22, 30, 35, 40 and 44. Q4 and Q34 found
related text before a narrower source. First searches for Q23 and Q36–37
returned nothing. One empty orientation query tried the questions path
outside the reader's corpus. Original destination misses were 10, 24, 26,
29, 34 and 47. The answers used ownership, interfaces, atomic, tasks,
readiness and platform pages respectively. For variant 4 the atomic page
also replaced the original class destination. Preserve both destination
metrics when comparing later work.

Only Q27 (nine lookups on native effects and blocking), Q37 (six on
conditional transfer versus release) and variant 1 (six on weak receiver
syntax) took more than five lookups. These were discovery issues. After
measurement we added an inline ownership example and direct routes for
closures, unsafe lifetimes and native consumption, expanded the contextual
index and clarified list swapping. Those follow-ups are unscored. On the
next review report individual and grouped first queries separately and
keep the original totals for comparison. Do not assume a shorter search
session improved first-hit accuracy.


## Objective

Make the hardest questions from the [Phase 35 handbook](../docs/README.md)
answerable from a primary reference and a tested example. Make the compiler
give the same answer about native argument eligibility in analysis and builds.
Keep the topic layout and use the same navigation for people and AI.

Follow [AGENTS.md](../AGENTS.md), the [V1 hierarchy](../docs/language/principles.md#which-rule-governs)
and [handbook maintenance](../docs/internals/documentation.md). Track progress
in the [roadmap](../docs/roadmap.md). The explicit argument decision above is the only approved rule change.
Do not add implicit borrowing, introduce collection methods, expand C pointer
eligibility, change the ABI or raise the library revision.

## Evidence and priorities

One fresh agent answered 50 questions in a single session using the handbook
and repository entry points. The reviewer checked citations, consulted source
and fixtures, and exercised ten questions in disposable CLI projects on
Windows x64 and WSL Linux x64. This is a baseline for comparison. It does
not establish general model accuracy or improvement over the former layout.

| Measure | Baseline | Proposed target for the original set |
| --- | --- | --- |
| Complete / partial / wrong or missing | 47 / 3 / 0 | 50 / 0 / 0 |
| First tagged lookup returned a page later cited | 46/50 | At least 46/50 |
| First tagged lookup touched a cited passage | 38/50 | At least 43/50 |
| Median lookups / pages returned / pages cited per question | 3 / 2 / 1 | At most 3 lookups and 2 returned pages, with enough evidence for every claim |
| Citation locations resolving within the files | 75/75 | All resolve, with independent review of meaning |

The reader made 131 lookups including two orientation reads. Nine searches
returned nothing. It retrieved 1,491 distinct handbook lines out of 19,394.
Treat returned text as a measure of retrieval volume. Token consumption and
attention were not measured. A broad search can find a page by accident.

| Priority | Work | Depends on |
| --- | --- | --- |
| P0 | 36.1 Preserve evidence and resolve the embedded-argument policy | Start here |
| P0 | 36.2 Align native argument diagnostics | Baseline reproducer, independent of the ownership decision |
| P0 | 36.3 Document borrowing, finality and mutation | 36.1 decision for disputed rows, 36.2 for native examples |
| P1 | 36.4 Complete the built-in collection reference | Existing method inventory and 36.3 terminology |
| P1 | 36.5 Explain cross-topic rules and command guarantees | Can proceed alongside 36.2–36.4 |
| P1 | 36.6 Add keyword, operator and symbol navigation | Stable topic headings |
| P2 | 36.7 Connect rules to enforcement and tests | Source and test mapping from each preceding step |
| P2 | 36.8 Repeat the navigation benchmark | Frozen question set and completed handbook changes |
| Release | 36.9 Verify and report | All preceding work |

## 36.1 Preserve the baseline and settle the ownership question

- [x] Before cleaning build output, recover the original `questions.txt`,
  `answers.tsv`, `log.jsonl`, `report.md` and `walk.py` from the ignored
  `dist/navigation35/` directory. Preserve a sanitized, versioned question
  set, rubric and baseline under `tests/documentation/navigation/`. Keep
  answers and reviewer notes outside the reader's permitted search scope.
  Strip local paths and record the source revision and handbook file hashes.
  If an artifact is unavailable, identify the missing evidence and label a
  reconstructed run separately.
- [x] Freeze the 50 IDs and record each required subanswer, authoritative
  topic, accepted alternatives, known uncertainty and applicable regression.
  Reconcile the original grading against the rubric before rerunning.
- [x] Compare [ordinary parameters](../docs/language/type-capabilities.md#parameters-and-results),
  [ownership](../docs/memory/ownership.md#ownership-and-lifetime), the
  [class rules](../docs/language/classes.md) and `require_explicit_reference`
  in [specialization analysis](../compiler/src/sema/sema_specialization.c).
  Inspect the relevant earlier approval and regression evidence before
  deciding that accepted syntax is intended.

### Decision A — Does a direct embedded field read satisfy a weak parameter?

Assume an ordinary Meo function `void use(Item w_item)` and a class field
`Item e_item`. These are observed results from the benchmark.

| Call | Observed behavior | Question being tested |
| --- | --- | --- |
| `use(s_item)` | Rejected | Strong local crossing a call boundary |
| `Item w_item = s_item;` followed by `use(w_item)` | Accepted | Explicit observation |
| `use(s_holder.e_item)` | Accepted | Embedded field read through a strong receiver |
| `use(this?.e_item)` | Accepted | Embedded field read through a weak receiver |
| `use(this.e_item)` | Rejected | Incorrect receiver access, before argument eligibility |

**Original recommendation (superseded):** if the earlier approvals permit it, preserve direct
embedded field reads as non-owning observations and keep the explicit weak
local requirement for strong owners. Explain empty slots and expiry. If the
approved rule requires a named weak view for embedded reads as well, inventory
affected standard packages, applications and examples before proposing the
breaking change. Ask for explicit approval for any V1 change. Continue
independent work while this question is open.

**Exit:** Each disputed case has a tested observation, an authority and a
disposition. Pending choices stay visible in planning and block only their
dependent assertions and final sign-off.

## 36.2 Fix the native argument discrepancy

### Reproduce before changing the compiler

Create a fresh project with `meo create cli nav`. In `nav/src/nav/main.meo`
use the following source unchanged. Run each command from `nav`.

```meo
module nav;
import std.console { print };
extern "C" void change(c_inout int64 v_num);
record Row { int64 v_id; }
void main() {
    Channel<Row> s_ch = new Channel<Row>(1, 65536);
    final Row v_row = Row(1);
    unsafe { change(v_row.v_id); }
    print(v_row.v_id);
}
```

| Command | Observed on both hosts | Required semantic result |
| --- | --- | --- |
| `meo check` | Exit 0 | Reject the field at the argument |
| `meo build` | Exit 1, line 8 | Reject before C generation |
| `meo build --debug` | Include in regression | Same source location and reason |
| `meo --emit-c src/nav/main.meo nav.c` | Rejected | Same reason, preserve previous C output |

The observed diagnostic is `C pointer argument requires a matching non-null local`.
A mutable record field also failed. A separate final scalar local failed with
a final-write diagnostic. Preserve that distinction. A supported writable
local needs a real matching C provider for a successful build and run.

### Investigate and implement

- [x] Add a failing regression first. Start from a successfully published
  program with a known output. Save the executable and emitted C bytes.
  Verify the exact project, working directory, command status, first
  diagnostic, path and argument location. Demonstrate the pre-fix mismatch.
- [x] Trace `arguments` in [sema_specialization.c](../compiler/src/sema/sema_specialization.c),
  `bind_native_arguments` and `validate_native_local` in
  [sema.c](../compiler/src/sema/sema.c), and the native argument path in
  [C lowering](../compiler/src/lowering/emit_c_construction.c). The
  report-mode branch currently filters on `input->kind == VARIABLE`.
  Verify where the field bypasses checking before changing that condition.
- [x] Classify each supported parameter contract before requiring a local.
  Reuse shared semantic validation after argument binding and generic
  resolution. Preserve source evaluation order and first-error precedence.
  Avoid a blanket rejection of all non-variable expressions. Keep C emission
  responsible for representation, address formation and copyback.
- [x] Exercise analysis through the editor path as well as CLI check, build,
  run and raw emission. Require agreement on semantic errors. Header,
  toolchain and link failures remain build-specific.
- [x] For each failing replacement verify that previous artifacts are intact
  and `meo run` never launches stale output. Exercise rejection, allocation
  failure and recovery in a later valid build. Require zero tracked live
  allocations and no retained state across compiler invocations.

### Native regression matrix

| Dimension | Cases to distinguish |
| --- | --- |
| Direction and writability | Read-only input, writable input/output, mutable local, final local, captured snapshot |
| Expression | Local, final and mutable record fields, class field, indexed element, temporary, literal, parenthesized expression |
| Type and presence | Matching and mismatched scalar, C integer alias, exact layout identity, nullable local, literal null where permitted |
| Separate native contracts | Resource borrow, erased pointer, arrays, strings, owned output and consuming parameters |
| Resolution | Positional and supported named arguments, wrappers, used generic specializations, imported declarations |

Derive expected outcomes from the approved [native types](../docs/interop/native-types.md)
and [resource contracts](../docs/interop/native-resources.md). Cover each
distinct validation path with a positive and a negative control where possible.
Never manufacture a temporary writable local to make a rejected call compile.

**Exit:** The reproducer fails consistently on both hosts. Valid controls
run and demonstrate the expected copyback. No public API or ABI change.

## 36.3 Make ownership and finality explicit at the point of use

- [x] Put the ordinary-call matrix in [type capabilities](../docs/language/type-capabilities.md#parameters-and-results).
  Link directly to it from [ownership](../docs/memory/ownership.md),
  [functions](../docs/language/functions.md) and [classes](../docs/language/classes.md).
  Include local and static roots, weak locals and parameters, embedded class
  and collection fields, weak receivers, private prefixes and generic calls.
  Separate receiver syntax, argument legality, lifetime and copy behavior.
- [x] For Q5 show accepted and rejected calls side by side after Decision A.
  Test whether arguments execute when a receiver starts absent or expires
  during evaluation. Explain the difference between an optional call and
  passing the result of an optional field read to an ordinary call.
- [x] For Q10 put initialization at declaration, permanent ownership,
  prohibited owner returns and the caller-owned result pattern together.
  Link to the [migration example](../docs/guides/migration.md).
- [x] For Q12 extend [final values](../docs/language/variables.md#final-values).
  Use a channel-eligible record with a scalar and an embedded list. Show
  successful list mutation and count, rejected scalar assignment, rejected
  binding reassignment, copying to a mutable value, and native pointer
  eligibility. Distinguish a final binding from a final field declaration.
- [x] Add tests for nested value writes, `??=`, receiver mutation, mutation
  through a weak view and writable native arguments. Cross-link
  [records](../docs/language/records.md) and [native types](../docs/interop/native-types.md)
  to the governing rules. Retain the existing final regression suite.

**Exit:** Q5, Q10 and Q12 have direct answers with executable examples.
Every rejection explains the actual violated rule and shows a legal alternative.

## 36.4 Publish an exhaustive built-in collection reference

- [x] Inventory the method table in [expression analysis](../compiler/src/sema/sema_expressions.c),
  special validation paths, indexed reads and writes, iteration, constructors
  and applicable type capabilities. Compare with lowering, runtime and
  [collection fixtures](../tests/language/generics/collection_arguments.json). Record omissions or
  mismatches separately from proposals for new functionality.
- [x] Organize [collections](../docs/language/collections.md) by List, Map
  and Set. Provide an alphabetical lookup table linked to detailed sections.
  Distinguish built-in methods from ordinary standard library functions.
  Give each operation one primary description.
- [x] For each operation list signature, result, receiver and operand roles,
  supported value, nullable, weak and embedded combinations, evaluation
  order, expiry, index or key failure, effects on iteration and cleanup.
  Share rules across rows where identical. Document optional receiver
  behavior and which failures are compile-time versus runtime.
- [x] For Q19 show that `reserve(n)` changes capacity without creating
  entries. Show a rejected `resize(2)` and a successful live insertion.
  Contrast search and removal of null with attempts to store it.
- [x] Include nullable map keys, dynamic expiry, embedded replacement,
  identity lookup, set algebra destinations, aliasing and failed updates.
  Connect iteration mutation rules to [iteration](../docs/language/iteration.md).
- [x] Add a coverage check comparing documented receiver/method pairs to
  compiler declarations and explicitly reviewed special operations. Fail on
  missing or extra entries and test the checker with a deliberately missing
  row. Keep expected semantics in tests independent of generated listings.

**Exit:** Every public built-in collection operation has an entry or a
reviewed explanation of its separate home. Unsupported resizing is searchable.
No new method is added to satisfy an example.

## 36.5 Resolve the remaining cross-topic questions

For each row, put the rule at its primary destination. Use a short example
and link back from the other topic. Preserve exceptions and negative cases.

| Question | Primary destination | Worked contrast and evidence |
| --- | --- | --- |
| Q7, Q9 | [Functions](../docs/language/functions.md) and [copying](../docs/memory/copying.md) | Initial absence versus expiry during argument evaluation. A live derived instance copied as its base throws, while narrowing to the exact derived type succeeds. |
| Q22 | [Iteration](../docs/language/iteration.md) | Updating an existing value versus structural mutation through an alias. Include embedded replacement and automatic weak expiry. |
| Q24 | [Interfaces](../docs/language/interfaces.md) | Apply the same compatibility check to `is` and switch patterns. Show a proof lost on assignment or capture. Link from switch syntax. |
| Q26 | [Atomic blocks](../docs/concurrency/atomic.md) | A yielding override is legal outside a restricted context. Dispatch through a base view that may reach it fails inside atomic. Link from virtual methods and use the paired [Phase 32 cases](../tests/language/semantic_rules.json). |
| Q29 | [Tasks](../docs/concurrency/tasks.md) | Immediate await does not permit strong socket capture. Link to the [accepted stream pattern](../docs/guides/socket-handoff.md) and preserve ownership. |
| Q32 | [Channels](../docs/concurrency/channels.md) | Read the same immutable receive result under a Received guard. Reject an unrelated result or a read after a join reached on failure. Distinguish a received nullable payload from no delivery. |
| Q34 | [Async operations](../docs/concurrency/async.md) | Cancellation revokes delivery. Native storage remains charged until final access and acknowledgement. Link to shutdown and cleanup. |
| Q37 | [Native results](../docs/interop/native-results.md) | Link the transfer predicate table from native resources. Contrast unconditional transfer, conditional consumption on raw return, borrowed access and failed explicit close. |
| Q45, Q46 | [CLI](../docs/tooling/cli.md) | Show what check, build, run and test publish or execute. Cover failure rollback, no stale launch, empty discovery, missing selection and zero-test execution. Link to driver and testing evidence. |

**Exit:** A reader can follow the relevant declaration or command to the
restriction and its counterexample without reconstructing the rule from
implementation details.

## 36.6 Add a searchable symbol and keyword index

- [x] Add `docs/language/symbols.md` to the [language index](../docs/language/README.md)
  and the [handbook task table](../docs/README.md#find-a-topic). Provide a
  route for readers who recognize syntax but do not know its official name.
- [x] Inventory [lexer vocabulary](../compiler/src/frontend/lexer_vocabulary.h),
  parser-recognized contextual forms, compound operators, ownership prefixes
  and native annotations. Distinguish reserved words, contextual syntax,
  naming conventions and library identifiers. Include the literal spelling,
  plain-language search terms, context and a stable link to the owning section.
- [x] Cover `?.`, `?.[`, `?.(`, `??`, `??=`, `as?`, `is`, `final`,
  `s_`, `w_`, `e_`, `v_`, `weak`, `embed`, `atomic_safe`, `unsafe`,
  `transfer`, `c_inout` and the native consumption predicates. Separate
  multiple meanings of the same token and link to collection operations.
- [x] Use descriptive headings for anchors so punctuation survives Markdown
  rendering and site generation. Verify exact text searches, anchor uniqueness,
  renamed destinations and rendered HTML. Test a new or omitted keyword,
  duplicate entry and broken target. Avoid a second grammar in the checker.

**Exit:** From the task index, a reader can find a literal spelling or
common synonym and jump to the rule in two links. Both repository Markdown
and the generated release handbook preserve those routes.

## 36.7 Connect rules to compiler enforcement and regression tests

- [x] Extend [semantic analysis](../docs/internals/semantic-analysis.md)
  with a compact contributor table. Link to it from the [compiler map](../docs/internals/compiler.md).
  Record rule section, responsible subsystem, source file and symbol,
  focused regression and first investigation step. Use stable file links and
  symbol names in preference to hard-coded line numbers.
- [x] Start with every rule touched in 36.2–36.5. Include the following anchors
  for work already supported by evidence.

| Concern | Implementation entry point | Regression starting point |
| --- | --- | --- |
| Ordinary arguments and specialization | [Argument discovery](../compiler/src/sema/sema_specialization.c) | [Generic and collection projects](../tests/language/generics/collection_arguments.py) |
| Finality and native pointer eligibility | [Native argument binding](../compiler/src/sema/sema.c) and [write validation](../compiler/src/sema/sema_validation.c) | [Final values](../tests/language/variables/final_tests.py) and new parity cases |
| Nullable flow and receive guards | [Flow proofs](../compiler/src/sema/sema_flow.c) and [path traversal](../compiler/src/sema/sema_paths.c) | [Nullable projects](../tests/language/nullable/promotion.py) and [channel cases](../tests/concurrency/channels/check_channels.py) |
| Virtual effects | [Effect analysis](../compiler/src/effects) | [Restricted calls](../tests/language/semantic_rules.py) |
| Command publication | [Shared driver](../driver/common) | [CLI projects](../tests/tooling/cli/driver_commands_tests.py) |

- [x] Extend [documentation checks](../scripts/check_docs.py) and
  [negative controls](../tests/documentation/handbook.py) to catch broken
  source, fixture and rule links. Verify named implementation symbols during
  review. Keep the contributor table descriptive. Normative rules remain in
  their existing references.
- [x] Update the [maintenance guide](../docs/internals/documentation.md) with
  the steps for adding a keyword, method, changed rule or new diagnostic.
  Update the owning topic, test, index and relevant contributor row together.

**Exit:** Every changed rule has a path to the source and a regression.
A missing target fails a deterministic check. Editorial changes do not
require maintaining a duplicate language specification.

## 36.8 Repeat the fresh-agent benchmark

- [x] Retain the same 50 questions for direct comparison. Prepare a separate
  set of at least ten unseen paraphrases or variants before the docs change.
  Include Q5, Q12, Q19, Q26, Q32, Q37 and Q45. Vary receiver type,
  liveness, control flow and phrasing. Keep the answer key and grading notes
  separate from the reader's input.
- [x] Run the original test with a fresh agent that receives no conversation
  history, implementation details, plan or earlier answers. Use a separate
  fresh session for variants. Permit only the repository README, AGENTS.md
  and current handbook via an instrumented reader. Keep source inspection
  and compiler probes in the independent review step.
- [x] Record model and settings when available, prompt, corpus identity,
  question order, shared orientation reads, query text, returned files and
  lines, no-result searches and returned character counts. Preserve the
  baseline search limits and attribution for shared queries. Do not count
  a single shared lookup multiple times in aggregate totals.
- [x] Require 50 distinct IDs, concise answers, specific citations and
  uncertainty notes. A reviewer scores every subanswer against the frozen
  rubric. Full means complete and correct, partial means useful but unresolved
  or incomplete, and wrong includes unsupported key claims or omissions of
  the entire answer. Verify citation meaning, not just file existence.
- [x] Publish first-page and first-passage hits separately. Also measure
  whether the reader found the expected primary reference from the rubric.
  Count unanswered questions and unsupported citations explicitly. Inspect
  cases with more than five lookups and distinguish discovery failures,
  contradictory text, missing rules, compiler divergence and reader mistakes.
- [x] Compare with the proposed targets above, report the variant set
  separately and review every regression. Aim for complete answers on all
  three original partial cases. Avoid tuning the wording solely to repeat
  benchmark prompts. A missed target needs an explanation and follow-up.
- [x] Run fixture validation, link checks and representative example tests
  in the existing quick tier. Register the full benchmark as a manual
  evaluation after major handbook or language changes. Keep agent-dependent
  scoring outside deterministic CI. Register any new test commands in the
  [inventory](../tests/test_inventory.json).

**Exit:** A maintainer can repeat the evaluation from a clean checkout.
Report raw counts, limitations, unresolved disagreements and proposed fixes.
Do not claim a pre-Phase 35 comparison or generalize a single reader's score.

## 36.9 Verify and close

- [x] Begin implementation with the quick tier. Use the [installation](../docs/getting-started/installation.md)
  and [verification](../docs/internals/verification.md) guides. Run the
  following on Windows x64, then on WSL Linux x64 with the installed Linux
  compiler and host Clang paths. Keep compilation serialized, package locks
  and the single Windows guard. Stop on an alarm.

```text
python -B tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/infrastructure/check_architecture.py
python -B tests/language/variables/final_tests.py --compiler dist/meo.exe
python -B tests/language/semantic_rules.py --compiler dist/meo.exe
python -B tests/language/nullable/promotion.py --compiler dist/meo.exe
python -B tests/language/generics/collection_arguments.py --compiler dist/meo.exe
python -B scripts/check_docs.py
python -B tests/documentation/handbook.py
python -B scripts/check_doc_examples.py --compiler dist/meo.exe
```

- [x] Run the new parity suite, focused native type, lifetime, channel and
  driver regressions, and the new index coverage checks. Exercise real
  projects through release and debug builds, check, run and rejection paths.
  Keep raw emission and editor probes where those interfaces are affected.
- [x] Build the handbook with [release_site.py](../scripts/release_site.py)
  into a fresh temporary destination and verify links, punctuation and anchors.
  Confirm no current page relies on a plan or ignored build artifact to
  explain approved behavior.
- [x] Report passes, failures, skips and unsupported configurations by host.
  Run applicable macOS-only checks if such a path changes. Exclude stress,
  live TCP and the 10.10 rerun unless explicitly requested.
- [x] Update the roadmap and this work order with decisions, regression paths,
  before-and-after benchmark results and unresolved risks. Keep unapproved
  alternatives out of the current handbook.

**Completion:** Approved ownership rules are explicit, the known native
analysis mismatch is closed, collection and symbol inventories are checked,
and the fresh-agent rerun is documented. A pending language decision or
unverified host is reported as open work.
