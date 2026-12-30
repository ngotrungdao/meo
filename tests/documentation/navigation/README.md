# Handbook navigation benchmark

From the checkout root, use Python 3.9+ and a clean output directory.
Run `python -B scripts/benchmark_docs.py check` for deterministic checks.
For manual evaluation, use two independent agents without prior history,
one per question file. Substitute questions or variants for SET below.
Record agent settings when exposed. Do not give the reader this file,
the implementation, logs, answers, plans, rubric or other feedback.

## Reader instructions

Answer all questions in tests/documentation/navigation/SET.txt using only
AGENTS.md, README.md and docs/. Start at AGENTS.md. For all handbook reads
use `python -B scripts/benchmark_docs.py SET '0;AGENTS.md;@1-26'`.
Supply one or more arguments of the form
`id;path-glob;case-insensitive-regex;context;limit`. Use 0 for orientation,
comma-separated IDs for shared searches. Star matches across directories.
Use @5-9,12 for line ranges. Defaults are zero context lines and 35 hits.
Save dist/navigation36/SET.tsv in question order, one line per ID with four
tab-separated fields. Give ID, concise answer, specific citations relative
to docs/ such as language/types.md:5-8 and navigation friction or a dash.
State uncertainty honestly. No other sources, edits or delegation.

## Review

Keep one session per set. Archive the TSV, JSONL search log and SHA256
manifest together before repeating. Use `python -B scripts/benchmark_docs.py report SET` for retrieval measures. Independently verify each answer and
its citations against the recorded snapshot and the relevant regression.
Accept equivalent wording and valid alternatives. A missing or uncertain
required part earns partial credit, a missing answer or false central
claim earns none. Report variants separately. The rubric specifies the meaning to check. Extra worked examples
and details beyond the requested subquestions are optional. Use the
[rule and test map](../../../docs/internals/semantic-analysis.md#rule-and-test-map)
for compiler regressions and the baseline report for per-question notes.
The original baseline report and reader are historical plain text.
Hashes are SHA-256 of UTF-8 with LF line endings. An archived citation
belongs to its measured snapshot, so a changed page needs manual review.
Shared queries count once
overall and once for each tagged ID. The original baseline predates the
explicit embedded-view decision. Grade that answer against its original
behavior. See the [work order](../../../plans/phase-36.md) for targets.
