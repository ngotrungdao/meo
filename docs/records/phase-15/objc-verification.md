# Phase 15.2F.I — Objective-C verification and release evidence

> **Historical record.** See the [author guide](../../language/native-packages.md#generate-reviewed-objective-c-bindings)
> for the current workflow. The [machine-readable evidence](objc-verification.json)
> includes compiler and package hashes, build profiles, resource counters
> and the raw samples behind the tables.

## Verified scope

All eleven [frozen operations](../../../tests/fixtures/objc152fa/expectations.json)
have generated bindings. The Mac harness extracts the class implementation
from the original [native oracle](../../../tests/fixtures/objc152fa/reference.m)
up to the C control boundary. The author supplies a
[reviewed declaration subset](../../../tests/fixtures/objc152fi/public.h).
It narrows `copy` to the actual receiver class, explicitly identifies
the borrowed result and retains the nullable byte contract. There are
zero handwritten per-selector Apple wrappers for this set. The vendor
code, review, public Meo module, private framework adapter, native
controls and test clients are separate work.

## Coverage and failure recovery

Every row uses the [real project harness](../../../tests/harness/native_objc_final_tests.py)
or one of its prerequisite suites. Every project must recover from an
incompatible provider, retain the last runnable image and rebuild after
repair. The table includes the more specific negative cases. Several
exercise the common dispatcher or owner contract in a separate fixture.

| Selector or contract | Expected observation | Rejection, retry and cleanup |
| --- | --- | --- |
| `+newWithValue:` | Own a new receiver holding 21 | Inject owner preparation failure. Require empty output and retry. Release once |
| `+defaultValue` | 21 | Missing class or selector rejected by the [dispatcher](objc-dispatch.md). Rebind a reviewed class. No owner |
| `-value` and `-setValue:` | Read 21, write 41, later mutate to 99 | Reject invalid receiver in the dispatcher. Read the independent copy after closing the original |
| `-add:to:` | -1 and 43 give 42 | Wrong encoding rejected before send. Use reviewed argument widths. No new owner |
| `-matchesNumber:` | True for 41, false for -1 | Wrong shape rejected. Verify both values on retry |
| `-scale:by:` | 1.625f times 2.0 gives 3.25 | Fixed float and double shapes, no contraction. Recheck both optimization levels |
| `-firstByte:` | 255 or -1 for absent input | Reject missing owner. Retry with a synchronous one-byte borrow. No pointer escapes |
| `-maybe:` | Receiver or nil | Reject missing owner. Compare before pool drainage. No returned borrow escapes |
| `-copy` | Distinct object holds 41 after mutation and release | Inject preparation failure. Reread the source, retry, release copy. [Owner suite](objc-ownership.md) also rejects aliases |
| `-release` | Two boxes retired and two objects destroyed | Failed acquisition leaves nothing to release. The owner suite verifies transfer and unwind |
| Inherited and optional selectors | [Delegate controls](objc-delegates.md) agree | Reject missing protocol methods and failed attach. Revoke and replace without stale delivery |
| Immediate, one-shot and repeated blocks | [Queue and block cases](objc-blocks.md) | Inject copy failure, abort registration, close early and [cancel during native use](objc-affinity.md) |
| Foundation, AppKit, Metal | [Independent native cases](objc-frameworks.md) | Missing framework, missing selector, partial GPU setup, held command, missing library and repair |

The remaining [baseline rows](../../../tests/fixtures/objc152fa/selectors.tsv)
set boundaries for the review.

| Additional cases | Route, rejection and cleanup |
| --- | --- |
| `value` on nil and `missingValue` | Native nil control returns zero. Checked dispatch rejects an invalid receiver or missing method. The live getter remains usable |
| `retired`, `total:` and `take:` | Unavailable, variadic or unreviewed consumed declarations stay excluded. No registration or ownership transfer. Retry only with a separate reviewed declaration |
| `checkedValue:` | Native exception caught with status -4. The dispatch client continues, then releases the receiver |
| `point` and `range` | Verify the native layouts and results. Exclude general aggregate dispatch. A package needs a typed adapter for either result |
| `badgeChanged:` and `observe:` | The declaration-only examples supply no registration lifecycle. Test their roles through the reviewed delegate and Feed fixtures. Exclude the original signatures without matching detach and acknowledgement contracts |
| `length`, `isEnabled` and `newBufferWithLength:options:` | Generated entry to a private multi-step provider. Check string length, offscreen enabled state and the actual buffer before use. See the framework record for negatives and last use |

## Measurement protocol

Each toolchain was extracted into a separate install. Consumer builds
use that install. The original native program, the handwritten Badge
client and the generated client use the same host C driver, target,
`-ffp-contract=off` and client optimization level. The original program
contains its provider. Badge and the generated client link separate
libraries. The measured executable size excludes those libraries.
Client compile and link are timed separately from generation and
provider construction. No release instrumentation runs in the samples.

Each mode has three fresh processes per client. A cold sample times the
first getter after construction. It includes checked lookup where
applicable. A repeated sample reads 21 exactly 4,096 times for a total
of 86,016. Separate reference and candidate measurements cover scale,
two byte inputs, two identity results and one independent copy.
The handwritten Badge client only supplies the getter comparison.
Times near the platform timer resolution can round to zero. Peak is
Windows peak working set, Linux process `VmHWM` or Mac `ru_maxrss` in
bytes. The JSON retains individual samples for both modes.

The [frozen review thresholds](../../../tests/fixtures/objc152fa/expectations.json)
are 2 seconds for generation, 100 microseconds of extra cold latency,
over 2x **and** over 100 ns extra per repeated call, over 1.5x **and**
over 50 ms extra for either compile or link, 64 KiB of additional
executable size and 1 MiB of additional peak memory. A timing flag
requires a matched repeat. Outstanding ownership is a hard failure.

## Host and ledger results

The five counts at right are managed allocation sites exercised by earlier
suites on each extracted install. The Mac additionally ran the Objective-C
Badge provider. The ownership suite exercised 27 native failure points per
host. Full tool versions, SDK build and compiler hashes appear in the report.

| Host | Clang | Apple SDK | C Badge | Dispatch | Scalars | Owners | Delegates |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Windows | 23.1.5 | n/a | 19 | 10 | 7 | 17 | 8 |
| WSL | 21.1.8 | n/a | 19 | 10 | 7 | 17 | 8 |
| Mac | 21.0.0 | 27.2 | 19 | 10 | 7 | 17 | 8 |

The first and last pairs below are injected managed sites and peak
tracked bytes. The middle columns count resources in the native block
test. Each capture, block copy, registration and provider had a matching
release or stop. Each successful registration had one acknowledgement.
The worker joined and the exit checks found zero live callback contexts
and I/O reservations. The ordinary native audit opened and retired two
owners and destroyed both objects. The framework run measured normal
allocation attempts separately, 42 on Windows and WSL and 43 on the
Mac. Every checked Meo ledger ended at zero.

| Host | Block sites | Peak B | Captures | Bridge copies | Provider copies | Starts | Providers | Ordinary sites | Peak B |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Windows | 62 | 1504 | 9 | 8 | 10 | 6 | 8 | 2 | 288 |
| WSL | 62 | 1504 | 9 | 8 | 10 | 6 | 8 | 2 | 288 |
| Mac | 62 | 1360 | 9 | 8 | 10 | 6 | 8 | 2 | 288 |

## Client medians

Cold, repeated per call, combined conversions and single copy are in
nanoseconds. Peak and executable size are bytes. Compile and link are
milliseconds. Candidate means the generated ordinary package. On the
Mac the reference uses direct Apple messages. Other hosts use C.

| Host | Mode | Client | Cold | Per call | Convert | Copy | Peak | Exe | Compile | Link |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Windows | -O0 | reference | 100 | 2.47 | 100 | 200 | 4366336 | 46592 | 377.99 | 93.61 |
| Windows | -O0 | badge | 0 | 3.00 | n/a | n/a | 4399104 | 44032 | 388.69 | 96.42 |
| Windows | -O0 | candidate | 100 | 3.30 | 100 | 300 | 4386816 | 47104 | 387.5 | 97.43 |
| Windows | -O2 | reference | 0 | 1.29 | 100 | 200 | 4366336 | 44032 | 399.37 | 94.89 |
| Windows | -O2 | badge | 100 | 2.78 | n/a | n/a | 4382720 | 44032 | 389.09 | 91.13 |
| Windows | -O2 | candidate | 100 | 1.78 | 100 | 300 | 4378624 | 47616 | 404.21 | 90.16 |
| WSL | -O0 | reference | 90 | 2.31 | 100 | 80 | 2060288 | 17144 | 40.17 | 116.42 |
| WSL | -O0 | badge | 360 | 3.79 | n/a | n/a | 1949696 | 16688 | 33.15 | 116.58 |
| WSL | -O0 | candidate | 360 | 3.09 | 841 | 360 | 1957888 | 17112 | 35.91 | 118.69 |
| WSL | -O2 | reference | 120 | 1.27 | 30 | 60 | 2064384 | 16472 | 61.08 | 112.55 |
| WSL | -O2 | badge | 321 | 3.79 | n/a | n/a | 1949696 | 16584 | 46.1 | 115.67 |
| WSL | -O2 | candidate | 361 | 1.78 | 812 | 361 | 1953792 | 16984 | 61.26 | 118.56 |
| Mac | -O0 | reference | 84 | 2.57 | 458 | 333 | 5816320 | 54728 | 130.4 | 53.14 |
| Mac | -O0 | badge | 42 | 3.20 | n/a | n/a | 5799936 | 50520 | 22.23 | 24.83 |
| Mac | -O0 | candidate | 584 | 70.55 | 1000 | 583 | 5783552 | 51176 | 25.16 | 25.81 |
| Mac | -O2 | reference | 84 | 2.33 | 375 | 375 | 5799936 | 54632 | 141.17 | 53.06 |
| Mac | -O2 | badge | 42 | 3.10 | n/a | n/a | 5799936 | 50440 | 21.78 | 23.79 |
| Mac | -O2 | candidate | 708 | 71.53 | 1000 | 459 | 5783552 | 51720 | 26.53 | 25.79 |

No median crossed a review threshold. The Mac result warrants attention
for hot loops. The optimized generated getter took 71.53 ns versus
2.33 ns for the direct reference and 3.10 ns for Badge. The additional
69.20 ns versus the reference is below the 100 ns absolute trigger,
although the ratio is about 31x. The [generated path](../../../scripts/objc/bindings.py)
calls [md_bind and md_send](../../../scripts/objc/dispatch.m) for each
getter. Those repeat class, selector, encoding, thread and receiver
checks with scoped pools and exception handling. These measurements
cover the whole path and cannot attribute individual costs. No validation
was removed or optimization applied. The portable controls do not
measure Apple message dispatch.

## Author pipeline and size

Times are milliseconds. Each column is its own median, so the columns
need not sum to the median total. The generation column excludes the
four timed child operations.

| Host | Generation | Provider build | Link check | Project create | Project build | Total |
| --- | --- | --- | --- | --- | --- | --- |
| Windows | 231.95 | 495.52 | 151.98 | 17.6 | 1690.54 | 2600.59 |
| WSL | 138.81 | 114.48 | 64.34 | 1.76 | 365.19 | 684.64 |
| Mac | 230.42 | 270.26 | 48.44 | 6.33 | 148.11 | 705.76 |

Sizes are bytes. Native source is the generated author translation
unit. Generated interface combines the generated C header and Meo
declarations. The consumer package includes the provider, manifest,
two headers and two Meo files.

| Host | Suite | Exports | Native source | Generated interface | Provider | Package |
| --- | --- | --- | --- | --- | --- | --- |
| Windows | blocks | 5 | 5663 | 1178 | 35840 | 38222 |
| Windows | frameworks | 6 | 6651 | 1357 | 35328 | 37612 |
| Windows | ordinary | 11 | 8748 | 2729 | 35328 | 40169 |
| WSL | blocks | 5 | 5663 | 1178 | 8624 | 11008 |
| WSL | frameworks | 6 | 6651 | 1357 | 8352 | 10638 |
| WSL | ordinary | 11 | 8748 | 2729 | 8120 | 12963 |
| Mac | blocks | 5 | 5663 | 1178 | 54016 | 56403 |
| Mac | frameworks | 6 | 6651 | 1357 | 57792 | 60081 |
| Mac | ordinary | 11 | 8748 | 2729 | 54160 | 59006 |

The reusable support files under [scripts/objc](../../../scripts/objc)
account for 14,801 native source bytes and
66,609 bytes of Python author tooling across all examples.
The handwritten block provider and its shared test backend total
3,552 bytes. The handwritten desktop provider is
6,167 bytes, the independent framework reference is
2,670 bytes and their shared byte vector helper is
417 bytes. The ordinary Apple vendor class occupies
1,401 bytes before the reference callers. Its generated adapter requires
zero handwritten Apple shims per selector. The three handwritten Meo
wrappers total 3,764 bytes. The portable C controls for these suites total
3,752 bytes excluding shared helpers. Source counts include conditional
audit code where present. Release libraries exclude test hooks.

## Release and resource checks

The release inventory must contain exactly the package manifest, two
headers, two Meo sources and one provider. Inspect PE exports and
imports, ELF dynamic symbols and dependencies, or Mach-O symbols and
load commands. Only the generated public C entry points may be exported.
On the Mac the provider install name is relative to `@loader_path`,
the deployment floor is 11.0 and dependencies are system libraries
and frameworks. Check the package for private author paths, sanitizer
symbols and test hooks. The executable imports the package library.
Review the dependency lists and per-file hashes in the JSON.

The [publication tests](../../../tests/harness/native_objc_binding_tests.py)
fail generation during validation and writing, interrupt publication
and cancel an author subprocess. One interrupted child must be reaped
and its input pipe closed. There must be zero abandoned stages, zero
changed files in the active image and zero leftover consumer scratch
files. Failed consumer builds preserve the previous executable, provider
copy and debug files. Successful builds must still run after relocation
with no host tools on PATH. Compiler and test subprocesses are waited
for. The checks count fixture resources and publication artifacts.
They do not enumerate every private OS handle, system framework cache,
Metal driver allocation or transient object created inside Apple code.

## Reproduce

Use the [installation guide](../../guides/installation.md) to build and
package the current host. Extract to a fresh directory. Run one host at
a time from the checkout, using the absolute paths of the extracted
compiler and bundled Clang. Create a separate report directory for each
host. For the eight Objective-C scripts add `--sanitize` on WSL and
macOS. The Mac requires Apple development tools and hardware Metal.
Only the author tests need the host Objective-C toolchain.

```text
python -B scripts/distribution.py --verify <install> --source-root .
python -B tests/harness/check_architecture.py
python -B tests/harness/run_quick.py --compiler <meo> --cc <clang>
python -B tests/harness/native_objc_project_tests.py --compiler <meo> --report badge.json
python -B tests/harness/native_objc_dispatch_tests.py --compiler <meo> --report dispatch.json
python -B tests/harness/native_objc_binding_tests.py --compiler <meo> --report bindings.json
python -B tests/harness/native_objc_ownership_tests.py --compiler <meo> --report owners.json
python -B tests/harness/native_objc_delegate_tests.py --compiler <meo> --report delegates.json
python -B tests/harness/native_objc_final_tests.py --compiler <meo> --suite blocks --report blocks.json
python -B tests/harness/native_objc_final_tests.py --compiler <meo> --suite frameworks --report frameworks.json
python -B tests/harness/native_objc_final_tests.py --compiler <meo> --suite ordinary --report ordinary.json
python -B scripts/check_docs.py
```

## Rollback

Keep the previous reviewed image and its `current.json` together. If
generation fails, leave the current image in place. Fix the first
diagnostic, inspect again, review any changed contracts and regenerate
into the author output directory. For a rollback after publication,
restore the saved pointer atomically to the intact previous image.
Redeploy the entire matching consumer package, including headers,
bindings and library. Restore its matching project lock and rebuild
offline. Verify the old output and a clean retry before retiring images.
Do not replace one generated file in isolation.

## Verification outcomes

**Passed.** The quick tier, architecture audit, distribution checks,
original adapter, typed dispatch, scalar generation, owners, delegates,
blocks, framework cases and ordinary selector comparison passed on
the applicable hosts. The installed compilers built offline consumers
in debug and release. The Mac also passed real Foundation, AppKit and
Metal scenarios. Tests ran sequentially by host.

**Failures resolved.** The new owner probe used the wrong counter
name. The timing harness needed the provider include directory before
the reference directory and an explicit environment argument. The
Linux probe needed POSIX declarations before system headers. All
affected checks passed on rerun. There are no outstanding test failures.

## Limits

macOS arm64 remains experimental. Windows and Linux run explicit
portable controls. Apple Objective-C, Foundation, AppKit and Metal are
unsupported by those controls. Windows used counters and the managed
allocation ledger. The POSIX native test clients ran ASan and UBSan,
with LSan on Linux. LeakSanitizer was disabled on the Mac. The hardware
audit uses the Mac build. The portable framework controls check the
Meo ledger and CPU results. Interactive windows, stress workloads,
live TCP and Swift were not run. None are required by these checks.
