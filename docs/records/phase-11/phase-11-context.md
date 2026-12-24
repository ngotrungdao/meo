# 11.4 — One context per compiler invocation

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**All nine steps complete.** The [11.1 closure reproducer](phase-11-baseline.md#closure-reproducer)
now emits identical C before and after rejection on Windows x64, Linux x64
under WSL and Apple Silicon macOS. Keep builds serialized. This milestone
establishes an invocation lifetime, without promising concurrent compilation
or a persistent editor session.

## Ownership and recovery

The [public API](../../../compiler/include/compiler.h) and V1 rules remain unchanged.
Follow [ownership](../../language/ownership.md), [native contracts](../../language/native-packages.md) and
[final acknowledgement](../../language/async-runtime.md#cancellation-and-shutdown-785).
Compiler memory belongs to the invocation. Generated programs retain their
own runtime ownership and cancellation rules.

| Step | Owner and lifetime |
| --- | --- |
| 11.4.1 | [compiler_generate_source_build](../../../compiler/src/core/compiler.c) passes a request to compiler_with_context. Each call owns a zero-initialized [CompilerContext](../../../compiler/src/core/context/compiler_context.h). The thread-local vo4_context pointer provides scoped access for existing passes. Save and restore its previous binding, including when a loader invokes the compiler. |
| 11.4.2 | CompilerResources owns the arena chain, scratch FILE and Windows path. The caller retains destination streams. On every return, unpublish the context, close scratch, remove the named Windows file and free each arena block. Cleanup failure makes the call fail. |
| 11.4.3 | Context stores path and line. The recovery buffer and mutable state live in the outer frame. Only run_protected executes setjmp. Thus longjmp never requires reading a changed nonvolatile local of the recovery frame. Diagnostics still use stderr and the original file/line format. |
| 11.4.4 | [Module resolution](../../../compiler/src/core/compiler_modules.c) borrows package identities, loader callbacks, readiness text and inputs from the current graph. Module lists, units, default bindings, readiness declarations, provider caches and feature mask are invocation-local. The immutable embedded snapshot remains shared. |
| 11.4.5 | Functions, classes, layouts, nested lists, maps, buckets, lexical bindings, receiver state and flow proofs belong to the context. The first unindexed link points at this call's function list. Scope resets within one function remain in place. |
| 11.4.6 | [Generic expansion](../../../compiler/src/frontend/generic_instances.c) keeps pending calls, type uses, bounds, counters, active expansion and sealing in the context. Queue cursors point into the new context. The [lambda counter](../../../compiler/src/frontend/parser_expressions.c) and iteration numbering also start fresh. |
| 11.4.7 | EmitCContext remains local to emission. The [source driver](../../../driver/common/source_build.c) and [package driver](../../../driver/common/package_compile.c) save, clear and restore the thread-local native unit descriptor around each build. Its paths remain driver-owned through publication. The static suspension unknown marker carries no per-build data. |

The [architecture guard](../../../scripts/check_architecture.py) now distinguishes
direct field uses through vo4_context from shared names. Its reviewed
[policy](../../../scripts/architecture.edges) records 308 direct field uses and
10 remaining binding or driver observations. The emitter call now belongs
to generate_source. The graph is identical across hosts with 244 C/header
inputs and 4,871 observations. All nine negative controls failed as intended.
The checker cannot follow arbitrary pointer aliases. Review context escape
and callback ownership explicitly when adding a pass.

## 11.4.8 and 11.4.9 — Evidence

The [context probe](../../../tests/fixtures/compiler_context_probe.c) compiles
the original closure, rejects a missing count argument and recompiles the
closure byte-for-byte. A separate sequence resolves identical app and helpers
names through distinct package identities. A and B return different values.
B then fails inside helpers, and A again emits the original bytes. A further
run rejects an inner compilation from A's loader and checks that the outer
context, package binding, live blocks and bytes survived unchanged.

The probe also rejects empty input, a first arena allocation failure,
an overflowing request and a native validator rejection after opening
scratch. It checks balanced frees and no current context after each top-level
return. The [runner](../../../tests/harness/phase11_context.py) checks the
temporary directory, compares C files and verifies diagnostics. Separate
source and package probes seed an outer link descriptor and check both
isolation and restoration on success and failure. The generic pattern
probe now runs under the same recovery and cleanup boundary.

| Fresh verification | Windows | WSL | macOS |
| --- | ---: | ---: | ---: |
| [11.2 observations](phase-11-rules.md#verification) matching, including 46 preserved rejections | 88 | 88 | 88 |
| Focused probes passing | 4 | 4 | 4 |
| Context probe peak / final tracked bytes | 98,352 / 0 | 98,352 / 0 | 98,352 / 0 |
| 11.1 compiler sequence peak / final tracked bytes | 327,680 / 0 | 327,680 / 0 | 327,680 / 0 |
| Compiler size change in bytes | +6,656 | +2,696 | +14,464 |
| Same-path C identical to 11.1 before and after rejection | Yes | Yes | Yes |

WSL passed all four focused probes under AddressSanitizer, UndefinedBehaviorSanitizer
and leak detection in a separate run. macOS leaks --atExit reported zero leaks
on the context probe. Windows also syntax-checked the updated standard package
and specialization probes. Their full sweeps were excluded. The synchronous
compiler API exposes no cancellation hook. The language suite exercises runtime
cancellation and callback drain. No stress tests, live TCP or 10.10 rerun.

The [paired record](phase-11-context.json) contains full compiler and library
hashes, toolchain versions, emitted C hashes, sizes, emitter memory peaks,
runtime allocation counts, compile/link and execution times. Reference denotes
the 11.1 candidate at 55811e5. The 11.4 source archive is retained at
`tiny/phase11/context1/source.tar`. The candidate uses working-tree line
endings. The initial Windows raw library comparison stopped on 22 differing
files. Each candidate installation matched all 71 pinned library files after
CRLF normalization. Preserve the raw digests separately. Revision remains 49.

| Host | Basic emit ms, reference → candidate | Text emit ms, reference → candidate |
| --- | ---: | ---: |
| Windows | 43.69 → 45.80 | 48.21 → 42.46 |
| WSL | 8.76 → 8.15 | 7.87 → 8.19 |
| macOS | 6.13 → 7.12 | 7.49 → 7.89 |

These are single paired observations. Embedded source locations affect C
sizes in different directories. The separate same-path check used the original
phase9_resolution_compiler.vo4 and compared first.c and second.c to the
retained 11.1 first.c. Both example executables retained their host-specific
sizes and runtime counters. No separate parsing, analysis or lowering timer
exists in this compiler. No throughput or full distribution-size claim follows.

## Reproduction and rollback

Use the [11.1 prerequisites and retained B](phase-11-baseline.md#reproduction).
Use a fresh D for each run. The saved D was tiny/phase11/context1 on Windows
and ~/vo4-baselines/11.4-context1 on POSIX. Run from a complete checkout.
On POSIX create D/install first and use the host's 11.1 candidate R, either
B/linux/vo4c or B/install/vo4c.

```sh
mkdir -p "$D/install"
python3 -B scripts/build.py --clang /usr/bin/clang --output "$D/install/vo4c"
python3 -B tests/harness/check_architecture.py
python3 -B tests/harness/phase11_context.py --save "$D/probe"
python3 -B tests/harness/phase11_rules.py --base "$B" --record docs/design/phase-11-baseline.json --candidate "$D/install/vo4c" --save "$D/rules"
python3 -B tests/harness/phase11_baseline.py --source . --compiler "$D/install/vo4c" --reference "$R" --save "$D/compare"
```

On WSL add a separate `python3 -B tests/harness/phase11_context.py --sanitize --save "$D/sanitized"`.
On macOS run `/usr/bin/leaks --atExit -- ./compiler_context_probe.exe`
from the probe directory. On Windows use the retained LLVM bundle.

```powershell
python -B scripts/build.py --llvm-root tiny/phase10/10.9-final/windows --output-dir "$D/windows"
python -B tests/harness/check_architecture.py
python -B tests/harness/phase11_context.py --llvm-root "$D/windows" --save "$D/probe"
python -B tests/harness/phase11_rules.py --base "$B" --record docs/design/phase-11-baseline.json --candidate "$D/windows/vo4c.exe" --save "$D/rules"
python -B tests/harness/phase11_baseline.py --source . --compiler "$D/windows/vo4c.exe" --reference "$B/windows/vo4c.exe" --save "$D/compare"
```

The final Windows outputs use probe3 and rules2. Earlier scratch runs preserve
the initial library mismatch and the test correction for a non-null closure
result. For same-path parity run D/compare/sequence.exe in a fresh directory
with the absolute B/src/tests/fixtures/phase9_resolution_compiler.vo4 and
B/{win1,linux1,mac1}/bad.vo4 paths. Compare both generated C files with the
reference in that host's 11.1 report directory.

No existing installation was replaced. For rollback choose the complete
11.1 candidate directory and verify both hashes against the reference
fields here. Restore the matching sibling library and toolchain together.
Keep failed outputs and the newer context probes for diagnosis. Proceed
to 11.5 with source identities scoped to this same lifetime.
