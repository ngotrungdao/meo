# V1 library migration and compatibility baseline

## Moving an application

Install the compiler with its matching revision 21 `stdlib`. Standard modules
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
  The [package guide](core-packages.md) lists the contracts and examples.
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
[R2](../../urgent_refactor.md#r2-verification) subsequently added function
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
The [backend probe](../../tests/fixtures/async_backend_probe.h) exercises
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
[process_reactor_tests.py](../../tests/fixtures/process_reactor_tests.py)
with `--compiler` and `--cc` to sample parked waits.

## Measurement

Use [runtime_selection.py](../../tests/harness/runtime_selection.py) with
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
