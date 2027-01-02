# Exceptions and handling failures

> **Status:** current · **Authority:** language rules · **Owner:** language design

`try`, `catch`, `finally`, `throw`, `rethrow` and `exception` are [reserved](lexical.md#keywords-and-separators).

## Exceptions

Declare custom exception values with primitive or string fields. A leading underscore marks a private field.
Name a string field `message` to expose its text in the debugger's exception
details. When migrating an exception with a `v_message` field, rename the
field and its uses together. The old spelling is an ordinary field name.

```meo
exception Failure {
    int64 code;
    string message;
}
```

Throw a constructed exception with its fields in declaration order, or rethrow the currently caught exception:

```meo
throw Failure(7, "problem");
rethrow;
```

Handle exceptions with typed catches, an optional final universal catch, and an optional `finally` block:

```meo
try {
    risky_operation();
} catch (Failure error) {
    print(error.message);
} catch {
    print("other exception");
} finally {
    print("cleanup");
}
```

`rethrow;` is valid only inside a catch and preserves the [original stack trace](#exception-diagnostics-and-stack-traces). Throwing a caught value with `throw` captures a new trace. Exception fields and catch bindings are immutable, and exception values cannot be stored in ordinary variables or passed to or returned from functions. Custom exceptions unwind managed scopes before propagation. Managed allocation failures raise [`OutOfMemoryException`](#emergency-allocation-failures). Exhausting the emergency reserve is fatal.

### Implemented exception subset

The current compiler supports explicit custom exception values and synchronous control flow:

```meo
exception Failure {
    int64 code;
    string message;
}

try {
    throw Failure(7, "problem");
} catch (Failure error) {
    print(error.code);
} catch {
    print("other exception");
} finally {
    print("cleanup");
}
```

`rethrow;` is valid only inside a catch clause. Exception fields and catch bindings are immutable, and exception values cannot be stored in ordinary locals, fields, parameters, or return values. Custom exceptions propagate across function calls and trigger compiler-managed cleanup before their caller's matching handler runs. General runtime faults such as invalid arithmetic remain fatal.

#### Exception diagnostics and stack traces

An ordinary `throw` captures the active Meo functions before any owner
cleanup or finalizer runs. This includes `throw error;` in a catch.
`rethrow;` forwards the original record and trace, even after a nested
handler has caught another failure.

An uncaught exception or an unobserved task failure prints its original
throw site, followed by the innermost function and its callers. Each
frame shows the active source statement. Constructors, methods and
static initializers include their owning type. A failed task retains the
original trace. Each observer separately records the await sites through
which the error reached it. For example, the
[await fixture](../../tests/concurrency/tasks/runtime/trace_await.meo) produces the following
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

---

[Language reference](README.md) · [Documentation index](../README.md)
