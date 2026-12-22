# Design boundaries and possible improvements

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
| [7.8.9 · Native package work](async-runtime.md#package-operations-789) | `runAsync` copies a nonempty buffer and permits one optional read-only handle. Native code must return to acknowledge cancellation. | Measure pool contention. Evaluate readiness adapters only with an enforceable acknowledgement and ownership contract. |
| [7.8.7 · Shared capacity](../implementation/runtime.md#asynchronous-operation-limits) | One isolate can occupy all shared slots or bytes. Worker ceilings apply separately to each blocking pool. | Measure contention before adding per-isolate reservations or a process-wide worker cap. Keep rejection immediate and cancelled work charged until final access. |

### Console review after std.process extraction

The [follow-up](console-process-audit.md#console-follow-up-after-basic-process-extraction)
removed Windows CR lookahead and hardened write failures. Two broader
changes depend on later compiler and runtime work.

- **Blocking calls, 8.5.** Keep current calls synchronous. Evaluate a
  separately suspending API with shared readiness, cancellation and final
  access acknowledgement. A worker can still block in a host call. Do
  not retain a borrowed pointer or close a host-owned standard stream.
- **Partial output.** Continue only after confirmed terminal progress.
  A failed flush or stdio write cannot establish how much reached the
  receiver. Preserve offset -1 and never automatically repeat the message.
- **Unused code after 8.8.** Unicode case tables now follow emitted
  operations. Whole-package elimination remains open. Example 78 imports only console. Windows generated
  C and unoptimized LLVM IR still contain `vo4StreamPrefix` and
  `vo4StreamAppend` calls from emitted decoder methods. Omitting their
  adapter alone would break linking. Evaluate general reachability from
  entry points, exports, initializers, cleanup, indirect calls, virtual
  dispatch and callbacks before removing functions and their native inputs.
  Preserve semantic checks for unused bodies and shared exception identity.

### Event-driven child readiness

The [package implementation](console-process-audit.md#child-ownership-and-readiness)
uses one-millisecond scheduler waits between readiness polls. Measure
idle wakeups with many children. Evaluate a shared event subscription
with explicit withdrawal and acknowledgement before replacing polling.
Do not retain an isolate's buffer or a weak receiver in a callback.
The current synchronous `wait` remains available.

## Iteration proposals

These ideas need a concrete use case before expanding core. See the
[iteration rules](iteration.md), [constraint parser](../../compiler/src/frontend/parser_generics.c)
and [iteration resolver](../../compiler/src/sema/sema_iteration.c).

| Current boundary | Available today | Possible improvement and decision needed |
| --- | --- | --- |
| `S : iterable<T>` applies to generic free functions and must stand alone on `S`. | Put the traversal in a free function. Generic collection classes can already declare `iterates Cursor<T>`. | Consider method or type bounds and combined constraints separately. Define how interface dispatch and specialization agree on the source type. |
| [7.7.7 exception analysis](iteration.md#control-flow-and-effects) can assume an unknown exception at every step when planning an enclosing handler before resolving a computed source. | Bind a known built-in collection to a typed local first when a handler needs more precise facts. | Reuse proven source shapes during early planning without committing speculative generic specializations. |
| [7.7.6 source guards](iteration.md#active-sources-in-776) reject ordinary field writes even for snapshot cursors. Independently owned data reached through weak links can still change. | Keep position in the cursor. Snapshot external inputs needed for stable traversal. | Consider relaxing the guard only with evidence that the selected item stays stable across writes, aliases and suspension. |
| One item per generic traversal. Maps supply keys. Custom cursors expose one `current()`. | Use a concrete `Map<K, V>` for two bindings, or return a value struct containing a pair. | Consider a paired protocol only if both components can come from the same selection and partial failure cleans up the first component. |
| Nested collection items cannot bind through `iterable<T>`. Ordinary `T : object` accepts classes only. | Use a concrete nested collection shape. An iterable interface can already be the source, independently of the item restriction. | Evaluate weak nested items and interface items separately. Preserve the complete collection shape, weak expiration and invariant type checks. |
| Enum traversal takes a type name. | Use a direct enum loop. | Consider passing enum traversal to algorithms only if there is a clear need for a type-level source. |
| Traversal does not grant indexed access. | Declare [indexed access](iteration.md#user-defined-indexing) separately. | Evaluate demand for a generic indexing constraint after the library examples. |
| No asynchronous iterator protocol. | Use existing task and channel operations explicitly. | Revisit after 7.8 defines who owns pending work and when cancellation permits release. |

## Earlier decisions worth revisiting

| Area | Current boundary | Condition for revisiting |
| --- | --- | --- |
| [6.6 · Native callbacks](io-and-native.md#synchronous-callback-feasibility) | Retained notifications use a queue. Direct synchronous callbacks are deferred. | Demonstrate safe handling of re-entry, indirect suspension and failures before returning through C. |
| [7.1 · Suspension](concurrency.md) | An unresolved callable or mutable field can force conservative rejection in restricted code. | Improve target analysis where mutation can be ruled out. Consider checked non-suspending annotations if real programs still need them. |
| [7.3 · Fatal cleanup](functions-and-closures.md#candidate-coordinated-fatal-cleanup--unapproved) | A blocked native call can prevent the runtime from regaining control. Damaged runtime state and unprotected stacks fall outside normal cleanup guarantees. | Investigate containment and diagnostics separately from normal unwinding. The coordinated cleanup proposal remains unapproved. |
| [7.5 · Generic types](type-capabilities.md) | Generic class methods remain nonvirtual. Ordinary object bounds exclude interfaces. | Require consistent dispatch, runtime identity and ownership checks across explicit and inferred specializations before widening either rule. |
| [7.6 · Smart casts](control-flow.md) | A statement switch can lose proof that the receiver is still live even when local facts survive. | Preserve the proof only when every reachable exit supports it. Test breaks, calls, alias mutation and suspension. |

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
