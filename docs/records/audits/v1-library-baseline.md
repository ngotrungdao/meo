# V1 library migration and compatibility baseline

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

For current installations see [Phase 9 verification](../phase-9/phase-9-verification.md). The revision 30 results below are historical.

## Moving an application

Install the compiler with its matching revision 30 `stdlib`. Standard modules
need no entries in the application manifest or lockfile. Keep existing
third-party dependencies in `vo4.toml`. Each file imports the names it uses.

```vo4
import std.console { print };
import std.process as cli;

void main() {
    print(cli.argumentCount());
}
```

- Add the explicit import for the former global `print`. Use
  `import std.console as io;` and `io.write("text");` for output without a newline.
- Replace `builtin.` with `std.` in a module import without changing the alias.
  Both spellings share package types and exceptions. A local module named
  `console` or `net` has its own identity. Keep named argument syntax `name = value`.
- Use `std.filesystem` for files, `std.process` for child ownership,
  `std.native` and `std.text` for byte conversion and `std.net` for sockets.
  The [package guide](../../language/core-packages.md) lists the contracts and examples.
- Standalone C API hosts without a resolver use embedded declarations for
  both import spellings. Compile generated C with the matching standard
  directory on the include path. A configured resolver still owns canonical
  imports. A failed lookup, invalid manifest or incompatible revision must
  fail without silently switching to embedded source.

## Compiler boundary after 8.8

| Area | Decision |
| --- | --- |
| Declarations and parsing | Keep the package catalog, platform switches, compiler-only snapshot and implicit native conversion dependency. The former built-in installer and per-package parser types for extracted classes are gone. |
| Resolution | Ordinary functions, callables and wrappers use normal resolution. Revision 17 uses private Vo4 error adapters. Revision 18 derives strong owner initializers and scoped transfers from package readiness declarations. |
| Ownership and suspension | Continue to reject escaped or suspended scoped buffers. Method resolution supplies the wait effect for buffer operations. The scheduler owns waits, cancellation and release acknowledgement. The [collection review](collection-extraction.md) covers identity and weak expiration. |
| Generated C | Include the case tables only for emitted lower, upper, title or folded comparison operations. Keep the fallback for unused stream bodies only when such bodies exist. Keep guarded async and callback fragments for native registrations that are invisible to Vo4 calls. |

