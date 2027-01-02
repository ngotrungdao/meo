# Work orders

Plans track implementation and review evidence. Use the
[handbook](../docs/README.md) for approved behavior and the
[roadmap](../docs/roadmap.md) for priorities.

- [Phase 52 — Bit shifts, integer masks and octal literals](phase-52.md) (in progress)
- [Phase 51 — Syntax consistency and rule ownership](phase-51.md) (implemented and verified on three hosts)
- [Phase 50 — Single ownership of compiler rules](phase-50.md) (Linux and macOS checks recorded, superseded by the Phase 51 pin)
- [Phase 49 — One owner for each compiler decision](phase-49.md) (development checkpoint verified, no language change)
  - [Compiler and tooling audit inventory](phase-49-audit.md)
- [Phase 48 — Explicit absence and initialized children](phase-48.md) (development work order)
- [Phase 47 — Channel delivery proofs and argument ownership](phase-47.md) (development compiler)
  - [Expected changes and guarded access controls](phase-47-cases.json)
- [Phase 46 — Ownership, access and weak projection](phase-46.md) (development compiler)
  - [Access and projection comparison cases](phase-46-cases.json)
  - [Post-Phase 46 language consistency audit](language-audit-after-46.md)
- [Phase 45 — Replace ownership prefixes with explicit declarations](phase-45.md) (repository migrated, qualification ongoing)
  - [Ownership syntax review](ownership-syntax-review.md) and [Meow adoption](../meow/plans/phase-45-adoption.md)
- [Phase 44 — Qualify Meo for dependable use](phase-44.md) (implementation started; maturity and CLI work remain incomplete; qualification gates open)
- Phase 44 companions: [Dart/Flutter research](../meow/plans/phase-44-toolchain-research.md), [CLI capability parity](../meow/plans/phase-44-cli-parity.md) and [Meow toolkit contract](../meow/plans/phase-44-toolchain.md) (implemented experimental commands, SDK adapters and session integration)
- [Phase 44 folder layout](../meow/plans/phase-44-toolchain-layout.md) (implementation layout; recorded 2026-12-31; separate language and CLI development)
- [Phase 44 Meow and bootstrap](../meow/plans/phase-44-cli-bootstrap.md) (implemented development bootstrap; separate Meow in meow/, C Meo compiler/runtime and qualified pin/cleanup rules)
- [Phase 43 — One owner for remaining compiler rules](phase-43.md) (completed; Windows x64, Linux WSL and installed VS Code hosts)
- [Phase 42 — Finish compiler rule ownership and editor parity](phase-42.md) (implemented with verification notes)
- [Phase 41 — Ownership across expressions, native calls and debugging](phase-41.md) (implemented with verification notes)
- [Phase 40 — Expression semantics and lifetime enforcement](phase-40.md) (implemented with verification notes)
- [Phase 39 — Consolidate compiler rule checking](phase-39.md) (implemented with verification notes)
- [Phase 38 — Organize tests by feature and maintain their value](phase-38.md) (implemented with verification notes)
- [Phase 37 — Test cleanup, organization and coverage](phase-37.md) (completed with verification notes)
- [Phase 36 — Language rule clarity, compiler consistency and handbook navigation](phase-36.md) (completed)
- [Phase 35 — Documentation consolidation](phase-35.md) (completed)
