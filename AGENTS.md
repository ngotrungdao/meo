# Active working instructions

- Test on Linux through WSL and on macOS at `daongo@192.168.1.27`; keep
  Windows, Linux and macOS test runs sequential. Do not run stress tests, live
  TCP tests or the 10.10 rerun.
- Respect the current language design and the
  [V1 rule hierarchy](docs/language/specification.md#which-rule-governs).
  Compare against the documented rule, current source and tests before changing
  either design or implementation. Keep the public compiler API and ownership
  and ABI contracts stable unless the work order explicitly changes them.
- Never hide or tolerate a memory leak. Keep compilation serialized. Require
  zero live tracked allocations after success and rejection, preserve an
  existing executable/library after a failed build, and retain the first failure
  and cleanup evidence. Keep the Windows package guard single and stop on an
  alarm.
- Update the [roadmap](docs/roadmap.md) and
  [work order](docs/records/phase-11/clean_house_1.md) together when a milestone changes.
- Put invocation state in
  [CompilerContext](compiler/src/core/context/compiler_context.h); never retain
  a callback, source or graph pointer across compilations. Restore borrowed
  state before freeing scratch or arena storage.
- For current setup use the [installation guide](docs/guides/installation.md), not
  commands copied from historical phase records. Current implementation and
  platform scope are in [status](docs/guides/status.md) and the
  [platform matrix](docs/architecture/platform-support.md#current-platform-matrix).

## Current phase

Phases 11.1 through 11.20 are complete; the stabilization result is scoped in
[11.20](docs/guides/stabilization.md). No further Phase 11 milestone
is scheduled; deferred Phase 12 work requires separate approval.
Phase records start at [11.1](docs/records/phase-11/phase-11-baseline.md); the concise
current posture is in [status](docs/guides/status.md).

## Verification entry points

Start with the lightweight tier when changing ordinary code or docs:

```text
python tests/harness/run_quick.py --compiler dist/vo4c.exe --cc dist/llvm/bin/clang.exe
```

- The tier definitions, prerequisites and commands are in the
  [test inventory](tests/test_inventory.json) and
  [verification record](docs/guides/verification.md). Fault sweeps,
  scale matrices and platform/toolchain audits are separate from `quick`.
- Dependency changes require
  `python -B tests/harness/check_architecture.py`; use
  `python -B scripts/check_architecture.py --report NEW_FILE` to review owners,
  includes, calls and cycles. Add policy evidence individually, remove obsolete
  entries, and follow the
  [regeneration instructions](docs/records/phase-11/phase-11-boundaries.md#1136--canonical-inputs-and-freshness).
- Compiler lifetime and analysis state are checked by
  [phase11_context.py](tests/harness/phase11_context.py) with a fresh output
  directory. Exact first-error diagnostics and C parity are covered by
  [phase11_diagnostics.py](tests/harness/phase11_diagnostics.py).
- Resource-flow decisions stay independent of the C writer; follow
  [ownership verification](docs/records/phase-11/phase-11-ownership.md#reproduction-and-results)
  and run the native-flow and rules harnesses with their ownership references.
- Shared language checks stay usable without C output; use the
  [11.9 failure inventory](docs/records/phase-11/phase-11-failure-sites.tsv) and
  [validation procedure](docs/records/phase-11/phase-11-validation.md).
- Semantic and generic boundaries are covered by the
  [frontend record](docs/records/phase-11/phase-11-frontend.md),
  [capability tables](docs/language/type-capabilities.md), and the
  [11.11](docs/records/phase-11/phase-11-effects.md) and
  [11.12](docs/records/phase-11/phase-11-program.md) records.
- Driver/package and distribution changes use
  [phase11-driver.md](docs/records/phase-11/phase-11-driver.md) and the
  [distribution guide](docs/records/phase-11/phase-11-distribution.md). Verify the
  versioned installation set with
  `python scripts/distribution.py --verify INSTALL --source-root .`.
- Documentation changes must keep
  [scripts/check_docs.py](scripts/check_docs.py) passing and keep historical
  phase records labeled historical rather than current setup instructions.
