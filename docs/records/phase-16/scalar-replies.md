# Phase 16.6A — Typed synchronous replies

> **Historical record.** See the [language rules](../../language/syntax.md#synchronous-scalar-replies),
> [native ABI](../../language/io-and-native.md#synchronous-callback-feasibility)
> and [author guide](../../guides/native-review.md#generate-a-synchronous-scalar-reply)
> for the current contracts.

## Approved scope

The [16.6 implementation](synchronous-replies.md) accepted only
`int64(int64)`. This extension allows any ordered pair drawn from
eight fixed-width integers, two floats, `bool` and `char4`. The
provider takes the input seed by value and returns the output type.
It receives a typed C callback and an integer ticket. The status
of the callback is independent of the answer.

The [handwritten project](../../../tests/fixtures/scalar166a/main.meo)
uses `accept` in Meo and `scalar_accept` in C because Windows already
declares the socket function `accept`. A Boolean false is an ordinary
answer. The provider also checks signed zero, infinity and NaN.

- **Compiler.** The marker is contextual in an external parameter slot.
  The parser normalizes both integer spellings. The semantic pass checks
  the exact seed, positional handler and result types, then walks each
  resolved helper graph once. Calls through local callable values, waits,
  recursion and execution during cleanup stay forbidden.
- **C ABI.** The compiler emits a bridge once for each reachable pair.
  The [runtime](../../../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc)
  stores a typed function pointer on the invoking stack. The common guard
  verifies the ticket and dispatch function before accessing the typed
  record. The provider receives no address into that record. No closure,
  registration, queue or allocation is required for this bridge.
- **Lifetime.** The provider owns its writable output slot through each
  callback. The bridge stages the answer until the last cancellation
  checkpoint passes. A failed callback leaves the slot alone. Native
  cleanup precedes ticket expiry and forwarding of any pending failure.
  The [provider fixture](../../../tests/fixtures/scalar166a/provider.c)
  deliberately replays a callback with an expired ticket and a different
  signature. The two signatures use identical C types for `uint32` and
  `char4`. Both invalid entries return stop.
- **Generation.** Explicit `input` and `output` review fields select the
  meaning of each scalar. Both must be present or both absent. Omitting
  them retains the integer contract. The matrix generates 144 direct
  declarations with no generated C wrapper, manual override or exclusion.

## Reproduction

Use a fresh output directory and the same installed compiler for each
host's quick tier and the following checks.

```text
python -B tests/harness/native_analysis_probe.py --save <scratch>/analysis
python -B tests/harness/native_scalar_reply_tests.py --compiler <meo> --report <scratch>/scalar.json
python -B tests/harness/native_sync_tests.py --compiler <meo> --sqlite <sqlite-amalgamation-3550000.zip> --report <scratch>/sync.json
```

Pass `--llvm-root <install>` to the analysis probe on Windows. Pass
`--sanitize` to all three commands on Linux and macOS. Instrumentation
applies to the probes. The CLI projects exercise the installed compiler's
normal release and debug configurations.

The [matrix](../../../tests/harness/native_scalar_reply_tests.py) builds a
separate C provider, publishes a reviewed package and runs it in a fresh
`meo create cli` consumer. Each handler checks the input, C checks the
status and output, and the caller checks the returned value. Samples
include signed minima, unsigned maxima and U+10FFFF. The handwritten
project also runs in a child task. Rejected builds preserve the previous
executable. Rejected reviews preserve the published image and consumer.

## Verification

The [allocation probe](../../../tests/fixtures/scalar166a/account.c)
checks one release per acquisition, an expired active ticket, matching
allocation and free counts and zero live storage. It injects a surrogate
and a value above U+10FFFF separately as callback input and provider
output. Input faults must stop the provider and suppress retry. Output
faults occur after the provider returns. All four cases preserve the
Unicode diagnostic and complete cleanup.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed in
that order. Each host passed distribution verification, the quick tier,
compiler analysis, mixed scalar replies and the original SQLite reply
suite. The [machine-readable results](scalar-replies.json) include
allocation counts, stop and cancellation paths and SQLite accounting.

| Host | Pairs in each of release and debug | Compiler peak | Mixed peak | SQLite peak without tasks | SQLite peak with tasks | Final live bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 144 | 63,432 | 184 | 257 | 752 | 0 |
| WSL Linux x64 | 144 | 63,432 | 184 | 257 | 1,760 | 0 |
| macOS arm64 | 144 | 63,432 | 184 | 257 | 984 | 0 |

Peaks are tracked bytes for separate probes. Compiler analysis checked
context reuse and three injected failures in reply analysis. The mixed
program acquired and released seven provider resources. Tests denied
each allocation once and persistently at 11 positions in that program,
14 in the task-free SQLite probe and 18 in the task probe. Tracked live
bytes and SQLite's own live memory counter returned to zero, including
after cancellation, arithmetic failure and exception storage failure.

The 21 invalid Meo cases checked the first diagnostic and source line
across `check`, `build` and the language server. Two incompatible C
headers failed compilation. Failed builds preserved the executable.
Rejected generator reviews preserved the package and consumer.

Windows used allocation accounting. Linux and macOS also ran the
instrumented probes with ASan and UBSan. Linux enabled leak detection.
Its ASan runtime warned about partial support for `makecontext` and
`swapcontext` in task tests. macOS ran with leak detection disabled.
Independent allocation and resource checks ran on all three hosts.
No stress or live TCP tests ran.
