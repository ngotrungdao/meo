# 11.8 — Symbols and type capabilities

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

The [type capability tables](../../language/type-capabilities.md) and [ownership rules](../../language/ownership.md)
remain authoritative. No syntax, layout, public API or library revision changed.
The [host record](phase-11-capabilities.json) identifies the 11.7 reference
and 11.8 candidate by compiler and library hashes.

## 11.8.1 — Identity within a compilation

A [DeclarationName](../../../compiler/src/core/compiler_internal.h) pairs a resolved
module with exact spelling. The loader interns modules by package and module
name. A qualified alias and a selective import therefore converge on the same
declaration, while two packages with the same module name remain distinct.
Function lookup additionally checks arity. Specialization uses invariant
arguments. Methods remain scoped to their declaring type. Compiler-provided
structures without a source retain their existing global visibility.

Local lookup uses lexical visibility and a separate BindingId pointing to
the declaring token, function or parameter. Replayed declarations and refined
reads retain the ID. Captures own fresh bindings. The [flow join](../../../compiler/src/sema/sema_flow.c)
recovers the original declaration by ID and checks it is still visible.
A same-spelled inner parameter cannot inherit an outer proof. IDs are borrowed
for the lifetime of the invocation. No persistent symbol cache was added.

## 11.8.2 — Capability decisions

[Semantic capability checks](../../../compiler/src/sema/sema_capabilities.c)
take resolved types or bindings. A successful check grants only the specified
operation. Layout-dependent checks still wait for complete field information.

| Question | Shared check | Preserved distinction |
| --- | --- | --- |
| Copy or replace a value | require_value_binding, require_reassignable | Strong roots cannot be copied as values; eligible plain-data classes use the separate explicit fresh-copy construction. A captured closure can be invoked but its owner cannot be rebound. |
| Store or embed | field_value_candidate, require_copyable_collection | Embedded collections in copyable structures must recursively support copying. Owning a class field is different from observing it weakly. |
| Borrow or transfer | weak_source_compatible, require_resource_transfer, require_buffer_write | Ordinary weak references can use proven views. Mutable collection tags and leaf classes must match exactly. A scoped borrow cannot transfer ownership. |
| Capture or return | require_capture, validate_return_ownership | Capturing an owner or native pointer and returning a captured environment remain forbidden. |
| Cross tasks, isolates or channels | task_result_supported, isolate_value, validate_message_argument | Each boundary has its own field and endpoint rules. A task result need not qualify for an isolate. |
| Cross the export ABI | validate_library_abi_type, validate_export_collection | Direct values and mutable array views retain distinct managed-storage restrictions. |
| Substitute or dispatch | value_type_candidate, same_signature_type, same_reference_shape | Inference and explicit arguments share the value check. Callable and interface signatures preserve exact weak results. Named parameters and runtime identities still matter. |

The C emitter still invokes some checks, including assignment validation.
Moving their invocation earlier requires the diagnostic-order comparisons in 11.9.

## 11.8.3 — Storage representation

[Storage helpers](../../../compiler/src/types/type_storage.h) separate tag classification
from the [interning and conversion routines](../../../compiler/src/types/sema_types.c).
Primitive optional IDs, the separate char4 optional, negative optional struct
IDs, positive list tags and negative map and set tags retain their V1 meanings.
A runtime owner is never a collection tag. The optional structure decoder checks
the registry and avoids negating INT_MIN. List encoding uses a wider intermediate
and fails before narrowing an unrepresentable tag.

The [in-process probe](../../../tests/fixtures/capabilities_probe.h) checks alias,
selective import, package and nested binding identity, 14 base/nullable pairs,
nested weak and embedded lists, map and set access, exact generic arguments,
weak upcasts and nine denial paths. The overflow case is a fatal internal
failure. Each invocation must detach the context and release all tracked bytes.

## 11.8.4 — Comparison and rollback

| Host | Compiler bytes 11.7 → 11.8 | Five-path runtime peak | Separate checks |
| --- | ---: | ---: | --- |
| Windows | 1,292,800 → 1,292,800 | 362 bytes | Allocation accounting |
| Linux WSL | 1,291,496 → 1,291,928 | 362 bytes | ASan, UBSan and leak detection |
| macOS | 1,169,544 → 1,169,976 | 346 bytes | leaks at exit on compiler probe and generated program, zero leaked bytes |

The [call comparison](../../../tests/harness/phase11_capabilities.py) keeps the
original string through ordinary calls, generic inference, explicit specialization,
interface dispatch and a callable alias, then replaces the input. All five
printed the saved value. All five wrong-type assignments failed on line 14
with the same expected-int64 diagnostic and preserved the last successful C.
Each host matched its reference with 47 allocation attempts and zero final bytes.

Each host passed the 88 rule cases, nine additional paired CLI rejections,
four context probes and the architecture guard with 249 inputs, 4,922 dependencies,
660 reviewed policy entries and nine negative controls. Context and repeated-build
peaks were 144 and 352 KiB, both ending at zero. Three additional fixtures
ran once each with runtime validation and allocation counting. In order,
generic_shared_types, generic_interfaces and generic_interface_methods matched
the pinned outputs with 44, 183 and 256 attempts and zero final bytes.

Same-path sequence C matched the pinned 11.1 output. The first Windows call
comparison exposed a longer encoded stdlib path. The corrected check replaces
only the absolute stdlib prefix inside octal trace strings. Basic and text C
also matched after normalizing installation and fixture paths. The extra path
character accounted for 32 and 48 bytes on Windows. Application executable
sizes and runtime allocation counts matched. Timings are single observations.
Windows had no independent system leak scan. Full fault sweeps, live TCP,
stress tests and the full ABI distribution suite were excluded.

Follow [11.6 reproduction](phase-11-diagnostics.md#reproduction-and-rollback)
using the 11.7 reference and fresh output. Keep 11.1 as the rule fixture base.
Add this comparison after the context and diagnostic probes.

```sh
python3 -B tests/harness/phase11_capabilities.py --reference "$PREVIOUS" --candidate "$CANDIDATE" --save "$D/caps"
```

For the three additional cases, emit each fixture into its own program.c,
compile allocation_probe.c with that include directory and VO4_RUNTIME_VALIDATE,
VO4_COUNT_ATTEMPTS and VO4_REPORT_LIVE_BYTES defined, then run with count.
Compare stdout with runtime_cases.json. On WSL separately compile caps/program.c
with -fsanitize=address,undefined -fno-sanitize-recover=all and run with
ASAN_OPTIONS=detect_leaks=1. On macOS run leaks --atExit on the context probe
and a standalone build of caps/program.c.

Windows uses tiny/phase11/context9/windows and context10/windows with final
results in context10 under probe1, rules1, caps2, cli1, extra, parity and compare.
POSIX uses ~/vo4-baselines/11.7-lex0001 and 11.8-type001. To roll back, verify
both reference hashes and restore the complete 11.7 installation. Preserve
the failing input and logs.
