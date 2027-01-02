# Language consistency audit after Phase 46

This is a review of the development compiler with stdlib 72. No language
change is approved or implemented by this report. The [audit cases](language-audit-after-46.json)
record observed results, including cases that should have failed.

Windows x64 and Linux x64 through WSL agreed on 127 real-project checks
and 17 selected build/run pairs. Of the checks, 50 were accepted and
77 rejected. These counts include intentional negative controls. Two
diagnostics cited temporary project directories, normalized to source
paths before comparison. All 17 programs ran successfully, including
the invalid programs discussed below.

## 1. Channel payloads can be read without a successful receive

**High priority.** On an empty channel the following code prints zero.

```meo
own Channel<int64> ch = new Channel<int64>(1, 1024);
Receiver<int64> rx = ch.receiver();
print(rx.tryReceive().value);
```

Replace the last line with the following and the compiler correctly
rejects the read.

```meo
ReceiveResult<int64> r = rx.tryReceive();
print(r.value);
```

The [channel contract](../docs/concurrency/channels.md#using-channels)
requires proof that this exact immutable local received a message.
`directRead`, `closedDirect`, `atomDirect`, `recordDirect`, `stringDirect` and
`directConditional` demonstrate the gap on calls and a switch expression.
An empty string compares equal to the observed string and a record field
reads as zero. A closed and drained channel also yields a spurious zero.
Wrapping the read in atomic does not establish delivery.

The [field discovery check](../compiler/src/sema/sema_specialization.c)
calls [require_received](../compiler/src/sema/sema_flow.c) only for a
variable receiver. [Channel lowering](../compiler/src/lowering/emit_c_methods.c)
initializes the result and fills the payload only when delivery succeeds.
The missing check therefore exposes default storage as an application value.

**Recommended repair.** Identify the synthetic result from the resolved
receiver type on every payload selection. Require a proof for that binding
or reject the read with guidance to bind and check the result. Keep ordinary
user fields named `value` unaffected. Preserve successful delivery of zero,
false, the empty string and nullable null as distinct from Empty, Closed
and Expired. Cover calls, switch arms, record fields and compound paths.

## 2. Generic inference bypasses receive-result restrictions

**High priority.** The [capability table](../docs/language/type-capabilities.md)
excludes receive results from parameters, user function returns and
collection storage. An inferred type parameter accepts the wrapper.

```meo
void consume<T : value>(T x) {
    x.status = ChannelStatus.Received;
    if (x.status == ChannelStatus.Received) { print(x.value); }
}
```

Passing an empty result to this function prints zero. The code mutates a
parameter copy. It does not demonstrate a write to the caller's binding.
`genericCopy` does the same with a local of type T. `genericRead` passes a
wrapper through an identity function, and `identityHidden` puts one in a
list and reads its payload. The ordinary named-local write is rejected.

The [parser](../compiler/src/frontend/parser_statements.c) sets finality
on explicit result declarations. [Generic storage validation](../compiler/src/sema/sema_capabilities.c)
checks boundary records and native pointers but misses the synthetic
wrapper. Enforce wrapper eligibility on the resolved type at inference
and specialization. Preserve legal generic endpoint copies and legal
payload use after a status check. Recheck nested collections, callable
signatures, inferred returns, constructor parameters and class storage.
Closing issue 1 alone would leave the fabricated status proof possible.

## 3. Set algebra skips direct element projection

**Medium priority.** An ordinary weak parameter rejects a bare indexed
embedded set. Built-in set operations accept it in both input and output
positions. These calls constructed and ran successfully.

```meo
own Set<int64> a = new Set<int64>();
own List<embed Set<int64>> sets = new List<embed Set<int64>>();
sets.add(new Set<int64>());
a.union(sets[0], &a);
a.union(&a, sets[0]);
```

Both direct selections should use `&sets[0]`. The equivalent map paths
also compile in `difference` and `intersection`. See `setSrc`, `setDest`,
`setMap`, `setMapDst` and the control `setUser`.

[Set argument discovery](../compiler/src/sema/sema_collection_calls.c)
checks shape after discovery without applying the resolved ownership
gate used for [ordinary arguments](../compiler/src/sema/sema_arguments.c).
Reuse that gate on both operands, including the special destination for
sets of embedded elements. Preserve guarded indexing, weak elements,
custom weak getters, aliasing and null-destination behavior. This finding
demonstrates a syntax enforcement gap. No ownership transfer or leak was
observed in these cases.

## Smaller consistency issues

- The [operator table](../docs/language/operators.md) lists binary `&`
  but omits prefix projection. The [parser](../compiler/src/frontend/parser_expressions.c)
  groups projection with the other prefix operations.
- [Await validation](../compiler/src/sema/sema_validation.c) names only
  `Task<T>` in its invalid-target diagnostic, although isolate owners are
  awaitable too. The weak isolate result correctly required nullable storage.

## Checks that held

- Async captured weak references and rejected strong-owner capture.
  Isolates rejected weak object captures and accepted direct endpoint
  captures. Task and isolate results rejected endpoints. Used boundary
  records were rejected as task and isolate captures.
- Weak and embedded task awaits required nullable values. Strong awaits
  preserved the declared result. Await and blocking channel operations
  were rejected in restricted contexts. Nonblocking operations were
  accepted. A deferred async body could yield after creation in atomic.
- Atomic rejected suspension through helpers, generics, callbacks,
  indexers and closures. It also rejected indirect isolate creation
  and an unpromised native call through a constructor.
- Unsafe did not propagate into a closure, task or isolate. An
  `atomic_safe` declaration still required unsafe at the call site.
  Unsafe did not remove the atomic restriction or allow pointer capture.
- Named receive wrappers rejected unchecked reads and proofs about
  another result. Guarded reads and returns after a failed-status exit
  were accepted. Direct projection of indexed elements expired on removal.

## Reproduction and limits

Create a real project with `meo create cli audit`. For each case, replace
`src/audit/main.meo` with its recorded source and run `meo check` in
the project directory. For cases with runtime observations, follow with
`meo build` and `meo run`. Output strings omit the trailing newline.
An accepted check alone does not establish runtime correctness.

For future regression tests, invert the erroneous acceptances, assert
the first offending source span, verify failed builds preserve both
profiles and check unsaved LSP diagnostics against the CLI. Exercise
debug launch rejection and installed VS Code against the same source.
Use the shared compiler decision in each consumer. Include allocation
failure and cancellation during channel message cleanup.

This targeted audit does not certify all language features. It excludes
live networking, stress, hardware, exhaustive scheduling, native provider
correctness and full debugger or editor qualification.
