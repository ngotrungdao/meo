# Maintaining the handbook

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

## Change a rule

1. Find the owner in the [topic index](../README.md). Follow the
   [rule hierarchy](../language/principles.md#which-rule-governs).
2. Compare the approved change, implementation and tests. If they disagree,
   write down the expected and observed results and escalate the decision.
3. Update the primary page. Link to it from related pages instead of copying
   its rules. Use a permanent heading for links from outside the page.
4. Test a valid program and an intended failure. Update [status](../status.md)
   only when observed support changes.

When adding syntax, update the [symbol index](../language/symbols.md).
For each collection method, add a [method row](../language/collections.md#built-in-method-index)
with every receiver and result type. Keep the detailed contract in its
receiver section. For a changed diagnostic, update the failing CLI example,
its regression and the [source map](semantic-analysis.md#rule-and-test-map).
Run `python -B tests/harness/documentation_tests.py` for negative controls.

After a major rewrite, repeat the manual [navigation evaluation](../../tests/fixtures/documentation/README.md).
Use independent fresh readers and keep grading separate from retrieval.

## Add a topic

Use a lowercase hyphenated filename. Link the page directly from its
directory README. Link a new directory index from the root. Include the
title, status, authority and owner in the existing format. The title is the
unique topic name. Reuse a section in an existing page if it owns the rule.
Use a concise overview, syntax, a minimal example, constraints, relevant
lifetime or failure behavior and related topics. Prefer under 500 lines
when the topic permits. Keep proposals in [the roadmap](../roadmap.md).

## Verify examples

Use a fenced block with language `meo` for an excerpt. Mark standalone
project examples with a leading comment inside that block. Use
`// stdout: 7` for a successful run or `// error: expected int64` for a
rejection. The first line may specify `// project: hello` if the module
is not `sample`. Use literal `\n` between expected output lines.
The checker strips these control comments before compiling. Use
`// fixture: tests/harness/...` for programs requiring a separate test
harness. Mark programs that depend on unavailable inputs with
`// requires: <host, package or provider>`. These are reported separately.
For a self-contained console example, follow the expected output with
`// stdin: Ada\n`. Use `// file: input.txt text` for one UTF-8 input in
the project directory. Full programs require an explicit marker.

Never run network clients, stress tests or native examples as
part of automatic snippet discovery.

Run these from the repository root with the matching installed compiler.

```text
python -B scripts/check_docs.py
python -B tests/harness/documentation_tests.py
python -B scripts/check_doc_examples.py --compiler dist/meo.exe
```

See [verification](verification.md) for platform and serialization rules.
Checks detect broken links, missing indexes, duplicate topic titles,
obsolete paths and example drift. Review meaning manually.

## Retire a page

Search the source tree, tests, release handbook generator and CI for all
readers and writers. Move test data with its consumers and compare hashes.
Update incoming links before deleting a superseded file. Preserve unique
decisions and open limitations. Check Git coverage first. An untracked file
cannot be recovered from history. Keep a recoverable copy outside the active
handbook. For a renamed published page, update site navigation and document
the changed URL in release notes.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
