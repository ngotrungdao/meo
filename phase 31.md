# Phase 31 — Ownership and memory safety hardening

> **Status:** planned · **Authority:** proposed work order · **Owner:** language and compiler

Follow the [V1 rule hierarchy](docs/language/specification.md#which-rule-governs)
and track completion in the [roadmap](docs/roadmap.md#phase-31--ownership-and-memory-safety-hardening).
Keep `v_`, `s_`, `w_` and `e_`. Strong roots stay bound to their declaring
scope. Embedded children stay with their parent. Weak observations never
extend lifetime. Keep native transfer inside explicit `unsafe`.
Seek a design decision before changing syntax, ownership, scheduling or ABI.

## Evidence and sequence

Windows probes reproduced an order-dependent buffer check and two missed
diagnostics for guaranteed-dead returns. Both weak results expired safely.
The probes found no managed leak. The remaining items are audit questions.
Start with 31.1–31.3, then extend lifetime analysis in 31.4–31.5. Complete
the concurrency audits before the final regression run. For each audit,
record the tested invariant and evidence even if no code change is needed.

## 31.1 Native buffer arguments

Reproduce these calls separately with a matching C header.

```meo
extern "C" void pair(nativebuffer v_a, nativebuffer v_b);
void main() {
    NativeBuffer s_data = new NativeBuffer(100);
    NativeBuffer w_data = s_data;
    unsafe {
        pair(s_data, w_data); // Currently rejected
        pair(w_data, s_data); // Currently accepted
    }
}
```

Review [buffer_argument_binding](compiler/src/sema/sema.c). Resolve storage
identity and access mode for every argument before applying the scoped
conflict rule. Reject both orders when a scoped alias overlaps a writer.
Accept shared reads and distinct buffers. Cover alias chains, forwarding,
named arguments where supported, views and typed adapters. Preserve the
separate unsafe contract for calls involving only direct owners.

## 31.2 Native worker lifetime

Use an offline native fixture with counters. Exercise failure before worker
start, cancellation while borrowed, close, reopen, late completion and
normal completion. Verify immediate invalidation, release exactly once
after last use, no stale write into a reopened resource and zero pending
workers after drain. Repeat with normal and exhausted cleanup budgets.

## 31.3 Weak receivers across suspension

Test methods, bound callbacks and indexed operations with a live, absent or
expired target. Count argument side effects. Where optional dispatch skips
arguments, verify the count stays zero. Remove an embedded target during
argument evaluation and across a yield. Verify revalidation before use,
no dispatch to a replacement object and cleanup of temporary values.

## 31.4 Return lifetimes through calls

```meo
class Item {}
weak Item identity(Item w_item) { return w_item; }
weak Item create() {
    Item s_item = new Item();
    Item w_item = s_item;
    return identity(w_item);
}
```

Extend [return analysis](compiler/src/sema/sema_flow.c) to describe which
parameters or receiver a result depends on. Reject the return in `create`.
Keep `identity` legal. Cover forwarding chains, methods, callable handles,
generics and branches. Require proof across all reachable targets. Treat
unknown dispatch, recursive cycles without proof and mixed lifetimes as
uncertain. Preserve legal caller-owned and static results.

## 31.5 Return lifetimes through collections

```meo
class Item {}
weak Item create() {
    Item s_item = new Item();
    Item w_item = s_item;
    List<weak Item> s_items = new List<weak Item>();
    s_items.add(w_item);
    return s_items[0];
}
```

Prove the element's origin independently of the container's lifetime.
Reject this example. Accept the same list holding a caller's weak parameter.
Cover map keys and values where observable. Invalidate stale facts after
replacement, removal, swaps, mutation through aliases and calls with unknown
effects. Preserve runtime expiry for uncertain results.

## 31.6 Atomic blocks and cancellation

Test nested blocks with return, break, continue, throw and cancellation.
Verify depth restoration and cleanup exactly once. Reject suspension and
isolate creation through helpers, callbacks, overrides and fallback
constructors. Check that a local task waits until scheduling is permitted.
Document the limits of native `atomic_safe` promises.

## 31.7 Isolates and native state

Verify independent static roots and teardown on success, failure and
cancellation. Reject captures of managed references, scoped buffers and
pointer-bearing C records. Check that new task and isolate bodies require
their own unsafe boundary. Inventory native globals used by packages and
record their synchronization or thread-affinity contracts. Escalate any
required new package restrictions for review.

## 31.8 Channel snapshots

Inject allocation failures during nested record copying, enqueue and
delivery. Cancel parked senders and receivers, close channels with unread
messages and terminate child isolates. Check snapshot independence, valid
receive status, no duplicate delivery, no linked waiters after teardown
and complete cleanup of partially constructed payloads.

## 31.9 Completion criteria

- Add real CLI project regressions using `meo create cli`, build and run.
  Include positive controls and low-level runtime probes. Compare concrete
  and generic diagnostics for the first error, source path and line.
- Preserve both working binaries after rejected builds. Verify release and
  debug behavior independently. Check zero live tracked bytes on success,
  rejection, exceptions and injected failures. Report native counters separately.
- Run Windows x64 first, then WSL Linux x64. Run the quick tier, Phase 30
  offline suite and focused Phase 31 tests on each. Follow the
  [verification guide](docs/guides/verification.md) for affected suites.
  Keep stress, live TCP and 10.10 outside the run without explicit approval.
- Record passes, failures, skips, unsupported checks and sanitizer limits.
  Update current rules and the roadmap only as evidence supports them.
  Run documentation and applicable architecture checks.
