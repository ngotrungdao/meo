# Phase 10.10 verification

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Distribution and rollback

Use the [10.1 inventory](phase-10-inventory.md) and [reference
measurements](phase-10-native-audit.md) for revision 45 at 940f92b.
Install the complete revision 49 compiler and stdlib together. The
10.9-final builds are the candidates. Phase 10.10 changes test tools and
documentation only. Keep the public C ABI, V1 grammar outside the
approved source block and existing import spellings.

- [Unicode](phase-10-unicode.md) keeps the nine ordered inputs in
  std.text. Regenerate the embedded snapshot after distribution changes.
- The [native contract](../../language/native-packages.md#phase-10-native-package-contract)
  separates synchronous calls from operations that can suspend. See
  [host decisions](phase-10-host-packages.md) for filesystem, child
  process and console behavior. Preserve the macOS launch fix.
- Use [Signal](../../../tests/fixtures/ready_source.meo) as a typed example
  and [std.net](../../../stdlib/net/src/net/ready.meo) for TCP. Follow the
  [migration mapping](phase-10-readiness-migration.md). Keep native inputs
  in the manifest. Choose one declaration form per provider module.
  Preserve the [TCP input order](phase-10-tcp-native.md), direct owners
  and final-access acknowledgement before freeing storage.
- To undo a source migration, restore the legacy manifest value and
  remove its source block in the same change. Restore the entire previous
  installation for a binary rollback. Use revision 45 for isolated
  compatibility comparison only. It predates the source syntax and the
  macOS launch fix. Never mix library revisions or overwrite the retained
  pairs. Rebuild and run the smoke and memory checks after rollback.

## Reproduction

Use Windows x64, Linux x64 under WSL and macOS ARM64. Under tiny/phase10
use 10.1-940f92b and 10.9-final with windows/meoc.exe or linux/meoc.
On macOS use the same directory names under ~/meo-baselines with
install/meoc. Use the staged Windows Clang and MinGW sysroot or
/usr/bin/clang on POSIX. Use a separate scratch directory per run.
The commands below use [harness](../../../tests/harness) or
[fixtures](../../../tests/fixtures). Supply --compiler and --cc unless noted.

### 10.10.1 Compatibility

Run example_tests.py, generic_matrix.py and generic_package_tests.py
(compiler only for both generic suites) on both pairs. Use the same
fixtures. Run run_rejection_tests.py --compiler CURRENT --reference OLD
--scratch DIR. Compare exit status and complete diagnostics including
relative file and line. Only the absolute stdlib prefix varies, for
example filesystem/src/filesystem/api.meo line 304 for readTextAsync.
V1 diagnostics omit columns. The paired baseline additionally verifies
that existing output survives failed builds.

### 10.10.2 Package and runtime coverage

Run string_method_tests.py --owned-trim, run_unicode_conformance.py
COMPILER CC UCD --verify-generated with Unicode 17, check_provider_catalog.py
and package_independence_tests.py --readiness-only. The
[author exercise](../../language/native-packages.md#1026-ordinary-package-acceptance-exercise)
uses a renamed provider beside std.net, locked builds and replacement
and restoration without changing the compiler. Keep the [full package
and readiness checks](phase-10-readiness-migration.md#revision-49-verification)
from the same builds.

Run console_input_tests.py, process_reactor_tests.py and process_tree_tests.py.
On Windows add process_arguments_tests.py and the filesystem base, write,
save, directory, mutation and removal suites. On both POSIX hosts run
run_linux_filesystem_tests.py and run_linux_process_tests.py with --clang.
Use --sanitize for process tests and add --leaks on macOS.

### 10.10.3 and 10.10.5 Memory and lifecycle

Run run_runtime_cases.py --scratch DIR --async-audit without a case filter.
Separately use --test-case unicode_extensions unicode_temporary_cleanup
string_method_contract console_print. Use phase10_baseline.py --save DIR
--text, then repeat with --audit-saved and independently on POSIX with
--sanitize-saved. Verify saved C hashes before execution. The live-byte
ledger measures tracked allocations in a separate validated binary.
Compiler peak RSS, runtime allocation peaks and OS handles are distinct.

Reuse the [10.9 checks](phase-10-readiness-migration.md#revision-49-verification)
only for matching compiler and library digests. They cover compiler arena
failures, cancellation, failed partial arms, release failure, stale events,
reuse, shutdown and a deliberate leak. The 32-round gate requires 225
acquisitions and releases and 160 arms and disarms. The Windows handle
probes stayed at 51 and 45 across 1,099 and 196 failures respectively.
There is no independent OS high-water counter for every pending operation,
worker or subscription. Runtime assertions check drain and final ownership.
Windows uses ledgers and handles without sanitizers. ASan has limited
support for makecontext and swapcontext. WSL enables leak detection.
macOS runs leaks --atExit on separate unsanitized binaries.

### 10.10.4 ABI and linking

Run abi_v2_tests.py and abi_upgrade_tests.py with --sysroot for the Windows
upgrade test. Use library_package_tests.py on Windows and Linux (add
--clang on Linux). Its ELF branch assumes .so files. On macOS use
run_macos_package_tests.py --reference-cc /usr/bin/clang for Mach-O and
dylib clients. Include library_stage_tests.py. The matched 10.9 checks
cover resolver-free emission, Windows Winsock requests versus PE imports,
and POSIX run_c_export_sanitizers.py --sanitizers with negative controls.

## Results

All three hosts matched the reference on the example fixture set, including
reported failure counts, generic packages and the generic matrix (803
accepted, 1,648 rejected). All 772 rejection messages and locations matched
after installation-root normalization. The catalog tests matched across
both revisions, including eight imports, aliasing, privacy, package
replacement and restoration. The final builds passed 58 string methods,
73 string diagnostics, four byte-identical Unicode headers and 402,625
Unicode checks. The independent transport and catalog exercises passed.
Frozen clients and upgrade controls passed on all three platforms, including
the wrong-library control. See the [ABI checks](../../../tests/fixtures/abi_v2_tests.py)
for layout, calling convention, status and output release assertions.

The following SHA-256 prefixes identify the binaries and the sorted
library file manifests. Each final pair matched the full 10.9 audit hashes.

| Host | Compiler 45 | Library 45 | Compiler 49 | Library 49 |
| --- | --- | --- | --- | --- |
| Windows | 53eb8ddd568ec94a | 2c5eccb05e809778 | c8ffe87b87182b20 | 7f4f5b26439ae6d6 |
| WSL | 3f8af2fdef6fbb8b | 98bc32ee703b41d0 | d3f3c54301902915 | 41647967e96564a0 |
| macOS | f8fcad7b113081c0 | 98bc32ee703b41d0 | 635fdfa042ea855d | 41647967e96564a0 |

### Failure positions per mode

The runtime audit injected each position once and persistently. Each
column counts positions for **one** mode. Counts can vary with scheduling.
The separate runtime cases covered 18 Unicode extension, 30 temporary
cleanup and 20 string contract positions per mode plus 120 console failures
per host. The catalog owned transformation covered both positions in both
modes. The intentional leak failed as required in the matched readiness
checks. No compiler or runtime changes were needed.

| Async case | Windows | WSL | macOS |
| --- | ---: | ---: | ---: |
| callback_int64 | 124 | 124 | 124 |
| retained_callback | 46 | 46 | 46 |
| tcp | 94 | 94 | 98 |
| tcp_async | 122 | 122 | 122 |
| tcp_flow | 189 | 194 | 243 |
| async_socket | 63 | 63 | 63 |
| async_capacity | 24 | 24 | 24 |
| async_relief | 64 | 64 | 64 |
| async_stream | 121 | 121 | 121 |
| async_file | 295 | 295 | 295 |
| async_worker_error | 28 | 28 | 28 |
| async_library | 323 | 323 | 323 |
| async_console | 66 | 65 | 65 |
| async_provider | 86 | 81 | 80 |
| async_child | 58 | 56 | 56 |
| async_mixed | 71 | 71 | 71 |
| async_file_pool | 151 | 151 | 151 |
| async_backend | 32 | 32 | 32 |
| async_operation | 108 | 108 | 108 |
| Total | 2065 | 2062 | 2114 |

Windows reaped a cancelled overlapped read. WSL drained both ring
completions and reused the ring. macOS reaped 64 requests (50 cancelled
and 14 completed). All three passed the blocking fallback. The 80-wait
process test observed four native threads on Windows and three on each
POSIX host. These are observations during the workloads, not global
resource limits.

The saved C sweeps covered 9 console, 4 Unicode, 100 Signal, 1 repeat
and 10 combined text fault positions per mode per host. TCP covered
189 on Windows, 194 on WSL and 225 on macOS. Empty, storage and count
made no allocation attempts. All nine saved programs passed ASan and
UBSan on WSL and macOS, with WSL leak detection and nine separate macOS
leaks runs. Final tracked bytes and blocks were zero. No tracked leak
or duplicate release was observed.

## 10.10.6 Paired performance

Run [profile_packages.py](../../../tests/harness/profile_packages.py)
with --compiler CURRENT --reference OLD --cc CLANG --compare --matched
--text --pairs 30. Two warmups precede alternating launches. Both
installations use the same temporary path. Emitted C was byte-identical
for all five workloads. Each cell gives median emission in ms for
45 / 49 followed by the median paired change in parentheses. A negative
change means faster emission. Use within-host comparisons only.

| Workload | Windows | WSL | macOS |
| --- | ---: | ---: | ---: |
| empty | 25.722 / 23.706 (-0.985) | 2.639 / 2.709 (+0.190) | 2.7 / 2.674 (-0.033) |
| literal | 41.509 / 40.23 (-1.504) | 9.228 / 8.531 (-0.240) | 6.065 / 6.01 (-0.118) |
| repeat | 26.972 / 25.833 (-1.277) | 3.696 / 3.631 (-0.190) | 3.568 / 3.465 (-0.102) |
| count | 32.769 / 32.584 (-1.036) | 3.768 / 3.571 (-0.206) | 3.615 / 3.554 (-0.039) |
| text | 70.082 / 68.661 (-0.044) | 11.472 / 10.956 (-0.218) | 6.371 / 6.279 (-0.026) |

Run [phase10_baseline.py](../../../tests/harness/phase10_baseline.py)
with --compare-saved OLD on the candidate save directory. The table
uses the same path for both installations, two warmups, 12 alternating
pairs for emission and execution and three for compile/link (Clang
-std=c99 without optimization). Unicode C matched byte for byte. TCP
changed native inputs. Both workloads verified process exit and output.
Runtime includes process startup. TCP throughput divides the 8 MiB
successful transfer by whole-program time including cancellation. It
does not estimate sustained network capacity. Columns show 45 / 49.

| Host and case | Emit ms | Link ms | Run ms | MiB/s |
| --- | ---: | ---: | ---: | ---: |
| Windows unicode | 32.56 / 30.9 | 833.64 / 829.05 | 9.311 / 8.641 | n/a |
| Windows tcp | 41.25 / 42.61 | 738.98 / 723.04 | 19.633 / 19.991 | 407.5 / 400.2 |
| WSL unicode | 6.825 / 6.44 | 393.51 / 391.86 | 1.555 / 1.493 | n/a |
| WSL tcp | 9.22 / 9.61 | 415.52 / 409.19 | 7.288 / 7.856 | 1097.7 / 1018.3 |
| macOS unicode | 4.7 / 4.66 | 78.62 / 78.98 | 2.015 / 1.997 | n/a |
| macOS tcp | 7.19 / 7.475 | 99.94 / 99.69 | 6.091 / 6.181 | 1313.4 / 1294.3 |

### Installation measurements

Use --text and a fresh --save directory per compiler. The first full
sample below uses the median of three fresh builds. Emission and
compile/link use separate clocks. Runtime includes first launch of each
new binary, which is particularly variable on Windows. The paired tables
above reuse executables and better isolate timing. Other test processes
could run concurrently. Allocation instrumentation, fault injection and
sanitizers run outside timed commands. Entries show 45 / 49 or one value
if identical. Peak KiB is compiler working set on Windows and maximum RSS
on POSIX. Live B is peak tracked runtime bytes. Attempts are measured in
a separate process from the fault sweeps.

#### Windows

| Case | Emit ms | Link ms | Run ms | C bytes | Exe bytes | Peak KiB | Attempts | Live B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| empty | 32.02 / 32.9 | 1134.15 / 905.47 | 763.1 / 612.7 | 167903 | 32256 | 8360 / 8368 | 0 | 0 |
| storage | 28.12 / 29.43 | 994.73 / 1090.23 | 606.73 / 650.91 | 168659 | 34304 | 8628 / 8436 | 0 | 0 |
| console | 44.88 / 47.46 | 839.82 / 986.41 | 595.54 / 838.6 | 216407 / 216343 | 56320 | 9392 / 9388 | 9 | 190 |
| unicode | 40.24 / 37.67 | 940.12 / 922.63 | 603.81 / 706.14 | 537367 / 537335 | 283648 | 8932 / 8772 | 4 | 81 |
| tcp | 46.73 / 57.96 | 857.12 / 798.46 | 999.22 / 687.35 | 384239 / 382347 | 142848 | 9600 | 189 | 8456568 |
| signal | 50.75 / 50.88 | 748.17 / 923.94 | 719.42 / 608.3 | 372327 | 129024 | 9576 | 100 | 1640 |
| repeat | 35.44 / 29.45 | 872.04 / 839.17 | 772.59 / 531.46 | 176890 / 176882 | 38912 | 8596 | 1 | 7 |
| count | 27.6 / 26.68 | 798.93 / 769.35 | 724.5 / 566.96 | 173519 / 173511 | 35840 | 8584 / 8588 | 0 | 0 |
| text | 46.47 / 47.36 | 979.03 / 843.03 | 496.01 / 590.61 | 225370 / 225290 | 60928 | 9404 / 9416 | 10 | 185 |

#### WSL

| Case | Emit ms | Link ms | Run ms | C bytes | Exe bytes | Peak KiB | Attempts | Live B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| empty | 4.32 / 5.05 | 411.7 / 374.56 | 1.78 / 1.88 | 167787 | 23080 | 3320 / 3388 | 0 | 0 |
| storage | 4.99 | 413.82 / 428.43 | 1.81 / 1.84 | 168543 | 23432 | 3320 / 3344 | 0 | 0 |
| console | 11.86 / 11.06 | 425.68 / 458.08 | 1.73 / 1.67 | 215043 | 47168 | 4608 / 4632 | 9 | 190 |
| unicode | 10.06 / 7.76 | 655.6 / 589.88 | 2.01 / 1.49 | 536511 | 276160 | 4440 / 4244 | 4 | 81 |
| tcp | 16.13 / 15.26 | 794.75 / 742.82 | 11.94 / 11.78 | 382059 / 377640 | 126792 / 126984 | 4804 / 4716 | 194 | 8457760 |
| signal | 17.69 / 13.46 | 715.54 / 666.97 | 24.1 / 23.61 | 370471 | 120312 | 4680 / 4752 | 100 | 2656 |
| repeat | 5.34 / 5.76 | 450.9 / 400.85 | 1.77 / 1.78 | 176618 | 32288 | 3636 / 3680 | 1 | 7 |
| count | 5.92 / 5.55 | 490.95 / 385.01 | 1.83 / 1.79 | 173247 | 27864 | 3632 / 3644 | 0 | 0 |
| text | 14.04 / 11.93 | 476.33 / 376.46 | 1.76 / 1.39 | 223694 | 51968 | 4704 / 4588 | 10 | 185 |

#### macOS

| Case | Emit ms | Link ms | Run ms | C bytes | Exe bytes | Peak KiB | Attempts | Live B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| empty | 3.73 / 3.64 | 48.38 / 48.45 | 31.96 / 31.99 | 167995 | 52344 | 2544 / 2576 | 0 | 0 |
| storage | 4.38 / 4.29 | 52.58 / 52.28 | 30.3 / 30.34 | 168751 | 52648 | 2576 / 2608 | 0 | 0 |
| console | 9.14 / 8.55 | 60.34 / 60.26 | 32.01 / 31.05 | 216083 / 216019 | 72312 | 4016 / 4048 | 9 | 182 |
| unicode | 6.23 / 6.53 | 82.62 / 81.01 | 36.13 / 35.7 | 537343 / 537311 | 303240 | 3888 / 3936 | 4 | 81 |
| tcp | 9.28 / 9.78 | 100.59 / 102.59 | 39.11 / 36.17 | 384035 / 379393 | 134056 / 134216 | 4304 / 4416 | 225 / 207 | 8456784 |
| signal | 14.85 / 13.31 | 106.3 / 102.57 | 64.74 / 66.01 | 373799 | 132296 | 4272 / 4304 | 100 | 1712 |
| repeat | 6.24 / 5.95 | 55.71 / 56.66 | 32.49 / 30.72 | 176930 / 176922 | 53448 | 2912 / 2928 | 1 | 7 |
| count | 5.3 / 5.06 | 53.39 / 53.33 | 31.87 / 31.5 | 173559 / 173551 | 52984 | 2992 | 0 | 0 |
| text | 8.75 / 8.65 | 62.38 / 61.1 | 31.73 / 32.48 | 224942 / 224862 | 73096 | 4128 / 4144 | 10 | 177 |

### Investigation and remaining costs

- The installation tables include diagnostic paths. Different library
  path lengths account for small text and Unicode C size differences on
  Windows and macOS. At equal paths the text and Unicode C comparisons
  passed. All nine tracked runtime allocation peaks matched revision 45.
  TCP retry counts vary with scheduling. The macOS repeat measured 211
  versus 229 TCP attempts, reversing the first sample's ordering.
- The initial ten-pair combined text medians of paired changes were
  +2.119 ms on Windows, +0.494 on WSL and -0.123 on macOS. The 30-pair
  table above shows no consistent combined regression. WSL empty emission
  was slower by 0.190 ms and by 0.056 ms in a further 30 pairs. The
  compiler grew by 5,944 bytes on WSL. Empty C, executable size and
  runtime allocation counts matched. The small startup difference remains
  unattributed. Identical Unicode C had variable link times, including
  +36.51 ms in a second WSL run. Treat three-link samples as descriptive.
- TCP emission increased by a median paired 1.885 ms on Windows, 0.295 ms
  on WSL and 0.300 ms on macOS. Repeat --compare-saved with the 10.6
  revision 47 compiler to exclude the move to source declarations.
  The increases persisted at 3.490, 0.755 and 0.380 ms respectively.
  Using 10.7 revision 48 on macOS reduced the gap to 0.045 ms.
  This points to the [eleven native inputs](phase-10-tcp-native.md)
  introduced in 10.7. The comparisons do not isolate individual file
  reads. The WSL runtime change fell from +0.427 ms to -0.026 ms on a
  repeat. Keep the separation and track emission under L8.
- The unoptimized TCP executable grew by 192 bytes on WSL and 160 on
  macOS. Windows size was unchanged. Rebuilding both WSL tcp.c files
  with clang -std=c99 -lm and inspecting size -A and nm -S showed
  .text +192 bytes and additional reactor helpers including meo_tcp_arm,
  meo_tcp_disarm and meo_tcp_open_queue. Data and BSS matched. With -O2
  both WSL files measured 114,304 bytes and size reported 48 more text
  bytes for revision 49. No equivalent optimized size claim for macOS.

## 10.10.7 Evidence and limits

The [limitation register](../../history/urgent-refactor-limitations.md#limitations-after-8610)
retains L1 through L36. The earlier Phase 7 size differences and the
older 7e8137e text comparison remain separate. These measurements compare
matched desktop installations. They do not certify other targets or rule
out leaks outside the exercised paths.

Local logs are in tiny/phase10/10.10 with suffixes 0 for Windows, 1 for
WSL and 2 for macOS. Use exact for the final diagnostic comparison,
oldbase and base for the installation tables, paired and compare for the
paired tables, sweep for fault checks and san for POSIX leak checks.
Use lib1 and mac2 for the successful POSIX package runs. Earlier logs
include setup failures from missing scratch directories, the ELF-only
branch on macOS, absolute installation paths and an incorrect temporary
module directory. The final comparisons kept the app module in app/.
