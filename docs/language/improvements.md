# Design boundaries and possible improvements

> **Status:** current · **Authority:** normative language design · **Owner:** design review

Reviewed through 7.9.3. This register collects recurring design questions
from 6.6 onward. The [roadmap](../roadmap.md) tracks commitments. Adding
an idea here leaves its priority and approval open.

**Recommended order** — Review the core specification in 7.9 before
considering asynchronous iteration. The [final 7.7 audit](iteration.md#final-consolidation-audit)
records the shared rules for traversal and indexing.

## Scheduled follow-up

| Step | Current boundary | What to verify or improve |
| --- | --- | --- |
| 7.7.10 · Compatibility | Built-in collections and custom cursors use different execution paths. | Compare binding types, diagnostics and lifetimes across both paths. Check explicit and inferred calls, allocation failures, leaks and C compatibility on WSL and macOS. |
| [7.8.4 · Cooperative deadlines](async-runtime.md#scheduler-and-deadlines-784) | A native call that blocks a scheduler worker can indefinitely delay timeout handling, cancellation and cleanup for every isolate pinned to that worker. A completion published before the worker checks an expired deadline still wins over timeout. | Test stalled calls alongside timers on the same worker. Consider routing blocking work through the bounded worker pool and reporting overdue operations. Keep buffers and handles alive until native access ends. |
| [7.8.5 · Backend shutdown](async-runtime.md#cancellation-and-shutdown-785) | Shutdown reports outstanding operations but can wait indefinitely for a provider that never acknowledges final access. | Explore isolation for uncooperative native providers. Preserve charges and live handles until access provably ends. |
| [7.8.6 · Staging costs](async-runtime.md#buffers-and-resource-transfers-786) | Outgoing snapshots and read staging temporarily consume additional memory. A read can also allocate a weak control block. | Measure peak charges under concurrent package transfers. Preserve weak identity checks and keep managed storage out of backend requests. |
| [7.8.9 · Native package work](async-runtime.md#package-operations-789) | `runAsync` stages bytes and supports multiple read-only handles and cooperative polling. Native code must return to acknowledge cancellation. | Measure pool contention. Evaluate readiness adapters only with an enforceable acknowledgement and ownership contract. |
| [7.8.7 · Shared capacity](../architecture/runtime.md#asynchronous-operation-limits) | L19 defaults each isolate to three quarters of the process limits, rounded down with a minimum of one. Worker ceilings apply separately to each blocking pool. | Measure contention before adding per-isolate reservations or a process-wide worker cap. Keep rejection immediate and cancelled work charged until final access. |

### Console review after std.process extraction

The [follow-up](../records/audits/console-process-audit.md#console-follow-up-after-basic-process-extraction)
removed Windows CR lookahead and hardened write failures.

- **Host limitations after [R7.1](../records/audits/console-process-audit.md#cancellation-and-input-recovery-r71).**
  Pending terminal and pipe waits support withdrawal and input recovery.
  L20 shares up to three workers. Evaluate interruptibility of
  stalled regular files and special devices separately. Keep host
  streams open and preserve the acknowledgement before releasing state.
- **Partial output.** [L23.1–L23.3](../records/audits/console-process-audit.md#l23-write-progress)
  use direct writes and report source byte counts. A split UTF-16 pair or
  CRLF can leave no valid retry offset. Never replay an uncertain prefix.
- **Native source granularity after [R2](../history/urgent-refactor-limitations.md#r2-verification).**
  Console output no longer pulls in the streaming decoder. A live adapter
  still contributes its entire C source. Consider splitting independent
  operations such as argument access and child management under R8.
  Keep shared exception identity and validate unused Meo bodies.

### Child readiness after R6.1

[Shared registration](../history/urgent-refactor-limitations.md#r61-verification) removes the
dedicated thread per wait. Measure POSIX poll scanning costs before adding
platform-specific backends. See [process cleanup](../records/audits/console-process-audit.md#process-cleanup) for escaping descendants, delayed OS completion and pre-launch reservation failures.

## Iteration proposals

These ideas need a concrete use case before expanding core. See the
[iteration rules](iteration.md), [constraint parser](../../compiler/src/frontend/parser_generics.c)
and [iteration resolver](../../compiler/src/sema/sema_iteration.c).

| Current boundary | Available today | Possible improvement and decision needed |
| --- | --- | --- |
| Paired cursors protect cursor and source selection. Unrelated mutable data can still change. | Capture shared values in cursor fields during `moveNext()`. | Keep both results consistent across suspension without extending weak lifetimes. |
| Nested collection items cannot bind through `iterable<T>`. Interface items are weak views. | Use a concrete nested collection shape. An iterable interface can already be the source, independently of the item restriction. | Evaluate weak nested items separately. Preserve the complete collection shape, weak expiration and invariant type checks. |
| Enum traversal takes a type name. | Use a direct enum loop. | Consider passing enum traversal to algorithms only if there is a clear need for a type-level source. |
| Traversal does not grant indexed access. | Declare [indexed access](iteration.md#user-defined-indexing) separately. | Evaluate demand for a generic indexing constraint after the library examples. |
| No asynchronous iterator protocol. | Use existing task and channel operations explicitly. | Revisit after 7.8 defines who owns pending work and when cancellation permits release. |

## Earlier decisions worth revisiting

| Area | Current boundary | Condition for revisiting |
| --- | --- | --- |
| [6.6 · Native callbacks](io-and-native.md#synchronous-callback-feasibility) | Retained notifications use a queue. [Ordered replies](syntax.md#ordered-synchronous-replies) extend checked scalars with records, text copies, input snapshots and weak class IDs. | Keep other callback signatures behind their own lifetime and failure review. |
| [7.1 · Suspension](concurrency.md) | An unresolved callable or mutable field can force conservative rejection in restricted code. | L24.1–L24.3 cover simple constructor branches and direct read-only weak arguments. Further proofs need mutation and escape checks across forwarding calls. [L24.4](callable-contracts.md) defers checked callable syntax until a concrete API needs it. |
| [7.3 · Fatal cleanup](functions-and-closures.md#candidate-coordinated-fatal-cleanup--unapproved) | A blocked native call can prevent the runtime from regaining control. Damaged runtime state and unprotected stacks fall outside normal cleanup guarantees. | [L34](../history/urgent-refactor-limitations.md#l34-verification) contains detected structural failures with emergency exit 125. The coordinated cleanup proposal remains unapproved. |
| [7.5 · Generic types](type-capabilities.md) | L25 and L26 implemented generic virtual dispatch and weak interface arguments. | Preserve concrete layout checks for embedded storage and verify override constraints before dispatch. |
| [7.6 · Smart casts](control-flow.md) | [L27](../history/urgent-refactor-limitations.md#l27-verification) preserves receiver liveness across safe statement switch exits. | Protected breaks now follow cleanup paths. Keep indirect stores and unknown operations conservative until their receiver effects can be proved. |

## Rules to preserve

- Keep strong roots in permitted local or static storage. A loop owns its
  cursor, observes its source weakly and releases its state on scope exit.
  Embedded object items yield weak references. See [ownership](ownership.md).
- Reject ambiguous iterator contracts. A caller can select the intended
  contract through a weak variable of the desired interface type.
- Keep exhaustion separate from a null item. Only `moveNext() == false`
  signals normal exhaustion through the cursor protocol.
- An [atomic block](concurrency.md) prevents suspension and provides no
  transactional rollback. Native `atomic_safe` remains an explicit promise.
- Preserve the public C ABI. Keep collection algorithms and examples in
  libraries or examples unless they require a language guarantee.

When a boundary changes, update its row with the decision and a regression
test or design link. Move approved work into the roadmap and remove
resolved limitations from this register.

## Mixed inline and linked native functions

Resolved under [R1](native-packages.md#r1-mixed-native-providers).
The module now identifies separately linked functions with
`native.linked_symbols`. The Windows object check handles an empty list
of called symbols. The earlier failure is recorded below for context.

Revision 14 process verification exposed a limitation in `source_external`.
It classified all external functions in a module by the presence of an
inline adapter. A test adding a linked answer function to that same module
failed to link on macOS and the Windows compiler exited abnormally.
Linux linked the original test.
