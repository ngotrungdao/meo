# Programming Language Design — V1 (corrected master specification)

**Revision:** 2026-12-08, after the designer's correction of the previous Markdown draft.  
**Status:** Design specification, not an implemented compiler or a verified memory-safety proof.

This revision reconciles the original design discussions, the subsequent detailed design decisions, and the previous V1 document. It incorporates the latest explicit designer instructions as authoritative. Available historical conversation excerpts and the consolidated decision history were reviewed; this is not a verbatim transcript and not every original message was retrievable. Illustrative APIs and grammar are not newly approved syntax.

## 0. The foundational decisions — read these first

These are non-negotiable V1 requirements. They take precedence over any conflicting historical proposal or generated implementation suggestion.

| Decision | Required design |
|---|---|
| Compiler backend | **Tiny C Compiler (TCC)**. Translate the source language into C, then compile/link with TCC. |
| Generated code | Portable C99 where practical; use the runtime for checked operations and platform-specific functionality. |
| Development and release | Bundle TCC and use it for both development and production. No mandatory LLVM toolchain. |
| Strong pointers | Function-local declarations and **class static strong properties only** may hold strong pointers. Each root has one permanent owner, tied respectively to its lexical scope or isolate lifetime. |
| Instance object properties | **Weak or embedded only.** Instance objects cannot hold strong class-object references. Primitive and other allowed value properties are ordinary values, not pointers. |
| Class static object properties | A static strong property is an isolate-owned root, initialized from a fresh constructor and destroyed at isolate shutdown. Static roots cannot be reassigned, transferred, or declared as top-level globals. |
| Embedded objects | Owned directly by a parent, created in place under that parent, exposed only through weak references; never transferred. |
| Weak pointers | Do not own, extend lifetime, or upgrade to strong. Automatically behave as null when the target dies; access via `?.`. |
| Memory management | Deterministic single-owner lifetime and embedded ownership trees. No tracing GC, ARC object ownership, manual managed deallocation, or ownership transfer. |
| Concurrency | Isolates from day one, no shared mutable managed heap; stackful coroutines inside isolates. |
| Language design policy | Solve problems with existing mechanisms first. Do not overengineer; ask the designer before adding a mechanism or syntax. |

### 0.1 Original design history and precedence

- March/September discussions established exactly one owning strong pointer, non-owning weak pointers, automatic destruction at scope exit, and liveness metadata surviving only as necessary for weak pointers.
- December 2–3 discussions explicitly selected translating to C and compiling/running with Tiny C Compiler, including release distribution. Earlier exploration included arenas, ARC, ORC and tracing GC; these are not the final object ownership model.
- December 5 discussions established function-owned roots, weak class object properties, and parent-owned embedded properties. The designer explicitly stated “only function can create strong pointers, class properties can only by weak pointers” and subsequently clarified that embedded properties may be weakly referenced but cannot be transferred. Dynamic embedding unified parent-owned object collections with the ownership tree.
- Later discussions refined automatic cleanup, control blocks, closures, isolates, tasks, type system, native interoperability, and runtime verification. Those refinements must preserve the original model.
- December 8 correction reiterates TCC, function-owned roots, and weak + embedded instance properties. A later explicit designer approval adds one narrow exception: class static strong properties may be isolate-owned roots, but top-level strong globals remain prohibited. This approval supersedes the earlier prohibition on static strong roots without changing instance-property or ownership-transfer rules.

If any other historical rule conflicts with this section, this section wins; do not silently invent a new mechanism to resolve a conflict.

## 1. Philosophy and engineering guidelines

- Simple, safe, native-compiled, statically typed language with deterministic memory management and Dart-like syntax.
- Prevent lost ownership, ownership cycles, dangling managed references and cleanup omissions by construction. No tracing GC or reference-counted object ownership. Weak metadata may use reference counts.
- Use existing mechanisms first, then compiler/runtime implementation or standard library. Do not overengineer V1. Defer nonessential optimizations and benchmark before optimizing.
- Obtain explicit designer approval before introducing any new language mechanism, keyword, syntax or ownership rule. Internal engineering decisions may be made independently.
- Safety and deterministic cleanup outrank performance; performance remains a primary goal. Release builds retain essential safety checks; proven redundant checks may be removed.
- Do not prohibit a useful capability solely because it needs careful design when it can preserve ownership and cleanup guarantees. Object-identity map keys and set elements are planned for investigation rather than permanently prohibited.
- No claim of absolute leak freedom: legitimate retained objects, weak metadata, compiler/runtime defects and arbitrary native code remain possible sources of memory consumption or leaks.

## 2. Initial language design and syntax

The language is a statically typed, Dart-like, native-compiled language that translates to C and uses TCC. It combines function-scoped single ownership, dynamic embedding, weak object references, unmanaged value structs, isolates and stackful coroutines. Ordinary functions can suspend without async coloring. Explicit async blocks launch tasks. No user destructors or ownership transfer.

```dart
class Person {
    public string name;
    public int64 age;
    public weak Person friend;
}

class Application {
    embed Person currentPerson;
    weak Person selectedPerson;
}

void update(weak Person person) {
    person?.age = 34;
}

void main() {
    strong Person person = new Person();
    weak Person ref = person;
    update(ref);
    int64 age = ref?.age ?? 0;
}
```

```dart
class Node {
    embed List<embed Node> children;
    weak Node parent;
}

struct Point {
    float32 x;
    float32 y;
}

void runTask() {
    strong Task<int64> task = async {
        return 30;
    };
    int64 result = await task;
}
```

Exact constructor, collection, module, FFI and effect annotation grammar remains provisional. Examples are not tested programs.

## 3. Ownership and lifetime

- Every managed object has exactly one logical owner. A function-local root is owned for its lexical scope; a class static strong property is an isolate-owned root, initialized lazily and destroyed at isolate shutdown. An embedded child is owned by its parent, without a separate user-visible strong pointer. Strong parameters, returns, and top-level strong globals are prohibited.
- Strong binding is permanent; no copy, move, reassignment, transfer, adoption or reparenting. Fresh construction occurs directly in the intended owner. Instance class object-reference properties are weak or explicitly embedded; strong instance fields are prohibited. A static strong property is the sole class-level ownership exception and must initialize from a fresh constructor. Value properties (e.g. int, string, unmanaged struct) remain allowed. An embedded property is an ownership slot, not a transferable strong pointer.
- Dynamic embedding uses separately allocated stable identities, not inline class storage. Explicit creation prevents eager recursive allocation. Removal destroys the embedded object; parent destruction destroys its descendants. Ownership is a tree and cannot form cycles.
- Weak references never extend lifetime. Weak access always uses `?.`, even after a null check. Expired reads produce null; writes/calls are skipped. Strong access uses `.`. No force unwrap. Ordinary method `this` is weak; constructors have restricted special `this`.
- Compiler may optimize validated regions but must not retain raw addresses across calls, suspension, callbacks or potentially invalidating operations. Retain temporary weak handles and revalidate immediately before final access. No suspension/reentrancy between final validation and primitive access. Cleanup temporaries on all exits.
- Self-destruction through an owning parent is permitted. Active execution storage is retained only as necessary for safe unwinding, not to extend public object lifetime.
- Ordinary functions may return value types, callable values, weak object references, or void. Returned weak references and bound-method receivers do not extend their targets' lifetimes. Strong and embedded object ownership and capturing closure owners cannot be returned. Tasks remain unimplemented.

