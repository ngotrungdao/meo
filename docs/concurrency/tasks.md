# Tasks and suspension

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Remove nullable result arguments. Resolve non-void weak await results while preserving the existing task lifetime rules. The earlier examples below describe the Phase 47 baseline.

## Using tasks

Immediate `await` does not allow a local task to capture a strong socket.
Keep an accepted stream in the accepting function, dispatch copied jobs
and write replies there. For long-lived connections see the
[stream map and socket handoff patterns](../guides/socket-handoff.md).

```meo
// stdout: 21\n42
import std.console { print };
void main() {
    int64 baseValue = 20;
    own Task<int64> workOwner = async {
        yield();
        return baseValue + 1;
    };
    weak Task<int64> workView = &workOwner;
    own Task<void> readerOwner = async {
        print((await workView) ?? 0);
    };
    await readerOwner;
    print(await workOwner + await workOwner);
}
```

`async` queues a block; it does not start a thread. `yield()` gives other
runnable tasks a turn. `await` can suspend through ordinary calls. Use
`Task<void>` for work without a result. Results can also be eligible values, including strings.
Each successful await
copies the retained result. `TaskResultCopyException` affects only the
failed copy; another await may retry.

An `own` local owns its task. A class can own an `embed` task field, initialized
or replaced with `parent.workChild = async { ... };`. Replacing it or losing the parent cancels unfinished work. Bare launches and
ownership transfers are rejected. [Captured bindings](../language/closures.md#callable-ownership)
are read-only. Values are copied at launch. For mutable work, initialize a
fresh task local from the captured value before the `try` so its `catch`
and `finally` blocks can observe updates. Use an explicit `weak` reference
to observe a managed object without capturing its strong owner.
Multiple tasks can await the same weak reference. An already expired
weak reference requires a fallback for a non-void result. Cancellation during a
pending wait raises `TaskCancelledException`. A committed delivery survives
owner destruction. A task cannot catch its own cancellation.

An unhandled task exception is retained and raised again on each await.
Each observer adds its own [await locations](../language/exceptions.md#exception-diagnostics-and-stack-traces)
without changing the stored throw trace or another observer's history.
Destroying an unobserved failure reports it. Cyclic waits are fatal rather
than silently hanging. `finally` cannot suspend. Each cancelled task, including
an isolate's root task during termination, gets 10,000 cleanup checkpoints
by default. Nested calls and finalizers spend the same allowance. The
first checkpoint beyond the limit reports exhaustion once for that task.
Ordinary handlers cannot catch exhaustion. The runtime skips remaining
user cleanup and still releases owned values and pending returns.

Set the environment variable `MEO_CLEANUP_BUDGET` to a decimal integer
from 0 through 4294967295 to change the allowance. The scheduler reads it
once before starting user code or worker threads. Invalid values produce
a diagnostic and startup failure. Zero skips user cleanup on cancellation.
Normal execution and fatal cleanup are exempt. Checkpoints measure work
in Meo code and cannot interrupt a blocked native call.

The root and each unfinished task reserve 1 MiB by default. On desktop,
each starts with a 64 KiB accounting charge that grows with observed stack
depth. The per-isolate and process-wide soft budgets both default to 64 MiB,
separate from the temporary 256 MiB virtual reservation cap. These charges
are estimates, not measurements of physical memory. Exceeding either
budget or reaching the low-stack threshold triggers fatal cleanup in the
affected isolate. See [stack limits](../internals/runtime.md#stack-reservations-and-growth).

## Suspension in cleanup

The compiler rejects a call in `finally` if it can reach an operation
that may suspend the current task. For example, this program is rejected
at the call to `clean`, even when the body of `pause` is declared later.

```meo
// error: may suspend
void clean() { pause(); }
void pause() { yield(); }
void main() {
    try {} finally { clean(); }
}
```

Suspension points include `yield()`, `await`, blocking channel send and
receive, asynchronous file reads, asynchronous TCP operations and retained
callback dispatch. A ready result or a zero timeout does not exempt a
potentially blocking operation. Use `trySend` or `tryReceive` for nonblocking
channel access. Launching a separate task does not run its body inline.

These checks apply even when the program has no other runnable task.
User-defined enum methods participate in the same analysis as ordinary
functions. The [restricted call tests](../../tests/language/control/restricted_calls.py)
cover expressions passed to constructors in both `finally` and `atomic`.
An ordinary caller may suspend while computing an argument to `new`.
[Construction](../memory/lifetime.md#construction-cd) itself always excludes
suspension and isolate creation. The [construction tests](../../tests/memory/ownership/ownership_audit_atomic.py)
cover field initializers and base calls, including `super(...)` arguments,
implicit calls and compiler-supplied constructors.

### Callable targets in cleanup

Two values of the same callable type can have different suspension behavior.
This program is accepted. The first call to `run` can yield. The second
receives a copy of `finish` made before the reassignment.

```meo
// stdout: done
import std.console { print };
alias Action = void Function();
void finish() { print("done"); }
void pause() { yield(); }
void run(Action jobValue) { jobValue(); }

void main() {
    Action jobValue = finish;
    Action copyValue = jobValue;
    jobValue = pause;
    try { run(jobValue); }
    finally { run(copyValue); }
}
```

Changing the last call to `run(jobValue)` makes the program invalid.
The [compiler analysis](../../compiler/src/effects/sema_effects.c)
tracks callable assignments, parameters, return values and captures by
value. It follows calls through constructors, generic specializations and
recursion. It combines possible targets at branches and repeats loop
analysis until no new targets reach the next iteration. A finalizer must
be safe on exceptional exits too. Cancellation can occur between two
assignments even if the second assignment restores a safe target.

A strong local constructed with a known class selects its actual method.
For a dynamic receiver the check includes the possible implementations
of its virtual or interface method.

The compiler tracks each callable field separately on a fresh, strong
local object with no base class. The field must be an instance field
without an initializer. Constructors can assign simple names other than
`this` directly to fields and branch on simple names or literals. Both
arms contribute possible targets. A missing assignment retains the incoming
state, which starts unknown. Calls and loops in constructors disable this
proof. Each construction uses its own bound arguments, including reordered
named arguments. See the [constructor example](../../tests/concurrency/coroutines/runtime/suspension_constructor.meo).

A direct assignment can replace a target independently of other fields
and owners. See the [field example](../../tests/concurrency/coroutines/runtime/suspension_fields.meo).

Meo rejects direct strong arguments. A weak alias exposes the owner,
so the compiler conservatively treats a callback read through it as
potentially suspending. Copy the callable value before exposing the owner
when a non-suspending target must be proven. See the
[callback example](../../tests/concurrency/coroutines/runtime/suspension_weak.meo) and
[rejected weak call](../../tests/concurrency/coroutines/invalid/reject_suspend_weak_alias.meo).

Calling an instance method
or binding it as a callback also exposes its receiver. The method may
replace a callback field or publish a weak alias. A later read of the
field therefore cannot rely on the previously assigned function.
This conservative rule applies only to suspension analysis. Weak lifetime
and resource checks are unchanged.

For a bound virtual method, a fresh local constructed with its exact
declared class identifies the implementation to check. A base-typed
owner of a subclass still requires the compiler to consider overrides.

Untracked reads have unknown targets. Both cleanup and atomic blocks reject
invocations when a target remains unknown. The compiler limits specialization of
the analysis to 128 distinct input combinations per function and 128
capture combinations per closure. Beyond those limits it treats additional
inputs or closures as unknown. These limits affect compilation only.
The [L24.4 evaluation](../language/closures.md) explains why checked
non-suspending callable syntax remains deferred.

During cleanup, the scheduler suppresses implicit task switches across
nested calls. Cancellation checkpoints and the cleanup budget still apply.
An external C call can block its thread. This check makes no guarantee
about native blocking, reentry or failure handling.

---

[Concurrency](README.md) · [Documentation index](../README.md)
