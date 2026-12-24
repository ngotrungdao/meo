# Section 3 — C interoperability and independent native packages

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Section 3 complete.** See also [section 4 shared text utilities](../../language/core-packages.md#shared-utf-8-conversions). See the [3.4–3.7 checks](../../language/native-results.md) and
[3.8 implementation](../../language/native-packages.md#streaming-decoder-extraction-in-38).
These numbers belong to the [urgent refactor](../../../urgent_refactor.md).

## Design rules

Follow [ownership and lifetime](../../language/ownership.md), [C interoperability](../../language/io-and-native.md) and the [native package boundary](../../language/native-packages.md). Keep one owner per allocation. Strong roots remain local to functions or in approved class statics. Embedded state follows its owner. End borrows before their storage expires and unwind acquired resources deterministically. Unsafe C must honor the documented bounds and lifetime contract.

Use the same facilities for ordinary and standard packages. Prefer a wrapper using existing C forms, then a general language or runtime capability when a test demonstrates the need. This plan approves no new syntax or ABI version. Preserve exported C and C++ clients independently of changes to how Vo4 imports C.

## 3.1 Audit the C interoperability contract

Completed by the [3.1 contract audit](c-interop-audit.md). The recorded scope follows.

Trace each required operation from Vo4 source through parsing, semantic checks, C emission, runtime cleanup and package linking. Separate C imports, exported library ABI v2, and private runtime helpers. Record the owner, byte extent, mutability, expiry, failure behavior and test for each crossing.

Start with these concrete cases.

| Case | Existing evidence | Question to settle |
| --- | --- | --- |
| Buffer forwarding | [Parameter parser](../../../compiler/src/frontend/parser_declarations.c) admits C exports and selected filesystem adapters | Can an ordinary function pass a scoped view onward without creating an owner? |
| String conversion | [C declarations](../../../compiler/src/frontend/parser_external.c) and [buffer methods](../../../compiler/src/sema/sema_expressions.c) | How can a package return counted bytes including NUL as a checked string? |
| State and errors | [Current native boundary](../../language/native-packages.md#section-3--native-interoperability) | Which state and conversions require runtime support? Which policies belong in package code? |
| Async delivery | [Worker results](../../language/native-packages.md#scoped-worker-results) | How are extra errors, variable output and final access communicated? |
| Process and networking | [Extraction gaps](../../language/native-packages.md#gaps-before-extraction) | Which startup, readiness and shutdown services need general runtime hooks? |

**Exit evidence** — A capability matrix with a compiling example or reproducible rejection for each row, a compatibility decision and a test owner. Classify existing support, language restrictions and actual ABI gaps separately. Freeze the old client fixtures before implementation.

## 3.2 Generalize scoped buffer parameters

Implemented in [scoped buffer parameters](../../language/syntax.md#scoped-buffer-parameters).
[Regression coverage](../../../tests/fixtures/scoped_buffer_tests.py) includes a locked ordinary package using its own C source.

Use one parameter rule for ordinary functions and methods. Distinguish read access from mutation and preserve the caller as sole owner. Prohibit escape through storage, return, capture or asynchronous retention. Prevent resize, replacement and overlapping writes while an address is live, including through aliases and reentrant callbacks. Preserve the existing C export copy rules.

**Exit evidence** — A renamed package forwards a buffer to C, including empty and sliced ranges. Invalid bounds, aliasing, escape and unsafe suspension are rejected or checked before access. Repeat with a throwing callee and verify the caller still owns the buffer.

## 3.3 Bridge counted bytes and managed strings

Implemented [counted UTF-8 conversion](../../language/syntax.md#counted-utf-8-conversion)
with `readUtf8` and the existing `writeUtf8`. Console now uses one counted
read per complete line. Streaming policy moved into the package in 3.8.

Provide a checked path from an initialized byte range to an independently owned managed string. Keep validation and allocation in the runtime. Evaluate existing `writeUtf8` for the reverse path. Keep NUL-terminated pointer copies separate. The package controls streaming policy and maintains at most the incomplete suffix. Never expose a private string layout.

**Exit evidence** — Round-trip embedded NUL, empty input, split scalars and multibyte text. Verify malformed and truncated sequences, error offsets, overflowing ranges and allocation failure. Discard partial output and preserve retryable decoder state.

## 3.4 Standardize native results and error translation

Try existing scalar statuses, C value structs and explicit outputs first. Specify initialized lengths, success, EOF, partial progress, primary failure and secondary close failure. Validate all counts before publishing results. Translate to typed exceptions in Vo4 after cleanup is secured. Preserve the existing intrinsic error identity for implicit callers.

**Exit evidence** — An ordinary wrapper reports both operation and close failures, rejects invalid native counts, releases temporary storage once and leaves a failed replacement unchanged. Document any unavoidable external ABI change before implementation.

## 3.5 Verify persistent state and resource ownership

Prefer inline value state for small codecs. Use existing resource acquisition and release contracts for actual native handles. Register ownership before a later allocation can fail. Define the transfer commit point, invalidation of views, idempotent logical close and exactly-once physical release.

**Exit evidence** — Exercise partial construction, failed replacement, transfer, repeated close, throwing cleanup and scope exit. Check balanced acquisition and release counters. A decoder must never retain the input address. The approved 3.8 design uses ordinary class ownership, including embedded fields and weak observers.

## 3.6 Define asynchronous completion and final access

Compare the existing worker and readiness interfaces against the [async runtime design](../../language/async-runtime.md). Specify bounded staging, compound outcomes, deadlines, cancellation, callback stop acknowledgement and shutdown. A timeout ends delivery rights. Only confirmed final access permits reclaiming pending storage. Keep synchronous calls free of async machinery.

**Exit evidence** — Demonstrate success, failure, timeout, cancellation and late completion with a test adapter. Verify no stale copyback, double delivery or outstanding storage after acknowledgement. Record any backend work required by sections 6–8 before migrating those APIs.

## 3.7 Verify ABI compatibility and cleanup

Run the [frozen ABI v2 clients](../../language/io-and-native.md#abi-v2-compatibility-baseline) and ordinary import tests. Keep experimental forms separate. Exercise allocation failure at every reachable acquisition, conversion and publication point. Test normal exit, exceptions, cancellation, shutdown and supported fatal unwinding.

**Exit evidence** — Record commands, platform results, allocation and handle baselines, sanitizer coverage and limitations on Windows, Linux WSL and macOS. Any unexplained imbalance or old-client regression blocks extraction.

## 3.8 Physically extract std.native

Completed with the [package decoder](../../../stdlib/native/src/native/native.vo4)
and [C adapter](../../../stdlib/native/native/stream.h). The
[ownership and runtime boundary](../../language/native-packages.md#streaming-decoder-extraction-in-38)
records the approved change from strong-local-only storage to ordinary
class ownership. No new syntax or private runtime layout is required.

The [streaming suite](../../../tests/fixtures/utf8_streaming_tests.py)
checks qualified and legacy imports, generic calls, invalid ranges, split
scalars, retry, bounded memory, embedded ownership, weak expiry and
private state. Generated C contains one adapter across both import names
and none for implicit conversion alone. The console suite covers the
transitive import and input diagnostics.

## 3.9 Prove independent replacement

The [replacement test](../../../tests/fixtures/package_independence_tests.py)
runs in a temporary distribution. It copies `std.native` to `mynative`
and changes the copy's C symbol prefix and header guard once before the
baseline. The two adapters then coexist in a single translation unit.
Ordinary C symbols and guards are shared across that unit.

Every run splits the UTF-8 bytes of `¢` across two reads. It checks the
exception from an incomplete finish, overwrites the first input byte, then
resumes decoding. The replacement changes the joined scalar to `£`.
The test reports 84 for `¢` and 85 for `£`. It checks the compiler, locks,
manifests and Vo4 sources against their original SHA-256 digests at every
stage. Only consumers are rebuilt.

| Temporary C header changed | Standalone standard and legacy | Locked app, ordinary / standard | C client via ordinary library |
| --- | --- | --- | --- |
| Neither | 84 | 84 / 84 | 84 |
| Ordinary only | 84 | 85 / 84 | 85 |
| Standard only | 85 | 84 / 85 | 84 |
| Both restored | 84 | 84 / 84 | 84 |

The decoder has no special compiler operation or ownership rule. The
checked core conversions still construct `NativeStringError` and validate
its two public fields. A renamed package's declared exception is distinct.
The [extraction boundary](../../language/native-packages.md#streaming-decoder-extraction-in-38)
also describes the legacy source-only fallback.

See the [verification log](../../history/urgent-refactor-limitations.md#39-independent-replacement)
for platform results, fault injection and reproduction commands.
