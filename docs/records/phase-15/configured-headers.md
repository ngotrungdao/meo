# Phase 15.3 — Configured C API discovery

> **Historical record.** See the [installation guide](../../guides/installation.md)
> and [offline author workflow](../../language/native-packages.md#offline-package-review-and-delivery)
> for current instructions.

## Results

Windows x64, WSL Linux x64 and experimental macOS arm64 agreed on every
signature, source location and classification in the [47-function comparison](configured-headers.json).
The JSON stores the shared rows once and retains target-specific compiler,
tool, input and discovery hashes. The [original pins](windows-discovery.json)
and [workflow selections](workflows.json) are unchanged.

| Public API | Matched workflow | Prefixed functions | Top-level layouts | Scalar candidates in all headers | Scalar candidates in workflow |
| --- | ---: | ---: | ---: | ---: | ---: |
| Nuklear v4.13.4 | 20/20 | 518 | 104 | 0 | 0 |
| LVGL v9.6.1 | 27/27 | 1,979 | 63 | 61 | 4 |

`lv_init`, `lv_deinit`, `lv_timer_handler` and `lv_tick_inc` meet the
scalar filter. The remaining 43 workflow calls require further review.
The 61 and zero counts reproduce the [15.1 experiment](baseline.md#header-evidence)
using the actual inspector. A candidate count gives no assurance about
retention, release, error behavior or blocking.

| Host | Installed Clang | Packed row bytes | Natural second field offset, bytes | Planning failures injected | Final tracked bytes |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows x64 | 23.1.5 | 13 | 4 | 75 | 0 |
| WSL Linux x64 | 21.1.8 | 25 | 8 | 96 | 0 |
| macOS arm64 | Apple 21.0.0 | 25 | 8 | 96 | 0 |

All three installations passed distribution verification, the quick tier,
the created project, pinned headers, constant assertions, delivery,
lifetime, planning and analysis tests. Each analysis probe injected four
failures, peaked at 45,740 tracked bytes and finished at zero. The planning
probe checked that staging was empty after success and rejection.
The Linux probes also passed AddressSanitizer, UndefinedBehaviorSanitizer
and leak detection. The other hosts used tracked accounting. The probes
measure Meo allocations. They do not measure Python or Clang internals.

The inspector owns Clang subprocesses synchronously, consumes their output
and retains only ordinary report data. The operating system reclaims child
resources on exit. File handles and publication directories use scoped
cleanup. No native handle, vendor object, callback or pending operation
crosses the inspection boundary.

## Reproduce

Follow [15.1 staging](baseline.md#reproduction) for the 810 pinned public
header inputs. Use an extracted Meo installation. Run each group separately
on Windows x64, WSL Linux x64 and experimental macOS arm64. Replace
`<meo>` and `<out>` with the installed executable and a scratch directory.

```text
python -B tests/harness/native_configured_tests.py --compiler <meo>
python -B tests/harness/native_discovery_tests.py --compiler <meo> --inputs dist/phase15.1/inputs --report <out>/headers.json
python -B tests/harness/native_constants_tests.py --compiler <meo>
python -B tests/harness/native_delivery_tests.py --compiler <meo>
python -B tests/harness/native_lifetime_tests.py --compiler <meo>
python -B tests/harness/native_contract_probe.py --cc <cc>
python -B tests/harness/native_analysis_probe.py --save <out>/analysis
```

Use the installed Clang on Windows and append `--llvm-root <install>`
to the analysis command. Use `/usr/bin/clang` on the other hosts. Add
`--sanitize` to the final two commands on Linux.

## Scope and interpretation

The [comparison](../../../tests/harness/native_discovery_tests.py) checks each
target against its own [15.1 header record](baseline.md#header-evidence).
Nuklear uses just `nuklear.h`. LVGL uses `lvgl/lvgl.h` plus `lvgl/include`.
The compiler sees the original package definitions. The public-root filter
runs after preprocessing. It never changes which file wins an include search.
The distinct-name counts use the original prefix expression. Names with
digits immediately after the underscore fall outside that metric.

The [created project](../../../tests/harness/native_configured_tests.py)
checks configured includes, colliding guards, macro locations, comments,
conditional and duplicate declarations, callback types, aliases, qualifiers,
array adjustment and opaque tags. Clang measures an enum, the packed and
natural layouts of a record containing three C `unsigned long` elements,
and a dependent integer macro. The reviewed scalar call prints `9`.
Changing the packing, feature or include order invalidates generation.
A conflicting prototype or unknown attribute leaves the report, reviewed
fragment and built project intact.

The frontend inspects headers without executing either toolkit. A scalar
candidate still needs the author's explicit decisions. Pointer lifetimes,
callbacks and publication of generated GUI bindings remain separate work.
No focused Mac UI, stress, live TCP or 10.10 checks are part of this record.
