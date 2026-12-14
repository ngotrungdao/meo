# Functions and control flow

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

- [Function lowering](../../compiler/src/codegen/c/emit_c_functions.c),
  [closure lowering](../../compiler/src/codegen/c/emit_c_closure.c), and
  [exception lowering](../../compiler/src/codegen/c/emit_c_exceptions.c).
- [Runtime cases](../../tests/harness/runtime_cases.json),
  [rejection cases](../../tests/harness/rejection_cases.json), and
  [cleanup probes](../../tests/harness/run_probes.py).

## 7. Functions, closures and control flow

- Functions and methods accept value parameters by value (`v_`) and managed object parameters as weak references (`w_`). The existing owner retains ownership, including when an embedded child is passed. Copy elision is allowed. Strong, embedded, ref, out, and inout parameters are prohibited. Parameters are mutable locals by default and may be readonly. Named and required named parameters and compile-time constant defaults are supported. Arguments are evaluated left to right, with cleanup on every exit path.
- Overload by parameter type/count, not return/name alone. Exact beats implicit, non-generic preferred otherwise equal, fewer defaults otherwise equal, ambiguity error; static types, no lossy or ownership bypass. Complex ranking pending.
- Callable signatures use aliases such as `alias Unary = int64 Function(int64);`; a named function reference and a lambda such as `(int64 v_value) { return v_value + v_delta; }` have that callable type. Calls use `callback(args)`, and weak/nullable callbacks use `callback?.(args)`. A call that may be skipped because the callback is weak/expired produces a nullable result; invoking a live strong local closure produces its declared result type.
- Capturing lambdas are compiler-generated callable objects. Capture primitives and value types by copy (a snapshot at closure creation) and weak references as weak references; strong owners and embedded objects cannot be captured, and locals cannot be captured by reference. Nested closures capture values through each enclosing closure as needed, and take their own snapshots when created. A capturing closure is owned by a function-local strong callable (`Callback s_callback = lambda`) or created directly in an embedded callable field (`this?.e_callback.create(lambda)`); it cannot be transferred or returned. Captured weak fields use normal validation. Invocation keeps its execution frame independent if the closure destroys itself.
- Ordinary noncapturing function references and weak bound instance method references are copyable callable values and may be passed or returned. Bound methods retain only a weak receiver, use normal virtual/interface dispatch, and become unavailable when the receiver expires. Callable aliases support concrete specializations of generic signatures and require an exact signature with no variance in V1; a non-suspending function is assignable to an unrestricted signature. Polymorphic callable values, effect-constrained callable signatures, and capturing-closure owner returns are not implemented.
- Lexical blocks; strong local lifetime declaring scope; cleanup reverse successful initialization on all exits; suspension retains locals; each loop iteration scope; no explicit early strong destruction V1.
- if/else, for/while/do while/for-in, break/continue and labeled enclosing loops, early return, short-circuit &&/|| and ternary, bool conditions, no goto. Switch statements/expressions, exhaustive expression and enum, no fallthrough, constant/type/null patterns, nested struct destructuring copies, object binding weak; collection and extractor patterns deferred.
- Implemented switch spelling is `switch (value) { case pattern: statements; default: statements; }`; expression arms use `case pattern => expression, default => expression`. Patterns are simple constants or enum members, `null`, `is Dog w_dog` runtime class matches, and nested positional struct patterns such as `Box(Point(v_x, v_y))`. A nested pattern on a nullable struct field matches only when the field is present. A type binding is weak; destructured fields are independent value copies in declaration order. Switch subjects evaluate once and arms do not fall through. Enum switches without `default` must cover every member (and `null` for nullable enums); switch expressions must be exhaustive, using all enum members, `true`/`false` for bool, or a `default`. Collection/rest and custom-extractor patterns are not implemented.
- Explicit types or `var` static inference; ownership explicit `strong var`/`weak var`; readonly and const. Typed values default initialized; inferred requires initializer; strong direct construction. No local shadowing within same function, field/parameter name overlap via this; no dynamic/uninitialized variables.
- Const compile-time values/functions also callable runtime, deterministic local mutation/loops/recursion bounded, struct/string/generic computation, no classes/weak/embed/mutable global/I/O/native/task/isolate/suspend. Compiler limits and checked arithmetic; immutable constants may share. Macros deferred.

## 9. Exceptions and cleanup

- Immutable exception values, not objects; typed catch; custom immutable primitive/string/enum fields, no refs/native/closures/inheritance/methods V1. Cannot escape catch via fields/collections/return/args/capture; copy fields instead. Throw caught value allowed; lexical rethrow preserves trace, new throw new trace.
- Finally on all exits, no suspend/switch or return/break/continue escaping finally. Original exception priority, cancellation higher priority, secondary diagnostics. Mandatory runtime cleanup continues even if user cleanup fails. Bounded cancellation/termination finally budget shared across nested calls; exhaustion skips user cleanup but not mandatory destruction.
- OOM catchable via bounded allocation-free emergency record; mandatory cleanup no allocation; fatal if emergency exhausted.
- Unhandled task exception affects task only, retained result/error for repeat awaits, unobserved diagnostics. Weak await nullable if expired before start; cancellation of awaited task catchable distinct from self-cancellation. Multiple waiters; commit irreversible; before commit destruction cancels, after commit result independent. Exact finally ordering still to specify.

### Implemented exception subset

The current compiler supports explicit custom exception values and synchronous control flow:

```vo4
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

`rethrow;` is valid only inside a catch clause. Exception fields and catch bindings are immutable, and exception values cannot be stored in ordinary locals, fields, parameters, or return values. Custom exceptions propagate across function calls and trigger compiler-managed cleanup before their caller's matching handler runs. Built-in runtime faults and out-of-memory conditions are not catchable; allocating the exception record can itself fail fatally. Cancellation, tasks, retained exception traces, and allocation-free emergency records are not implemented.

