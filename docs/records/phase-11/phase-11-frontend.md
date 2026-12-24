# 11.7 — Lexer, parser and syntax tree

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## 11.7.1 — Identifier decision and migration

The project owner approved rejecting leading Unicode decimal digits only,
preserving all other V1 acceptance. This resolves [F1 and the compatibility
decision for F2](phase-11-rules.md#findings). A name such as `٢a` must
be renamed, for example to `a٢`. Update references, imports, the manifest
name and matching module directory together when applicable. Paths in
general remain independent of this rule. Leading ASCII digits still follow
the existing numeric token path. Non-ASCII digits do not become numeric
literal syntax.

The [lexer](../../../compiler/src/frontend/lexer.c) and [module validator](../../../compiler/src/frontend/parser_names.c)
share identifier_end after UTF-8 validation. The package graph and platform
source loaders use vo4_valid_module_name. Unicode decimal digits are category
Nd in Unicode 17. Other non-ASCII starts and continuations retain V1 behavior.
No normalization or case folding is introduced. Composed and decomposed names
remain distinct. Keep the existing reserved words and bare ownership prefix
checks. Readiness, provider, owner and operation remain contextual.

The [generator](../../../scripts/generate_identifier_digits.py) derives 76 blocks
of ten non-ASCII decimal digits from Unicode 17.0.0. It verifies exact coverage
against Nd before writing the [compiler table](../../../compiler/src/frontend/identifier_digits.h).
Run `python -B scripts/generate_identifier_digits.py --check` with Python using
that Unicode version. Ordinary builds consume the checked-in header and have
no dependency on std.text or the host Unicode database.

## 11.7.2 — Literal and operator parsing

The lexer scans numeric, character, string and template literals in one
routine. Scalar widths assume the source registry has validated UTF-8.
Punctuation recognition returns token length and binary precedence together.
The [expression parser](../../../compiler/src/frontend/parser_expressions.c)
shares literal classification with coalescing throw lookahead. Coalescing
still groups right, arithmetic groups left and prefix precedence stays above
multiplication. Template substitutions use the ordinary expression parser.
Numeric typing, escape interpretation during emission and runtime behavior
retain their V1 contracts.

## 11.7.3 — Tree ownership and origins

- The caller keeps input text and display paths immutable until compilation
  returns. The [invocation arena](phase-11-context.md) owns token copies,
  line indexes, comment records, AST nodes, links and specialization records.
  Parser snapshots borrow these objects. Discarding lookahead or a failed
  statement does not free subtrees. The entire graph expires together on
  success or failure. Copy [diagnostic snapshots](phase-11-diagnostics.md)
  before teardown. Runtime value ownership is independent.
- Written syntax uses the original [half-open byte ranges](phase-11-source.md).
  A token selects its spelling, while an expression or statement selects
  consumed syntax. Parentheses can extend an expression range without
  introducing a separate node. Template expressions map copied bytes back
  to the containing file.
- Synthesized nodes can inherit real ranges. A nonempty range alone cannot
  prove that a node was written. The iteration rewrite keeps the loop origin.
  The implicit constructor uses the class name. Lowered string calls copy
  the receiver before attaching arguments. These are diagnostic anchors,
  not additional source text to rewrite. A missing origin has a null file.
- Specialized bodies replay saved parser positions. Generated names retain
  the declaration spelling and the instance stores its first use. A shared
  cached instance must never replace individual call-site locations.

## 11.7.4 — Declaration and instance separation

[Generic declarations](../../../compiler/src/frontend/parser_generics.c) own
syntax, parameter lists, signature probes and saved body positions.
[Generic instances](../../../compiler/src/frontend/generic_instances.c) own
key comparison, queues, caching, parent chains, counters, replay and sealing.
Declaration parsing submits concrete uses through register_generic_type and
queue_generic_call. Signature probes still avoid dummy instantiations.
The three budgets remain 1,024 each. Cache hits precede limit checks.
The [frontend probe](../../../tests/fixtures/frontend_probe.h) seeds the function
counter at 1,023, repeats an outer call and checks the exact nested failure
ending in `inner' <- outer#1024`. This avoids a large expansion workload.

## Verification and rollback

The [host record](phase-11-frontend.json) pairs each compiler with the
[11.6 hashes](phase-11-diagnostics.json). Both use revision 49.

| Host | Compiler bytes 11.6 → 11.7 | Approved cases | Unchanged CLI rejections | Memory checks |
| --- | ---: | ---: | ---: | --- |
| Windows | 1,292,288 → 1,292,800 | 88 | 9 | Tracked allocations |
| Linux WSL | 1,291,504 → 1,291,496 | 88 | 9 | ASan, UBSan and leak detection |
| macOS | 1,169,160 → 1,169,544 | 88 | 9 | leaks at exit reported zero leaked bytes |

All hosts passed four context probes and nine architecture controls with
247 inputs, 4,907 dependencies and 660 policy entries. The frontend probe
checks 24 operators, tree grouping, escapes, interpolation, malformed
delimiters, 19 spelling cases across function declarations, module declarations
and the package name validator, and the specialization chain. The matrix
includes 35 runtime cases with zero final bytes. The approved digit case
rejected with the previous output intact. The other 87 observations matched
the [historical record](phase-11-rules.json).

Context and repeated-build peaks stayed at 144 and 352 KiB respectively.
Both returned to zero tracked bytes. Same-path sequence C matched the pinned
control. Basic and text C matched after normalizing just the octal-encoded
directory names. Application sizes, runtime peaks and allocation counts
matched. Individual timing samples vary and do not isolate parser cost.
There was no independent Windows system leak scan, full package suite,
fault sweep, live TCP or stress run.

Follow the [11.6 verification commands](phase-11-diagnostics.md#reproduction-and-rollback)
with the retained 11.6 compiler as reference and fresh output. Keep the
11.1 rule fixtures. Only pass --legacy-identifiers to phase11_rules.py
when reproducing pre-11.7 candidates. The Unicode generation check ran
on Windows before the same archived header was built on both POSIX hosts.
Windows results use tiny/phase11/context9 under probe1, rules1, cli1,
compare and parity. POSIX results use ~/vo4-baselines/11.7-lex0001.
For rollback restore the complete verified context7/windows or
11.6-diag001/install pair. Retain failure logs and the approved policy.
