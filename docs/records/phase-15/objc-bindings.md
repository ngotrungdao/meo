# Phase 15.2F.C — Objective-C binding generation

> **Historical record.** See the [author guide](../../language/native-packages.md#generate-reviewed-objective-c-bindings)
> for the current workflow. The [three-host results](objc-bindings.json)
> include decisions, host fingerprints, file hashes, timings, resource
> balances, executable output and rollback evidence.

## What the author controls

The [inspection command](../../../scripts/native_review.py) accepts an
explicit Objective-C mode. Only these commands import the Objective-C
tooling. No Meo syntax, public ABI, ownership rule, compiler or runtime
change was needed. The existing C delivery tests passed independently.

The [inventory](../../../scripts/objc/inventory.py) processes the ordered
declaration headers as one Clang translation unit. The [author file](../../../tests/fixtures/objc152fc/config.json)
pins local paths, include order and integer definitions. The report adds
hashes of selected and included files, author inputs, dispatch support,
generator implementation and Meo compiler. It also identifies Clang,
target, deployment floor, SDK version and SDK build where applicable.
Header spans use one-based lines and byte columns with an exclusive end.
Unselected dependencies contribute to the fingerprint. The requested
headers supply the declaration list.

The [main interface](../../../tests/fixtures/objc152fc/widget.h) and
[category](../../../tests/fixtures/objc152fc/extra.h) exercised a
superclass, adopted protocol, implicit property accessors, forward
declaration, selectors, parameter and result types, nullability,
availability, retained results and a consumed input. The Mac inventory
contained 22 declarations. The freestanding controls had two more because
they supplied a local root class and Boolean typedef. Every host reviewed
the same 16 method declarations.

| Author decision | Selectors |
| --- | --- |
| Bind the six previously verified scalar or void calls | `+defaultValue`, `-value`, `-setValue:`, `-add:to:`, `-matchesNumber:`, `-scale:by:` |
| Exclude protocol delivery and block storage | `-didChange:`, `-observe:` |
| Exclude object transfer or consumption | `-adopt:`, `-token` |
| Exclude unavailable, version-dependent or variadic forms | `-obsolete`, `-later`, `-total:` |
| Keep category-only naming cases in review | `-while`, `+while`, `-add:with:` |

The review links one explicit decision and reason to each method ID.
Source spellings and canonical types remain visible. The two `while`
methods differ by receiver kind. Both parts of `add:to:` and `add:with:`
participate in their names. Alias collisions and a bare keyword failed
before native compilation. Two declarations of `value` with different
return types blocked both candidates. The test also rejected missing
decisions, a changed retention contract, an unsupported binding, a
modified target, changed ownership attributes and invalid headers.

## Generated boundary and cleanup

The [generator](../../../scripts/objc/bindings.py) emits a private Meo
declaration, C prototype and typed native call for each accepted method.
Its map connects all three output lines with the source span and decision.
The [15.2F.B library](objc-dispatch.md) checks the selector and live
method encoding before invocation. Each entry lives on the native stack
for one synchronous call. The class, selector and borrowed receiver are
never retained by generated code. A failure returns a status with zeroed
value fields. A signed overflow in the sample provider exercised native
exception containment on the Mac and the next getter succeeded.

The package author supplies one [native session implementation](../../../tests/fixtures/objc152fc/button.m)
and a [handwritten Meo API](../../../tests/fixtures/objc152fc/buttons.meo).
The native implementation supplies the example class itself, one private
receiver borrow and the session operations. There are zero handwritten
per-selector adapters on the Mac. The [portable C implementation](../../../tests/fixtures/objc152fc/control.c)
is independent test code. A strong Meo resource owns the session. Native
code frees a partially constructed session, releases its private object
before freeing storage and never stores a Meo address. Tests covered
null acquisition, failed initialization, repeated close, an exception
leaving an open session and failed managed allocations.

The author stages a complete image, compiles the provider, links a C
probe that references every selected symbol and builds a temporary Meo
consumer. It reinspects inputs before publishing. Renaming the staged
image and replacing `current.json` last makes publication atomic for
readers who resolve the pointer once. The generator preserves old images.
Tests forced a compiler error, a partial write, an interrupt between image
rename and pointer replacement and cancellation while a child was active.
The prior files were unchanged, no partial image remained and the child
was reaped with its input stream closed.

## Validation and measurements

The [harness](../../../tests/harness/native_objc_binding_tests.py)
generated twice from relocated trees. Within each host the inventory,
review, map, Meo and native sources were byte-identical. The generated
Objective-C source, C declarations and private Meo declarations also
matched across hosts. Compiled libraries were measured separately.
The clean consumer received only the library package. Analysis and LSP
ran without the provider or Clang and left the tree unchanged. With
an empty `PATH`, release and debug locked offline builds and release
`meo run` produced `21 21 41 42 1 0 3.25 -4 0`, one value per line.
An incompatible provider preserved the previous executable, library and
debug map. The old program ran and repair succeeded in each mode.

| Host | Provider | Runtime fault checks |
| --- | --- | --- |
| Windows x64 | Portable C control, bundled Clang 23.1.5 | Seven generated-consumer sites, ten dispatch sites. Explicit ledgers. |
| WSL Linux x64 | Portable C control, bundled Linux Clang | Same counts. ASan, UBSan and LSan on the native client. |
| Experimental macOS arm64 | Generated Objective-C, Apple Clang 21.0.0, SDK 27.2 build 26B118, minimum 11.0 | Same counts. ASan, UBSan and explicit native counts. |

Each failure probe refused subsequent allocations in the same run.
All tested exits had zero live tracked bytes and no outstanding sample
session or object. The checks cannot enumerate every private OS or
framework allocation. Only the Mac executed real Objective-C. No UI,
GPU, stress or live TCP tests ran.

The [generation review threshold](objc-baseline.md#cost-baseline-and-future-review-thresholds)
is 2,000 ms. The complete Windows command crossed it, so the harness
repeated the operation three times with separate measurements. Medians
in milliseconds below are independent. Generation includes inspection,
review comparison, code emission, reinspection, publication and cleanup.
Provider compilation and linking are grouped in one Clang invocation.
The C link check and validation project use separate commands. Total
covers the same generation in process. The final column gives the two
whole CLI runs from separate author locations, including process startup.

| Host | Generation | Provider | C link check | Project creation | Project build | Total | Whole CLI runs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| Windows | 244.5 | 170.8 | 146.7 | 16.7 | 1,730.1 | 2,290.9 | 2,394 / 2,382 |
| WSL | 139.8 | 114.5 | 64.4 | 1.8 | 365.2 | 685.8 | 974 / 762 |
| Mac | 230.6 | 150.3 | 48.4 | 6.3 | 146.9 | 583.9 | 613 / 617 |

The Windows validation build accounted for most of the elapsed time.
All validation gates stayed enabled. The measurements apply to this
six-binding sample. The full matched performance comparison remains
scheduled for 15.2F.I.

## Reproduce and limits

Follow the [installation guide](../../guides/installation.md) on one host
at a time. Add `--sanitize` to the last two commands on POSIX. Windows
and Linux use freestanding target parsing and explicitly request the C
control. The Linux inspector uses the packaged frontend directly because
the Linux C launcher injects host headers and GCC settings. Normal C
builds continue to use the launcher.

```text
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B tests/harness/native_delivery_tests.py --compiler <meo>
python -B tests/harness/native_objc_dispatch_tests.py --compiler <meo> --report <out>/dispatch.json
python -B tests/harness/native_objc_binding_tests.py --compiler <meo> --report <out>/bindings.json
```

All four suites passed on the three current installations. The older
archived Mac installation passed the quick tier but lacked the framework
`Versions/Current` link needed by the C delivery test. Restaging the
toolchain with the current packaging script preserved that link. The
existing archive was left unchanged. The Mac inspection also exposed
Apple Clang's `bool` spelling for the underlying `BOOL` type. The tool
normalizes it to `_Bool` while retaining the declared name and the native
compile-time type check.

Use small, trusted declaration headers. The inventory rejects Clang JSON
larger than 64 MiB. Review generated names, lifetime, implementation
dependencies and SDK availability before shipping. Broad framework
imports, retained results, inherited dispatch, protocols, blocks, UI
affinity and real GPU use require their later milestones.
