# Phase 16.4.3b — Inline C array fields

> **Historical record.** See the [current rule](../../language/syntax.md#fixed-arrays-in-c-records),
> [author guide](../../guides/native-review.md#generate-records-and-checked-accessors)
> and [host measurements](fixed-fields.json).

## Approved scope

The [earlier adapter decision](native-types.md#direct-type-decision) was
reopened after 16.5. Approval covers one positive literal dimension for
`uint8` and `c_int` fields of an imported C struct. No standalone array,
implicit pointer, slice, owner or new lifetime was introduced. The
existing [adapter project](../../../tests/harness/native_arrays_tests.py)
remains useful for other shapes and continues to run unchanged.

## End-to-end comparison

The [handwritten client](../../../tests/fixtures/fixed164b/direct.meo)
uses the [real header](../../../tests/fixtures/fixed164b/vendor.h).
Previously, parsing stopped at the first bracket with a request for an
adapter. The new program calls `shift` by value and `change` through a
scoped mutable pointer to a nested record. Neither needs C glue.
`Packet` occupies 20 bytes, aligned to four, with fields at offsets
0, 4 and 16. The independent copy retains its own elements. A throwing
right side leaves the old value intact. The index runs once before the
right side.

The [generated client](../../../tests/fixtures/fixed164b/api.meo) uses
the same `shift` declaration and provider. It needs one newly representable
direct function and zero generated C adapters. The two lifetime imports
for the guard resource were already supported. The 16.4 comparison against
twelve earlier symbols remains a separate measurement.

## Failure checks

The [harness](../../../tests/harness/native_fixed_fields_tests.py) creates a
project for each client. It compares diagnostics for malformed shapes,
bare array uses, invalid stores and indices. Six header changes cover
length, rank, signedness, pointer substitution, const qualification and a
smaller array hidden by padding. Each failed build preserves the existing
output. A changed header also prevents stale package publication.

A separately allocated native ticket is released on normal return, fatal
bounds and narrowing failures, and during allocation failure. Each observed
allocation is denied once and then persistently in separate processes. The
provider verifies matching acquisition and release counts and the allocation
probe verifies zero live tracked allocations. The array adds no heap owner.
Inline records consume storage in every copy. Review stack use for large
records and use an adapter for variable-size data.

## Results

Windows x64, WSL Linux x64 and experimental macOS arm64 all passed.
The pre-change Linux and Mac compilers rejected line 4 of this exact
project. The earlier [Windows comparison](native-types.md#compiler-results)
used the unsupported inline field in the original record fixture.
Both new clients printed 42 in release and debug builds. Fourteen
invalid programs agreed across check, build and LSP on each host.

| Allocation probe | Positions per mode | Peak bytes | Final bytes | Native tickets acquired and released on success |
| --- | ---: | ---: | ---: | ---: |
| Handwritten | 13 | 473 | 0 | 1 |
| Generated | 10 | 184 | 0 | 1 |

The probes exercise different programs. These counts establish cleanup,
not a speed or size comparison. The POSIX probes passed AddressSanitizer
and UndefinedBehaviorSanitizer. LeakSanitizer ran on Linux only. Windows
used tracked allocations and explicit resource counters.

On each host the quick tier, previous record suite, fixed-array adapters,
aliases, configured header tests and package generation with SQLite
3.55.0 also passed. The SQLite provider reported zero live bytes.
Stress tests, live TCP and 10.10 were excluded.

## Reproduction

```text
python -B tests/harness/native_fixed_fields_tests.py --compiler <meo> --report fixed.json
```

Use `--sanitize` for the POSIX C probes. Reinspect before regenerating
against a changed array bound. To keep supporting an earlier compiler,
retain the previously reviewed accessor adapter and its original header.
