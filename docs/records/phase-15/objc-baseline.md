# Phase 15.2F.A — Objective-C runtime and ABI baseline

> **Historical record.** See the [package guide](../../language/native-packages.md#objective-c-behind-a-c-interface)
> and [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for current support. The [raw evidence](objc-baseline.json) includes the
> selector locations, toolchains, call signatures, diagnostics, resource
> checks, artifact hashes and all timing samples.

## What this establishes

The [original badge](objc-adapter.md) still works through its public C
interface. The [reference fixture](../../../tests/fixtures/objc152fa/reference.m)
uses ordinary Objective-C message expressions compiled by Apple Clang.
The [portable control](../../../tests/fixtures/objc152fa/control.c) uses
fixed-width C values with the same workload. Both are independent of
future generated code. No new syntax, compiler path, dispatch library,
ownership rule or public ABI was introduced.

The [frozen matrix](../../../tests/fixtures/objc152fa/selectors.tsv) has
24 cases for 23 distinct selector spellings. Two cases read `value`, one
on a live instance and one on `nil`. The [expectations](../../../tests/fixtures/objc152fa/expectations.json)
fix the 11 ordinary operations, outcomes, layout, sample counts and budgets.
The later generator must cover all 11 with zero handwritten native code per
operation. Count generated adapters and reusable support code separately.

## Independent badge control

The [project test](../../../tests/harness/native_objc_project_tests.py)
created a real CLI consumer, checked read-only analysis and LSP without
the provider or author compiler, relocated the project and exercised
locked offline builds. Both debug and release agreed with the
[C client](../../../tests/fixtures/objc152f/client.c). Missing and
wrong-architecture providers produced the expected first diagnostic,
preserved the published executable, library and any debug map, left staging
empty and allowed the old program to run. Reinstating the provider repaired
each build.

Every client returned the sequence `7 0 8 8 8 8 7 7 1 0`. The copy
kept 7 after closing the source, cleanup returned 0, eight handles and
eight payloads were created and released, seven registrations detached,
one delivery completed and none remained active. Probes covered invalid
input, wrong-thread access and close, four construction faults, an exception
during copy, cancellation, stale tickets, repeat close and shutdown.
The [allocation probe](../../../tests/fixtures/objc152f/probe.c) checked
all 19 observed Meo allocation sites with continued failure from each site.
Each exit reported zero live tracked bytes and balanced native counts.

The separate `-O2` public builds exported exactly `badge_start`,
`badge_create`, `badge_copy`, `badge_status`, `badge_byte`, `badge_query`,
`badge_ticket`, `badge_notify`, `badge_cancel` and `badge_close`. The
instrumented clients also used `badge_count` and `badge_fail_next`.
Source sizes use physical lines including comments and blanks and UTF-8
bytes with LF endings. Count the shared implementation once.

| Source | Lines | Bytes |
| --- | --- | --- |
| `badge.c` | 176 | 4284 |
| `apple.m` | 83 | 2643 |
| `badge.h` | 47 | 1838 |
| `badge_internal.h` | 20 | 686 |
| `badge.meo` | 30 | 1329 |
| `control.c` | 45 | 1254 |

The shared C implementation plus the Apple implementation totals 259
lines and 6,927 bytes before headers. The C control replaces `apple.m`.
Windows used bundled Clang 23.1.5 and WSL used Ubuntu Clang 21.1.8.
The report identifies each Meo compiler by SHA-256.

| Public library | Bytes |
| --- | --- |
| Windows x64 | 35,840 |
| WSL x64 | 16,496 |
| Mac arm64 C | 51,104 |
| Mac arm64 Objective-C | 53,440 |

## Selector decisions

The [declarations](../../../tests/fixtures/objc152fa/reference.h) pin
nullability and parameter types. Each row in the matrix includes a reason
and a contract key. The evidence records its file and line. `+` means
a class message and `-` an instance message. Routes are decisions for
later work. No selector is enabled by this baseline.

| Case | Receiver and selector | Expected | Route | Contract | Location |
| --- | --- | --- | --- | --- | --- |
| create | `+MEOReference newWithValue:` | `1` | generated | owned | `reference.m:48` |
| constant | `+MEOReference defaultValue` | `21` | runtime | value | `reference.m:49` |
| get | `-MEOReference value` | `21` | runtime | value | `reference.m:50` |
| set | `-MEOReference setValue:` | `41` | runtime | value | `reference.m:51` |
| sum | `-MEOReference add:to:` | `42` | runtime | value | `reference.m:52` |
| flag | `-MEOReference matchesNumber:` | `1,0` | runtime | value | `reference.m:53` |
| scale | `-MEOReference scale:by:` | `3.25` | runtime | value | `reference.m:54` |
| byte | `-MEOReference firstByte:` | `255,-1` | generated | bytes | `reference.m:55` |
| maybe | `-MEOReference maybe:` | `1,1` | generated | borrow | `reference.m:56` |
| copy | `-MEOReference copy` | `41` | generated | owned | `reference.m:57` |
| release | `-MEOReference release` | `2,2` | generated | release | `reference.m:58` |
| nil | `-MEOReference value` | `0` | reject | nil | `reference.m:59` |
| missing | `-MEOReference missingValue` | `0` | reject | nil | `reference.m:60` |
| unavailable | `-MEOReference retired` | `unavailable` | reject | excluded | `reference.m:73` |
| variadic | `-MEOReference total:` | `variadic` | reject | excluded | `reference.h:25` |
| consumed | `-MEOReference take:` | `consumed` | reject | excluded | `reference.h:26` |
| throwing | `-MEOReference checkedValue:` | `-4` | generated | caught | `reference.m:61` |
| pair | `-MEOReference point` | `7,1.5` | generated | value | `reference.m:67` |
| large | `-MEOReference range` | `3,5,8` | generated | value | `reference.m:68` |
| delegate | `-MEOListener badgeChanged:` | `deferred-E` | generated | delegate | `deferred.m:6` |
| block | `-MEOReference observe:` | `deferred-F` | generated | block | `deferred.m:9` |
| foundation | `-NSString length` | `3` | generated | framework | `reference.m:69` |
| appkit | `-NSControl isEnabled` | `deferred-H` | generated | ui | `deferred.m:12` |
| metal | `-MTLDevice newBufferWithLength:options:` | `deferred-H` | manual | gpu | `deferred.m:13` |

Six scalar or void calls on the sealed fixture qualify for a typed
runtime trial. Twelve cases need generated adapters, one needs a manual
adapter and five require rejection. The delegate and Metal receivers
denote protocol-qualified instances. The four deferred rows check signatures
only. E, F and H identify their later milestones in the roadmap.

Require an exact class, selector, signature, availability,
live receiver, thread and reviewed nonthrowing implementation first.
A successful lookup alone cannot prove any lifetime or exception guarantee.
Send unresolved cases back for review. If recovery requires native exception
handling, use a reviewed generated adapter or keep the operation disabled.

## Ownership and final access

Apply the [native ownership rules](../../language/native-packages.md#ownership-and-failure-rules),
[resource contract](../../language/syntax.md#native-resource-ownership)
and [failure priority](../../language/ownership.md#release-and-failure-priority).
Every executed reference call ran synchronously on the entry thread.
The manual reference used a single lexical autorelease pool per run.
Each owned object was released before draining it. The original badge
uses ARC with exception cleanup and per-operation pools. No Meo address
or callback entered the reference fixture.

| Contract | Transfer, error and last use |
| --- | --- |
| `value` | Non-null instance borrowed until return, or fixed class receiver. No input consumed. Stage value fields until success. Keep valid zero and false separate from failure. Check signed conversions and preserve float widths. The setter returns void and a second read checks 41. |
| `bytes` | One readable unsigned byte borrowed through the call, or null. No retained pointer. The fixture returns 255 or −1. A binding must check the extent before access. |
| `owned` | A successful `newWithValue:` or `copy` yields one +1 result. Prepare a distinct `s_` native owner before acquisition. A null result leaves it closed. Roll back any partial object once, keep the borrowed source valid and read failure status before another operation. The copy survives mutation and destruction of the source. |
| `borrow` | `maybe:` returns nullable +0 self. Compare identity while the receiver lives. No implicit retain, escaped pointer, second owner or release. |
| `release` | Consume one live +1 on the owning thread. Invalidate the slot, release once without allocation or waiting and never dereference it again. No retry of a consumed resource. |
| `nil` | A native nil scalar read yielded zero. Reject a missing receiver before dispatch. Lookup of `missingValue` returned false and the missing message was never sent. |
| `excluded` | Reject the unavailable declaration, open argument list and consumed input before any transfer. The last case lacks a proved handoff on every exit. |
| `caught` | The native boundary caught the expected exception inside the pool and returned −4. No native exception or partially written result crosses into Meo. |
| `framework` | Borrow the live string for one synchronous length query. Copy the unsigned count by value with a checked conversion. No object escapes. |
| `delegate` and `block` | Signature checks only. Keep disabled pending documented receiver retention, delivery thread, registration failure, detach, cancellation, final callback acknowledgement and release of every capture or copy. No borrowed pointer may escape. |
| `ui` | Main-thread access only. A future test must keep the control alive through the query and retire it on that thread after final event delivery. |
| `gpu` | Review manually. A nullable +1 buffer needs a prepared owner, verified size and storage mode, documented thread and a last-use signal before release. No device work was submitted. |

The [Clang ARC rules](https://clang.llvm.org/docs/AutomaticReferenceCounting.html)
distinguish retained method families and consumed parameters. A consumed
argument sent to nil has no callee to take it. This case was inspected
without performing that transfer. The reference recorded two ordinary
objects and two more from retry and partial copy. It forced a nil factory
before allocation and a copy failure after acquisition. All four objects
were destroyed in each run. The reference creates no workers, registrations
or pending operations. Counters cover fixture resources, with no visibility
into every private Foundation or OS allocation.

## ABI observations on the Mac

The reference ran on macOS 27.2.1 (26B131) arm64, SDK 27.2, Apple
Clang 21.0.0 (clang-2100.4.1.1). The LLVM target was
`arm64-apple-macosx11.0.0`. The image linked `/usr/lib/libobjc.A.dylib`
with recorded current version 228.0.0. Both badge dylibs used
`@loader_path/libbadge.dylib`. The Objective-C provider depended on
Foundation, CoreFoundation, libobjc and libSystem. The Meo application
loaded the adapter without a direct Foundation import. The load commands
recorded a deployment minimum of 11.0. Older OS releases remain untested.

The [harness](../../../tests/harness/native_objc_baseline.py) compared
20 call sites from Apple Clang's unoptimized LLVM IR with independent
expectations. Four came from [compile-only trials](../../../tests/fixtures/objc152fa/deferred.m).
It also checked the 14 live method encodings from the fixture and its
superclass, retaining byte offsets in the report. Look up the two class
methods on the class side. All other messages here use instances. The
[Apple arm64 ABI](https://developer.apple.com/documentation/xcode/writing-arm64-code-for-apple-platforms)
and this exact target matter. Repeat the probes if Clang, the SDK,
deployment target or receiver changes.

- Clang emitted selector-specific message stubs. Their first pointer is
  the receiver. The stub supplies the selector for the second slot. A
  future direct runtime call must supply a real selector and match the
  exact prototype. Clang lowered `release` to `objc_release(ptr)`. The
  inherited method encoding was `Vv16@0:8`. Do not emit a generic
  two-argument send based on its source spelling alone.
- `int` is signed 32-bit. `NSInteger` and `long long` are signed 64-bit.
  `NSUInteger` is unsigned 64-bit. The sum used −1 and 43. `BOOL` stores
  one byte with zero-extended `i1` arguments and results in IR. `float`
  and `double` have widths 4 and 8 bytes. The fixture passed 1.625 and
  2.0 without varargs promotion and got 3.25. Pointer width is 8 bytes.
  The byte argument is `const unsigned char * _Nullable`. Its encoding
  includes `r*`. The IR pointer alone cannot prove bounds or nullability.
- [The mixed record](../../../tests/fixtures/objc152fa/types.h) has
  size 16, alignment 8 and offsets 0 and 8. Clang returned `[2 x i64]`
  for fields 7 and 1.5. The three signed 64-bit fields have size 24
  together, alignment 8 and offsets 0, 8 and 16. Clang used an aligned
  indirect `sret` destination before the receiver and selector slots.
  Field values were 3, 5 and 8. Keep both behind generated adapters.
- Foundation returned length 3 for `A` and one supplementary character.
  No UI or GPU call ran. Clang rejected the unavailable method and an
  integer passed to the byte pointer at the intended lines. The variadic
  and consumed declarations were reviewed as exclusions. They are legal
  Objective-C declarations. No unsafe dispatch was attempted.

## Cost baseline and future review thresholds

The [workload](../../../tests/fixtures/objc152fa/workload.h) times the first
getter on an initialized object in a fresh process. It excludes process
startup and factory time. It then times 4,096 calls on that same instance,
checking a total of 86,016. A zero duration means the first call
finished within one timer tick. The Mac uses `CLOCK_UPTIME_RAW` to
avoid the coarser initial monotonic clock. Compilation to an object and linking were timed
separately with wall time including tool launch. Peak means executable
working set on Windows, process `VmHWM` on WSL and child `ru_maxrss`
on macOS. Linux `wait4` initially included the launcher. The final results
use the executable's own `/proc/self/status` after the workload.

Each number is the median of three clean builds and fresh executions
per mode. Sanitized runs are separate. Times are host observations,
sensitive to scheduling and caches. Compare like-for-like on the same
machine. The C control deliberately models outcomes without an Apple
runtime. It cannot establish Objective-C ABI compatibility.

The [public badge client](../../../tests/fixtures/objc152fa/badge_client.c)
measures `badge_query` after setup and notification. This reads a
C field for both providers. Its compile and link times cover the client
against the prebuilt `-O2` library. Library sizes are listed above. The
standalone C and Objective-C rows cover the entire reference executable,
including its validation code. Compare each row with the same workload.

| Host and provider | Program | Mode | First ns | 4,096 calls ns | Compile ms | Link ms | Executable B | Peak B |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Windows x64 | Reference | -O0 | 100 | 10200 | 378.33 | 94.28 | 46592 | 4366336 |
| Windows x64 | Reference | -O2 | 100 | 5200 | 402.60 | 88.62 | 44032 | 4366336 |
| Windows x64 | Badge client | -O0 | 100 | 12400 | 377.38 | 97.56 | 44032 | 4386816 |
| Windows x64 | Badge client | -O2 | 100 | 11400 | 394.51 | 95.57 | 44032 | 4386816 |
| WSL x64 | Reference | -O0 | 101 | 9468 | 41.77 | 114.84 | 17144 | 2052096 |
| WSL x64 | Reference | -O2 | 160 | 5200 | 62.08 | 112.22 | 16472 | 2052096 |
| WSL x64 | Badge client | -O0 | 311 | 15529 | 38.01 | 111.42 | 16688 | 1941504 |
| WSL x64 | Badge client | -O2 | 311 | 15529 | 46.10 | 121.12 | 16584 | 1941504 |
| Mac arm64 C | Reference | -O0 | <1 tick | 3834 | 26.51 | 25.15 | 50760 | 1753088 |
| Mac arm64 C | Reference | -O2 | <1 tick | 3209 | 27.84 | 25.01 | 50200 | 1736704 |
| Mac arm64 C | Badge client | -O0 | 42 | 14291 | 21.75 | 25.28 | 50520 | 1835008 |
| Mac arm64 C | Badge client | -O2 | 42 | 12500 | 21.75 | 25.03 | 50440 | 1818624 |
| Mac arm64 Objective-C | Reference | -O0 | 83 | 10625 | 129.83 | 53.27 | 54728 | 5816320 |
| Mac arm64 Objective-C | Reference | -O2 | 125 | 9666 | 141.00 | 53.27 | 54632 | 5799936 |
| Mac arm64 Objective-C | Badge client | -O0 | 42 | 13125 | 20.40 | 25.02 | 50520 | 5799936 |
| Mac arm64 Objective-C | Badge client | -O2 | 42 | 12500 | 21.36 | 24.42 | 50440 | 5799936 |

Before enabling generated paths, rerun the matched controls and candidate
with the same counts and settings. Review a median generation time above
2,000 ms for this frozen input, an additional 100,000 ns on first call,
or growth above 65,536 executable bytes or 1,048,576 peak bytes. For
repeated calls investigate when both 2× and an extra 100 ns per call
are exceeded. For compilation and linking apply the same two-part rule
to each stage separately using 1.5× and an extra 50 ms. Repeat a flagged
comparison and retain all samples. Generation cost is prospective. Any
wrong output, skipped cleanup or outstanding tracked resource fails
regardless of timing.

## Reproduce

Use the [installation guide](../../guides/installation.md). Run the hosts
sequentially. Start with Windows x64, then WSL Linux x64 and finally
experimental macOS arm64. Supply the installed Meo executable and bundled
Clang. Both POSIX author probes use `/usr/bin/clang`. Run the bundled
toolchain check only on POSIX. Add `--sanitize` to the last two commands
there. The Mac author needs the Apple SDK and developer tools. The original
badge and the new reference run independently.

```text
python -B scripts/distribution.py --verify <install> --source-root .
python -B tests/harness/check_bundled_toolchain.py --compiler <meo>
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B tests/harness/native_objc_project_tests.py --compiler <meo> --report <out>/badge.json
python -B tests/harness/native_objc_baseline.py --compiler <meo> --report <out>/objc-abi.json
```

The quick tier, badge and reference checks passed on all three hosts.
Windows and WSL ran the portable controls. The Mac ran both providers
and both references. ASan and UBSan passed on both POSIX hosts. Linux
also ran LeakSanitizer. Windows used the explicit ledgers. The Mac used
explicit counts for leaks. No stress, live TCP, desktop interaction,
GPU execution or generated binding tests ran.
