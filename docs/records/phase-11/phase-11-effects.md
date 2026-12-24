# 11.11 — Semantic effects, suspension and initialization

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

[Semantic effect analysis](../../../compiler/src/effects/sema_effects.c) now owns call
facts, dispatch enumeration, restricted suspension, atomic restrictions and
the ownership-independent effect summaries used before emission.
[Semantic static initialization](../../../compiler/src/effects/sema_initialization.c)
owns the static-field dependency graph and the old initialization/finally
semantics. The old C static-cycle source was removed.

Call discovery records direct, virtual, generic, callable, external, task,
channel, ready-factory and builtin facts. It records statements even in
unreachable declarations. Constructor ownership, weak exposure, static-field
dependencies and `direct_call` are completed before
`sema_effects_check()` runs. Resource flow remains after lowering because its
reader still consumes the emitter's native argument annotations; its
dispatch targets are now also available to semantic analysis.

## Reproduction and results

Build with `scripts/build.py`; build the check-only probe with
`tests/harness/phase11_context.py`; then run:

```sh
python tests/harness/phase11_effects.py --probe <compiler_context_probe> \
  --compiler <vo4c> --save <fresh-directory>
```

Each host passed 79 check-only diagnostics: the selected atomic, suspension,
static-cycle and static-initialization rejection fixtures, plus an effect and a
cycle in unreachable declarations. The check-only path created no output, and
the 77 fixture diagnostics matched the CLI. Windows, WSL and macOS each ran
this comparison. WSL additionally passed the Linux core and CLI harnesses.
The architecture audit passed 251 inputs, 5,119 dependencies and 658 policy
entries.

Known pre-existing harness failures remain outside these checks: the Windows
external-declaration diagnostic-order mismatch and typed-pointer allocation
sweep, and the macOS runtime allocation sweep. They reproduce independently
of the semantic effect results. [Measurements](phase-11-effects.json).
