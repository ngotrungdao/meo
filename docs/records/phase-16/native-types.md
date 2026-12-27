# Phase 16.4 — Handwritten C imports and reviewed records

> **Historical record.** See the [author guide](../../guides/native-review.md#generate-records-and-checked-accessors)
> for use, [V1](../../language/specification.md#which-rule-governs) for
> language rules and the [host reports](native-types.json) for the pinned
> sources, diagnostics, outcomes, tool versions and allocation counts.

## Compiler results

The [handwritten project](../../../tests/fixtures/types164/direct.meo)
calls the [original C declarations](../../../tests/fixtures/types164/vendor.h).
No author tool or adapter participates. On each target the release and
debug traces were `42 40 42 0 1 1`. The nested record returned by value
changes independently of its input. The scoped array sums to 42. Throwing
from a later argument leaves the call count at zero. The two mutable
parameters alias the same local on the successful call. A `short` out of
range and an invalid nested `char4` both fail at runtime.

Before the change on Windows, `meo check` accepted a `LocalPair` local
passed to a mutable `TextBox` pointer, while code generation rejected it.
The [shared semantic check](../../../compiler/src/sema/sema.c) now checks
known value locals during [analysis](../../../compiler/src/sema/sema_specialization.c)
and [lowering](../../../compiler/src/lowering/emit_c_construction.c).
Resource, transfer, array and erased pointer paths retain their separate
checks. `meo check`, build and LSP agree on lines 4, 18 and 32 for an
unsupported array field, conflicting alias and wrong pointee, respectively.
The [parser](../../../compiler/src/frontend/parser_external.c) points the
array case to a checked native adapter.

The [C emitter](../../../compiler/src/codegen/c/emit_c.c) attributes
each target check to the field or record that produced it. Member
checks precede total size and alignment. Taking the member address in
the unevaluated type check also rules out bitfields. Header validation
still requires the target compiler.

| Mutated declaration | Windows before | Windows, Linux and macOS after |
| --- | --- | --- |
| Plain `Point` missing name, type, offset | No Meo line for any of the three | 4, 4, 4 |
| Aliased `LocalPair` missing name, type, offset | 17, 18, 15 | 9, 9, 8 |
| Extra trailing member on `Point` and `LocalPair` | No Meo line, 13 | 3, 7 |

All eight failed builds preserved the previous artifacts. No new direct
Meo type, ownership rule, calling convention or public ABI was introduced.

## Coverage on the same twelve requested symbols

The Windows baseline used the previous planner with the same requested
functions and their corresponding pre-extension decisions. It counts
planning capability. The new results additionally require publication,
linking and execution. The [C reference](../../../tests/fixtures/types164/reference.c)
and [generated package consumer](../../../tests/fixtures/types164/api.meo)
exercise all ten callable selections. Locations are in the provider header.
The control-only functions `mutate` and `invocations` are outside this
selection.

| Symbol and line | C and handwritten Meo boundary | Generator before | Generator after |
| --- | --- | --- | --- |
| `shift` 10 | Nested scalar record by value, handwritten round trip | Unsupported record | Direct |
| `total` 11 | Unsized const array, explicit count, handwritten sum | Unsupported scoped input | Direct |
| `acquire` 24 | Owned result, explicit release | Direct | Direct |
| `dispose` 25 | Mutable handle release | Direct | Direct |
| `inspectCell` 26 | Nullable read-only handle | Unsupported qualification | Direct |
| `touch` 27 | Mutable handle, provider owns internal fields | Direct | Direct plus six private accessors |
| `measure` 28 | Mutable unsigned short, publish only on zero status | Unsupported output type | Staged adapter |
| `ADD_ONE` 29 | Function-like macro has no external symbol | Adapter | Adapter |
| `twice` 30 | Header-local implementation | Adapter | Adapter |
| `formatValue` 31 | No direct variadic import | Unsupported variadic prototype | One fixed format and promotion list |
| `graph` 32 | No bounded ownership contract or provider | Excluded | Excluded |
| `packedSum` 33 | Non-natural layout, no provider | Manual | Manual unpacking required |

Twelve discovered, five previously plannable (three direct and two
adapters), ten now exercised (six direct and four adapters). The six
accessors are helpers for one symbol. No unsupported case is counted as
a callable result. The [inspection pass](../../../scripts/native_discovery.py)
keeps the original array bound and adjusted pointer, typedef chain,
qualifier depth, enum representation, packing attributes and bitfield
storage facts. The [record generator](../../../scripts/native_records.py)
uses measured layouts and typed C access. It never computes a bitfield
address. An out-of-range index, a rejected three-bit write and an inactive
union tag leave the previous value intact. The provider must establish
the active union member. The author must validate array counts and the
actual format semantics. Changed member type, packing, discriminator or
array bound invalidates review before publication. The previously built
consumer still returns 42.

## Direct type decision

Keep the [14.5 adapter decision](../../roadmap.md#145--extend-the-verified-c-type-subset).
The sample needs two operations each for an inline array, a bitfield
and a tagged union. All six operate on a live native owner. Exposing a
by-value array field would remove none of the ten selected call boundaries.
The remaining two selections each affect one symbol. A packed record
needs an explicit provider conversion. A triple pointer lacks a bounded
shape and release contract. This sample supplies no reason to change V1.

If a future by-value API justifies reopening the decision, review the
target element type, constant positive bound, overflow-checked byte size,
alignment, offsets and full initialization first. Require checked indexing
before access, independent element copies for value assignment and no
implicit decay to a pointer. Specify how repeated arguments alias, when a
scoped borrow expires and how a failed write avoids partial publication.
Exclude managed elements, retained addresses, flexible tails and pointer
graphs. These are review questions for a future proposal. Step 16.4.3b
remains conditional and unimplemented.

All three C callers measured `Pair` size 12, alignment 4 and `delta`
offset 8. `Part` occupies 16 bytes, `Cell` occupies 32 with its union at
24, and the packed row occupies 5 with its integer at 1. The signed
enum occupies 4 bytes. A hidden second byte in `Padding` fits without
changing its 8-byte size or the final integer offset. The flexible tail
contributes nothing to the 4-byte `Tail` prefix. A successful size and
offset check cannot prove either declaration complete. The author must
supply every field and keep flexible storage behind an adapter.

## Verification and cleanup

Run the [quick tier](../../guides/verification.md), then use the installed
compiler and the pinned SQLite 3.55.0 archive. Use `--sanitize` for the
types, resources and call plan suites on the supported POSIX hosts.
Run hosts and commands sequentially.

```text
python -B tests/harness/native_types_tests.py --compiler <meo> --report native-types.json
python -B tests/harness/native_configured_tests.py --compiler <meo>
python -B tests/harness/native_generation_tests.py --compiler <meo> --sqlite <sqlite-zip>
python -B tests/harness/native_author_tests.py --compiler <meo>
python -B tests/harness/native_resources_tests.py --compiler <meo>
python -B tests/harness/native_alias_tests.py --compiler <meo>
python -B tests/harness/native_arrays_tests.py --compiler <meo>
python -B tests/harness/native_adapters_tests.py --compiler <meo>
python -B tests/harness/native_call_plan_tests.py --compiler <meo>
```

| Host | Handwritten peak bytes | Generated peak bytes | Final live bytes | Additional memory checks |
| --- | ---: | ---: | ---: | --- |
| Windows x64 | 528 | 496 | 0 | Allocation and native owner counters |
| WSL Linux x64 | 528 | 496 | 0 | ASan, UBSan, leak detection and counters |
| Experimental macOS arm64 | 528 | 496 | 0 | ASan, UBSan and counters, leak detection disabled |

Both columns measure different programs. They independently verify
cleanup in each program. Each host denied each
observed allocation once and persistently, at 60 positions for the
handwritten program and 14 for the generated consumer. The native
fixture lends one static cell per generation. The successful program
acquires and releases it twice. The first close is explicit and the
second owner unwinds at scope exit. On every instrumented exit,
acquisitions equal releases and tracked allocations return to zero.
The accessors allocate nothing and retain no arguments. No new asynchronous
path is involved. Existing resource and call-plan tests cover 47 and
32 additional allocation positions in each mode including interrupted
construction and task cancellation. The SQLite consumer also reports
zero live bytes. These probes do not track arbitrary vendor internals.

The quick tier and the nine listed suites passed on all three targets.
The first Windows run hit a sandbox linker denial. The installed binary
then rejected the source-only alias fixture. Rebuilding from current
sources and running with permission to link temporary outputs resolved
both issues. The same generated package files were obtained on every
host. Roll back a publication by retaining the earlier release directory
and selecting its matching package and review. Reinspect before changing
a pinned tool, provider, configuration or header.