### 3.1 Ownership examples and illegal cases

```dart
void main() {
    strong Person owner = new Person();
    weak Person observer = owner;
    {
        strong Person temporary = new Person();
        observer = temporary;
    } // temporary destroyed; observer now behaves as null.
    observer?.age = 10; // skipped.
}
```

```dart
class Window {
    embed List<embed Button> buttons;
    weak Button selected;
    string title;
    int64 width;
    // strong Button bad; // ERROR: strong class property.
}
```

The ownership tree starts at a function-local root. Every embedded object has exactly one parent; weak edges can point arbitrarily within the same isolate and can form cycles without creating ownership cycles.

```text
function scope: strong Window
    |
    +-- embedded List
    |       +-- embedded Button A
    |       +-- embedded Button B
    +-- embedded other child

Window.selected --weak--> Button A
Button A --weak--> Window (allowed; not an ownership cycle)
```

Creating a new object directly in an embedded slot or embedded collection is supported. Exact create/access/destroy API spelling is provisional. The following operations are **not** supported: adopting an already-owned object into a parent, returning strong or embedded ownership, extracting an embedded child as an owner, moving a strong reference, promoting weak to strong, or assigning a new object to an already-bound strong variable. A weak observation can be returned.

```dart
void fill(weak Person destination) {
    destination?.age = 30;
}

void main() {
    strong Person result = new Person();
    fill(result); // caller keeps ownership; parameter is weak.
}
```

No need for a new `out`, `ref`, move, region, or borrow language feature to implement this pattern.

### 3.2 Weak access and revalidation

A null check never turns a weak pointer into a strong one or a permanently valid raw address. For an expression such as `button?.text = window.reset()`, retain a temporary weak handle, validate the target, evaluate the right side only if appropriate, revalidate before the final assignment, perform a non-reentrant commit if still live, and release the temporary on all paths. If the reset destroyed the button, skip the assignment and clean up the temporary value. Compiler-proven non-invalidating regions can eliminate redundant validations without extending object lifetime.

## 4. Construction, destruction and weak metadata

### Construction (CD)

- Fields have valid initial values before access; track partial initialization and embedded ownership immediately. Failed construction cleans up all initialized resources.
- Constructors cannot suspend, switch coroutines, create isolates or publish partial objects. Restricted `this` permits field initialization and embedded creation, but not copying, storing, passing, capturing, weak conversion or ordinary instance calls. Non-suspending static calls allowed.
- Base constructor precedes derived constructor; explicit super or implicit parameterless base construction. No virtual calls during construction. Publish only after full chain succeeds.
- Parent destruction during construction invalidates affected subtree immediately, cancels affected constructors, unwinds partial state, and defers storage reclamation if active execution requires it. No resurrection.

### Destruction (OD)

- Automatic exactly-once destruction; no user-defined destructors. Two phases: invalidate all affected weak references, then physically reclaim child before parent by default.
- Iterative traversal, no unbounded recursion, no new allocation during mandatory cleanup, no coroutine switching or user callbacks. Exceptions/cancellation cannot interrupt mandatory cleanup.
- Synchronous logical destruction; deferred physical reclamation only for active execution/native access safety, tracked until complete. Cleanup includes strings, weak handles, collections, subscriptions, timers and resources. Derived-to-base generated cleanup.
- O(N) traversal target excluding resource-specific costs. Allocation-free traversal metadata takes priority over compact headers; exact layout remains unresolved.

### Weak control blocks (CB)

