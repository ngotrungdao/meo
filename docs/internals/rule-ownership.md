# Compiler rule ownership

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

The private [owner registry](../../compiler/rules/owners.json) records the
remaining audit groups, their concrete policy symbols and the facts needed
at each stage. The [ownership guard](../../tests/infrastructure/check_rule_owners.py)
checks owner/adaptor links and selected consumer boundaries. Its disposable
negative controls introduce a writer predicate, an editor filter and an
unclassified consumer failure. This is a focused review guard, not a proof
that arbitrary future predicates are equivalent.

| Decision | Owner and consumers |
| --- | --- |
| Enum static intrinsics | `require_enum_static_intrinsic`, after user method resolution; inference, discovery and lowering share availability and shape. |
| Flags operands | `require_enum_intrinsic` supplies syntax; discovery requires the receiver's exact flags type. |
| Stream-map operands | Resolved builtin operation, `require_ready_range` and `require_ready_buffer`; discovery checks insertion and indexed-operation key, range and timeout types. Insertion selects its direct-listener factory contract before ordinary-call checks. Lowering retains short-circuit evaluation and generation revalidation. |
| Jumps and returns | `require_jump_scope`, `require_return_shape`, `require_function_exit`, `require_super_position` and `require_implicit_super`; lexical resolution and typed flow precede cleanup emission. |
| Member access and argument slots | `member_access_reason` and the AST-free [slot kernel](../../compiler/src/types/argument_slots.h); source diagnostics and partial LSP queries adapt the same decisions. Pending suggestions do not establish valid complete calls. |
| Signature and field eligibility | Feature-owned predicates distinguish known signature flags, parsed shape and completed layouts. Existing deferred work lists require completion; unused generic bodies retain their existing checking contract. |
| Feature and generic gates | `weak_collection_disabled` owns weak-collection option bits; `require_generic_pointer_free` checks direct and transitive native-pointer facts. `require_method_generics` owns explicit method type-argument eligibility. |
| C library namespace | The pure [target planner](../../compiler/src/codegen/c/library_plan.c) validates selected library exports and generated names before output. Header and implementation writers share its naming and ABI-shape helpers. Library project analysis uses the same plan; ordinary source analysis does not invent library mode. |

Transfer admission uses the exact syntax node selected by a resource or native
take contract. `require_transfer_context` rejects transfers in ordinary operands,
including nested expressions. Discovery restores the invocation-scoped pointer;
resource-result admission separately requires a directly transferred call.
Native source loading shares callback/error handling while module
discovery and selected native-unit preparation keep their own scheduling.
Generated native adapters use `native_requires_atomic_safe`; they consume
effect policy without adding edges to the sealed source graph.

Similar diagnostics can describe different facts. Source optional-slot legality
does not replace a materialized presence expression; class overload identity
does not replace enum method identity. Template parsing, generic token
observation and restricted debugger expressions keep separate grammar jobs.
The registry explains retained distinctions instead of treating every repeated
message as duplicated policy.

Cursor error proofs record dependencies and are discarded/rechecked after
specialization and dispatch closure. Snapshot safety uses a separate proof,
first requested after sealing; it may still throw. Read-only helper checks are
uncached and answer a different question. No success from one proof substitutes
for another. Editor assets reuse the authored token vocabulary while cursor
masking and debugger field paths retain their incomplete/restricted grammars.

The [Phase 43 record](../../plans/phase-43.md#implementation-record) contains
cross-consumer regressions, installed VS Code acceptance, baseline comparisons,
cleanup measurements and the remaining platform/test exclusions.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)

