# Type classification and the Phase 8.1 audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**8.1.12 · Windows verification.** The compiler keeps runtime owner identity
separate from collection storage. The 8.1.1 audit records the starting point.

Use [type capabilities](../../language/type-capabilities.md) for permitted combinations,
[ownership](../../language/ownership.md) for lifetime, [iteration](../../language/iteration.md) for protocols,
[async operations](../../language/async-runtime.md) for completion and the
[library boundary](../../language/core-library-boundary.md) for extraction decisions.
The [roadmap](../../history/legacy-roadmap.md#phase-8--compiler-and-standard-library-separation)
tracks implementation.

## Classification rules

Resolve a declaration once, then answer the following questions independently.
Parsing, inference, diagnostics and C generation must agree on the answers.

| Question | Required information |
| --- | --- |
| Which type is this? | Resolved declaration and package identity, type arguments, nullability and any required resource release contract. An import alias preserves identity. A matching user declaration name confers no built-in behavior. |
| Does it have a collection shape? | Only a list, map or set has the current interned collection shape. Preserve key and element types, nested shapes, referents and each weak or embedded qualifier. |
| Which operations apply? | Resolve construction, method calls, indexed reads, indexed writes and iteration separately. Check arguments and result type for the selected operation. |
| Where can it live? | Apply the binding and storage rules to the use site. Check owner, embedded child, weak observation, value, parameter, result, capture and message separately. |
| What can happen during the operation? | Check suspension, mutation, possible invalidation, unsafe access and release obligations. Preserve those effects through generic calls and aliases. |
| What must survive the call? | Track live owners, outstanding native operations, view validity and cleanup boundaries separately from static type identity. |

The term **runtime-backed** below refers to the eight special owner types
formerly encoded among list tags. Many other types also require runtime
support. That implementation detail grants no common operations.

## Compatibility against 2b9180b in 8.1.12

The [owner operation matrix](../../../tests/harness/runtime_owner_operations.py)
checks each of the eight runtime types in isolation. Construction succeeds.
Only buffers and views support byte indexing. No runtime owner gains list
methods or implicit iteration. Rejected cases must leave no generated file.

The Windows baseline comparison used the same source inputs for both builds.

- Of 502 runtime fixtures, 498 produced identical C. The remaining four
  differ only in the private `meo_copy_list_` and `meo_equal_list_` suffixes.
  Removing eight reserved tags shifted these internal IDs by eight.
- Both public `exports.h` files matched for the frozen ABI v2 source and
  the current C export fixture.
- Of 706 single-source diagnostic cases, 693 matched exactly. Ten retained
  rejection with more specific diagnostics. Three previously accepted
  substitutions now reject inferred `Task`, `Isolate` and `Channel` owners
  under the 8.1.5 rule. The separate multi-file check verifies the failing
  source location.

### Windows verification results

All 502 runtime cases passed with 11,814 injected allocation failures.
All 707 rejection checks, 2,451 generic matrix cases, 40 runtime owner
operation checks and 78 resource flow cases passed. The 12 async cases
covered 1,484 single and persistent fault positions in this run.

All 81 compiler cleanup groups passed in isolated working directories
with 80,308 injected failures. An earlier combined run stopped at the
last allocation in `loop_exits`. All 933 positions passed in isolation
and in three repeats in the original directory. The initial cause remains
unconfirmed. The probe now distinguishes file errors, unexpected results
and live allocations.

Windows AddressSanitizer, native handle accounting, buffer and view
lifetime, release failures, child process cleanup and frozen C and C++
clients passed. These results cover the tested paths on Windows only.

## Collection storage in 8.1.11

The eight runtime owner tags left the collection encoding in 8.1.3.
The [collection predicates](../../../compiler/src/core/compiler_internal.h) now
keep the remaining sign and range checks out of semantic callers and C
generation. `map_or_set_tag` selects interned maps and sets. `list_tag`
selects lists. `stored_list` includes both weak and value slots, while
`value_list` selects the slots that encode a value type. Zero satisfies
none of these predicates. Runtime identity remains independent.

The parser uses `reference_list_type` to apply the outer qualifier to a
class or interned child. The semantic probe checks the first and last
tags around the weak and value boundaries and round-trips a nullable
element. These checks require no new runtime allocation or cleanup.

## Construction and destruction in 8.1.10

[Resource construction](../../../compiler/src/lowering/emit_c_statement_bindings.c)
registers a closed owner before acquisition. Named locals, staged assignment
results and pending returns use the same choice of ordinary or status-reporting
release callback. Moving from a local preserves both callback slots from the
source. The destination binding receives its release contract after the move.

For constructors that evaluate arguments before registering the owner, the
compiler emits one shared sequence after successful construction. It detaches
the new owner, releases the argument temporaries and puts the owner back on
the surrounding scope's cleanup stack. Constructors that already register
below the temporaries, including TCP initialization, keep their original order.

[TCP, UTF-8 and process methods](../../../compiler/src/lowering/emit_c_builtin_receiver.c)
check the buffer once and evaluate offset then length once each. Each method
still checks its own arity and handles errors and suspension separately.

## Suspension, atomic blocks and cleanup in 8.1.9

[Method resolution](../../../compiler/src/sema/sema_expressions.c) classifies
a wait by receiver identity and operation. Type probes only read the
signature. Evaluating a call records its effect for the existing
[suspension analysis](../../../compiler/src/lowering/emit_c_suspension.c).

| Operation | Where the compiler identifies the wait |
| --- | --- |
| `NativeBuffer.runAsync`, `NativeCallback.dispatchAsync` | Runtime method signature |
| `TcpStream.readAsync`, `TcpStream.writeAsync`, `TcpListener.acceptAsync` | Runtime method signature, including stream initialization and calls without timeouts |
| `net.connectAsync` | Direct stream initializer after package and argument checks |
| Both `readTextAsync` overloads | Shared filesystem operation classification, also used to reject callable conversion |

Direct and indirect suspension remains forbidden in atomic blocks, static
initialization and `finally`. A synchronous native call still needs
`atomic_safe` in an atomic region. That promise cannot authorize a scheduler
wait. Child process stream operations keep their synchronous behavior.
A resource passed to a buffer job must remain a strong local owner.

## Ownership and borrowing in 8.1.8

The [binding checks](../../../compiler/src/core/compiler_internal.h) use both runtime
identity and the declared resource mode. A checked native pointer still
belongs to the original binding. Passing a weak parameter to C preserves
its read-only or mutable access and never creates a second owner.

| Binding | Permitted access | Restrictions |
| --- | --- | --- |
| Strong native resource local | Borrow, explicitly transfer, replace or close | Match the release contract and check liveness and aliasing. |
| Typed resource field | Access through a checked receiver and field slot | Preserve the parent and dependency checks. A dependent field cannot move out. |
| Read-only resource parameter | Observe or forward read-only access | No mutation, replacement, transfer, close, capture or escape. |
| Mutable resource parameter | Also pass to compatible mutable operations | The same ownership and escape restrictions apply. |
| Other runtime-backed types | Use their individual operations | No resource transfer or ordinary weak conversion. Exported buffer arguments keep their existing adapter. |

A native view can observe a buffer or an accessible resource. Resource views
still require an unsafe extent and lifetime contract. Runtime validation
checks expiry and write permissions. The ownership flow analysis separately
tracks closed, moved and conditional states.

## Operation capabilities in 8.1.7

The [classifier](../../../compiler/src/types/sema_types.c) gives built-in
references separate read, write and iteration permissions. A permitted
operation still needs a valid receiver and compatible arguments.

| Receiver | Index read | Index write | Built-in iteration |
| --- | --- | --- | --- |
| List of values or weak references | Yes | Yes | Elements |
| List of embedded children | Yes | No, use `replaceAt` with a constructor | Weak observations |
| Map with value or weak storage | Yes | Yes | Keys or key/value pairs |
| Map with embedded values | Yes | No, use `insert` or `replace` with a constructor | Keys or key/value pairs |
| Set | No | No | Elements |
| Native buffer or view | Yes | Only writable backing | No |
| Other runtime owners | No | No | No |

The [method resolver](../../../compiler/src/sema/sema_expressions.c) selects
an operation and result type before lowering. For example, `List.add`
returns `void` and `Set.add` returns `bool`. Maps use `containsKey`,
while lists and sets use `contains`. Only lists of weak elements and maps
of weak values support `removeExpired`. Only string lists support `join`.
An unknown method in a generic argument produces the same diagnostic as
a direct call. C generation consumes the selected operation and retains
the existing argument staging, mutation, lifetime and cleanup checks.

[Iteration resolution](../../../compiler/src/sema/sema_iteration.c) uses the
iteration capability for both loops and generic iterable sources. Classes
and interfaces still require explicit protocols. Their declared views
determine whether indexing is writable. Enum traversal remains separate.

### Verification for 8.1.7

The `collection_capabilities` fixture exercises indexed replacement, set
insertion, iteration and inferred method results. Six rejection cases check
unsupported methods in generic arguments. The semantic probe checks
read-only indexing for embedded lists, nested lists and embedded map values.

Windows passed 502 runtime cases with 11,812 allocation-failure checks.
The compiler emitted byte-identical C for all 501 fixtures shared with
8.1.6. WSL and macOS each passed 50 targeted runtime cases. All three
platforms passed 705 rejection checks, resource flow, native buffers,
views and streaming UTF-8 tests. Windows AddressSanitizer passed. The
semantic probe passed with WSL sanitizers and macOS `leaks`.

## Receiver resolution in 8.1.6

[Receiver checks](../../../compiler/src/symbols/sema_lookup.c) classify built-in
receivers and enforce access syntax. A method call proceeds directly to
class, collection or runtime handling. Indexing a user-defined type still
requires an explicit indexed contract. Only collection indexing decodes
a collection shape.

[Runtime method resolution](../../../compiler/src/sema/sema_expressions.c)
provides the same method names and result types to inference and C
generation. An unknown decoder or process method fails before its result
can influence generic inference. A child process keeps the declaring
module for resolving the built-in `StreamReady` flags. The existing
`acceptAsync` rule still requires a strong stream initializer.

[Byte access](../../../compiler/src/lowering/emit_c_builtin_receiver.c)
handles buffers and views separately from collection storage. Both read
and write paths evaluate the index once. Writes validate the destination
before evaluating the right-hand side and use the checked setter afterward.
A read-only view cannot become writable through indexed assignment.

The `receiver_dispatch` fixture checks side-effect order, shared byte
storage and type inference alongside a real list. Five rejection cases
cover unknown methods in direct and inferred calls and unsupported reads
and writes. No new ownership, runtime allocation or C ABI is required.

### Verification for 8.1.6

Windows ran 501 runtime cases with 11,802 allocation-failure checks.
The final compiler reproduced the tested C for all 501 cases, including
byte-identical output for the 500 fixtures shared with 8.1.5. WSL and
macOS each ran 31 targeted runtime cases. All three platforms passed
699 rejection checks. Windows AddressSanitizer passed. The semantic probe
passed under WSL sanitizers with leak detection and macOS `leaks`.

## Type compatibility and generic arguments in 8.1.5

The [generic eligibility table](../../language/type-capabilities.md#generic-eligibility)
applies to explicit, inferred and forwarded arguments. The shared
[eligibility checks](../../../compiler/src/types/sema_types.c) reject runtime
owners and synthetic task, isolate and channel classes. Primitive and
struct candidates still undergo constraint, layout and message validation.
A nullable value keeps its distinct storage identity.

| Use | Compatibility rule |
| --- | --- |
| Ordinary weak reference | Accept the declared class, subclasses, implemented interfaces and proven flow views. |
| Weak collection reference | Require the same shape, element ownership and leaf class. A subtype cannot replace the element type of a mutable collection. |
| Embedded construction | Require a fresh constructor matching the exact collection tag and class. Existing null and argument checks still apply. |
| Generic identity | Match the value type, class and collection tag together in inference and specialization keys. |
| Iterable source | A weak `S : iterable<T>` may forward a collection to another iterable source. It cannot convert that collection to an ordinary `object` argument. |

For example, a declared `Task<void> w_job` parameter may observe a task.
Passing the same task to `inspect<T : object>(T w_item)` cannot infer a
class for `T`. The compiler previously accepted this through the synthetic
class used to implement the task. No new owners, copies or runtime checks
are introduced.

### Verification for 8.1.5

The 8.1.4 compiler accepted the three inferred `Task`, `Isolate` and
`Channel` owner cases. All three now produce the same owner diagnostic
as explicit substitutions. The `generic_reference_identity` case verifies
ordinary class inference, a concrete weak task parameter and forwarding
both inferred and explicit iterable sources.

Windows, Linux WSL and macOS passed the [generic matrix](../../../tests/harness/generic_matrix.py)
with 788 accepted and 1,663 rejected cases. Each platform passed 694 rejection
checks, 85 generic runtime cases with 1,641 allocation-failure checks,
and the resource flow suite. The Windows compiler emitted byte-identical C
for all 499 pre-existing runtime fixtures compared with 8.1.4.

## Runtime type recognition in 8.1.4

The [runtime type table](../../../compiler/src/core/compiler_modules.c) associates
each runtime identity with its spelling, package and built-in capabilities.
The four reserved native names require no import. Revision 18 gives
[readiness owners](../../language/native-packages.md#package-readiness-declarations)
distinct identities scoped to the declaring module. A module name alone
grants no capabilities. An ordinary `net` module cannot supply the
identity of `std.net.TcpStream`, even with identical declarations.

[Reference parsing](../../../compiler/src/frontend/parser_types.c) shares
name resolution across declarations, constructors and explicit generic
arguments. Qualified imports, aliases and selective imports resolve to the
same package. A recognized owner in a value or collection position fails
before the parser can register it as a user type. The parser still checks
resource release contracts and exported C buffer parameters separately.
The table has static storage and holds no per-compilation pointers.

The semantic probe checks all eight names against their expected scope,
a user module and a different built-in package. The `runtime_type_names`
fixture uses all four same-named user classes alongside an imported decoder.
Additional rejection cases cover selective imports, aliased collection
members, generic arguments and native buffers in value lists.

### Verification for 8.1.4

All three platforms passed 688 rejection checks, resource flow checks and
the new runtime identity fixture. On Windows all 499 runtime cases passed,
including 11,787 allocation-failure checks. All 498 existing fixtures
generated byte-identical C compared with 8.1.3.

WSL passed 19 targeted runtime cases after enabling the existing Linux
process-argument probe for `builtin_identity`. macOS passed 18 of those
cases. The remaining fixture calls `process.argumentCount()`, which raises
`ProcessError` on macOS. The 8.1.3 build produced identical C and failed
at the same call. Process support remains separate from parser recognition.

The expanded semantic probe passed under macOS `leaks` and WSL sanitizers
with leak detection enabled. Windows AddressSanitizer checks passed.

## Shared query and representation in 8.1.2–3

[reference_traits](../../../compiler/src/types/sema_types.c) accepts a collection
tag and a `RuntimeType`. It returns a [ReferenceTraits](../../../compiler/src/core/compiler_internal.h)
value with a kind, a diagnostic name, built-in capabilities and, for maps
and sets, a pointer to their existing interned description. The query
allocates nothing. Its names are literals and the interned description
belongs to the current compilation. Do not retain it across compilations.

| Kind | Built-in index read / write | Built-in iteration | Additional rule |
| --- | --- | --- | --- |
| `REF_UNTAGGED` | Neither | No | Resolve class protocols and other type-specific rules separately. |
| `REF_LIST` | Read, write unless embedded | Yes | Decode the element and nested qualifiers in `collection_shape`. |
| `REF_MAP` | Read, write unless the value is embedded | Yes | Use the interned key and value types. |
| `REF_SET` | Neither | Yes | Use the interned key type only. |
| `REF_RUNTIME` | Both for buffers and views only | No | Only a resource can qualify for a typed embedded resource field. |

`REF_INDEX_READ` and `REF_INDEX_WRITE` describe the operations a type can
support. The actual receiver can still prohibit writes. `REF_ITERATE` covers
the built-in collection path. The enum and explicit user protocols keep
their own resolution. `REF_RESOURCE_FIELD` allows the parser to consider
a declared release contract. The embedded prefix, matching release
signature and lifetime checks still apply. An exported buffer parameter
and a synchronous weak resource parameter retain their explicit rules.

The classifier does not decide whether two declarations are identical,
whether a method may suspend or whether a resource is open. Keep package
identity, concrete type arguments, operation effects and flow facts in
their existing owners.

Expressions, bindings and declarations store the two identities inline.
For a runtime owner, `list_type` is `LIST_NONE`. For a collection,
`runtime_type` is `RT_NONE`. Ordinary classes have neither identity.
The classifier rejects a pair with both set. Constructors carry their own
pair so a mismatched initializer cannot silently change ownership.
Semantic analysis and C generation use the same declaration binding
function. No additional allocation, retention or cleanup is required.

Only list shapes occupy positive collection tags. Value lists begin at
`2 * LIST_WEAK`, immediately after the weak range. Negative tags still
identify interned maps and sets. A zero tag alone cannot identify a class.

The [semantic probe](../../../tests/fixtures/semantic_expression_probe.c)
checks all eight runtime owners, ordinary untagged references, map and set
shapes, embedded and weak list forms, a nested map and a nullable element
without linking the C emitter. It also parses buffer and view declarations
and checks both constructors and the resulting local bindings.

### Verification for 8.1.3

All 498 Windows runtime cases passed, including 11,774 allocation-failure
checks. Compared with the pre-extraction baseline, 494 generated C files
were byte-identical. Removing the eight runtime slots changed only the
numeric suffixes on private list copy and equality helpers in the other
four files. The final binding simplification reproduced all 498 outputs
from the first 8.1.3 build exactly.

Windows, macOS and WSL passed the 684 rejection checks and the resource
flow suite. The final macOS and WSL builds also ran targeted collection,
callback, TCP, buffer and view tests. The semantic probe passed under
macOS `leaks` and under AddressSanitizer and UndefinedBehaviorSanitizer
with leak detection on WSL. Windows AddressSanitizer checks passed, as did
all 81 compiler cleanup groups across 80,308 injected allocation failures.

### Windows verification for 8.1.2

The pre-change compiler was built from revision `2b9180b`. For all 498
runtime cases, the candidate emitted byte-identical C using the same input
paths and headers. All 498 ran successfully, including 11,773 allocation
failure positions. The 684 diagnostic checks passed. A separate comparison
of weak locals, instance fields and statics for all eight runtime owners
matched the original compiler in 24 rejected programs.

The 81 compiler cleanup groups exercised 80,308 allocation failures.
Resource flow, native view and Windows AddressSanitizer tests passed.
This comparison covers generated programs on Windows. The broader
8.9.1 baseline still needs package, ABI and performance comparisons.

## Operation and storage matrix

### Collections and other language types

| Type | Indexed access | Iteration | Rule to preserve |
| --- | --- | --- | --- |
| `List` | By position, writes subject to element rules | Elements | Distinguish inline values, weak references and directly constructed embedded children, including nested collections. |
| `Map` | By key, subject to key and value rules | Keys alone or key and value pairs | Keep missing-key behavior, key identity, insertion order, expiry and mutation checks. |
| `Set` | No, use membership operations | Elements | Keep set semantics even though maps and sets share storage. |
| User-defined type | Only through a supported access protocol | Only through an explicit iteration contract | Neither protocol turns the receiver into a built-in collection. Check access and effects on the resolved methods. |
| Enum | No collection indexing | Supported enum traversal | No collection storage is required. |
| Strings and fixed arrays | Existing type-specific rules | Follow the existing iteration resolver | Keep their representation and bounds rules independent of list tags. |
| Tasks, isolates, channels and endpoints | No collection indexing | No implicit collection traversal | Keep scheduling, message and endpoint lifetime rules. Queue storage does not confer collection capabilities. |
| Native pointers | No managed collection access | No | Preserve opaque address, const, unsafe and escape restrictions. A pointer value owns no managed allocation. |

### The eight runtime-backed owners

All eight reject built-in `for-in` traversal and ordinary generic owner
substitution. None gains permission to be copied, captured as an owner,
sent as a message, stored in a collection or held as a static root.
Names such as `net` denote the corresponding built-in module regardless
of the spelling of its import alias.

| Type | Index read / write | Storage and lifetime | Operations that distinguish it |
| --- | --- | --- | --- |
| `NativeBuffer` | Checked byte / checked byte | Strong local owns storage. An exported buffer parameter uses the dedicated C adapter. | Count, resize, UTF-8 writes and `runAsync`. Preserve bounds and busy-state checks. |
| `NativeView` | Checked byte / writable backing only | Strong local owns the descriptor. Its weak backing can expire. | Count and byte access. Validate backing identity, epoch, range and write permission. |
| `NativeResource` | No / no | Strong local or embedded field with an exact typed contract. Restricted synchronous weak parameters and explicit handle transfers have separate rules. | Open-state checks, close, release status, replacement, dependencies and deferred release. |
| `NativeCallback` | No / no | Strong local registration. Keep native state until final acknowledgement. | Open-state checks, close and suspending `dispatchAsync`. |
| `process.ChildProcess` | No / no | Ordinary resource-owning class since revision 15. Weak references expire with the owner. | Wait, exit status, stdin and output streams. Keep platform gates and readiness flags. |
| `native.Utf8Decoder` | No / no | Ordinary class since 3.8, with private copied state and normal embedded ownership. | Decode and finish, preserving error offsets and incomplete input behavior. |
| `net.TcpListener` | No / no | Strong local created by `listen`. | Local port, close and suspending `acceptAsync` producing a separate stream owner. |
| `net.TcpStream` | No / no | Strong local created by `connectAsync` or `acceptAsync`. | Suspending connect, reads and writes, deadline handling and close. |

### Non-negotiable lifetime rules

* A function scope owns its strong locals. The approved class-static
  exception applies only to eligible types. Instance ownership stays
  embedded, weak references never prolong the target's lifetime, and
  ordinary managed roots cannot be transferred or rebound.
* A resource transfer moves the native release obligation. Check contract
  identity, dependency order and outstanding access. Preserve exactly-once
  release on successful replacement, partial construction and unwind.
* A view assignment checks its destination before evaluating the right
  side and checks it again before writing. An intervening call can resize
  or close the backing store. A static capability cannot prove liveness.
* Suspension belongs to an operation. For example, `count()` and
  `runAsync` have different effects on the same buffer. Preserve cleanup
  and atomic restrictions even when calls are indirect. A blocking native
  wait and a scheduler suspension have different semantics.
* Cancellation ends the caller's right to receive a result. Physical
  release can wait for native acknowledgement. Preserve staged copies,
  destination validation and the [native caller's obligations](../../language/io-and-native.md).
  Compiler classification must add no hidden runtime owner.

## Source audit at 8.1.1

At the 8.1.1 baseline, the following search matched **128 lines in 20 files**.
These are references to the tag families, not a count of defects.

```text
rg -n 'LIST_(NATIVE|TCP|CHILD|UTF8)' compiler/src
```

The table also includes indirect dependencies. In particular, inspect
`list_type` truth tests, sign comparisons, `LIST_WEAK`, `LIST_VALUE_BASE`,
`tcp_type`, `builtin_handle`, `list_constructor` and name-based recognition.
Paths below are relative to [compiler/src](../../../compiler/src).

| Finding | Current implementation and consequence | Follow-up |
| --- | --- | --- |
| A1. Identity shares an integer with shape | [compiler_internal.h](../../../compiler/src/core/compiler_internal.h) uses zero for ordinary class references, negative IDs for maps and sets, and positive ranges for list shapes and all eight special owners. `LIST_NATIVE_BUFFER` also bounds the weak and nested list predicates. Changing the enum alone changes those predicates. | 8.1.2–3, 8.1.11 |
| A2. Recognition and storage checks repeat | [parser_types.c](../../../compiler/src/frontend/parser_types.c) recognizes four native names directly and four through package-aware `builtin_handle`. [parser_statements.c](../../../compiler/src/frontend/parser_statements.c) checks fields and local prefixes. [parser_declarations.c](../../../compiler/src/frontend/parser_declarations.c) handles statics, weak resource parameters and exported buffers separately. Preserve package identity and exceptional parameter forms. | 8.1.4, 8.1.8 |
| A3. Generic parsing has multiple paths | `parser_types.c` handles call-site collection patterns, forwarded arguments and owner rejection separately. `frontend/parser_generics.c` also recognizes resource syntax by name. [sema_specialization.c](../../../compiler/src/sema/sema_specialization.c) consults resource tags during discovery. Keep legal weak collection patterns distinct from prohibited owner substitutions. | 8.1.4–5 |
| A4. Shape decoding already exists | [sema_types.c](../../../compiler/src/types/sema_types.c) decodes nested lists and maps in `collection_shape`. Sets use a void map value. Runtime tags currently yield an empty shape. [sema_iteration.c](../../../compiler/src/sema/sema_iteration.c) then enumerates the special owners for diagnostics. Reuse the decoder and preserve the separate enum and user protocol paths. | 8.1.5–7 |
| A5. Receiver dispatch assumes a list | [sema_lookup.c](../../../compiler/src/symbols/sema_lookup.c) uses `checked_list_receiver` to rule out invalid indexing. [emit_c_methods.c](../../../compiler/src/lowering/emit_c_methods.c) routes nonzero tags to `emit_c_lower_index` and tests a numeric range to reach the built-in receiver. Clearing the tag prematurely sends methods through ordinary class lookup. | 8.1.6–7 |
| A6. Result hints and final validation differ | [sema_expressions.c](../../../compiler/src/sema/sema_expressions.c) gives an integer fallback for unrecognized child methods and a void fallback for non-decode decoder methods. [emit_c_builtin_receiver.c](../../../compiler/src/lowering/emit_c_builtin_receiver.c) checks specific method names and arguments. The hints alone do not establish that an invalid call compiles. Test direct and inferred calls against one operation definition. | 8.1.5–7 |
| A7. Construction depends on branch order | [emit_c_statement_bindings.c](../../../compiler/src/lowering/emit_c_statement_bindings.c) handles special owners before generic list storage and class construction. `emit_c_types.c` spells out eight names. `emit_c_construction.c` and `emit_c_methods.c` check concrete buffer arguments. Keep owner registration ahead of fallible work and preserve diagnostic names. | 8.1.6, 8.1.10 |
| A8. Resource and view checks cross phases | `sema/sema.c` checks factories and borrows. Closed-state analysis lives in `sema/sema_resource_flow.c`. In `codegen/c/`, `emit_c_construction.c`, `emit_c_assignment.c` and `emit_c_statement_jumps.c` use tags for arguments, transfers, writes and returns. Keep flow state separate from identity. | 8.1.8, 8.1.10 |
| A9. Effects are recorded during lowering | `emit_c_builtin_receiver.c` marks buffer jobs, callback dispatch and TCP waits, including waits reached through construction. Async reads use the same buffer jobs. `emit_c_suspension.c` follows reachable call targets. Preserve these checks when changing dispatch. | 8.1.9 |
| A10. C exports have a specific buffer path | `parser_declarations.c`, `sema/sema.c`, `emit_c_dispatch.c` and [emit_c.c](../../../compiler/src/codegen/c/emit_c.c) distinguish exported buffers from collection adapters. Keep C signatures, copyback, status handling and cleanup unchanged. | 8.1.8, 8.1.10–12 |

The runtime already has independent mechanisms for [view and resource
validation](../../runtime/embedded_runtime.h), [owner unwinding](../../../runtime/memory/object_runtime.h)
and [asynchronous retirement](../../../runtime/async/async_operation_runtime.h).
The audit found no reason to change those mechanisms for classification.
Source inspection alone cannot establish leak freedom.

## Migration order and acceptance checks

1. **8.1.2–5.** Define semantic queries over the current representation first.
   Decide how bindings, parameters, constructor targets, generic substitutions
   and expression results carry identity. Preserve declaration identity,
   nested qualifiers and exact resource contracts. Avoid independent mutable
   flags that could describe a receiver as both a collection and a handle.
2. **8.1.6–10.** Migrate method and index resolution, storage, ownership,
   effects and C generation together for each type. During migration, compare
   old and new answers before removing a path. Test a buffer and a view
   together, then a resource field and weak parameter, then the callback,
   decoder, process and both socket roles.
3. **8.1.11–12.** Remove the legacy tags only after checking implicit zero,
   sign and range branches. Repeat the search, inspect remaining collection
   arithmetic and compare against the pre-change baseline from 8.9.1.

| Verification area | Existing evidence to rerun and cases to check |
| --- | --- |
| Identity and generic compatibility | [Generic matrix](../../../tests/harness/generic_matrix.py), `builtin_identity` and package tests. Include qualified imports, selective imports, aliases, same-named user types and forwarded substitutions. |
| Operations | [Runtime cases](../../../tests/harness/runtime_cases.json) and [rejections](../../../tests/harness/rejection_cases.json). Pair each owner with invalid iteration, disallowed indices and unknown methods. Keep positive buffer and view access, nested collections and user-defined protocols. |
| Lifetime | [Resource flow](../../../tests/fixtures/native_resource_flow_tests.py), [view tests](../../../tests/fixtures/native_view_tests.py) and [owner returns](../../../tests/fixtures/native_owner_returns_tests.py). Check failed acquisition, stale views, read-only writes, replacement, escape and all cleanup exits. |
| Effects | Run the counted async audit, atomic and cleanup rejections, process stream tests and callback shutdown tests. Include cancellation during a pending operation and late completion. |
| Compatibility | Compare source results, diagnostics, generated public headers and [frozen ABI clients](../../language/io-and-native.md#abi-v2-compatibility-baseline). Repeat allocation and native handle accounting plus platform sanitizer checks. |

These are acceptance criteria for the full migration through 8.1.12.
