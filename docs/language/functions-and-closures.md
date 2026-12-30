# Functions and control flow

> **Status:** current · **Authority:** normative language design · **Owner:** functions and closures

Code fragments that call `print` assume `import std.console { print };` at the top of the file.

**Scope:** declarations, parameters, calls, closures, switches, exceptions,
and scope cleanup.

## Design and syntax

- [Functions, closures, and control flow](#7-functions-closures-and-control-flow).
- [Exceptions and cleanup](#9-exceptions-and-cleanup),
  including the [implemented exception subset](#implemented-exception-subset).
- [Function declarations](syntax.md#function-declarations),
  [overloads](syntax.md#function-overloads-and-named-parameters),
  [control flow](syntax.md#control-flow), and
  [exceptions](syntax.md#exceptions).
- [Task and cancellation design](concurrency.md#10-coroutines-tasks-and-atomic-blocks)
  is separate from the implemented synchronous exception subset.

## Implementation and evidence

- [Function lowering](../../compiler/src/lowering/emit_c_functions.c),
  [capture and signature checks](../../compiler/src/sema/sema_callable.c),
  [closure lowering](../../compiler/src/lowering/emit_c_closure.c), and
  [exception lowering](../../compiler/src/lowering/emit_c_exceptions.c).
- [Runtime cases](../../tests/harness/runtime_cases.json),
  [rejection cases](../../tests/harness/rejection_cases.json), and
  [cleanup probes](../../tests/harness/run_probes.py).

## 7. Functions, closures and control flow

### Member access inside closures

A closure uses the access rules of the declaration that contains it, including
when nested inside another closure. A class method can use its own private
members and inherited protected members inside a closure. Calling the closure
from elsewhere grants no additional access to the caller.

The usual ownership rules still apply. Class references captured through
`w_` remain weak. Enum receivers are copied by value. See the
[closure visibility example](../../tests/fixtures/closure_visibility.meo).

### Callable ownership

An optional invocation evaluates its target once. When that target is
absent or expired, `w_fn?.(next())` skips `next()`. If the target expires
while evaluating arguments, the argument effects remain and dispatch is
skipped. A skipped call produces null or, for a void call, no action.
An ordinary stored call `v_fn(next())` still evaluates `next()` before checking availability.

```meo
alias Read = int64 Function();
class Item {
    int64 v_id;
    int64 read() { return this?.v_id; }
}
weak Item identity(Item w_item) { return w_item; }
Read reader(Item w_item) { return w_item?.read; }
// Rejected because the owner dies at function exit.
// weak Item bad() { Item s_item = new Item(); return s_item; }
// Read badReader() { Item s_item = new Item(); return s_item.read; }
```

Local alias tracking follows ownership through embedded fields and owned
collection elements. A weak field can point outside its container.
The [return analysis](../../compiler/src/sema/sema_lifetimes.c) also
follows a receiver or argument through forwarding functions, specialized
generics, bound methods and known callable values. All possible dispatch
targets must support the proof. When a caller-owned result remains possible
or a recursive call cannot be resolved, normal weak expiry applies.

For a fresh local collection, the compiler can track the origins of weak
entries. It considers map keys and values separately. A list filled from a
weak parameter may return that parameter. Filling it only from local owners
and returning an element would produce a dead observation. The compiler
discards uncertain facts after aliases, unknown mutations or conflicting
stores. Returning a handle never prolongs ownership.

Captured bindings are read-only, including native copyback destinations.
Use a fresh local inside the invocation to perform a calculation.

```meo
int64 v_seed = 9;
Read s_read = () {
    int64 v_local = v_seed;
    v_local = v_local + 1;
    return v_local;
};
```

See the [call and lifetime tests](../../tests/harness/phase30_9.py).

A strong callable local such as `Reader s_read = () { return v_text; };`
keeps its original environment until scope exit. Reassignment is rejected
for every callable signature, including generic specializations. To change
targets, assign a callable copy to a `v_` or `w_` local. Copies of a closure
observe its environment weakly and expire when its owner leaves scope.

An inner closure or task cannot capture the strong name `s_read`. Create
a handle **before** the inner body. Assigning a handle inside that body
would still capture the owner. A direct call in the owner's own scope
remains valid.

```meo
alias Reader = string Function();
exception Failure { string v_message; }

void example() {
    try { throw Failure("missing"); }
    catch (Failure v_error) {
        string v_text = v_error.v_message;
        Reader s_read = () { return v_text; };
        Reader w_read = s_read;
        Reader s_inner = () { return w_read() ?? "expired"; };
    }
}
```

The catch binding belongs to the handler. Even a closure invoked immediately
cannot capture `v_error` or read `v_error.v_message` through a capture.
Copy eligible fields into locals in the handler first. Captured copies keep
their ordinary value semantics through return, rethrow and unwinding.
A handle to a closure still expires when its owner leaves scope, including
on a throw. See the [capture and expiry tests](../../tests/harness/phase30_5.py).

- A [presence proof](syntax.md#nullability) lets a stable nullable argument supply a non-null parameter. A successful assignment of a present value can also establish that proof inside the function. The original parameter storage and closure capture rules remain unchanged. For an optional call, use `??` for a default or `?? throw` to exit on absence.
- Functions and methods accept value parameters by value (`v_`) and managed object parameters as weak references (`w_`). The existing owner retains ownership, including when an embedded child is passed. Copy elision is allowed. Strong, embedded, ref, out, and inout parameters are prohibited. Value parameters are mutable locals by default. Use `final` for single assignment. Declare [named parameters](syntax.md#function-overloads-and-named-parameters) in braces and supply each with `name = expression` after the positional arguments. All named parameters are required. Arguments are evaluated left to right, with cleanup on every exit path.
- Resolve top-level functions, class methods and class constructors by argument count. An ordinary top-level function takes precedence over a generic declaration of equal arity unless type arguments are explicit. Parameter types, ownership, return types and argument labels cannot distinguish same-arity declarations. Select the signature before virtual dispatch. More general type-based ranking remains deferred.
- Callable signatures use aliases such as `alias Unary = int64 Function(int64);`; a named function reference and a lambda such as `(int64 v_value) { return v_value + v_delta; }` have that callable type. Calls use `callback(args)`, and weak/nullable callbacks use `callback?.(args)`. A call that may be skipped because the callback is weak/expired produces a nullable result; invoking a live strong local closure produces its declared result type.
- Capturing lambdas are compiler-generated callable objects. Capture primitives and value types by copy (a snapshot at closure creation) and weak references as weak references; strong owners and embedded objects cannot be captured, and locals cannot be captured by reference. Nested closures capture values through each enclosing closure as needed, and take their own snapshots when created. A capturing closure is owned by a function-local strong callable (`Callback s_callback = lambda`) or created directly in an embedded callable field (`this?.e_callback.create(lambda)`); it cannot be transferred or returned. Captured weak fields use normal validation. Invocation keeps its execution frame independent if the closure destroys itself.
- A generic function or method reference acquires one concrete signature from its destination. An explicit tuple selects the generic declaration. Otherwise an ordinary top-level overload of the required arity takes precedence and must match exactly. A class method referenced through its class must be static. Instance method references retain a weak receiver.
- Ordinary noncapturing function references and weak bound instance method references are copyable callable values and may be passed or returned. Bound methods retain only a weak receiver, use normal virtual/interface dispatch, and become unavailable when the receiver expires. Callable aliases support concrete specializations of generic signatures and require an exact signature with no variance in V1; a non-suspending function is assignable to an unrestricted signature. Polymorphic callable values, effect-constrained callable signatures, and capturing-closure owner returns are not implemented.
- Lexical blocks; strong local lifetime declaring scope; cleanup reverse successful initialization on all exits; suspension retains locals; each loop iteration scope; no explicit early strong destruction V1.
- Use Boolean conditions with `if` and `else`, short-circuit `&&` and `||`, and `while`, `for` or `for-in` loops. Use a branch or switch expression instead of a ternary. For a loop that always runs once, use `while (true)` with a conditional `break` at the end.
- Implemented switch spelling is `switch (value) { case pattern: statements; default: statements; }`; expression arms use `case pattern => expression, default => expression`. Patterns are simple constants or enum members, `null`, `is Dog w_dog` runtime class matches, and interface matches. A type binding is weak. Switch subjects evaluate once and arms do not fall through. Enum switches without `default` must cover every member (and `null` for nullable enums); switch expressions must be exhaustive, using all enum members, `true`/`false` for bool, or a `default`. Collection/rest and custom-extractor patterns are not implemented.
- Write explicit types and ownership prefixes, for example `int64 v_count = 0;`. Inferred `var`, `strong var`, `weak var`, `readonly` and `do while` are unsupported. A [final value](syntax.md#final-values) receives one value. This does not freeze a referenced object graph. Module finals use the documented constant operations. User functions cannot run at compile time.

## 9. Exceptions and cleanup

- Immutable exception values, not objects; typed catch; custom immutable primitive/string/enum fields, no refs/native/closures/inheritance/methods V1. Cannot escape catch via fields/collections/return/args/capture; copy fields instead. Throw caught value allowed; lexical rethrow preserves trace, new throw new trace.
- Finally runs on all exits. It cannot suspend, switch tasks or return. A `break` can target a loop or switch inside the same finalizer. An unlabeled `continue` skips switches and targets the nearest loop in that finalizer. A [labeled jump](syntax.md) may target an enclosing loop only within that same finalizer. Each nested `finally` starts a new jump scope. Original exception priority, cancellation higher priority, secondary diagnostics. Mandatory runtime cleanup continues even if user cleanup fails. Bounded cancellation/termination finally budget shared across nested calls; exhaustion skips user cleanup but not mandatory destruction.
- OOM catchable via bounded allocation-free emergency record; mandatory cleanup no allocation; fatal if emergency exhausted.
- Unhandled task exception affects task only, retained result/error for repeat awaits, unobserved diagnostics. Weak await nullable if expired before start; cancellation of awaited task catchable distinct from self-cancellation. Multiple waiters; commit irreversible; before commit destruction cancels, after commit result independent. Exact finally ordering still to specify.

### Implemented exception subset

The current compiler supports explicit custom exception values and synchronous control flow:

```meo
exception Failure {
    int64 v_code;
    string v_message;
}

try {
    throw Failure(7, "problem");
} catch (Failure v_error) {
    print(v_error.v_code);
} catch {
    print("other exception");
} finally {
    print("cleanup");
}
```

`rethrow;` is valid only inside a catch clause. Exception fields and catch bindings are immutable, and exception values cannot be stored in ordinary locals, fields, parameters, or return values. Custom exceptions propagate across function calls and trigger compiler-managed cleanup before their caller's matching handler runs. General runtime faults such as invalid arithmetic remain fatal.

#### Exception diagnostics and stack traces

An ordinary `throw` captures the active Meo functions before any owner
cleanup or finalizer runs. This includes `throw v_error;` in a catch.
`rethrow;` forwards the original record and trace, even after a nested
handler has caught another failure.

An uncaught exception or an unobserved task failure prints its original
throw site, followed by the innermost function and its callers. Each
frame shows the active source statement. Constructors, methods and
static initializers include their owning type. A failed task retains the
original trace. Each observer separately records the await sites through
which the error reached it. For example, the
[await fixture](../../tests/fixtures/trace_await.meo) produces the following
diagnostic with paths shortened here.

```text
MEO uncaught exception 'Failure' at trace_await.meo:4
  at fail (trace_await.meo:4)
  at <async> (trace_await.meo:17)
  awaited by relay (trace_await.meo:7)
  awaited by main (trace_await.meo:22)
```

Set these environment variables before launching a compiled program.
The runtime reads them once at startup, before workers start. Child
isolates inherit the settings. A C library reads them at context creation.

| Environment variable | Default | History kept |
| --- | ---: | --- |
| `MEO_STACK_TRACE_LIMIT` | 32 | Innermost Meo frames at the throw |
| `MEO_AWAIT_TRACE_LIMIT` | 8 | First await sites for ordinary exceptions |
| `MEO_EMERGENCY_AWAIT_LIMIT` | 8 | First await sites for out-of-memory and task result copy failures |

Each accepts a decimal integer from 0 through 4294967295. Invalid settings
fail startup or context creation with a diagnostic. Zero disables the
corresponding history and its omission marker. The exception headline
remains visible. Positive limits mark omitted entries. These settings
affect diagnostics only. For example, on macOS or Linux, run
`MEO_STACK_TRACE_LIMIT=64 MEO_AWAIT_TRACE_LIMIT=16 ./app`.

The ordinary record allocation includes only the captured frames.
The first eight await sites fit inline. Longer deliveries allocate space
for the additional sites as needed. If that allocation fails, the runtime
keeps the original exception and marks the history as truncated. Emergency
failures use their own limit even when ordinary await history is disabled.

For example, `MEO_EMERGENCY_AWAIT_LIMIT=16` keeps up to sixteen await
sites without allocating during failure propagation. At scheduler startup
each runtime, including each child isolate, reserves four overflow nodes
per site above eight, enough for four independent full histories. Limits
of eight or less require no reservation. If reservation fails, that
runtime fails to start and reports the error.

Waiters share the prefix of a history. Each additional site beyond eight
uses one node until the last observer releases it. If simultaneous branches
fill the pool, the affected delivery marks its history as truncated and
preserves the original exception. Released nodes can be reused. Shutdown
frees the pool after task and static cleanup.

Static function descriptors and copied line numbers remain valid after
stack retirement. Native frames and synthetic handler frames are excluded.
Secondary cleanup reports stay compact. Emergency exceptions and the
allocation-free task result copy error omit the throw stack. Isolate
boundaries retain the bounded failure summary and raise a local
`IsolateException`. The C export error API retains its existing fields.

#### Emergency allocation failures

When a managed allocation fails, Meo raises `OutOfMemoryException`. A typed
catch or a catch-all can handle it. If construction of another exception
fails, the runtime releases the partial record and payload and raises
`OutOfMemoryException` instead. A function that cannot allocate its initial
exception state can only propagate to an already active caller.

Each runtime context reserves four records. Tasks in an isolate share that
reserve. Raising the exception, including an explicit throw, needs no heap
allocation. Records use static messages and omit the stack trace. Rethrow
preserves the record. A task failure holds a record until its last reference
is released, so multiple awaits observe the same failure. A failure while
copying a successful result still uses the separate allocation-free
`TaskResultCopyException` and only affects that waiter.

A fifth simultaneous failure exhausts the reserve and triggers fatal
unwinding. Completed catches release their records for reuse. Mandatory
releases continue during exhaustion. User cleanup can itself fail, and
the usual failure priority applies. Recovery code should avoid allocating
until memory is available again.

Scheduler startup, stack reservation, OS resource errors and native
allocation policies retain their own failure paths. C exports preserve
their ABI. An unhandled managed allocation failure poisons the context,
while a caught failure permits reuse.

### Fatal unwinding

When a checked runtime operation fails fatally with live Meo frames, the
runtime unwinds those frames on their current stack. It releases registered
owners and enters applicable `finally` blocks from the inside out. A fatal
failure carries no catchable exception record. A finalizer can still throw
and catch an ordinary exception locally.

Fatal failure takes priority over cancellation, which takes priority over
an ordinary exception. A fatal failure during a finalizer stops that action
and continues through enclosing scopes. A saved ordinary exception is
released when superseded. A secondary exception escaping cleanup cannot
replace the fatal outcome. The cancellation budget no longer applies once
the outcome becomes fatal. During fatal unwinding the runtime emits up to
eight secondary diagnostic annotations per runtime context, then one
omission notice. Individual failing operations may still print their own
diagnostics.

A plain executable exits with failure. A scheduled fatal failure drains
the affected isolate's tasks. An awaiting parent receives `IsolateException`
if a child isolate fails. A C export keeps its context busy during cleanup,
leaves outputs uncommitted and returns `MEO_FATAL`. The failed context is
poisoned. Independent contexts remain usable.

These guarantees require intact runtime state and a live unwind boundary.
A blocked native release can delay cleanup indefinitely. Process termination,
corrupted stacks and invariant failures that call `abort()` can interrupt it.

### Candidate coordinated fatal cleanup — unapproved

This proposal describes broader coordination beyond the [implemented frame
unwinding](#fatal-unwinding). Failure classification, explicit status
propagation and wait reporting still require review. The
[platform experiments](../records/platform/coroutine-platform.md#coroutine-platform-feasibility)
show a suspended-task cleanup gap and exercise limited explicit-status
models; they do not establish this design.

**Propagation.** A first implementation candidate would propagate a fatal
status separately from ordinary exceptions through generated internal calls
and fallible runtime helpers. Return values would be staged separately and
committed only on success; a fatal path must drop partial results and release
their owners. Each generated scope would route that status through its
cleanup and applicable `finally` paths instead of calling the current
`meo_cleanup_and_exit` directly. This includes constructors, indirect and
virtual calls, statics and generated built-ins, not just explicit `throw`
or object allocation. Ordinary exceptions could initially keep their current
mechanism, subject to the migration issue below. Catchable out-of-memory exceptions and the emergency
reserve are already implemented. This proposal concerns failures that
have entered fatal unwinding.

**Task ownership.** A production scheduler would retain an allocation-free
way to enumerate its tasks and their saved execution/owner state. The existing
debug suspended-root registry is a validator, not that scheduler. For a fatal
outcome, the responsible failure scope would stop normal task progress and
resume each suspended task at an appropriate safe point to unwind. Root
registration must follow the transition between suspended and active state
without exposing a root twice or losing it at an observable validation
point. Retain the task's
stack until execution and cleanup have ended and no root still references
it. Scope and static cleanup must respect other tasks still holding references.
The selected direction is to contain a failure to the smallest safe scope
and escalate when necessary. Classification remains open: the point where a
failure appears does not by itself prove that task, isolate or context state
is intact, that shared resources are safe, or that affected execution can
quiesce. While the failure scope is uncertain, the selected direction is to
pause normal work in the affected context until it is shown safe, while
allowing safe work needed for quiescence and cleanup. This requires
cooperation at safe points; native calls already in progress cannot
necessarily be paused. Once containment and safety are established, the
selected direction is to let tasks outside the failure scope resume even if
cleanup remains blocked. Tasks inside that scope do not resume normal work,
and resources still accessible to the blocked task remain alive. Resumption
must respect the one-executing-coroutine-per-isolate rule and account for
native access and worker availability; no mechanism is established yet.
Independent contexts may continue only when safe. Runtime or process integrity
failures may require a wider shutdown.

**Failure-scope classification map — candidate, unapproved.** A failure's
origin or diagnostic alone is not a scope decision. The following are
questions for a future classifier, not guarantees about today's runtime:

| Observation | Containment questions |
| --- | --- |
| A checked operation fails before committing its result. | Are its partial values and owners recoverable, and are all shared invariants intact? Task containment is a possibility only if the task and anything it affected can be isolated and cleaned up safely. A failure returned normally, such as a permitted `MEO_FAILED`, is not automatically fatal. |
| A failure occurs after shared isolate state or a native resource was modified. | Which tasks, statics, native users and descendants can observe that state? An isolate or a wider scope may be necessary; external side effects are not rolled back merely by widening cleanup. |
| Cleanup encounters a second failure or a native call remains active. | Does the secondary failure compromise more state, and can affected work quiesce? A blocked call alone is not proof of corruption, but its stack and accessible resources must remain live. Continue to honor the selected primary-failure and blocked-wait policies. |
| A runtime invariant fails or native code may have corrupted memory. | Can the affected state and its boundaries actually be trusted? Context or process integrity may be at risk; in sufficiently damaged state, even coordinated cleanup or reporting may be unsafe or impossible. Arbitrary native corruption cannot be reliably classified by the runtime. |

A possible decision sequence is to identify affected execution and resources,
pause normal work in the uncertain affected context, and determine whether
quiescence, cleanup and safe access outside a candidate scope can be
established. Consider task, isolate, context and process consequences as
applicable; these are not necessarily interchangeable or a simple nesting
hierarchy. Failure scope and the public boundary are separate: a fatal that
escapes a C export still returns `MEO_FATAL` and poisons that context even if
the originating task could otherwise have been contained.

The evidence must remain valid while other work runs, including across
concurrent failures, native calls and cleanup. An escalation must also
account for newly affected work before it continues; how to coordinate that
transition is open. The selected direction is to escalate to the smallest
scope whose containment and required cleanup can be established as safe when
a narrower scope cannot be proven safe. If no such scope can be established,
affected work remains paused rather than being declared safe by default,
subject to the integrity-failure exception below. This does not promise that
cleanup will finish, or that a corrupted process can be safely contained or
cleaned up. How to establish and maintain that evidence and coordinate
escalation remains open. No category above proves a specific scope, and no
production classifier or scheduling mechanism is approved here.

**Serious integrity failure — selected direction.** If serious runtime or
process integrity damage is detected, safe containment cannot be established,
and continued execution is unsafe, emergency process termination is allowed.
This includes a process hosting a C library. Cleanup, diagnostics and a return
to the host cannot be guaranteed in that situation. A blocked native call,
elapsed timeout or uncertainty alone is not proof of such damage and does
not by itself authorize termination. How to detect and distinguish qualifying
failures remains open; arbitrary native corruption may be undetectable.

**Possible integrity signals — candidate, unapproved.** A signal needs
context and a trustworthy observation before it can support an integrity
decision. None of these examples automatically authorizes termination:

| Observation | Questions and limits |
| --- | --- |
| A runtime ownership, root or reclamation invariant is violated. | Is the check valid at this lifecycle point, including intermediate cleanup states, and is the evidence itself trustworthy? An implementation or validator defect may be indistinguishable from damaged state without further evidence. |
| Scheduler or synchronization bookkeeping is inconsistent. | Can active execution, published roots and pending retirement still be accounted for? A damaged coordination mechanism cannot be assumed capable of safely pausing or cleaning up participants. |
| A native binding reports a contract violation or returns an invalid value. | Did managed code detect and reject it before unsafe access or shared mutation, or is wider state potentially affected? A bad result alone does not establish memory corruption; arbitrary corruption may leave no detectable signal. |
| Allocation fails, a checked operation reports an error, or a call blocks. | These are not by themselves evidence of integrity damage. Apply the relevant failure and blocked-wait policies unless separate evidence establishes a more serious problem. |
| A process fault or external diagnostic reports possible memory corruption. | The runtime may not receive a reliable notification or be able to continue safely. Sanitizers and diagnostic tools provide evidence in tested executions, not a production corruption detector or proof of recovery. |

Any future classification must account for whether its own observation,
failure bookkeeping and coordination remain trustworthy. Reporting is best
effort, and the absence of a signal is not proof of intact state. Criteria for
credible detection, the response to each signal and platform-specific
termination mechanisms remain open; this map adds no production behavior.

**Evidence for a containment decision — candidate, unapproved.** A future
decision needs evidence about actual affected state, not just the failure
category. These are necessary questions, not sufficient checklists:

| Candidate scope | Evidence needed before work outside it can resume |
| --- | --- |
| Task | The task and its dependent execution can unwind safely, or remain safely retained while a native call or cleanup is blocked; their partial operations, owners, roots and exception state remain accounted for. Isolate state and other tasks' accessible resources remain consistent, and active native access is compatible with their continued work. |
| Isolate | Its tasks and descendants affected by termination can quiesce or remain safely retained; its heap, statics, pending cleanup and in-flight communication remain accounted for. Other isolates and any shared runtime or native state they access must remain safe. |
| Context | All affected isolates, exports and runtime-owned resources within the context can be contained; active calls and their accessible state remain valid through cleanup. Other contexts and process-wide runtime or native state they access must remain safe. An escaping export fatal still poisons its context. |
| Process | No work outside the process is assumed recoverable by the runtime. Determine whether even in-process coordinated cleanup or reporting is safe; if integrity is too damaged to establish that, neither is guaranteed. External native effects are not undone. |

For each candidate, establish ownership and lifetime of every affected stack,
root, partially constructed value, detached reclamation and native resource
until its final user and any observer are finished. Establish how affected
execution reaches safe points, how shared state and communication are
protected during the transition, and how the evidence stays valid as cleanup
and other work progress. A blocked native call or user cleanup can prevent
completion indefinitely without making its retained state disposable.

These obligations also apply during escalation and overlapping failures; the
classifier cannot assume that observations taken before another task runs
remain true afterward. Allocation-independent failure bookkeeping and a
trustworthy way to publish and maintain the decision are still needed.
Existing feasibility probes cover only controlled interleavings and do not
establish these properties for a production scheduler.

**Escalation coordination — candidate, unapproved.** A wider scope cannot be
made safe merely by changing a scope label. A possible logical sequence is:

1. Retain the primary failure and affected execution state; request that
   normal work in the uncertain affected context pause. Permit work needed
   for safe quiescence and cleanup.
2. Identify work and resources that may become affected by the wider scope,
   including active and suspended tasks, descendants, native calls,
   communication, shared state and observers. Prevent newly affected work
   from starting or resuming normal execution while its safety is unknown.
3. Coordinate with work already running. A pause request is not proof of
   quiescence: managed execution may need a supported safe point, and a
   native call may remain active indefinitely. Retain every stack, owner and
   resource that can still be accessed; do not forcibly reclaim them.
4. Establish and maintain the containment evidence for the wider scope.
   Resume work outside it only after that work is shown safe, even if cleanup
   inside it remains blocked. If no safe scope is established, keep affected
   work paused subject to the integrity-failure exception above; do not infer
   safety from a timeout or a missing response.
5. Continue applicable cleanup and eventually retire execution and state only
   after their users and observers have finished. If another failure changes
   the assessment, repeat the coordination for any newly affected work.

Transitions must handle simultaneous failures and concurrent start, resume,
completion and retirement without missing an affected participant or
publishing a partial decision as settled. The first recorded failure remains
primary in its scope under the selected policy, even if a more severe
secondary failure widens that scope; how independently recorded failures
merge when scopes overlap is still open. Synchronization must not require
holding a coordination lock across arbitrary user cleanup or a potentially
blocked native call. A native call already active cannot be assumed stopped
or rolled back, and may make a proposed containment boundary unsafe.

The ordering, synchronization mechanism, evidence representation and
behavior when coordination itself encounters damaged runtime state remain
unresolved. This is not a production protocol or proof that quiescence,
cleanup or reporting will always complete.

**Illustrative lifecycle map — candidate, unapproved.** These are logical
phases, not proposed public APIs or a production state machine:

| Phase | Execution and retention obligations |
| --- | --- |
| Created or runnable | The task has its language owner; the scheduler can enumerate it without taking that ownership. Until execution is finished, retain any allocated stack and all roots and state needed to resume or clean it. |
| Running | One coroutine executes in an isolate at a time. A synchronous native call is still executing on its worker, including while blocked; it is not automatically a safe suspension point. |
| Suspended | Save the execution, root and exception state needed for that task. Its stack and reachable owners remain live until it resumes or completes cleanup. |
| Cancellation or fatal cleanup | Stop normal execution in the affected scope, retain the task and its cleanup state, and resume suspended tasks only at supported safe points. Task-owner destruction requests cancellation; it does not free a still-active stack. Fatal classification and escalation remain separate decisions. |
| Completed and retired | Publish a result or failure only under the applicable task or export contract. Reclaim a stack off-stack only after execution, cleanup and native access have ended and no observer can still use the stack or its data. Retain the completed result while its task owner requires it. |

These phases can overlap across tasks. A pending fatal outcome is not itself
proof that every task or isolate has stopped: pause normal work in the
uncertain affected context, then resume only work outside the established
failure scope when its safety is demonstrated. A blocked native call keeps
its worker, stack and accessible resources alive; under the current
one-executing-coroutine-per-isolate rule it does not free that isolate for
another coroutine. Other isolates or contexts may progress only when their
state and native interactions are safe and a worker is available. This is a
safety boundary while proof is missing, not a new permanent language
restriction.

**Owner destruction during a blocked native call — candidate, unapproved.**
Destroying a task's language owner requests cancellation; destroying an
isolate owner requests termination. Neither request proves that executing
native code has stopped or that its stack and accessible resources can be
reclaimed. Public invalidation and eventual physical retirement are distinct.

The following cases need a coordinated ownership and lifetime design:

| Interleaving | Required accounting |
| --- | --- |
| Owner destruction wins before the task starts or resumes. | Prevent normal execution once cancellation takes effect, account for any saved roots and partial state, and retire only when no scheduler or observer can still access them. |
| A synchronous native call is already running. | Retain its worker, stack and everything it can access until it returns, potentially indefinitely. Under the planned isolate exclusivity rule the blocked call does not free that isolate for another coroutine. |
| The native call returns while cancellation or termination is pending. | Coordinate the return and cancellation so cleanup proceeds at a supported point without restarting normal work after cancellation takes effect. Exactly-once release still depends on the applicable native contract. |
| Completion or result publication races owner destruction. | Coordinate owner invalidation, completion and any observers; do not reclaim a result or task state still in use. The precise race and publication rules must be defined consistently with the existing task and await design. |
| Fatal cleanup overlaps cancellation or termination. | Preserve fatal priority, account for secondary cancellation and retain blocked state. The selected no-budget and blocked-wait directions continue to apply; a separate serious integrity failure may permit emergency termination. |

If destruction removes the language owner before execution retires, some
already-available scheduler or cleanup state must preserve the information
and storage still needed. Whether that means retaining owner-associated
storage or another safe arrangement is unresolved; moving or freeing storage
that a native call or observer can still access is not allowed. The design
must account for nested owners, descendant isolates, exception frames and
in-progress reclamation without introducing an ownership leak or requiring
allocation for mandatory cleanup.

How cancellation is published, how concurrent observations and completion
are synchronized, and whether owner destruction can return before physical
retirement remain open for tasks. The planned isolate termination request is
non-suspending. This map does not authorize asynchronous native retention,
change native binding contracts, or establish a production scheduler.

An isolate undergoing termination retains its tasks, heap, static state and
other required cleanup state until all applicable work and descendant
termination have safely completed. If a native call or required fatal
cleanup never returns, retirement can remain pending indefinitely. At a C
export boundary, keep the context unavailable while the call is active; a
fatal outcome that escapes the export must follow the selected `MEO_FATAL`
and context-poisoning contract, with output publication rules preserved.
The map does not settle worker handoff, stack migration, ordinary-exception
frames, failure classification or the reclamation-tracking mechanism below.

**Safe resumption — unresolved proof obligations.** Before allowing a task
outside the failure scope to run, a future scheduler must establish and
maintain, at least:

- The failure is contained and the runtime, shared statics, heap and any
  state the task can access remain consistent throughout its execution.
- Active and suspended owners, exception state, roots and stack lifetimes
  remain valid; in-progress invalidation and pending expirations are either
  safely completed or otherwise correctly accounted for.
- A native call still in progress cannot race unsafely with resumed work over
  shared state or resources, and everything it can access remains alive.
  Unsafe native behavior depends on its binding's actual contract, not
  ownership assumptions that the runtime cannot verify.
- Execution respects isolate exclusivity, available workers, native thread
  affinity and supported stack, TLS and exception-frame behavior. A blocked
  call does not itself establish that its isolate can run another coroutine.
- C export context locking, poisoning and output contracts remain intact;
  internal task scheduling does not authorize concurrent external context
  use.

The current same-thread probe swaps a limited set of execution state and
checks suspended roots; it does not establish these obligations for concurrent
native calls or production scheduling. If safety cannot be established, the
affected work remains paused subject to the integrity-failure exception
above. These are necessary conditions, not a complete proof or an approved
implementation.

**Blocked native-release trace.** In the current synchronous runtime,
`meo_release_owner` removes the owner before destroying its object.
Destruction invalidates weak references, unlinks a node being reclaimed, and
calls its release function before freeing that node. `NativeResource` disarms its
handle and advances the view epoch before entering native release. If that
call never returns, the C cleanup frames and in-progress reclamation remain
live; disarming does not prove that native release completed. Do not retry
the release or reclaim state the call or cleanup frames can still access.

The suspended-owner debug registry does not represent that in-progress
reclamation by itself. A future design permitting other work during the wait
must account for the cleanup's intermediate state and native access, as well
as the isolate and worker constraints above. The current synchronous call
does not establish that another coroutine in the same isolate can run.
This trace is code inspection, not a blocked-release concurrency test.

**In-progress reclamation tracking — candidate, unapproved.** One direction
to investigate is an allocation-free record for each active reclamation,
linked to its task or scheduler-owned state. A record could live in a retained
cleanup frame or other already-available storage, provided its lifetime and
safe observation are established. Nested cleanup needs distinct records.

The record would identify the operation and its protected in-progress state;
it would not make the resource usable again or imply that native release has
completed. Publication must happen before ownership becomes invisible to the
normal root census. Updates and retirement must be synchronized with observers,
and storage must stay valid until no observer can use it. No synchronization
may assume that a native release will return promptly. The existing debug
validator would need explicit rules for such intermediate states rather than
treating each as an ordinary strong owner.

Tracking only the currently released handle is insufficient. Pending weak
expirations can be held in cleanup-local lists, and list and map clear paths
detach multiple owned objects and retain traversal storage in their active
frames. A complete design must account for all still-live detached work,
including nested reclamation and failure paths, without allocating during
mandatory cleanup. It must also establish how native access, isolate
exclusivity, stack affinity and potentially unsafe shared state are handled.
The record alone neither proves safe resumption nor replaces the retained
stack. No production design or implementation is approved by this candidate.

**Failure during cleanup.** The selected direction is that an already-fatal
outcome remains primary if a `finally` has an uncaught secondary exception or
another failure. The failing action stops, its partial temporaries and owned
values are released, and cleanup continues through applicable enclosing
scopes and finalizers. A secondary exception caught inside `finally` follows
the normal catch rules. A more severe secondary failure may still require
escalation to a wider failure scope.

Saved primary exceptions must stay owned until they are restored or
explicitly released. Secondary failures need bounded, allocation-independent
diagnostic state, including an indication if details overflow; delivery is
best effort when an external diagnostic sink fails. This direction applies
to fatal cleanup only; normal exception and return behavior must remain
compatible unless separately approved.

**Fatal failure and cancellation.** The selected direction is that a fatal
failure takes priority when it overlaps with cancellation; cancellation is
retained as secondary context. This does not change the separately planned
priority of cancellation over an ordinary exception.

**Independent fatal failures.** If independent fatal failures occur in the
same scope before a primary is selected, the selected direction is to keep
the first recorded failure primary and report the others. Recording order can
vary between runs. A more severe failure may still require broader escalation.

Mandatory runtime destruction must run without interruption or allocation.
The [allocation failure regression](../../tests/fixtures/oom_mandatory_cleanup.meo)
checks that a live weak observer expires before the inner finalizer runs
and that no further allocation is attempted after the injected failure.
The [nested control-flow regression](../../tests/fixtures/cleanup_nested_routes.meo)
checks scope exit, finalizer order and the original payload after rethrow.
User-written `finally` code can allocate, and native calls can fail or block.
Each registered cleanup or native release reached is *attempted* once under
its existing contract, not that the operating system or native code
guarantees success. An infinite loop, stuck native call, corrupted runtime or
process termination can prevent later cleanup from being attempted.

**Fatal-cleanup budget.** The selected direction is not to impose an
execution budget on user `finally` blocks during fatal cleanup. They may
therefore run indefinitely and prevent subsequent cleanup from starting.
The planned application shutdown timeout does not by itself terminate the
process while that user fatal cleanup is still running.
When an observer can detect long-running user fatal cleanup, the selected
direction is to report it once after a configurable delay without interrupting
it. The report indicates duration, not proof that cleanup is stuck; it cannot
be guaranteed if no observer can run or the diagnostic sink fails. The delay
default and reporting mechanism remain open.
If a fatal failure occurs during cancellation cleanup, stop applying the
cancellation budget to remaining applicable cleanup. Cleanup already skipped
or interrupted before the fatal failure cannot necessarily be recovered.
The separately planned cancellation/termination budget otherwise remains
unchanged.

**Blocked native calls.** The selected direction is to wait for a native call
to return rather than time out and force termination. The affected stack and
resources accessible to that call must remain alive while waiting, which may
be indefinitely. Cleanup completion therefore cannot be guaranteed. This
does not rule out escalation for a separate, more severe integrity failure.
The selected direction also keeps waiting after the planned application
shutdown timeout rather than terminating solely because the timeout expired.
When an observer can detect the wait, the selected direction is to report it
once. Reporting cannot be guaranteed if no observer can run or the
diagnostic sink fails; the reporting mechanism remains to be designed.

**Boundaries and migration.** Application and C-library boundaries would
translate the internal fatal outcome to their existing public contracts,
including library context poisoning and per-export output rules. They must
not return a context for reuse or free a stack while a task or native call
can still access it. Different library contexts must remain independently
usable when safe; a process-wide failure lock is not implied. Fatal-status
propagation alone does not remove existing ordinary-exception `setjmp` frames,
make cross-thread `longjmp` valid, or establish that a C stack, TLS and
native calls can migrate. A full ordinary-exception redesign, original-worker
handoff, or another supported mechanism remains a separate decision.

Task-level containment within a context must not bypass the existing C export
contract. The selected direction is that a contained task-level fatal failure
that escapes an exported call returns `MEO_FATAL` and poisons its context.

Before production adoption, define failure classification, finalizer
continuation and the mechanism for reporting waits.
Validate actual generated fatal paths and all relevant
runtime helpers, not only the fixture-specific status transformation. Required
evidence includes partial construction and returns, pending exceptions,
multiple suspended stacks, exactly-once resource cleanup and failure
injection on supported platforms. The current experiments are not that
evidence.
