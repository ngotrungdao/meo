use linux wsl for testing
use mac os: daongo@192.168.1.27 for testing
RESPECT language design
no memory leak

## Phase 11 — Clean House 1

[11.1 complete](docs/design/phase-11-baseline.md) and [11.2 reviewed](docs/design/phase-11-rules.md) at `55811e5`.
[11.3 complete](docs/design/phase-11-boundaries.md). [11.4 complete](docs/design/phase-11-context.md). [11.5 complete](docs/design/phase-11-source.md). [11.6 complete](docs/design/phase-11-diagnostics.md). [11.7 complete](docs/design/phase-11-frontend.md). [11.8 complete](docs/design/phase-11-capabilities.md). [11.9 complete](docs/design/phase-11-validation.md). Next is [11.10](docs/clean_house_1.md#1110--consolidate-ownership-and-lifetime-analysis). Keep the public compiler API stable and defer physical moves.
Update the [roadmap](docs/roadmap.md) and work order together. Follow the
[V1 hierarchy](docs/design/v1-specification.md#which-rule-governs) and preserve ownership and ABI.

- Keep [shared checks](compiler/src/sema/sema_validation.c) usable without C output. Follow the [11.9 inventory](docs/design/phase-11-failure-sites.tsv) for remaining decisions. Run [phase11_validation.py](tests/harness/phase11_validation.py) with --reference, --candidate, --probe from phase11_context.py and a fresh --save. Require first-error and C parity, preserved output and zero tracked bytes. Repeat with the sanitized probe on WSL.
- Run Windows, Linux WSL and macOS sequentially. Keep timing separate from leak checks. No stress runs, live TCP or 10.10 rerun. Keep the Windows package guard single and stop on any alarm.
- Use [phase11_baseline.py](tests/harness/phase11_baseline.py) with fresh output and separate matched installations. Verify both hashes in the [record](docs/design/phase-11-baseline.json). Both pairs say revision 49.
- Require zero live allocations after each success and rejection. Keep the [closure regression](tests/fixtures/compiler_context_probe.c) and same-named package checks. Keep compilation serialized.

- Run [phase11_rules.py](tests/harness/phase11_rules.py) against the pinned 11.1 candidate with fresh output. All three hosts matched 88 observations each. Compare [results](docs/design/phase-11-rules.json) and require zero final bytes. Keep the separate compiler success/rejection/success check.
- Reject leading Unicode 17 decimal digits in identifiers and module names. Preserve exact spelling, contextual readiness words, Unicode paths, symbols and combining marks. Verify the table with python -B scripts/generate_identifier_digits.py --check using Unicode 17.0.0. Use --legacy-identifiers only for pre-11.7 candidates. Follow [section 17](docs/roadmap_LEGACY.md#17-open-issues-and-approval-gates) for further changes.
- Run `python -B tests/harness/check_architecture.py` for dependency changes. Use `python -B scripts/check_architecture.py --report NEW_FILE` to review file owners, calls, includes, shared names and cycles. Run from the repository root with the host Python 3.
- Remove obsolete [policy entries](scripts/architecture.edges) as dependencies disappear. Review additions individually with lifetime and cleanup evidence. Follow [regeneration instructions](docs/design/phase-11-boundaries.md#1136--canonical-inputs-and-freshness) for generated artifacts.
- Put invocation state in [CompilerContext](compiler/src/compiler_context.h). Keep mutable recovery resources outside the setjmp frame. Restore the previous binding before freeing scratch and arena storage. Never retain a callback or source pointer across compilations.
- Run [phase11_context.py](tests/harness/phase11_context.py) with fresh output, the candidate rule comparison and separate leak checks. See [11.4 reproduction](docs/design/phase-11-context.md#reproduction-and-rollback) and [matched hashes](docs/design/phase-11-context.json).
- Keep [source identities and half-open byte ranges](compiler/src/frontend/source.c) within one invocation. Borrow immutable input only until teardown. Use source_position and source_offset for editor conversions. Preserve V1 path and line output separately.
- Run [the source range probe](tests/fixtures/source_ranges_probe.h) through phase11_context.py. Compare with the [11.5 record](docs/design/phase-11-source.json), require zero live bytes and keep same-path emitted C comparisons separate from timing.
- Keep detailed reports caller-owned and bounded to 16 copied diagnostics. Only recover explicit syntax mismatches at statement boundaries. Fatal errors bypass recovery. Never emit a recovered tree or treat a front-end-only check as a full build.
- Run [phase11_diagnostics.py](tests/harness/phase11_diagnostics.py) with --reference, --candidate and fresh --save alongside phase11_context.py. Preserve exact first-error text, exit status and prior output. See [11.6 hashes and results](docs/design/phase-11-diagnostics.json).
- Keep [generic declarations](compiler/src/frontend/parser_generics.c) separate from [instance queues, budgets and replay](compiler/src/frontend/generic_instances.c). Run the [frontend probe](tests/fixtures/frontend_probe.h) via phase11_context.py. Check the [11.7 measurements](docs/design/phase-11-frontend.json) and preserve the expansion chain.
- Use resolved module identity and spelling for declarations, BindingId for scoped locals and exact collection shapes for generic substitution. Keep [operation checks](compiler/src/sema/sema_capabilities.c) separate from [storage tags](compiler/src/type_storage.h). Preserve the [capability tables](docs/design/type-capabilities.md).
- Run [phase11_capabilities.py](tests/harness/phase11_capabilities.py) with --reference, --candidate and fresh --save alongside the context, rules and CLI comparisons. Compare all five call paths and preserve output after rejection. See [11.8 results](docs/design/phase-11-capabilities.json).
