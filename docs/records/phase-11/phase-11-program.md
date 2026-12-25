# 11.12 — Typed program and cleanup representation

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

The resolved projection is owned by [sema_program.c](../../../compiler/src/effects/sema_program.c)
and the effect-fact dump/validation helpers in
[sema_effects.c](../../../compiler/src/effects/sema_effects.c). It does not emit C or
replace type checking. It projects the already resolved AST and existing
11.8–11.11 facts into a deterministic, read-only trace.

Each entry has a stable step, source origin and range, statement/expression
kind, resolved type, target/specialization/callable identity, temporary
classification, conversion metadata, resource borrow/parameter facts and
cleanup obligation. Owner/weak/value cleanup records name normal, exceptional
and suspension-resume paths and mark final access required before a native
release. Finally edges and static initializer entries are explicit. Top-level
functions are ordered by source origin, name, owner and type; child-module
functions are analyzed but only entry-source functions, static fields and
their lambdas are printed.

`meo_dump_resolved_program` is an additive compiler API. The existing
`compiler_context_probe --program` mode invokes it without opening a C
destination. Consistency checks reject missing function bodies, malformed
control-flow shapes and invalid effect-fact links before writing the dump.
Data remains in the invocation arena; the caller owns only the borrowed output
stream.

## Reproduction and results

Build the probe with `tests/harness/phase11_context.py --save <fresh>`, then:

```sh
python tests/harness/phase11_program.py \
  --probe <compiler_context_probe.exe> --save <fresh-directory>
```

Windows, WSL and macOS each passed four deterministic dumps covering
suspension cleanup, weak/generic proofs, ownership interactions and static
initialization. Repeated runs matched byte for byte; no files were created.
Architecture passed 252 inputs, 5,139 dependencies and 661 policy entries.
[Measurements](phase-11-program.json).
