# Phase 10.8 host package review

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## 10.8.1 Declaration inventory

Checked the [inventory](phase-10-inventory.md) against the four source
trees and their native headers. All 46 public entries and 52 private C
declarations matched, including class members and release callbacks.
No new syntax, compiler dispatch or public ABI change was needed.

| Package | Public / extern | Package responsibility | Retained language or runtime guarantee |
| --- | ---: | --- | --- |
| [console](../../../stdlib/console/src/console/api.vo4) | 9 / 12 | Encoding, progress and error translation | Scoped buffers, wait cancellation and final access |
| [process](../../../stdlib/process/src/process/api.vo4) | 14 / 17 | Arguments, exit codes, child and watch adapters | Startup arguments, program status, single ownership and suspension checks |
| [filesystem](../../../stdlib/filesystem/src/filesystem/api.vo4) | 19 / 21 | Paths, native operations and FileError | Checked storage, guarded release and worker accounting |
| [native](../../../stdlib/native/src/native/native.vo4) | 4 / 2 | Streaming decode and conversion policy | Typed access to private storage and callback lifetimes |

The [catalog](../../../stdlib/providers.toml) supplies provider identity and
feature gates. Process and filesystem availability are host capabilities.
Console and child waits already use the shared resource protocol.
Filesystem workers use scoped runAsync. Replacing these operations with
ordinary blocking calls would change suspension and cancellation.

## 10.8.2 Console

The [adapter](../../../stdlib/console/native/console.h) reports confirmed
source bytes, including partial output. Preserve -1 for uncertain
progress and never replay it. A pending line stays recoverable until
the job commits the copy. Cancellation waits for acknowledgement before
reusing job storage. Workers join at shutdown. The console tests cover
encoding recovery, prompt flushing, short writes, blocked streams,
pending input, worker reuse and the Windows terminal path.

## 10.8.3 Process

Revision 48 on macOS ran an executable text file without an interpreter
through a shell. This violated the [direct launch contract](../../language/syntax.md).
Revision 49 uses [posix_spawn](../../../stdlib/process/native/process.h)
on macOS for explicit paths and each bare-name candidate. PATH and
candidate scratch share the child-owned argument allocation. The search
retains argv[0], uses the system default for an unset PATH and honors
empty components. It continues past missing paths and remembers access
denial. An unrecognized executable stops the search with ENOEXEC.
An explicit interpreter and valid shebang still work.

The constructor transfers the handle only after successful launch.
Failed setup unwinds through vo4ChildDrop. Keep close-on-exec actions,
private process groups or jobs, pipe ownership, disarm before watch
release, and the pre-reserved deferred reaper slot. See the
[cleanup limits](../audits/console-process-audit.md#process-cleanup).
The POSIX fault probe now targets child pipe descriptors so it can
report errors through the console without failing that output too.

## 10.8.4 Filesystem

Keep the [failure guarantees](../../architecture/filesystem-adapters.md). Validate paths
before native use. Preserve the primary operation and report a secondary
close failure separately. Binary transfers can be short and a direct
write can already have changed the destination. A staged save preserves
the old target before rename. A later failure can leave the replacement
visible. Directory listing commits only after enumeration and close.
Async reads validate the destination before transferring storage and its
charge. The fallback retains staging until the worker acknowledges.

## 10.8.5 Native conversions

The three implicit spellings and failure reasons live in
[conversions.toml](../../../stdlib/native/conversions.toml).
[Resolution](../../../compiler/src/core/compiler_modules.c) checks receiver type
before loading the canonical error adapter. A namesake method or a
renamed decoder cannot claim that identity. Keep bounded storage access,
resource revalidation, weak expiry and borrow scope in core. The decoder
commits its tail after constructing the result and combines at most four
bytes across chunks. Ordinary borrowed views expire on return. Retained
callbacks require final-access acknowledgement before releasing storage.

## 10.8.6 Verification and rollback

Build matched revision 49 installations with scripts/build.py. The
verification directories are tiny/phase10/10.8-r49/windows and linux,
and ~/vo4-baselines/10.8-r49/install on macOS. Preserve the 10.7
revision 48 pair for comparison. Rolling back both components restores
the macOS shell fallback, so avoid that pair for direct child launches.

Run these fixtures with --compiler and --cc from each matching pair.

- console_input_tests.py, process_tree_tests.py and process_reactor_tests.py.
  The 80-wait probe observed four native threads on Windows and three
  on each POSIX host. Tree tests cover live and exited parents.
- package_independence_tests.py and its --process-only mode. A renamed
  provider changed exit status from 1 to 7 and back. Invalid child API
  and missing header builds preserved both executable and lockfile.
  Restoration ran the original child, cancellation and expiry callers.
- native_conversion_resolution.py, utf8_streaming_tests.py,
  native_borrowed_string_tests.py and native_resource_alias_library_tests.py.
  The borrowed string probe covered 230 failures. Counted UTF-8 covered
  132 positions and the split scalar case covered 46 in both failure modes.
- On Windows run process_arguments_tests.py and filesystem_tests.py plus
  the write, save, directory, mutation and removal suites.
- On WSL and macOS run tests/harness/run_linux_filesystem_tests.py and
  run_linux_process_tests.py with --compiler, --cc and --clang. The latter
  includes argument checks and accepts --sanitize and macOS --leaks.
  Both hosts passed 21 argument-copy positions in both modes, 30 live-child
  failures and 416 staged-save failures. Check explicit and searched
  launch, permission errors, inherited descriptors, backpressure and
  failure after acquisition.

Follow the [memory gate](phase-10-readiness-implementation.md#1055-hard-memory-gate).
Use --asan for POSIX console and UTF-8 checks. On WSL set ASan log_path
to a fresh prefix and inspect every report separately because its
makecontext/swapcontext warning interferes with exact console comparisons.
Use leak detection on WSL and separate leaks runs on macOS. Windows
uses allocation and handle accounting. These checks cover the tested
paths and schedules. They cannot prove absence of all leaks.

### Counts from revision 49

Run tests/harness/run_runtime_cases.py with --async-audit and the six
case names below. Counts are positions exercised once and persistently.
Run phase10_baseline.py with a fresh --save directory, then separately
with --audit-saved. The saved TCP count varies with scheduling.

| Case | Windows | WSL | macOS |
| --- | ---: | ---: | ---: |
| async_console | 66 | 65 | 65 |
| async_child | 58 | 56 | 56 |
| async_file | 295 | 295 | 295 |
| async_stream | 121 | 121 | 121 |
| callback_int64 | 124 | 124 | 124 |
| retained_callback | 46 | 46 | 46 |
| Saved TCP | 189 | 194 | 251 |

The saved console, Unicode and Signal probes passed 9, 4 and 100
positions respectively on each host. The TCP reuse probe released
256 sockets and joined its reactor on each host. All 21 WSL console
ASan logs contained only the context-switch warning. The POSIX child
search probe passed ASan and UBSan, WSL leak detection and the separate
macOS leaks run. Both POSIX hosts passed C/C++ export sanitizer controls.

Windows standard_package_tests.py held 51 handles through 1,099 compiler
and package allocation failures. All hosts passed 772 rejection cases,
the two- and twenty-position compiler cleanup probes, source/manifest
parity, the 32-round readiness stress test and the intentional leak control.
No leak was detected in these runs.