- Lazy control block allocated only when needed; one current block per object. Ownership metadata separate. Count weak copies and compiler temporaries; decrement on every exit. Prevent overflow/underflow.
- Invalidate object pointer before destruction. Reclaim block when weak count is zero and runtime no longer needs it, even while object is alive (clear object's block pointer first). This supersedes the earlier destroyed-object-only rule.
- Isolate-local counters are non-atomic. Failed weak allocation preserves existing state. No allocation during mandatory cleanup. Compiler may eliminate provably unnecessary weak handles.

## 5. Values and type system

- Primitive types are `bool` (1 byte), `int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`, `uint32`, `uint64`, `float32`, `float64`, and `char4` (a 4-byte Unicode scalar). Use explicit-width names for numeric and character types.
- Checked integer arithmetic/conversions by default, including overflow, underflow and division by zero. Explicit wrapping/saturating operations. No undefined behavior or global disable. Same debug/release semantics.
- Lossless implicit conversions only; lossy explicit. Mixed numeric operands require compatible explicit types; no automatic promotion. Bool is not numeric. Literals contextual; default integer int64, floating literal float64.
- IEEE floating-point semantics including NaN, infinity, signed zero and subnormals. Explicit checked operations; float-to-int truncation with range/NaN/infinity checks; lossy int-to-float explicit; exact conversion and rounding facilities.
- Implemented conversion subset: explicit conversions among `int64`, `float32`, and `float64`, strict and nullable decimal and boolean parsing, and numeric/boolean `toString()`. See [numeric conversions](syntax_design_decision.md#numeric-conversions).
- Nullable primitives, strings, structs, enums, flags and distinct values; inline representation for unmanaged values with possible niche optimization. Weak inherently nullable, redundant weak `?` rejected; strong nonnullable; embedded slot may be empty.
- Implemented enum syntax is `enum Status : uint8 { Ready = 5, Busy, Done }`. The backing type defaults to `int32`; signed and unsigned 8/16/32/64-bit backing types, explicit and automatic members, range/duplicate checks, first-member defaults, nullable enums, value methods and static methods are supported. `Status.count`, `Status.count()`, `Status.fromInt64(i)`, `Status.tryFromInt64(i)`, `value.name()`, and `value.toInt64()` provide count, checked conversions, optional conversion, name lookup and integer conversion. Invalid checked conversion raises `EnumConversionError`. `for (Status v_status in Status)` visits members in declaration order without allocating.
- `??`, `??=`, null-aware chains and throw expressions; no postfix force unwrap. Stable nullable local promotion, not weak access promotion. `??=` revalidates after RHS and skips if another coroutine supplied a value.
- Structs are fixed-size unmanaged inline values: primitive/nullable primitive, enum, flags, nested structs; no dynamic strings, object refs, native handles or recursive inline layout. Value copy, return, capture and cross-isolate copy allowed. No inheritance. Natural alignment, declaration order, padding, target sizeof/alignof; packed layout deferred.
- Struct methods/constructors supported; mutating methods inferred automatically (supersedes earlier explicit proposal). Direct mutable storage cannot suspend, switch, escape, relocate or be destroyed during access. Nonmutating snapshot methods may suspend. Default initialization and generated fieldwise constructor when no custom constructor; custom constructor cannot suspend/escape.
- Struct equality fieldwise ignoring padding; IEEE float equality. No custom equality/order by default. Eligible map keys recursively exclude floating-point fields, including nullable floats.
- Enums default int32, explicit integer backing, auto increment, checked range, no duplicates or empty enum, first member default. Explicit checked/nullable conversions, immutable methods, name/iteration/count, exhaustive switch.
- Implemented flags: distinct unsigned values with `uint32` default, unique powers of two, none/all, no unknown bits, masked NOT, bitwise operations, no arithmetic, checked conversion and default none; `.has()` checks all requested bits. See the [flags syntax](syntax_design_decision.md#flags).
- Type aliases preserve identity, including generic aliases. Distinct types unmanaged only, same layout but separate identity, explicit conversions, no inherited arithmetic/order/bitwise, equality same type, eligible keys and cross-isolate copy.

## 6. Strings and collections

### Strings

- Immutable valid UTF-8 dynamic value, independently owned buffer, deterministic cleanup, no ARC/control block. Copy semantics with compiler copy elision; immutable literals may share. Nullable, returnable, cross-isolate copy.
- Construct replacement before releasing old; allocation failure preserves old value (not RHS side effects). Revalidate weak destination after RHS. Final commit non-suspending. Self-assignment safe.
- Explicit byte length/scalar count/index; no ambiguous length or indexing. Scalar iteration; grapheme operations in library. Exact equality, no implicit normalization. Substrings independently owned, explicit byte/scalar slicing, valid boundaries, no views V1.
- StringBuilder ordinary owned library object, geometric growth, append/reserve/clear/toString copy, checked capacity, failure preserves state, no raw pointer or cross-isolate reference.

### Collections

- Fixed Array and dynamic List; value elements inline, weak elements nonowning, embedded elements owned. `List<Person>` ambiguous and prohibited; use `List<weak Person>` or `List<embed Person>`. Embedded elements created directly in collection; no insert existing object/extract/transfer.
- O(1) indexing, bounds checks, initialized defaults, weak null/embedded empty, inaccessible spare capacity. Explicit embedded creation/destruction; resize value/weak defaults. Invalid index throws even with null-aware access if collection is live.
- Evaluate collection/index once, revalidate after RHS; position semantics, expired skips, invalid bounds throws. Compound RHS before current value read, checked arithmetic, final access non-suspending.
- Explicit structural changes are rejected during iteration; reserve and replacement of a value or live weak entry are not structural. Expiration automatically removes weak entries and adjusts active iterators. Iterator compiler-managed, retains weak collection, no raw pointer/escape, expired collection ends, cleanup all exits, prevent version wrap.
- Embedded replacement constructs new before destroying old; failure preserves old, no suspension or reentrant structural mutation of same collection.
- Maps hash table with insertion order; value/weak/embed values and value, weak-identity, or embedded-identity keys. Nullable hashable value keys are supported, with null as a distinct key; float keys and custom hash/equality are not currently supported. Missing null, containsKey, duplicate insert error, replace existing only, value/weak upsert, remove bool. Explicit structural mutation is forbidden during iteration; expired weak keys or values cause automatic entry removal. Key evaluated once, revalidate, missing compound throws. Open addressing and separate ordered entries proposed, randomized string hash, geometric growth, failure preserves state, stable embedded identities.
- Current sets use the same value-key rules and insertion order, or weak or embedded object identity, with add bool and fail-fast explicit mutation. Set operations use caller-provided results and an alias-safe temporary before commit. Embedded-set algebra produces weak observations.
- Weak lists, weak sets, weak-value maps, and weak-key maps automatically remove expired entries, including weak-key maps with embedded values. `hashable` behavior is unchanged. See [the decision register](language-design-decisions.md#planned-object-identity-collections).
- Binary Array<byte>/List<byte> contiguous, explicit endian, safe unaligned access, validate entire range before writes, no partial write/raw pointer, snapshot cross-isolate.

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

## 8. OOP, modules and generics

- Single class inheritance, multiple interfaces, abstract classes, explicit virtual/override, nonvirtual default. Static/constructors/struct/enum methods nonvirtual; mixins deferred. One owner and weak block across base/interface views; devirtualization allowed.
- Public/private/protected/internal module visibility. Class fields/constructors private default, top-level internal, struct fields/interface methods/enum members public. Protected receiver and override visibility details pending.
- Direct fields and computed get/set/getter-only; no setter-only or automatic backing. Readonly value fields assign during construction only. Computed properties non-suspending, nonvirtual default, getters return values only; direct embedded field weak view allowed. No new ownership. Compound computed assignment and readonly embed semantics pending.
- Directory modules, explicit declarations, multiple files, package manifests TOML, qualified/alias/selective imports, no wildcard injection or circular module imports, mutual classes within module allowed, no transitive expose, explicit dependencies, incremental build. Imports do not initialize statics. File extension/resolution details pending.
- Local-only packages: a root `vo4.toml` declares package name, explicit application/library kind, optional version metadata and local path dependencies; sources are under `src`. Applications default to `src/<package-name>/main.vo4`, with an optional entry override. Dependency paths are relative to their declaring manifest, dependency keys match target package names, and only own and directly declared dependency modules are importable. Existing import syntax is retained; missing packages, dependency cycles and duplicate visible module names are errors. On Windows, `vo4c build` builds applications and their local libraries into a package-named executable under `build/`; standalone library output and remote dependencies are deferred. See [package/build syntax](syntax_design_decision.md#packagebuild-milestone) for details.
- Planned Git dependencies, not yet implemented: select a tag or full commit hash, optionally with a repository subdirectory, and record resolved commits in an application-root TOML `vo4.lock`. Different commits may coexist with distinct module and named-type identities; matching exact URL, commit and resolved subdirectory share an instance. Updates are explicit and atomic, with whole-graph and targeted forms; builds support locked and offline modes. Local-only builds need not create a lockfile. Existing visibility and collision rules apply. Branches, version-range solving, Git submodules and LFS are deferred. See [planned Git dependencies](syntax_design_decision.md#planned-git-dependencies).
- Package names follow module-identifier rules, including supported Unicode identifiers; host-invalid required directory and output names are errors. Discover modules in immediate `src` subdirectories and visible module names for collision detection; compile and validate only the entry module and imports reachable from it. Module identities are package-scoped: the same name can occur in separate dependency visibility scopes, but two distinct modules visible to one package cannot share a name.
- A module directory must directly contain at least one `.vo4` file. Process each module's sources in lexicographic UTF-8 filename byte order, not as an initialization order. Package and module names are case-sensitive, declarations match directory names exactly, and host filesystem conflicts or unrepresentable required names are errors.
- Package manifests are strictly validated; dependencies must be libraries, are identified by canonical filesystem location including resolved symbolic links, and shared locations are built once per build. Application entries must be `.vo4` files directly inside the application's own `src/<module>/` directories. Missing imports and mismatched module declarations identify the source file; visible-name collisions identify both package locations. Ignore non-`.vo4` files and nested directories for discovery.
- The manifest reader supports TOML 1.0. Required `[package]` string fields are `name` and `kind`; `version` and application `entry` are optional strings. `[dependencies]` is optional, and each dependency requires a nonempty path string naming a package directory containing `vo4.toml`. Incorrect types are errors; version-format rules are deferred. After resolving symbolic links, application entries and module sources must stay within their package's canonical `src` directory.
- Every package requires `src`; a library may have an empty `src`, but an application must have its entry. Application entry overrides and dependency paths must be relative to the declaring manifest; dependencies may use `..`, and absolute paths are rejected. Duplicate module names visible to a package are errors even when unused, including duplicates exposed by two direct dependencies.
- `vo4c build` creates `build/` if needed, prints the executable path and does not run it. Build to a temporary output and replace the executable only after success; failures return a nonzero status, clean temporary files and preserve and identify any previous executable. Reject concurrent builds of the same package; different packages may build independently. Generated C and other intermediate files are not promised outputs.
- Generic class/struct/function/interface/method, multiple parameters, monomorphization, no mandatory boxing/runtime specialization. Specialized ownership validation/cleanup, equivalent code sharing, reject unbounded specialization recursion.
- Built-in constraints value/unmanaged/object/hashable/message/numeric/integer plus interface/base/multiple constraints; explicit ownership, no bypass of struct rules; user structural constraints deferred. Inference from args/expected result, ambiguity error; invariant all generics, variance deferred, individual weak upcast allowed, no automatic collection conversion. ABI and exact ownership-qualified syntax pending.
- Runtime type checks: implicit upcast, `is`, and weak `as?`/`as` class and interface casts are implemented. `is` returns false for mismatch/null/expired; `as?` returns null and `as` throws `InvalidCastException` for those cases. Casts share the weak control block without extending lifetime, and generic specializations have distinct identities with immutable metadata shared. Direct `if` type tests smart-cast weak locals/parameters in the true branch, with assignment invalidation and conservative control-flow handling. Broader smart-cast flow and surviving suspension if unchanged remain planned; no mutable field/property/collection promotion; weak always `?.`. See [object casts](syntax_design_decision.md#object-casts).
- Custom operators unmanaged structs only, arithmetic/comparison/bitwise/shift, no mutation/external state/managed allocation/suspend/switch, unmanaged result. No custom assignment/equality/indexing/symbol/precedence; logical/null/type operators not overloadable; ++/-- deferred.
- Compiler effect inference fixed-point call graph, conservative unknowns, module metadata, trusted native declarations. Virtual/interface contracts conservative by default, overrides may only reduce effects. Compile-time restrictions plus runtime fallback; enables safe check elimination.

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

## 10. Coroutines, tasks and atomic blocks

- Stackful coroutines, Go-like suspension through ordinary call stack, no async function coloring. Explicit `async { ... }` launches task; await explicit, no implicit await. One executing coroutine per isolate at a time. Strong locals survive suspension.
- Task single owner strong local or embedded parent; no transfer/detach, weak no lifetime extension. Owner destruction cancels unfinished task. Scheduler execution is not ownership. Await suspends current task, not isolate. Completed task releases stack/locals, retains value result/error until owner destruction.
- Cooperative two-phase cancellation: immediate public invalidation, mark cancelling, retain active stack until safe unwind, reclaim off-stack. Checkpoints function entry/return, loop backedges, before/after suspension/I/O and potentially destroying operations. No normal resume or catch swallowing cancellation. Cleanup all scopes, no suspension, exactly once, pending reclaim tracked, safe completion IDs.
- Atomic blocks isolate-local: no coroutine switch, no direct/indirect suspension, nested depth restored all exits, no rollback, other isolates continue. Cancellation/termination priority remains. New tasks cannot execute until exit/yield; locally owned task may cancel before running. Synchronous callbacks allowed but no reentrancy protection. Native explicitly atomic-safe only; no isolate creation/await; nonblocking channel operations allowed, not collectively atomic across isolates. No global lock/mutex exposed V1. Debug long-block warning, no mandatory time limit.
- Scheduler per-isolate FIFO round robin, waiting no CPU, automatic and explicit yield, hybrid time/counter budgets, compiler checkpoints, no arbitrary preemption. Intrusive queues, no allocation per switch, cancellation priority. Bounded worker pool default logical processors configurable; one worker per isolate at a time, synchronized migration, global runnable queue/bounded turns. Work stealing/affinity optimization deferred; native affinity respected.
- Stable independent coroutine stacks; reserve virtual memory where supported, demand-backed, guard pages, compiler capacity checks, configurable max and total budget. Overflow detection/emergency cleanup; fixed fallback. No relocation/segmented stack V1. Suggested 8–16 KiB initial and 1 MiB reserve unbenchmarked. ABI/TLS/migration and overflow recovery pending.

## 11. Isolates and communication

- Independent heaps/schedulers, no shared mutable managed heap, parallel execution. Single owner strong/embed; main runtime-owned. No detached isolates, no transfer. Any isolate may own child isolates, tree recursive termination, unrelated isolates unaffected.
- Owner destruction requests termination without suspension, immediately invalidates public handle. Cooperative checkpoints, termination priority over atomic, cancel tasks/I/O/channels, destroy objects/children, track terminating until safe reclamation, exactly once. Not catchable. Await suspends the caller task. Repeat awaits are allowed and isolates cannot restart. Unhandled worker exception isolated; bounded copied error record, local IsolateException, unobserved diagnostics, cancellation distinct.
- Isolates may return void or one copied result from the plain-value subset of existing channel message types: primitives, enums, flags, eligible distinct and nullable values, strings, and eligible unmanaged structs. Apply the existing recursive message-eligibility checks. Callable references, native handles and object references cannot cross via isolate completion. Use channels for structured messages containing embedded data.
- Lower function results using existing C value lowering and string cleanup. For a task or isolate, the runtime prepares one owner-bound completion result before publishing it. Each await receives its own value copy. Isolates use the existing message snapshot copy rules for the completion payload. A failed or cancelled preparation frees partial storage. A failed or cancelled await frees its temporary copy. A copy failure affects only that waiter. After commitment the delivered value belongs to the awaiting scope. Owner destruction releases the retained result after any active runtime access ends. Charge result storage and copies to the existing runtime budgets.
- Capture primitive/value/string copies, dedicated message snapshots and endpoint tokens; no ordinary class/weak/strong/embed refs, tasks/closures/isolate refs. Prepare before start; failure cleanup. No mutable state inheritance.
- Configurable isolate count, per-isolate and process memory, parallelism limits. Initializing/terminating count until reclaimed, thread-safe reservation, creation fails rather than waits, runtime allocations count.
- Main return shuts down: no new tasks/isolates/channels, terminate remaining, unwind tasks, reclaim safely, join workers. Configurable timeout, diagnostic then emergency process termination if needed; no forced thread kill.
- Dedicated message types: primitives/string/eligible structs copied, nested embedded message data/collections recursively validated; no ordinary classes, weak refs, tasks, closures, native handles or endpoint messages. Sender snapshot before suspension; receiver writes into existing destination, independent lifetimes, reclaim buffer. No callbacks during snapshot.
- Channels single logical owner, bounded message count and bytes, zero-capacity rendezvous, no unbounded buffers. Endpoint tokens ID/generation/permissions, copyable, nonowning, send/receive-only, explicitly distributed at isolate creation, no global named channels, no endpoint transfer in messages. Thread-safe registry and internal operation protection; expired tokens do not retain storage.
- Full send/empty receive suspend current task; trySend/tryReceive nonblocking. Graceful close stops sends and drains queue, wakes waiters, closed-empty status, idempotent/no reopen. Destruction invalidates endpoints, discards queue, wakes waiters, reclaims after active ops; registry removal exactly once.
- Send snapshot before suspend, source mutation/destruction independent. Commit synchronized with cancellation; before commit cancel removes pending and reclaims, after commit message unaffected, exactly once/no duplicates. Pending snapshots count toward limits.
- Receive retains temporary weak destination, revalidate before commit; expired destination does not consume; cancel before commit leaves message; final delivery no suspend/callback, destination isolate alone modifies it. Cleanup temps all exits.
- FIFO accepted messages and eligible waiting senders/receivers; no bypass, remove cancelled/expired; simultaneous cross-isolate ordering unspecified, no priorities. Large binary copied, no zero-copy/shared binary, chunking and limits. Detailed rendezvous reservation/status API pending.

## 12. Static state, events, timers and I/O

- Static state is isolate-local and lazily initialized, with independent state. Mutable value properties and weak references may be reassigned; weak references never keep objects alive. Class static strong properties are the only global-lifetime ownership exception: syntax uses a class member such as `static Node s_root = new Node();`; it is initialized once, cannot be reassigned or transferred, and is destroyed at isolate shutdown. Static strong properties must be initialized from fresh construction, not from another owner. Top-level strong globals and static embedded roots remain prohibited. Static methods have no instance receiver and are non-virtual. Immutable compile-time constants may share. No direct cross-isolate access; channels synchronize.
- Static initialization must not suspend, switch isolates, or create an isolate. Track uninitialized/initializing/initialized/failed states and clean up partially constructed temporaries. Recursive initialization fails with a cycle diagnostic before exposing partial state; an initializer exception propagates, marks the property failed, and later access reports that failure rather than retrying. Static roots do not introduce ownership cycles: instance object properties remain weak or embedded, embedded children cannot be reparented, and weak references do not retain. All initialized static values, weak handles, and strong roots are reclaimed deterministically at isolate shutdown after tasks unwind; do not initialize new statics during cleanup. With future multiple-isolate support, storage and cleanup must be per isolate; the current single-context executable uses process shutdown.
- Events runtime-supported library, event owns subscription records, callbacks weak, auto unlink on either destruction, manual unsubscribe, registration order, synchronous default, explicit task for async, isolate-local. Dual linked lists proposed. During emission removal skips, new excluded, destruction stops, recursion independent bounded cursors; callbacks may suspend, revalidate, exception stops/propagates, cleanup all exits, no full copy. Registration high-water mark and safe cursor updates; cursor cost/exhaustion pending.
- Timers single-owner function-local strong or embedded, one-shot/repeating, monotonic clock, fixed delay default, fixed rate skips missed ticks, no overlap/unbounded queue, callbacks owning isolate may suspend. Nonowning registration, auto stop callback destruction, idempotent stop/restart, generation guards stale events, prompt removal, no dedicated thread, indexed min heap proposed. Running callback safe completion; exact cancellation/exception API pending.
- Async I/O suspends current coroutine, OS epoll/IOCP/kqueue etc and bounded blocking worker pool. Limits/backpressure for pending ops/buffers/network. Outgoing snapshot, incoming native buffer, no native pointer into managed heap across async. Revalidate destination/bounds, discard expired, no suspension final commit, cancel prevents later mutation, native buffers reclaimed only when access ends. No zero-copy V1 or suspending I/O in atomic.
- Implemented initial filesystem milestone: Windows x64 supports UTF-8 `readText` with an optional byte limit, create-or-replace `writeText`, staged `saveText`, bounded `readAt` and existing-file `writeAt`, exclusive `createFile`, existing-file `truncateFile`, metadata, directory creation and bounded listing, file and empty-directory removal, and rename without replacement. Its module-qualified `FileError` reports the primary operation and Windows code, plus any close failure. See the [filesystem syntax and cleanup contract](syntax_design_decision.md#built-in-filesystem). Other encodings, non-Windows backends, async I/O, flushing and persistent handles remain future work.
- Initial Windows child-process streaming is implemented: a strong child local starts a program with separate arguments, performs bounded `NativeBuffer` I/O for stdin, stdout, and stderr, and terminates a still-running direct child during scope cleanup. Readiness flags allow multiplexing, and pending I/O is observed complete before reclamation. Other backends and relative executable paths are future work. See the [streaming contract](syntax_design_decision.md#streaming-child-processes).
- External resources single owner, automatic runtime cleanup, idempotent explicit close, immediate logical invalidation and tracked deferred physical release, no cross-isolate/native handles exposed in safe code, no guaranteed flush on destruction.

## 13. Native interoperability (FFI)

- Initial milestone, partially implemented: Windows bundled-TCC source-file and package builds use module-private `extern "C"` declarations and explicit `unsafe` blocks for fixed-arity, direct, positional native calls. ABI values include `int64`/`int64_t`, checked `c_int`/C `int` and `c_size_t`/C `size_t` (both represented as Vo4 `int64`), `float32`/`float`, `float64`/`double`, opaque nullable non-owning `NativePtr`/`void *`, call-scoped `cstring`/`const char *`, `nativebuffer`/`void *` and `const nativebuffer`/`const void *` parameters, and `void` returns. Zero-initialized `NativeBuffer` strong locals support checked byte access, resizing and synchronous native calls. Calls are synchronous; normal Vo4 checks and cleanup remain active. Broader native resource ownership, direct C string returns, `bool`, callbacks, variadics and other platform-specific C types are later work.
- Local native resource milestone: `NativeResource` strong locals own a handle acquired by a direct external factory and released by a specified `void (NativePtr)` external function. Explicit idempotent close and scope/error cleanup release once; `nativeresource` parameters borrow open handles synchronously. Unsafe native code must honor the unique-ownership and non-retention contracts. Broader ownership, release errors and asynchronous access remain later work.
- Owned native strings: `NativeResource.copyUtf8Z` performs an unsafe bounded UTF-8 copy to an independent Vo4 string; conversion errors are catchable as `builtin.native.NativeStringError`. The caller must guarantee the readable bound. Borrowed returned strings and direct `char *` returns remain deferred; see the [native string contract](syntax_design_decision.md#owned-native-strings).
- Use repeatable `--c-header` and `--native-lib` inputs for precompiled DLLs and compatible static libraries, not user-provided C source. Packages may declare ordered `native.headers` and `native.libraries` paths. Explicit Vo4 declarations must match a supplied header and have exactly one provider among the supplied libraries; macros and static inline implementations cannot provide the external functions. `--emit-c` checks headers without linking or requiring libraries. Users deploy DLLs separately. See [initial C interoperability syntax](syntax_design_decision.md#initial-c-interoperability-milestone).
- Compiling C sources included in packages is deferred; consider explicit opt-in support later, after defining toolchain, reproducibility and trust rules.
- C ABI V1, static/dynamic linking, C-compatible structs and additional platform-specific C types (c_long, c_char etc). C++ ABI and automatic header generator deferred.
- Explicit unsafe boundary for unverified native operations, safe library wrappers preferred. No direct managed class/weak/embed exposure or native pointer conversion to managed references. Strings converted, collections via buffers, structs/primitive ABI values.
- Nonblocking calls direct, blocking calls bounded worker pool, thread-affine calls appropriate thread, async completion notifications. Native workers never access managed heap directly. Async callback adapters validate registration/lifetime and enqueue to owning isolate; synchronous callbacks deferred.
- NativeBuffer and NativeResource use existing single ownership and automatic matching release; NativePtr is a nonowning unsafe address. NativeBuffer supports bounded byte access and resizing with preserved prefix and zero-initialized growth. Allocation failure preserves the old buffer until fatal cleanup. Native calls are synchronous; asynchronous access, busy exceptions and custom alignment remain future work.
- Scoped native access cannot escape/return/store/capture/suspend/cross isolates/free borrowed pointer. The earlier illustrative `borrow` syntax is NOT a requirement: use existing safe binding/runtime mechanisms first; seek approval before adding syntax or a new language mechanism.
- Async native access tracked internally, public invalidation immediate, physical reclaim only after native access ends. No second strong owner. Matching release contract includes dependencies, failure and affinity. Restricted native finalizer is not a user destructor.
- General native ownership transfer prohibited; narrowly trusted bindings may implement explicit native API transfer contract (success/failure, invalidation, final cleanup). No ordinary detach. Manual malloc/free unsafe only. Native diagnostics track registered allocations/handles/borrows/pending releases; arbitrary C internals may be untracked.
- Native code can violate contracts, corrupt memory, leak or block indefinitely. No safe forced thread kill. This remains an explicit safety boundary and unresolved reclamation limitation.

## 14. Runtime memory and verification

- Independent logical heap/allocator state per isolate, stable addresses, no relocating compaction. Start system allocator; size-class pools, dedicated weak-block pool, large allocation bypass and bounded page caches later. Internal arenas permitted; no new user-visible arena mechanism approved in final design. Reclaim empty pages, enforce budgets, no allocation in mandatory cleanup.
- Heap class allocation first. Compiler may stack-allocate when proven safe, no new syntax; stable across suspension, weak metadata separate, invalidate before reuse, capacity checks, heap fallback for large/uncertain/deferred cases.
- Compact header target 16 bytes on 64-bit (type info pointer and weak block pointer), not finalized ABI. Compiler-generated ownership metadata via embedded fields/collection records; no universal parent/sibling pointers unless required. Partial init tracking and allocation-free destruction outrank header size.
- Built-in per-isolate memory stats, debug allocation tracking/stack traces, ownership and weak-count validation, memory poisoning, snapshots and leak assertions, allocation failure injection, randomized tests, sanitizer testing where supported, debug shutdown leak reporting. Release essential safety remains; optional expensive diagnostics.
- Distinguish live allocations, expired weak metadata, pending reclamation, native buffers/handles, coroutine stacks, channel snapshots, allocator cached/reserved pages. Quiescent leak tests account for intended survivors and pending native operations. Validate ownership tree, counts, exactly-once cleanup, no cross-isolate refs.
- Test failed allocations, partial construction, exceptions, cancellation, deep trees, self-destruction, weak expiry/reuse, channel commit races, shutdown. ASan/LSan/UBSan/TSan where supported; custom allocator hooks as needed. Tests do not constitute a proof of leak freedom.

## 15. Compiler, runtime and tooling decisions

### 15.1 Required compiler backend: TCC, not LLVM

The designer selected **Tiny C Compiler (TCC)** in the original design. The language compiler generates C source (C99 as the baseline) and invokes TCC or its `libtcc` library to compile/link native code. Bundle TCC for both development and release; neither release builds nor normal execution require LLVM. The compiler must support compiling and running programs. Native executable output and shared-library/DLL output through the C ABI are intended capabilities, subject to platform and linking verification.

```text
Language source files
    -> lexer
    -> recursive-descent parser / AST
    -> name resolution and type checking
    -> ownership, lifetime and effect validation
    -> typed intermediate representation / cleanup lowering
    -> generated C99 + calls to runtime APIs
    -> Tiny C Compiler (TCC / libtcc)
    -> native executable or shared library (target permitting)
```

- TCC is the primary compilation backend in development and release. A separate LLVM backend is not selected. An alternative optimizing backend is not needed for V1 and would require a separate decision before adoption.
- Use a small native runtime and C-compatible interfaces. The earlier design discussed implementing the language compiler in C; C is the initial implementation direction, rather than introducing a required C++/LLVM dependency. Keep platform-specific runtime components behind a C interface.
- Handwritten recursive-descent parser, typed IR with explicit cleanup operations, generic monomorphization, native debug information where supported. These are internal engineering defaults, not extra syntax.
- Emit explicit checked arithmetic and safe conversions. Do not rely on undefined C signed overflow, unspecified argument evaluation order, uninitialized memory, or implementation-defined layout without target validation. Lower evaluation order, cleanup, exception paths and weak validation explicitly.
- Runtime APIs implement control blocks, embedded cleanup, allocation, channels, scheduling and platform operations. Precompile/bundle runtime pieces where necessary rather than expecting TCC to implement unsupported platform primitives or advanced optimizer features. TCC-specific architecture and OS support, native linking and debug capabilities must be tested; do not promise unverified target parity.
- Fast compile/run and small distribution are design goals. Generated native performance must be measured. Safety checks cannot be dropped merely because TCC has a simpler optimization pipeline.

### 15.2 Runtime and developer tools

- Start with the system allocator and heap class allocation. Keep isolate-local ownership bookkeeping non-atomic. Defer advanced allocator optimization, compact headers, stack allocation optimization, work stealing and aggressive optimizations until correctness and benchmarks justify them.
- Compiler-generated deterministic cleanup, stackful coroutines, isolates, C ABI, automatic scope unwinding and built-in memory verification.
- Incremental compilation/dependency tracking, TOML package manifests/versioned dependencies, Linux/Windows/macOS intended initially (subject to TCC/runtime feasibility); reduced embedded runtime profile later.
- All engineering defaults are subordinate to the original design. They do not authorize new syntax or a new ownership/concurrency mechanism.

## 16. Implementation roadmap

Status labels describe the current compiler implementation, not the completeness of the design or a release guarantee. The examples and tests under `examples/` and `tests/` define the behavior currently exercised.

1. **Implemented:** Lexer, parser, AST, C generator and TCC compile/run pipeline.
2. **Implemented:** Primitive types, variables, functions, control flow, checked lowering and native executable output.
3. **Implemented:** Structs, strings, V1 enums and flags.
4. **Implemented:** Classes, single ownership, weak references and embedding.
5. **Partial:** Automatic scope cleanup and allocation-failure behavior have test coverage. The allocation probe tracks live blocks and requested bytes, rejects unknown/double frees, checks for zero tracked allocations at process exit, and self-tests leak detection. Custom exception values, typed/universal catches, rethrow, cleanup during unwinding, and `finally` are implemented; built-in runtime faults and out-of-memory remain uncatchable. This is not a formal memory-safety proof.
6. **Partial:** Collections, generics, interfaces, inheritance, and documented switch patterns are implemented. Generic functions and methods support `value`, `object`, `unmanaged`, `numeric`, `integer`, `hashable`, and named class/interface constraints within the documented type subset; constraints can be combined with `&`. Generic methods work on classes, structs, and interfaces, including generic types; class generic methods cannot be declared virtual, abstract, or override. Generic interfaces support invariant `value`, `hashable`, `object`, and named class/interface specializations, and classes can extend specialized generic classes, including abstract ones. Static `List`, `Map`, and `Set` roots support normal collection operations and shutdown cleanup, with allocation-failure tests. Direct inheritance from a type parameter and collection/extractor patterns remain unsupported.
7. **Not implemented:** Stackful coroutines and atomic blocks.
8. **Not implemented:** Isolates and channels.
9. **Partial:** C interoperability supports source-file and package builds on Windows x64 with the bundled TCC backend. Async I/O and native library/shared-library output remain unimplemented.
10. **Partial:** A Windows build and test workflow exists. A standard library, package/build system and broader developer tooling remain future work.
11. **Partial:** Numeric conversion methods, nullable and strict string parsing, checked or nullable enum and flags conversions, weak upcasts, `switch` type patterns, `is` type tests, nullable or checked weak object casts, and direct-`if` smart casts are implemented. Further numeric conversions and broader smart-cast flow remain planned; follow the design in §5 and §8. Continue testing numeric boundaries, invalid casts, expired references, and cleanup.

**Long-term tooling follow-up (planned):** Add a compiler command that generates a basic CLI project template. Implement the command itself in Vo4 and generate a project with Vo4 source. The command syntax and template details will be designed later.

**Project refactoring (in progress):** Reorganize the growing compiler, runtime, tests, examples, and documentation incrementally, preserving language behavior, build workflows, and memory-safety and failure-path test coverage. Compiler sources, emitted runtime fragments, scripts, vendored dependencies, and test runners now have top-level homes. Compiler core units separate module loading and built-in registration from compilation orchestration, and the command-line driver separates source loading and backend handling. Package building separates graph discovery, source loading, lockfiles, native paths, and path helpers. Native library handling separates archive and PE inspection from staging and provider validation. The frontend separates names, types, expressions, statements, switches, declarations, module and import headers, external declarations, enum numeric parsing, generic specialization, argument validation, and constraint comparison. Semantic analysis separates types, lookup, expression hints, class validation, and struct validation. C code generation now separates expression lowering, call arguments and construction, strings, methods, operators, built-in operations, callables and closures, assignments, field access, function bodies, statement control flow, bindings, jumps and exception cleanup, static properties, generic inference, dispatch, class, struct and map type emission, stored-list operations, embedded-map construction, other map/set and list operations, switch lowering and validation, runtime fragments, and shared formatting and value helpers. Lowering shares an explicit context, although the existing inference callback still uses compiler-wide state. Weak-return and weak-reference lifetime fixtures have moved to `tests/runtime/weak_returns` and `tests/runtime/weak_lifetime`, and named runtime cases can be run with their allocation-failure sweeps. Further compiler decomposition and test fixture, example, and documentation reorganization remain planned.

**Weak-reference returns:** Functions, methods, and callable values can return weak object references, including generic object type parameters. The returned reference remains non-owning and expires when its target is destroyed or replaced. Null and expired targets, cleanup, and allocation failures have test coverage.

**Closure follow-up:** Nested closures are implemented with the same capture and ownership rules as other closures. Static callable storage retains only a weak handle and does not extend a closure's lifetime. A single closure callable polymorphically with different type arguments remains a separate future design decision.

Generic callable aliases use concrete specializations:

```vo4
alias Transform<T : value> = T Function(T);

class Labels {
    static string apply(Transform<string> v_transform, string v_input) {
        return v_transform(v_input) ?? "unavailable";
    }
}

void main() {
    string v_prefix = "Order: ";
    Transform<string> s_label = (string v_name) {
        return `${v_prefix}${v_name}`;
    };
    print(Labels.apply(s_label, "tea"));
}
```

Each specialization has a concrete signature. The closure captures `v_prefix` by value; passing its callable handle to the static method does not transfer or extend the closure owner's lifetime.

**Cross-platform follow-up (planned):** Linux and macOS support remains future work, subject to TCC and runtime feasibility:

- **TinyCC builds:** Validate `scripts/build_tinycc.py` on Linux, macOS, and supported BSD hosts and architectures, including compiler prerequisites, fresh builds, installed headers and libraries, executable generation, and failure recovery. The Windows MSVC path has been exercised; Unix-like paths and the Windows MinGW path still need validation. Add platform-specific build and regression coverage before claiming support.
- **Compiler and tooling:** Migrate build and test tooling from PowerShell to Python to prepare for cross-platform support, then port and validate the bundled TCC toolchain, source and package builds, executable generation, module and path handling, and build/test workflows. The build, Unicode generator, source lists, Windows ASan runner, runtime cases, cleanup probes, rejection checks, and most integration suites use Python; the main test harness, package-build tests, and native-library tests still use PowerShell. Python entry points alone do not provide non-Windows compiler or runtime support.
- **Filesystem:** Implement non-Windows backends for the existing file and directory APIs, including UTF-8 paths, bounded I/O, staged saves, errors, and handle cleanup. Account for platform-specific path and filesystem semantics.
- **Process:** Implement command-line argument access and child-process streaming on non-Windows platforms. Preserve bounded stdin, stdout, and stderr I/O, readiness, EOF, error reporting, and deterministic cleanup of child processes, pending I/O, buffers, and OS handles.
- **Native interoperability:** Support and validate each platform's C ABI, native library discovery and inspection, linking, headers, and resource cleanup.
- **Runtime validation:** Exercise generated C and core language behavior, console input/output, UTF-8 handling, static initialization, exceptions, and cleanup on each target. Portable-looking code is not yet a claim of tested platform support. Include partial transfers, backpressure, timeouts, OS errors, and allocation-failure tests where applicable.

Continue the planned object-identity collection design. Embedded ownership and automatic expiration of weak entries are the approved direction; embedded set operations and some operational details remain open. The current compiler automatically removes expired entries from weak lists and weak-value maps, but still rejects object keys and set elements.

Continue to validate each feature with focused tests before expanding the language. This snapshot should be revised as implementation and test coverage change.

## 17. Open issues and approval gates

- Validate TCC/libtcc integration, C99 lowering, target ABI, native executable/shared-library generation, runtime atomics and platform support. No LLVM substitution without designer approval.
- Allocation-free iterative destruction metadata/layout; compact header feasibility.
- Exact grammar, module resolution, file extension, generic ABI and ownership-qualified syntax, overload ranking, protected receiver/override visibility, compound computed properties and readonly embedding.
- Object-identity collection details: identity representation and address reuse, embedded set operations, automatic expiration and iteration, reentrancy, construction sequencing, argument revalidation, and failure cleanup.
- Exact finally ordering, cancellation checkpoints/budgets, bare async behavior, task/isolate result API spelling, stack overflow recovery and platform ABI/TLS migration.
- Channel rendezvous reservation/status/limits, event cursor complexity, timer active cancellation/exception API.
- Native indefinite calls, callback and release contracts, safe buffer access without new syntax, platform-specific ABI details.
- Benchmarking and implementation verification remain outstanding. Any new language mechanism or syntax must be approved before adoption. Earlier speculative syntax is not automatic approval.


## 18. Historical decision register and supersession notes

This register maps the available numbered design-rule families to the substantive sections above. It is a coverage index, not an assertion that every individual historical identifier was recovered verbatim. The latest explicit user requirements take precedence.

| Family | Coverage in this specification |
|---|---|
| CD-01–57, OD-01–15 | Construction, partial initialization, automatic destruction, iterative allocation-free teardown, inheritance cleanup (§4) |
| CB-01–19 | Weak handles, temporary counts, lazy metadata and reclaim (§4) |
| CL-01–10, FC-01–17 | Closures, captures, callable values (§7) |
| TK-01–10, TC-01–15, TR-01–08 | Task ownership, cancellation, return restrictions (§3, §10) |
| AT-01–35 | Atomic blocks, cancellation priority, isolate-local scope (§10) |
| IC-01–14, CH-01–83 | Inter-isolate snapshots, bounded channels, endpoints, send/receive commit, FIFO (§11) |
| IS-01–99 | Isolate ownership, lifecycle, captures, failures, shutdown and resource limits (§11) |
| ST-01–61 | Lazy static values and weak references, init failure, cleanup (§12); static strong rules superseded |
| PT-01–70, NS-01–20 | Primitive and nullable value types, checked arithmetic and weak access (§5) |
| SR-01–64 | UTF-8 strings and StringBuilder (§6) |
| CO-01–203 | Arrays, lists, maps, sets, binary buffers, iteration and embedded elements (§6) |
| IO-01–27, RS-01–15 | Async I/O and native resource lifetime (§12–13) |
| EX-01–116 | Exceptions, finally, task errors, OOM and catch restrictions (§9) |
| SV-01–95, EI-01–24 | Structs, mutation inference and effect contracts (§5, §8) |
| EN-01–37, FL-01–21, TY-01–16 | Enums, flags, aliases and distinct types (§5) |
| OOP-01–28, AC-01–13, MD-01–24, PR-01–17 | Classes, interfaces, visibility, modules and properties (§8) |
| GN-01–44, RT-01–30 | Generics, type tests and casts (§8) |
| FN-01–34, OP-01–19, CT-01–21 | Functions, overloads, operators and compile-time computation (§7–8) |
| PM-01–18, VD-01–18, SC-01–17, CF-01–18 | Patterns, declarations, lexical scopes and control flow (§7) |
| EV-01–31, TM-01–20 | Events and timers (§12) |
| CS-01–18, SCH-01–32 | Stackful coroutines, stacks, scheduling and migration (§10) |
| MA-01–29, OH-01–13 | Isolate allocators, stack optimization and object header goals (§14) |
| MV-01–16 | Memory statistics, debug validation, leak testing and release safety (§14) |
| FFI-01–17 | C ABI, unsafe boundary and native resources (§13) |

### Rejected or superseded alternatives

| Earlier idea | Active V1 decision |
|---|---|
| LLVM backend from previous draft | TCC with C generation for development and release |
| Mandatory C++/LLVM runtime toolchain | Small native runtime behind C-compatible interfaces; initial compiler direction C |
| ARC, ORC, tracing GC or BDWGC object management | Single logical ownership and deterministic cleanup; weak metadata counts only |
| Strong static/global roots | Strong declarations only inside functions |
| Strong parameters/returns, moves, adoption or reparenting | Weak object parameters and returns, permanent ownership |
| User-visible arena ownership or general-purpose borrowing | Function roots and dynamic embedding; internal allocator optimizations allowed, new mechanisms require approval |
| Strong class properties | Weak or embedded object properties, plus ordinary values |
| Explicit mutating-method syntax | Compiler inference of mutation/effects |
| Always allocate a weak control block or retain until object dies | Lazy block and reclaim when no weak handles/runtime need remain |
| Recursive mandatory destruction | Allocation-free iterative destruction |
| User-defined destructors | Generated runtime cleanup only; restricted trusted native cleanup contracts |
| Shared mutable heap, detached tasks/isolates | Isolate-private heap, owned tasks and child isolates |
| Add syntax to simplify compiler implementation | Reuse existing mechanisms; consult the designer first |

## 19. Implementation-agent acceptance checklist

Before adding any feature or submitting a change, confirm:

- [ ] The source-to-C-to-TCC pipeline is preserved; TCC is used in debug/development and release.
- [ ] Strong declarations are function-local except for approved class static roots; no top-level strong globals, strong instance fields, strong parameters or strong returns. Static roots are fresh, permanent, isolate-local, and cleaned up at shutdown.
- [ ] Object properties are weak or embedded; embedded objects are never transferred or exposed as owning pointers.
- [ ] Every allocation has a known owner/cleanup path, including allocation failure, exception, cancellation and isolate shutdown.
- [ ] Weak references never prolong the lifetime of objects and are revalidated after potentially invalidating operations.
- [ ] Mandatory cleanup cannot allocate or be interrupted, and native deferred reclamation is tracked.
- [ ] No new language mechanism, keyword, syntax or ownership rule has been introduced without explicit designer approval.
- [ ] Use the simplest working internal solution; defer unnecessary features and optimizations.
- [ ] Release safety checks are preserved unless proven redundant.
- [ ] Tests cover cleanup, lifetime, failure paths and memory accounting; no unsupported claim of leak freedom.

The central design principle remains: **functions own root objects; embedded properties own children; weak pointers connect objects; TCC compiles the generated C.**