At this baseline the compiler still emitted uncalled package bodies.
[R2](../../history/urgent-refactor-limitations.md#r2-verification) subsequently added function
reachability and native provider selection. Argument-only process users
can still include child support from the same C source.

## R9 verification

The revision 21 verification used native Windows x64, Linux x64 under
WSL and macOS ARM64 compilers. The Phase 7 comparison used a separate
build from commit `2b9180b`. The current build used the working tree,
including R8.1 and R8.2. No compiler, runtime or public ABI change was
needed for this verification.

### Ownership and compatibility

- Each host passed the generic matrix (798 accepted, 1,653 rejected),
  frozen C and C++ clients, version and upgrade checks, package
  independence and the standalone and library tests for separate C units.
  Each also passed the embedded manifest target test. The Windows and
  WSL rejection suites passed.
- All hosts ran fatal cleanup, cancellation, exception priority, weak map
  expiry, ownership interactions and generic ownership tests. The
  interaction test passed 52 fault positions. The harness now recognizes
  the exact secondary OOM diagnostic when cancellation's final print
  itself fails. This requires successful cleanup and the preceding output.
  The successful execution still requires the normal cancellation message.
- The Windows console tests passed Unicode, short-write, flush and recovery checks.
  The Windows standard package probe held 52 handles across 6,369 injected
  failures and 233 revision mismatch failures. The Windows example suite
  passed. WSL passed the compiler cleanup, parallel context, export sanitizer,
  filesystem and child-process suites. WSL also ran the full async matrix
  with ASan, UBSan and leak detection.
- On macOS, seven separate `leaks --atExit` runs reported zero leaked
  bytes for backend shutdown, native operation cancellation, file pool
  contention, ownership interactions, generic cancellation, generic
  effects and dual weak maps. Those programs also ran under ASan and
  UBSan. A separate Mac run repeated all 15 async cases with ASan and
  UBSan, passing 1,772 single and 1,772 persistent injections.
  The measurements cover exercised paths and providers.

### Asynchronous resource accounting

Use `run_runtime_cases.py --async-audit` with no case filter and the
compiler, CC and scratch flags below. The audit first measures successful
allocation attempts and then tests each position in both modes. The totals
can change with socket retry timing. Resident memory is one parent process
sample with 80 simultaneous child waits. It includes runtime and OS
overhead and is neither a peak measurement nor a leak check.

| Host | Async cases | Single failures | Persistent failures | Parent threads | Resident KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows | 15 | 1,753 | 1,753 | 4 | 8,512 |
| Linux WSL, sanitized | 15 | 1,752 | 1,752 | 2 | 3,072 |
| macOS | 15 | 1,794 | 1,794 | 2 | 3,456 |

The resident samples used ordinary validation builds on all hosts.
The [backend probe](../../../tests/fixtures/async_backend_probe.h) exercises
shared process and isolate limits, withdrawal, dispatch order and release
after acknowledgement. The file pool test saturates a single worker and
two request slots, checks rejected work, cancels queued work and verifies
slot reuse. TCP flow runs with one byte of staging capacity. None of these
checks establishes a bound on blocking OS calls or guarantees admission
when capacity is exhausted.

### Performance against Phase 7

Same WSL host and Clang, using the protocol below. Sizes are bytes and
times are milliseconds. Each pair goes from Phase 7 to R9. The compiler
went from 1,490,616 to 1,422,024 bytes.

| Program | Generated C | Executable | Median emission | Compile and link |
| --- | ---: | ---: | ---: | ---: |
| Empty | 317684 → 188947 | 17536 → 17536 | 3.38 → 3.25 | 600 → 494 |
| List and print | 319091 → 236345 | 21800 → 35552 | 3.56 → 8.68 | 700 → 830 |
| Uppercase and print | 318198 → 360676 | 42128 → 55880 | 3.29 → 8.51 | 673 → 876 |
| Task and print | 346729 → 264064 | 32016 → 49856 | 3.36 → 7.85 | 944 → 1033 |

The R9 compiler is about 4.6% smaller. Three programs emit less C.
Uppercase still needs Unicode data. All three printing examples grew
in executable size and took longer to emit and link than Phase 7.
Treat this as a remaining cost of extraction. These are build measurements,
not application execution speed or a throughput guarantee.

For the other hosts each cell gives generated C bytes, executable bytes,
median emission and compile/link milliseconds for R9 only. Timings were
collected during verification with other tests running. Compare sizes
more confidently than elapsed times.

| Program | Windows | macOS |
| --- | --- | --- |
| Empty | 189063 / 27136 / 27.75 / 792 | 189155 / 34680 / 4.64 / 75 |
| List and print | 236429 / 44544 / 35.44 / 873 | 236585 / 36488 / 5.45 / 115 |
| Uppercase and print | 360760 / 62976 / 36.28 / 934 | 360916 / 69384 / 5.66 / 124 |
| Task and print | 264380 / 58368 / 35.98 / 994 | 264720 / 55048 / 5.66 / 165 |

Use `runtime_selection.py --save-c DIRECTORY` to retain the four verified
C fixtures for separate target builds. Run
[process_reactor_tests.py](../../../tests/fixtures/process_reactor_tests.py)
with `--compiler` and `--cc` to sample parked waits.

## L8 build measurements

Revision 29 emits 9–14% less C than R9 across the four programs. The
compiler itself shrank about 9–10%. The largest reduction in a program
binary was 1,024 bytes for the Windows task. The Windows uppercase
binary grew 512 bytes. Empty program sizes stayed fixed.

The three printing examples still cost more than Phase 7 on Windows and
WSL. Their executables grew 29–63% and their median Clang times rose
5–42% over Phase 7. Compared with R9, median emission rose on all three
hosts for those examples. Clang times fell on WSL and rose slightly on
macOS. Fewer C bytes alone do not establish faster builds. Profile
provider resolution and native selection separately before changing
either. These measurements cannot attribute the cost to a single feature.

### Results

Read each cell left to right as Phase 7 (`2b9180b`), R9 (revision 21,
`aa4b912` on Windows and WSL) and revision 29. macOS compares the two
available builds only, starting with the original R9 compiler. Sizes
are bytes. Times are milliseconds. List, uppercase and task all print.

| Host and Clang | Compiler bytes |
| --- | ---: |
| Windows x64 23.1.5 | 1637376 → 1561088 → 1426944 |
| Linux WSL x64 21.1.8 | 1490616 → 1422024 → 1286832 |
| macOS arm64 Apple 21.0.0 | 1463288 → 1315528 |

| Host | Program | Generated C | Executable | Emit | Compile and link |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows | Empty | 317800 → 189063 → 166253 | 27136 → 27136 → 27136 | 28.52 → 26.65 → 28.79 | 770.83 → 736.61 → 776.29 |
| Windows | List | 319207 → 237586 → 203701 | 32256 → 44544 → 44544 | 27.34 → 36.44 → 40.67 | 821.23 → 872.78 → 927.86 |
| Windows | Uppercase | 318314 → 361917 → 327068 | 49664 → 63488 → 64000 | 27.87 → 37.39 → 40.93 | 824.00 → 914.66 → 922.97 |
| Windows | Task | 347077 → 265537 → 231652 | 44032 → 58368 → 57344 | 28.35 → 37.58 → 39.69 | 949.75 → 998.24 → 1001.23 |
| WSL | Empty | 317684 → 188947 → 166137 | 17536 → 17536 → 17536 | 1.87 → 1.76 → 1.59 | 346.60 → 340.19 → 302.57 |
| WSL | List | 319091 → 236766 → 203457 | 21800 → 35552 → 35448 | 2.09 → 5.41 → 7.07 | 400.43 → 539.75 → 521.38 |
| WSL | Uppercase | 318198 → 361097 → 326824 | 42128 → 55880 → 55824 | 1.86 → 5.55 → 7.27 | 393.82 → 576.68 → 558.04 |
| WSL | Task | 346729 → 264485 → 231176 | 32016 → 49856 → 49752 | 1.96 → 5.48 → 7.21 | 596.52 → 751.28 → 710.12 |
| macOS | Empty | 189155 → 166345 | 34680 → 34680 | 2.78 → 2.75 | 69.23 → 67.61 |
| macOS | List | 236585 → 203793 | 36488 → 36392 | 5.57 → 6.20 | 116.53 → 118.69 |
| macOS | Uppercase | 360916 → 327160 | 69384 → 69336 | 5.71 → 6.23 | 124.02 → 126.61 |
| macOS | Task | 264720 → 231928 | 55048 → 54968 | 5.73 → 6.41 | 166.33 → 167.86 |

### Reproduction and limits

Run [runtime_selection.py](../../../tests/harness/runtime_selection.py)
with `--compiler PATH --cc CLANG --save-c DIRECTORY`. Use `--legacy` for
Phase 7 and `--baseline` for both later builds to run identical workloads
without the separate dependency probes. Use each compiler's matching
library and the same host Clang throughout. Each run checks program
output and reports the median of five emissions after one warmup plus
one C99 `-O2` compile and link. Rotate build order across three rounds
and take the median of each reported timing. Compare within a host.
The fresh R9 measurements above supersede historical timings for this
comparison. Small timing differences can reflect machine load. The
figures exclude compiler installation, program execution and leak checks.

All four revision 29 programs passed separate Windows allocation
accounting and runtime validation, WSL ASan and UBSan with leak detection,
and macOS `leaks --atExit` with zero leaked bytes. ASan warns that its
coverage of the task's context switching is incomplete.

## L8.1 package profiling

Revision 29 spends measurable time on both package resolution and
native selection. For literal printing the largest of these two costs
was package work on Windows and macOS, and native selection on WSL.
The unused console import parsed four manifests and loaded three Vo4
modules on every host. It assembled no native source. Removing native
work alone therefore cannot recover the entire import cost.

### Standalone emission profile

Milliseconds, one warmup and 15 measured emissions per case per host.
Driver is the median elapsed time in `driver_run_source_build`, including
generation, cleanup and saving C. It excludes CLI startup and Clang.
Packages sums exclusive medians for resolution, manifest parsing and
module loading. Native sums exclusive medians for inline source assembly,
path selection, block indexing, selection and reference scans. Scans
is the portion of Native spent in `referenced`. The remaining driver
work includes semantic analysis, lowering and final native path preparation.
Individual medians need not add to the median total.

| Host | Case | Driver | Packages | Native | Scans |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows | minimal | 2.662 | 0.000 | 0.000 | 0.000 |
| Windows | list | 16.716 | 5.578 | 2.690 | 1.467 |
| Windows | case | 17.463 | 5.392 | 2.887 | 1.396 |
| Windows | task | 17.653 | 5.786 | 2.748 | 1.478 |
| Windows | unused | 14.169 | 5.700 | 0.000 | 0.000 |
| Windows | literal | 16.260 | 5.701 | 2.058 | 1.408 |
| Windows | upper | 9.398 | 2.595 | 1.279 | 0.000 |
| WSL | minimal | 0.527 | 0.000 | 0.000 | 0.000 |
| WSL | list | 6.079 | 0.675 | 1.553 | 1.277 |
| WSL | case | 6.307 | 0.672 | 1.698 | 1.290 |
| WSL | task | 6.075 | 0.697 | 1.609 | 1.336 |
| WSL | unused | 4.136 | 0.689 | 0.000 | 0.000 |
| WSL | literal | 6.413 | 0.694 | 1.514 | 1.298 |
| WSL | upper | 1.455 | 0.334 | 0.173 | 0.000 |
| macOS | minimal | 0.716 | 0.000 | 0.000 | 0.000 |
| macOS | list | 3.107 | 0.785 | 0.545 | 0.382 |
| macOS | case | 3.230 | 0.789 | 0.553 | 0.363 |
| macOS | task | 3.151 | 0.780 | 0.542 | 0.384 |
| macOS | unused | 2.461 | 0.781 | 0.000 | 0.000 |
| macOS | literal | 3.019 | 0.790 | 0.469 | 0.367 |
| macOS | upper | 1.188 | 0.407 | 0.093 | 0.000 |

The L8 cases are minimal, list, case (uppercase) and task. The controls
are unused (console import only), literal (print a constant) and upper
(uppercase without printing). Both literal and case invoked
[reference scanning](../../../driver/common/package_native.c)
47 times. List and task invoked it 55 times. Upper made no such calls.
For literal, scans consumed 68–86% of measured native time. A call
can stop at the first match. These counts do not represent full passes.

On Windows the literal case spent 3.538 ms in resolution excluding
manifest parsing, 0.160 ms parsing manifests and 2.003 ms loading
modules. Investigate filesystem and path costs within those calls before
adding caches. On all hosts, evaluate a per-emission index of references
if the savings justify its memory cost. Preserve backward dependencies,
address-taken helpers, private module identity and cleanup on failure.
No cache, new owner or production compiler change was introduced.

### Reproducing the profile

Run [profile_packages.py](../../../tests/harness/profile_packages.py) with
`--compiler PATH --cc CLANG` against a matching build. On Windows use
the compiler alongside its bundled LLVM and MinGW toolchain. The harness
instruments only a temporary copy, builds it with the normal build script
and puts a copy of the unmodified compiler beside it so both embed identical
source paths. It compares every generated C file byte for byte, checks
call counts across runs, builds the last result at `-O2` and verifies
output. The harness prints total microseconds and calls/median microseconds
for each function. Timers use a monotonic clock and pause parent scopes
during nested calls. They add overhead. Compare phases within the same
run. This is a single-threaded CLI profile, with no timing threshold or
claim about project builds, cold caches or the cause of changes since R9.

## L8.2 indexed native selection

[Helper indexing](../../language/native-packages.md#l82-helper-index-lifetime) replaces
repeated searches through the live source. For literal printing, 47 calls
to `referenced` became one traversal of the reachable blocks. For list
and task printing, 55 calls became two traversals, one per provider.
Each traversal processes a live block at most once.

| Printing case | Windows µs | WSL µs | macOS µs |
| --- | ---: | ---: | ---: |
| Literal | 1551.7 → 171.6 | 1399.2 → 108.5 | 423 → 52 |
| List | 1621.4 → 206.5 | 1381.4 → 131.3 | 444 → 63 |
| Uppercase | 1538.2 → 173.4 | 1389.1 → 107.8 | 418 → 52 |
| Task | 1634.2 → 213.1 | 1442.6 → 137.9 | 443 → 63 |

These are sums of exclusive medians for block selection and compaction.
L8.1 includes `select_blocks` and `referenced`. L8.2 includes
`select_blocks`, `index_helpers` and `follow_references`. Both exclude file
loading and marker parsing. This part of selection took 86–92% less
time. The old and new runs were separate. Other verification ran
concurrently, particularly on Windows. The measurements do not establish
an end-to-end speedup.

Use the L8.1 procedure with `--reference PATH` pointing to the
pre-index compiler. Both builds used revision 29. Every emission across
the seven cases matched byte for byte on each host. All executables
produced their expected results. The native selector regressions also
exercise a 96-step chain, same-bucket names, grouped helpers, unmarked
references, function pointers, unreachable cycles and malformed blocks.

## L8.3 package filesystem work

The [shared loader](../../../driver/common/package_graph.c)
keeps the canonical standard library root for the life of the build graph.
A completed dependency can satisfy an import only when it is the canonical
catalog entry. Ordinary packages, nested namesakes and loading packages
cannot use that shortcut.

The literal printing control resolves console, text and native, with
textcase also present in the graph. L8.2 opened each module directory to
discover sources and reopened the three loaded modules. L8.3 retains the
paths from discovery and frees them after successful loading or during
graph cleanup. This trades temporary memory proportional to discovered
source paths for fewer directory operations. Unused modules retain paths
until teardown, with no source text loaded.

| Literal print operation | L8.2 | L8.3 |
| --- | ---: | ---: |
| Standard library root lookups | 3 | 1 |
| Module directory listings | 7 | 4 |
| Manifest parses | 4 | 4 |
| Vo4 module loads | 3 | 3 |

The earlier macOS profile counted four discovery calls and three module
loads, each with its own listing. The new profiler recorded four listings
and one root lookup on each host. These counts exclude parent directories.
Windows also checks containment through the same open handle used to read
each standard manifest and module file. That removes one separate file
open for each of four manifests and six source files in this example.

Run [profile_packages.py](../../../tests/harness/profile_packages.py)
with the L8.2 compiler as `--reference`. All seven cases emitted identical
C and produced the expected results across Windows, Linux WSL and macOS.
For a separate Windows wall-time check, alternate the two compilers in
the same directory with the same library, discard two warmup pairs and
time 30 pairs of literal print emissions. Median time including process
startup was 56.17 ms before and 54.30 ms after. The interquartile ranges
overlapped (52.28–58.76 and 51.70–59.36 ms). The operation reductions
are reproducible. A general speedup has not been established.

## L8.4 unused imports

**Decision.** Keep resolving and validating explicit imports, including unused
aliases. Keep reading unrequested module contents lazily. Preserve deferred
selection of conditional native sources and first-use initialization of
static roots. Revision 29 needs no compiler or language change.

The [parser](../../../compiler/src/frontend/parser_headers.c) records each
binding in file scope. The [module loader](../../../compiler/src/core/compiler_modules.c)
loads transitive sources and checks cycles. The [semantic pass](../../../compiler/src/sema/sema.c)
requires a public declaration for every selected name, even an unused one,
as specified in [the syntax reference](../../language/syntax.md). A scan for uses of an
alias cannot establish those properties. It can also hide a missing
dependency, an illegal strong field or a type error in a function that is
never called. Postponing all checks until the end still incurs the work
and can reorder diagnostics.

The [package loader](../../../driver/common/package_graph.c)
can defer an inline source when the manifest opts into native selection.
[Reachability](../../../compiler/src/codegen/c/emit_c.c) then determines which
providers are needed. This does not cover unconditional native sources.
A separate declaration cache would have to account for changed files,
transitive dependencies, visibility, revision and compiler options. L8.4
introduces no cache or additional ownership lifetime.

### Measurements

The [profiler](../../../tests/harness/profile_packages.py) ran an empty main
with no import, an unused selective import of `print`, an unused qualified
alias for `std.console` and both imports together. Times are median
driver milliseconds over 15 samples after warmup. They exclude CLI startup
and Clang. The no-import control illustrates the cost of removing the
dependency entirely. It does not predict savings from a compatible loader.

| Host | No import | Selective | Qualified | Both |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 3.42 | 12.85 | 14.97 | 15.30 |
| Linux WSL x64 | 0.59 | 4.61 | 5.14 | 4.59 |
| macOS arm64 | 0.91 | 2.43 | 2.45 | 2.41 |

Every unused form parsed four manifests, loaded three modules and read
zero inline native sources on all hosts. Combining imports added a
resolver call without loading a module twice. The no-import control did
none of that work. On Windows each unused form increased generated C
from 166,281 to 175,712 bytes, including type definitions and helpers.
All four optimized executables were 27,136 bytes and the runtime
allocation probe observed zero allocation attempts. These results
apply to the measured programs only. A future experiment could measure
omitting unused type helpers after validation while preserving type
identity, cleanup, dispatch and exported layouts.

### Regression coverage

The [package suite](../../../tests/fixtures/package_independence_tests.py)
checks unused qualified and selective imports, missing and private names,
duplicate bindings, cycles, transitive failures, ownership and type errors,
provider revision and preservation of the previous executable. A missing
conditional header is tolerated until a call needs it. Import alone
produces no initializer output. Two calls that access the same static
produce one initialization.

## L8.5 paired verification

**Finding.** All four printing workloads had lower median C emission
times after L8.2 and L8.3. The current compiler won 27 of 40 printing
pairs on Windows, 38 of 40 on WSL and 40 of 40 on macOS. Results for
empty programs, unused imports and uppercase without printing were
mixed. The comparisons measure the combined changes. They do not
establish a speedup for every build.

These optimizations reduce compiler work. Each pair emitted byte-identical
C, so the additional executable size seen against Phase 7 remains a
separate concern. The compiler itself grew from 1,426,944 to 1,429,504
bytes on Windows, 1,286,832 to 1,288,512 on WSL and 1,315,528 to 1,332,504
on macOS. All builds used revision 29.

### Method

Run [profile_packages.py](../../../tests/harness/profile_packages.py)
with `--compare --reference BEFORE --compiler CURRENT --cc CLANG`.
Use the uninstrumented pre-L8.2 compiler and the current compiler on
the same host. The harness stages both beside the same standard library.
It alternates launch order, drops two warmup pairs and times ten fresh
CLI processes per build for each case, including startup and file output.
All emissions are compared against the first result. Clang compiles and
links that common C three times with C99 and `-O2`, checking executable
size consistency and expected output each time. Absolute source paths
and executable names can affect sizes across separate runs. Timing and
memory checks ran separately on each host.

Emit lists before and after medians in milliseconds. Delta is the median
of paired after-minus-before differences, so it may differ from the
difference of medians. Wins count faster current emissions. Clang is
the median backend time in milliseconds. Both sizes are bytes.
The four printing cases are list, case (uppercase), task and literal.

| Host | Case | Emit | Delta | Wins | C | Executable | Clang |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows | minimal | 36.838 → 34.785 | -2.747 | 7/10 | 166289 | 27136 | 801.38 |
| Windows | list | 54.762 → 49.571 | -3.55 | 6/10 | 204441 | 44544 | 1156.14 |
| Windows | case | 53.104 → 49.929 | -3.216 | 8/10 | 327808 | 64000 | 1028.05 |
| Windows | task | 50.212 → 46.598 | -3.215 | 7/10 | 232464 | 57856 | 1140.89 |
| Windows | unused | 46.535 → 44.177 | -2.792 | 7/10 | 175720 | 27136 | 863.09 |
| Windows | qualified | 43.871 → 44.34 | -0.132 | 5/10 | 175720 | 27136 | 814.42 |
| Windows | mixed | 45.841 → 44.69 | -0.329 | 5/10 | 175720 | 27136 | 812.55 |
| Windows | literal | 47.435 → 45.651 | -0.82 | 6/10 | 201230 | 43520 | 926.2 |
| Windows | upper | 44.723 → 45.914 | 0.181 | 5/10 | 293127 | 48128 | 933.96 |
| WSL | minimal | 1.662 → 1.601 | -0.077 | 6/10 | 166173 | 17536 | 330.8 |
| WSL | list | 7.015 → 5.581 | -1.456 | 10/10 | 203397 | 35448 | 556.17 |
| WSL | case | 9.905 → 9.167 | -0.681 | 8/10 | 326764 | 55824 | 621.72 |
| WSL | task | 7.407 → 5.895 | -1.448 | 10/10 | 231188 | 49752 | 749.63 |
| WSL | unused | 5.54 → 5.261 | -0.283 | 7/10 | 175604 | 17536 | 346.41 |
| WSL | qualified | 5.382 → 5.598 | 0.164 | 4/10 | 175604 | 17536 | 325.87 |
| WSL | mixed | 5.267 → 5.285 | 0.008 | 4/10 | 175604 | 17536 | 346.27 |
| WSL | literal | 7.029 → 5.948 | -1.198 | 10/10 | 200186 | 31216 | 516.4 |
| WSL | upper | 2.345 → 2.514 | 0.035 | 3/10 | 293011 | 41944 | 420.91 |
| macOS | minimal | 3.223 → 3.181 | 0.011 | 4/10 | 166381 | 34688 | 77.5 |
| macOS | list | 5.383 → 4.971 | -0.454 | 10/10 | 205269 | 36392 | 126.24 |
| macOS | case | 5.53 → 5.071 | -0.457 | 10/10 | 328636 | 69336 | 134.2 |
| macOS | task | 5.551 → 5.025 | -0.523 | 10/10 | 233476 | 54968 | 176.48 |
| macOS | unused | 4.78 → 4.757 | -0.026 | 7/10 | 175812 | 34680 | 78.1 |
| macOS | qualified | 4.763 → 4.689 | -0.08 | 8/10 | 175812 | 34688 | 78.76 |
| macOS | mixed | 4.73 → 4.68 | -0.03 | 6/10 | 175812 | 34680 | 77.38 |
| macOS | literal | 5.264 → 4.789 | -0.446 | 10/10 | 202058 | 36160 | 119.37 |
| macOS | upper | 3.348 → 3.342 | -0.042 | 7/10 | 293219 | 51096 | 101.23 |

### Cleanup coverage

The [runtime harness](../../../tests/harness/run_runtime_cases.py) exercises
`console_print`, `list_join`, `unicode_temporary_cleanup`,
`string_method_contract`, `ownership_interactions`,
`weak_reference_accounting`, `generic_static_collection_ownership`,
`cleanup_nested_routes` and `conversion_parse_noalloc`. The nested cleanup
case now measures its 115 allocation attempts before running both
single and persistent failures. Its previous fixed limit of 64 stopped
the test early. The allocation-free parse case still records zero attempts.

## L8.6 text compilation

The [Phase 9.10 comparison](../phase-9/phase-9-verification.md#9108--paired-measurements)
found that printing `"abc".repeat(2).count("a")` cost more than the
retained 7e8137e compiler. To isolate current compiler changes, compare
against the unmodified 9.10 compiler on the **same revision 45 files**.
The two comparisons have different purposes.

### Where time went

Run [profile_packages.py](../../../tests/harness/profile_packages.py) with
`--text --compiler CURRENT --cc CLANG` for instrumented phase timings.
The WSL 9.10 driver took 9.52 ms for the combined case and 9.30 ms to
print a literal. The standalone repeat and count cases took 1.58 and
1.78 ms. Console imports the text and native providers for UTF-8 I/O.
Printing either value parsed 20 source units. On the combined case,
parsing took 2.53 ms and emission 3.76 ms excluding nested driver work.
Skipping unused declarations would lose V1 diagnostics.

- The compiler now uses zeroed 16 KiB chunks for compile-lifetime
  allocations. Large objects have dedicated blocks. The same release
  path drains both on success and after a diagnostic. No runtime
  allocator or generated application build flag changed.
- When an explicit import already loaded a binding source, the loader
  borrows that checked module file within the current build graph.
  Otherwise the normal contained read remains lazy. The graph still
  owns all file paths and contents. These two changes reduced the
  unoptimized WSL driver median to 8.89 ms.
- [build.py](../../../scripts/build.py) now builds the compiler with
  Clang `-O2` on the three desktop hosts. Building the compiler itself
  can take longer. An optimized WSL profile measured 7.04 ms, including
  2.56 ms lowering functions.
- The function index adds declarations in order as parsing and
  specialization append them. Name collisions still require exact
  comparisons. Module identity, arity, generic filtering and external
  symbol conflicts remain checked. Reset the index before freeing the
  arena. Compared with the optimized build before indexing, the index
  saved a median 0.92 ms per pair on WSL and 0.20 ms on macOS.

### Matched revision 45 comparison

Add `--compare --reference BEFORE` to the profiler command. It alternates
fresh launches and discards two warmup pairs. Use `--pairs 30` on Windows
because the initial ten pairs split evenly amid startup variation.
The other hosts used ten pairs. The profiler checks every C byte,
compiles the common C three times at `-O2` and executes each output.
The delta is the median of paired differences. Times are milliseconds.

| Host | 9.10 emit | L8.6 emit | Delta | Faster pairs | C bytes | Executable bytes | Compile/link |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows | 56.256 | 49.783 | -6.101 | 25/30 | 224340 | 50688 | 1020.55 |
| Linux WSL | 10.965 | 7.025 | -3.957 | 10/10 | 223064 | 44496 | 621.18 |
| macOS ARM64 | 7.577 | 5.946 | -1.651 | 10/10 | 225352 | 54360 | 149.40 |

Empty, literal, repeat, count and combined emissions all matched 9.10
byte for byte. The gains apply to compiler emission. There is no claim
of reduced application size, faster execution or faster C compilation.

### Historical comparison

The separate three-sample `verify_phase9.py` run with 7e8137e used
each compiler's own library, unoptimized C and peak memory accounting.
The current text case still costs more than the older implementation.
The Windows startup measurements varied substantially even for empty
input. Prefer the paired revision 45 measurements for the effect of
this change.

| Host | 7e8137e / current emit ms | Compile/link ms | Compiler peak KiB |
| --- | ---: | ---: | ---: |
| Windows | 43.86 / 72.34 | 765.93 / 751.88 | 9912 / 10276 |
| Linux WSL | 7.77 / 8.43 | 262.23 / 277.30 | 4204 / 4588 |
| macOS ARM64 | 5.89 / 9.30 | 55.63 / 62.05 | 3824 / 4096 |

### L8.6 cleanup and regression coverage

Run [run_phase9_compiler_probe.py](../../../tests/harness/run_phase9_compiler_probe.py)
with `--run-generated`, then with
`--positive tests/fixtures/function_index.vo4`. The compiler allocation
ledger now counts physical chunks. The default probe covers 20 allocation
positions versus 3,760 individual requests in 9.10. The collision fixture
covers 11 positions and distinguishes `ab` from `bA`, overloads,
specialization and a late default binding. The probe also checks
alignment, zero initialization, a dedicated large allocation, injected
chunk failures, overflow rejection and recovery. Smaller counts reflect
batching. Every physical failure must still unwind.

All hosts passed the nine L8 runtime cleanup cases, 58 string methods,
73 string diagnostics, replacement and restoration, catalog and snapshot
checks, no-library fallback, distribution checks and frozen ABI v2 C/C++
clients. Each host passed 803 accepted and 1,648 rejected generic
cases and all 772 diagnostic checks. Windows package sweeps held 52 handles. Linux WSL exercised
the full compiler cleanup suite and ASan compiler. Nine generated text
cases passed ASan and UBSan with leak detection. macOS checked the
compiler and generated collision program with `leaks --atExit`.
Sanitizers cover allocations at chunk boundaries and cannot generally
detect an overrun from one slot into another in the same chunk.

## Measurement

Use [runtime_selection.py](../../../tests/harness/runtime_selection.py) with
`--compiler` and `--cc`. Use `--legacy` on Phase 7 commit `2b9180b` and
`--baseline` on the pre-8.8 compiler. The test verifies results, measures
the median of five emissions after warmup and records one Clang `-O2`
compile and link. Timings are local observations, not release thresholds.

Linux WSL, same host Clang and equivalent source with the required print import.
Sizes are bytes. Times are milliseconds. Each pair runs from Phase 7 to revision 16.

| Program | C bytes | Executable bytes | Emit | Compile and link |
| --- | ---: | ---: | ---: | ---: |
| Empty | 317684 → 189830 | 17536 → 17536 | 1.84 → 1.80 | 356 → 361 |
| List and print | 319091 → 292509 | 21800 → 58152 | 1.80 → 4.50 | 391 → 810 |
| Uppercase and print | 318198 → 416840 | 42128 → 78528 | 1.73 → 4.41 | 404 → 827 |
| Task and print | 346729 → 320228 | 32016 → 80736 | 1.88 → 4.59 | 593 → 1048 |

The WSL compiler went from 1,490,600 to 1,393,312 bytes in these builds.
Under `compiler/src`, C translation units went from 119 to 116 and physical
C lines from 38,806 to 38,669. This excludes headers and package code.
On Windows the empty program went from 314,853 to 189,946 generated bytes
across 8.8 alone. The linked program stayed at 27,136 bytes. Case data
removal reduces front-end work even where the linker already discarded it.
The larger printing executables and build costs relative to Phase 7 remain
a real cost of the package migration.

## Verification scope

- Windows ran the generic matrix (798 accepted and 1,653 rejected), rejection
  suite, example suite, console, arguments, child streams, filesystem and
  package discovery. Of 100 example entry files, 90 emitted C directly.
  Example 18 used its companion source. Package and native examples
  53–58, 63 and 97 used their build harnesses, including the native library
  entry in 55. This checks compilation coverage, not every program output.
  Package cleanup retained 52 handles over 4,579 injected
  failures and 164 revision failures.
- Windows and WSL ran frozen C and C++ clients and upgrade checks. WSL
  ran the shared export and allocation checks with ASan, UBSan and leak
  detection. No new public ABI or standard library revision was required.
- Both ran fatal priority, cancellation and generic fatal cleanup. The
  counted asynchronous audit covered 699 single and 699 persistent failures
  per host across callback, TCP, socket, file, mixed, backend and operation
  cases. WSL also ran the POSIX file and process suites.
- All 82 Linux compiler cleanup groups passed. The combined standard
  provider case exercised 18,235 failed allocations. The compiler probe
  tracks up to 32,768 simultaneous allocations. This test-only bound
  does not restrict the compiler or generated applications. Static state,
  fatal recovery and independent parallel contexts passed.
- Zero-allocation tests check values directly without console conversion.
  Generic copy and interpolated struct method output also have separate
  allocation sweeps. Unicode case conversion exercised 241 fault positions.
- macOS ran generated C with runtime validation, ASan and UBSan for
  case conversion, folded queries, generic parameters, cancellation,
  dual weak maps, struct interpolation and collection capabilities. This is a targeted runtime
  check, not a native Mac compiler or full ABI run.

## Reproducing the checks

Build with `scripts/build.py` and use a matching Clang toolchain. Pass the
compiler to `tests/harness/generic_matrix.py` and `run_rejection_tests.py`.
The latter also takes a scratch directory. For `run_runtime_cases.py` use
`--compiler`, `--cc`, `--scratch` and the following selections.

- `--test-case generic_fatal_cleanup fatal_priority fatal_cancel`
- `--async-audit --test-case retained_callback tcp_async async_socket async_file async_mixed async_backend async_operation`
- `--test-case oom_explicit object_type_test_noalloc iteration_enum_noalloc generic_struct_copy generic_struct_copy_noalloc string_queries string_parse_int64 numeric_conversions conversion_parse_noalloc unicode_case unicode_case_queries struct_values struct_methods struct_method_template`

The package and ABI checks use `tests/fixtures/standard_package_tests.py`,
`package_independence_tests.py`, `abi_v2_tests.py` and `abi_upgrade_tests.py`.
The Windows upgrade runner needs `--sysroot`. Linux uses
`tests/harness/run_linux_core_tests.py --asan`, `run_c_export_sanitizers.py
--sanitizers`, `run_linux_filesystem_tests.py` and `run_linux_process_tests.py`.
Use the platform-specific flags shown by each runner's `--help`.

## L8.7 TCP compilation

The [Phase 10.10 measurements](../phase-10/phase-10-verification.md#investigation-and-remaining-costs)
found that the split provider took longer to emit than the revision 45
installation. Retain the eleven [ordered inputs](../../../stdlib/net/vo4.toml),
the [Vo4 declarations](../../../stdlib/net/src/net/ready.vo4), target selection
and native helper elimination. The compiler has no new TCP knowledge.
The matched distribution remains revision 49. To roll back, restore the
10.9-final compiler with its own revision 49 library.

### Profile and implementation

Run [profile_packages.py](../../../tests/harness/profile_packages.py) with
--compiler TOOL --cc CLANG --tcp SAVED/tcp.vo4. Use the 10.10/base
workload for the host. The instrumented compiler checks byte equality
against the ordinary build, samples 15 emissions, then compiles and runs
the result. The TCP workload includes console and its dependencies.
Three native providers and 15 selected inputs were processed on each host.
These are exclusive median microseconds in separate development runs.
Other work overlapped these profiles, particularly the second Windows
sample. Use the balanced uninstrumented comparison below for sign-off.

| Host and build | Catalog | Module load | Native paths | Native read and assembly | Function lowering |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows before | 417 | 4256 | 2362 | 1333 | 4737 |
| Windows after | 640 | 5764 | 2836 | 2146 | 7379 |
| WSL before | 81 | 556 | 229 | 143 | 2156 |
| WSL after | 50 | 478 | 219 | 131 | 1797 |
| macOS before | 243 | 541 | 180 | 180 | 1044 |
| macOS after | 35 | 460 | 152 | 161 | 942 |

- [POSIX package paths](../../../driver/host/linux/package_linux_paths.c)
  copy ASCII paths directly and retain iconv for non-ASCII validation.
  Read regular files with fstat and bounded reads, retry interrupted reads
  and close the descriptor on all paths. Directory and containment checks
  remain in the resolver.
- [Windows package paths](../../../driver/host/windows/package_paths.c)
  query a short final path once and retry with a larger buffer for long
  paths. Use GetFileSizeEx and ReadFile. Rooted reads validate the same
  handle used for input. Both hosts reject short reads, embedded NULs
  and close failures. No cache outlives a build.
- [Generated names](../../../compiler/src/codegen/c/emit_c_names.c) use a
  256-byte local formatting buffer. Fitting results are copied into the
  existing arena allocation. Longer strings use the full reported size
  and a second formatting pass. No local pointer escapes. No changes to
  the language, ownership, suspension, runtime or public ABI.

### Reproduction

Build with scripts/build.py following the [10.1 commands](../phase-10/phase-10-native-audit.md)
into a new l87 directory beside 10.9-final. Run
[profile_tcp.py](../../../tests/harness/profile_tcp.py) --baseline OLD
--reference BEFORE --compiler CURRENT --tcp SAVED/tcp.vo4. OLD is the
10.1-940f92b revision 45 pair. BEFORE is the 10.9-final revision 49 pair.
Use the saved file from phase10_baseline.py --text under the host's
10.10 base directory. Each compiler runs from a disposable copy with
its own library at the same path. Rotate through all six orderings,
discard one warmup cycle and measure ten cycles. Each duration includes
process launch and emission. Staging and output checks are outside the
timer. Every before and after C file must be byte-identical. The revision
45 output must be stable across runs. It predates the split.

### TCP emission results

Median CLI emission time in milliseconds over 60 measured runs per
compiler. The final column counts faster paired runs against the previous
revision 49 compiler. Every candidate C file matched that compiler's output.
These numbers exclude linking and execution.

| Host | Revision 45 | Previous 49 | L8.7 | Faster pairs |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 39.329 | 41.284 | 38.547 | 57/60 |
| Linux WSL x64 | 7.672 | 7.773 | 7.341 | 43/60 |
| macOS ARM64 | 6.891 | 7.103 | 6.625 | 58/60 |

All three hosts passed the nine TCP source comparisons, package
independence, six boundary controls, 772 matched rejection diagnostics,
compiler cleanup and resolver-free builds. The split probe joined 256
sockets per host and rejected empty, NUL-containing and missing reactor
inputs while preserving the previous C. Windows linker requests matched
PE imports. TCP, async TCP and flow fault positions per mode were
94/122/189 on Windows, 94/122/194 on WSL and 96/122/236 on macOS.
Use the [readiness checks](../phase-10/phase-10-readiness-implementation.md#1056-reproduction-and-results)
including the intentional leak, 100 single and persistent positions per
form, 49 per mode for one round and the exact 32-round ledger.
The POSIX sanitizer builds passed catalog and TCP source tests. WSL
enabled leak detection. macOS leaks reported zero bytes for the compiler
on tcp_flow. Windows uses ledgers and handle checks. No tracked leak was
observed. Logs are under tiny/phase10/l87 with suffixes 0, 1 and 2 for
Windows, WSL and macOS respectively.

### Windows test safeguards

The workstation froze during an earlier Windows standard-package run and
the user forced a reboot. The last surviving adapter source preceded
mixed-provider emission. No matching Windows crash dump or event identified
the cause. The empty redirected log did not establish a stuck allocation
probe. The two probes precede creation of that adapter directory.

The [guard](../../../tests/fixtures/windows_test_guard.py) runs one guarded
job per Windows session. A separate supervisor assigns a waiting launcher
before releasing the test. Windows limits the job to 512 MiB of committed
memory, 10% CPU and 12 simultaneous processes. The supervisor samples
every 100 ms and stops the tree above 2,048 handles, 1 GiB of writes,
1,500 launches, 120 CPU seconds or 300 elapsed seconds, or below 4 GiB
of physical or commit headroom. Handle peaks are sampled, so short spikes
can be missed. Job closure terminates descendants. Other applications,
kernel drivers and WSL guest workloads are outside this job.

Run windows_test_guard_tests.py first to check memory refusal, timeout,
handle termination, exit status and restart. Run standard_package_tests.py
normally using --compiler and --cc. It enables the guard automatically.
For a separate Windows benchmark, prefix the Python command with
`python tests/fixtures/windows_test_guard.py`. Run each command alone.
The WSL timing run used a separate user systemd service with MemoryMax=256M,
MemorySwapMax=0, TasksMax=8, CPUQuota=100%, LimitNOFILE=256, LimitCPU=20
and RuntimeMaxSec=45. It peaked at 21.9 MiB. The Mac ran separately.

An isolated emission crossed the initial diagnostic threshold of 512
handles. A trace with a 768-handle threshold and the same 128 MiB memory
ceiling completed in 1.8 seconds with Clang children and 531 sampled
handles. The full guarded Windows fixture finished in 71.1 seconds,
using 45.02 CPU seconds, 160.2 MiB peak commit and 717 sampled handles.
It ended with zero active job processes. The 1,099 allocation failures
held 51 handles stable and 196 revision mismatch failures held 45 stable.
These reruns did not reproduce the freeze. The limits reduce exposure
to runaway test processes without establishing a machine-level diagnosis.
