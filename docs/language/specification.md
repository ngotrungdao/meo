# V1 specification guide and source audit

> **Status:** current · **Authority:** normative language design · **Owner:** language design

**V1 core specification, 7.9.10.** Use this page to locate the rule, its implementation and
the evidence for it. The [7.9 checklist](../history/legacy-roadmap.md#phase-79--core-language-specification-review)
tracks review work. The initial baseline follows 7.8.10. The
[Windows verification record](#windows-verification-at-7910) defines the scope
of the final checks.

See the [Phase 8 compatibility baseline](../records/audits/v1-library-baseline.md) for
standard imports, compiler-only hosts, migration and measured costs.
For current setup use the [installation guide](../guides/installation.md); current
implemented scope and target limits are in [implementation status](../guides/status.md)
and the [platform matrix](../architecture/platform-support.md#current-platform-matrix).
Verification tiers are recorded in the [test inventory](../../tests/test_inventory.json)
and [verification record](../guides/verification.md).

## Which rule governs?

1. Start with the [foundational decisions](master-specification.md#0-the-foundational-decisions--read-these-first)
   and explicit subsequent design approvals. A later exception applies only
   to its approved scope. Record unresolved conflicts for review.
2. Use the topic specifications below for semantics, the
   [capability tables](type-capabilities.md) for allowed combinations and
   [syntax decisions](syntax.md) for spelling. An illustrative example
   cannot authorize an additional owner, keyword or conversion.
3. Use the compiler, runtime and tests to establish current behavior.
   A disagreement with an approved rule is a finding. Record the smallest
   reproducer, expected outcome, observed outcome and responsible review
   before changing either the rule or the implementation.
4. Use the [roadmap](../roadmap.md) for scheduling and the
   [improvement register](improvements.md) for options. The
   [decision history](../history/decisions.md) supplies provenance.
   An unapproved proposal has no effect on current programs.

## Application data and ownership

Use classes for application aggregates. Ordinary `struct` declarations,
including public and generic forms, are removed. An owner constructs each
object with `new`. An embedded child belongs to its parent, and a weak
view observes the same live object until replacement or destruction.
Use an explicit eligible class copy for an independent object.

[Boundary records](syntax.md#boundary-records) describe channel snapshots,
C exports and ordered reply text rows. They contain public value fields
and eligible embedded collections. The compiler rejects object references
throughout the data, including keys and elements of nested collections.
Conversely, a class cannot store a record or a collection of records.
Keep record parameters, results and local values out of constructors and
methods. A top-level function can convert between the two representations.
Imported C records keep the `extern "C" struct` contract.

Value bindings, enum methods, exception payloads and callable aliases
retain their own rules. The [class migration guide](../guides/class-migration.md)
covers replacement APIs, lifetimes and collection keys.

See the [migration guide](syntax.md#migrating-struct-behavior) and
[project and cleanup regressions](../../tests/harness/struct_data_tests.py).

## Specification inventory

[Single assignment](syntax.md#final-values) governs `final` value
declarations, compile-time module expressions and constructor writes.
The [ownership contract](ownership.md) governs lifetime and cleanup.


| Question | Primary documents |
| --- | --- |
| What owns an allocation and when does it die? | [Master decisions](master-specification.md), [ownership and destruction](ownership.md) |
| Which bindings, conversions and substitutions are legal? | [Values](types.md), [type capabilities](type-capabilities.md), [syntax](syntax.md) |
| What can be stored or traversed? | [Collections](collections.md), [iteration](iteration.md) |
| What does a branch, call or failure guarantee? | [Flow](control-flow.md), [functions, closures and exceptions](functions-and-closures.md) |
| Who can access a declaration? | [Classes and modules](classes-and-modules.md), [visibility prefixes](syntax.md#ownership-and-visibility-prefixes) |
| What may suspend or cross an isolate? | [Concurrency](concurrency.md), [asynchronous operations](async-runtime.md) |
| How does C request an immediate answer? | [Ordered replies](syntax.md#ordered-synchronous-replies), [exact ABI and lifetime rules](io-and-native.md#ordered-reply-abi) |
| How do copied records, weak observations and private outputs expire? | [Reply ownership](io-and-native.md#ordered-reply-abi), [verified examples](../records/phase-18/advanced-replies.md#ownership-and-failure-obligations) |
| What crosses the native boundary? | [Static state and native I/O](io-and-native.md), [direct field construction](syntax.md#direct-resource-field-construction), [resource transfers](syntax.md#explicit-resource-transfers) |
| Which APIs can move to packages? | [Core language and standard library boundary](core-library-boundary.md) |
| How is the language implemented and tested? | [Compiler](../architecture/compiler.md), [runtime](../architecture/runtime.md), [current status](../guides/status.md), [platform matrix](../architecture/platform-support.md#current-platform-matrix), [test inventory](../../tests/test_inventory.json), [macOS linker audit](../records/audits/macos-lld-trace-audit.md) |

## Status and conflict register

| Status | Interpretation and examples |
| --- | --- |
| Implemented and verified | The specific claim has a passing check. Examples include rejection of strong instance fields, permanent closure bindings and catchable dynamic initialization failures. |
| Implemented with limits | The supported subset is explicit. A timed-out package adapter can keep native storage until it returns. A callable with unproven effects can be rejected in cleanup. |
| Approved but unfinished | The [current implementation status](../guides/status.md) and [platform matrix](../architecture/platform-support.md#current-platform-matrix) identify the tested target slices; go beyond an exercised slice only as a separate platform/design decision. Use the [ABI baseline](io-and-native.md#abi-v2-compatibility-baseline) for compatibility checks. |
| Proposed | Phase 8 extraction candidates and the candidate coordinated fatal cleanup design require separate decisions. |
| Deferred | Remote Git dependencies, asynchronous iteration and effect-constrained callable signatures are outside the verified subset. |
| Superseded | Earlier TCC selection and the blanket ban on static roots have explicit replacements. Historical binding examples using `strong Person owner` are illustrative. Use `Person s_owner`. |

The following distinctions settle recurring documentation conflicts.

- **Ownership.** A managed root stays in its declaring scope or isolate.
  Every `transfer` expression requires an `unsafe` block. A committed
  native transfer changes the release obligation for a handle and closes
  the source. It confers no right to adopt a managed child. A C export's
  `NativeBuffer` input is copied into a temporary adapter owner.
- **Visibility.** An underscore marks a private class member, including
  a static property. The older blanket private-field default conflicts
  with member lookup. Module exports are checked independently.
- **Initialization.** A statically proven unconditional cycle is rejected.
  Runtime reentry throws `CircularInitializationException`. The original
  escaping failure reaches the first caller. Subsequent reads throw
  `InitializationException`. First initialization in cleanup remains fatal.
- **Failure handling.** Follow [implemented fatal unwinding](functions-and-closures.md#fatal-unwinding).
  The adjacent candidate section describes alternatives. Catchable OOM
  recovery already uses reserved records.
  Trace sizes are configurable runtime defaults.
- **Core boundary.** Runtime classification tags do not grant collection
  operations. The original Phase 7 review kept file and network APIs available
  pending Phase 8. These APIs now belong to standard packages. See the
  [native package contract](native-packages.md#phase-10-native-package-contract)
  and [Phase 11 review](../records/phase-11/phase-11-rules.md#findings).

## V1 feature compliance matrix

Paths below are relative to [compiler](../../compiler) and
[tests/fixtures](../../tests/fixtures). Fixture names omit `.meo`.
Each row records a concrete check or boundary. The last column assigns
the responsible review. An example is evidence only for the path it exercises.

| Design rule | Source observation | Example evidence | Review |
| --- | --- | --- | --- |
| Generate C for the Clang toolchain | `src/compiler.c` discovers and seals specializations before `emit_program`. `src/driver/host/linux/driver_linux_backend.c` builds the Clang command. | Revised master and ownership examples | 7.9.10 |
| Local root is permanent and scope-bound | `parser_binding` in `src/frontend/parser_statements.c` restricts object fields and parameters. `require_reassignable` in `src/sema/sema_capabilities.c` checks object and closure owners. | `strong_scope_cleanup`, `reject_owner_reassignment`, `reject_strong_field`, `reject_strong_parameter` | 7.9.2 |
| Static root is fresh and isolate-local | `src/sema/sema_classes.c` checks constructor compatibility. `src/codegen/c/emit_c_statics.c` registers successful roots and emits separate cycle and failed-state throws. | `static_owner_write`, `reject_static_strong_reassignment`, `static_initializer_cycle`, `static_initializer_failure` | 7.9.2, 7.9.5 |
| Children belong to their parent | `runtime/embedded_runtime.h` links children. `meo_destroy_subtree` in `runtime/object_runtime.h` invalidates before reclamation. | `reject_embedded_transfer`, `reject_embedded_add_existing`, `iterator_lifetime` | 7.9.2 |
| Weak observations cannot prolong life | `meo_weak_acquire` retains metadata. `emit_c_assignment.c` resolves a held target again after potentially invalidating evaluation. | `nullable_revalidate`, `reject_cast_owner_escape` | 7.9.2, 7.9.4 |
| Captures cannot acquire an owner | `src/sema/sema_capabilities.c` rejects strong and embedded captures, weak resource parameters and native pointers. `emit_c_statement_bindings.c` marks owned environments. | `closure_owner_scope`, `reject_closure_rebind_inner`, `reject_generic_capture_owner` | 7.9.2, 7.9.5 |
| Substitution preserves ownership | `src/sema/sema_specialization.c` visits concrete bodies. `parser_binding` checks specialized object parameters and fields. | `generic_ownership_effects`, `generic_ownership_cancel`, `reject_generic_weak_owner` | 7.9.3 |
| Flow and iteration grant no new owner | `src/sema/sema_flow.c` separates alternative paths. `src/sema/sema_iteration.c` requires a weak source parameter and value or weak cursor result. | `flow_consolidation`, `iterator_lifetime` | 7.9.3, 7.9.4 |
| Private fields stay inside their declaring class | `check_member_access` in `src/symbols/sema_lookup.c` compares the declaring class. | `reject_inherited_private`, `reject_static_private_write` | 7.9.5 |
| Cleanup follows ownership on failure | `meo_cleanup_to`, `meo_release_owner` and `meo_co_unwind` in `runtime/object_runtime.h` manage scope exit and unwinding. | `fatal_unwind`, `oom_recovery`, `static_initializer_failure` | 7.9.6 |
| Construction, atomic and cleanup paths cannot suspend | [Effect analysis](../../compiler/src/effects/sema_effects.c) checks direct operations and possible call targets. Construction and atomic blocks also exclude isolate creation. Only atomic contexts require the native `atomic_safe` promise. | `atomic_blocks`, `suspension_cleanup`, [constructor and atomic checks](../../tests/harness/phase31_atomic.py) | 7.9.7 |
| No shared mutable managed heap | `sema_capabilities.c` restricts isolate capture. `src/frontend/parser_types.c` excludes native pointers from message types. `runtime/task_runtime.h` unlinks waits on cancellation. | `reject_message_weak`, `channel_generic_collections`, `generic_ownership_cancel` | 7.9.7 |
| Exactly one release obligation | `src/sema/sema_resource_flow.c` checks known closed or moved state. `meo_native_resource_consumed` detaches the handle and can defer release. | `native_resource_wrapper`, `modules/reject_async_library_moved/main` | 7.9.2, 7.9.8 |
| Asynchronous cancellation cannot free active storage | `meo_io_run_scoped` in `runtime/async_operation_runtime.h` guards the ID until claim. `runtime/async_library_runtime.h` snapshots data and resolves the destination before copyback. | `modules/async_library/main`, `async_operation_probe.h` | 7.9.7, 7.9.8 |
| Export adapters do not transfer managed roots | `src/frontend/parser_declarations.c` has an export-only buffer branch. `src/codegen/c/emit_c.c` creates the call-state buffer owner. | `c_exports`, `reject_strong_parameter` | 7.9.8 |
| Runtime support does not imply iterability | `src/compiler_internal.h` groups I/O and collection tags. `sema_iteration.c` explicitly excludes native buffers, resources and TCP. `src/compiler_builtins.c` installs filesystem operations. | `iterator_lifetime`, `modules/async_mixed/main` | 7.9.9, 8.1 |

## Verification at 7.9.1

On Linux WSL and macOS the five revised examples compiled through generated
C and ran with runtime validation. The two declaration-only fragments used
an added entry point. The checks observed `34` after the weak update and
`true` after the temporary owner left scope.

The [rejection suite](../../tests/harness/run_rejection_tests.py) covered
634 diagnostics. The [runtime harness](../../tests/harness/run_runtime_cases.py)
passed 35 task, channel, isolate and atomic regressions and the following
15 focused cases. These groups can overlap.

```text
strong_scope_cleanup  static_owner_write  closure_owner_scope
static_initializer_cycle  static_initializer_failure  nullable_revalidate
generic_ownership_effects  generic_ownership_cancel  iterator_lifetime
flow_consolidation  suspension_cleanup  atomic_blocks
fatal_unwind  oom_recovery  async_library
```

The matrix also lists source examples outside this run. No fresh sanitizer
or full native ABI sweep was performed for this documentation review.

## Ownership and type review (7.9.2 and 7.9.3)

The [ownership review](ownership.md#ownership-verification-792) found a
validation gap for disconnected cycles in internal ownership links.
The regression constructs the links directly. The
[type review](type-capabilities.md#expression-compatibility-793) unified
conversion classification and callable result handling. The generic
compatibility matrix covers functions, classes, methods, aliases,
interfaces, implications and nested substitutions.

On Linux WSL and macOS the generic matrix accepted 788 cases and
rejected 1,663. The diagnostic suite passed 637 cases. The runtime checks
included 100 type, lifetime and cleanup cases and 35 task, channel, isolate and
atomic regressions. A 21-case subset passed AddressSanitizer,
UndefinedBehaviorSanitizer and separate leak checks. The Linux sanitizer
has limited support for stack switching. Its standard context-switch
warning was excluded from expected program output. C interoperability
and native handle checks passed. These results cover the tested programs.

## V1 scope and compiler consolidation

The topic documents in the inventory define the V1 core together. The
[capability tables](type-capabilities.md) govern type combinations. The
[library boundary](core-library-boundary.md) records which operations can
move without changing language semantics. Phase 8 must preserve existing
programs, diagnostics, ownership and C clients throughout migration.

| Area | Shared implementation and remaining boundary |
| --- | --- |
| Type and name resolution | `generate_project` validates declarations and seals discovered specializations before emission. Field and method visibility share `check_member_access`. Iteration uses `resolve_iteration`. Keep the independent generic matrix as an external check on accepted substitutions. |
| Assignment and calls | `require_reassignable` protects permanent object and closure roots. Ordinary native calls and resource factories share `validate_external_call`. A handle transfer still needs its separate release contract and cleanup. |
| Flow and effects | Smart casts use semantic flow facts. Resource state and suspension still have separate analyses under C generation. They track different facts, including release obligations and possible callable targets. Unknown targets cannot prove safety in restricted contexts. |
| Lifetime | Both compiler recovery and normal completion release compilation storage. Generated code unwinds registered owners to a boundary. Subtrees invalidate weak observations before reclaiming storage. Cancellation can revoke delivery before a worker acknowledges its last native access. |
| Packages | Built-in identity and installation use the same registry. Runtime-backed type tags still share storage with collection classifications. Separate them in 8.1 without making a handle iterable. |

## Windows verification at 7.9.10

These checks used a fresh Windows x64 build with the bundled Clang toolchain.
MSVC AddressSanitizer instrumented generated C separately. Counts below
describe overlapping tests and must not be added together as unique programs.

| Check | Evidence |
| --- | --- |
| [Runtime matrix](../../tests/harness/runtime_cases.json) | All 498 cases passed twice. The 400 cases reporting allocation sweeps exercised 11,775 failure positions in the final run. Counts varied slightly across map and set runs. |
| [Generic matrix](../../tests/harness/generic_matrix.py) | 788 accepted and 1,663 rejected substitutions, including constraint implications and nesting limits. |
| [Compiler and runtime probes](../../tests/harness/run_probes.py) | 81 compiler cleanup groups passed 80,308 injected allocation failures. Separate probes verified semantic inference without C generation, specialization recovery, deep weak cascades and concurrent library contexts. |
| [Resource flow](../../tests/fixtures/native_resource_flow_tests.py) | 53 rejections and 25 accepted cases. Each case has a distinct output path so an older result cannot satisfy a new check. |
| [Rejection suite](../../tests/harness/run_rejection_tests.py) | 683 fixture and module diagnostics and one multi-file source-location check passed. Rejected inputs produced no output file. |
| [Async fault audit](../../tests/harness/run_runtime_cases.py) | All 12 cases passed at 743 single and 743 persistent failure positions. The baseline allocation count prevents successful recovery from ending a sweep early. |
| [Native resources](../../tests/fixtures/native_owner_returns_tests.py) | Accounting controls distinguished clean release, leaks, double release and stale reads. The [scratch DLL](../../tests/fixtures/scratch_handles.c) showed no handle growth after warm-up across 256 successes and 256 recovered exceptions. |
| [C interoperability](../../tests/fixtures/library_package_tests.py) | Frozen C and C++ consumers passed original, upgraded and restored deployments. Collection and array adapters passed allocation checks. |
| [Windows AddressSanitizer](../../tests/harness/run_asan_tests.py) | The intentional invalid-access control was detected. All 12 ownership cases passed. Runtime validation detected both deliberately incorrect weak counts. |

Three additional rounds passed for `memory_lifetime_randomized`,
`generic_ownership_cancel`, `iterator_cancel`, `static_cancel`,
`pending_return_cancel`, `fatal_cancel`, `channel_stress` and
`isolate_shutdown`. The [fatal context probe](../../tests/fixtures/runtime_context_probe.c)
now initializes its recovery point before inducing allocation failure.
It checks that cleanup discards the pending exception, unwinds the frame
and leaves the other context usable.

The platform-specific part of 7.9.10.9 remains open for Linux WSL and
macOS. Earlier results above describe earlier builds. Windows allocation
accounting checks tracked allocations and handle checks cover the exercised
providers. AddressSanitizer checks invalid accesses separately.

The inspected paths support the original single-owner model. This review
does not prove all paths leak-free. In particular, a native provider can
violate its contract or indefinitely postpone retirement. Scope exit revokes
delivery even when physical native release must wait.
