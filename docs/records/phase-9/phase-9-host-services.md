# 9.9 — Host services and readiness factories

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

The compiler and standard library remain compatible at revision 45.
Existing packages need no edits. The typed factory syntax requires a
compiler with 9.9 support. The runtime structs below are private to a
generated translation unit. The exported C ABI is unchanged.

## 9.9.1 — Host services

| Adapter | Host dependencies | Package responsibilities |
| --- | --- | --- |
| [Process](../../../stdlib/process/native/process.h) | The [startup runtime](../../../runtime/platform/process_runtime.h) stores argc and argv on Linux and macOS for `meoHostArgc` and `meoHostArgv`. `meo_process_set_exit_code` records the requested status. The host returns it through `meo_process_return_status`. | Windows reads the wide command line and releases the parsed arguments. The package owns argument conversion, range checking and process errors. |
| Child operations in process | `meoHostAllocationFailure` raises the runtime allocation failure. `meoHostReleaseError` reports cleanup failures. `meo_event_arm` and `meo_event_disarm` manage event subscriptions for a logical operation ID. | Launch, pipes, jobs or groups, termination, deferred reaping, interest masks and withdrawing all registrations before freeing watch storage. |
| [Console](../../../stdlib/console/native/console.h) | `meo_ready_reserve` charges staging. `meo_ready_oom` reports allocation failure. `meo_ready_notify` publishes the operation ID. `meo_ready_cleanup` registers shutdown and `meo_ready_report` records release errors. | Encoding, redirected and terminal I/O, partial writes, pending input, worker wakeup and joining the shared workers. |
| [Filesystem](../../../stdlib/filesystem/native/filesystem.h) | Checked native buffers, scoped resources, ordinary adapter results and worker completion. The synchronous file operations require no process startup or socket registration. | Decode paths, preserve primary and close errors, stage output, replace at commit, remove temporary files on failure and close file and directory handles. See [rollback rules](../audits/filesystem-audit.md). |
| [Network](../../../stdlib/net/meo.toml) | [Readiness](../../../runtime/async/readiness_runtime.h) tracks operation IDs, leases, deadline, disarm and final release. Provider coordination uses ready lock, unlock, notify and report services. | Socket setup, nonblocking steps, OS-specific interest registration, error translation, shutdown and reactor drain. |

## 9.9.2 — Feature masks

The [public masks](../../../compiler/include/compiler.h) keep their numeric
values. The [C host probe](../../../tests/harness/stdlib_distribution.py)
exercises enabled and disabled builds within one process on each desktop
host. Unsupported paths are simulated with masks. Mobile targets were
not executed.

| Mask | Effect |
| --- | --- |
| `MEO_DISABLE_FILESYSTEM` (4) | Reject the gated provider at import. |
| `MEO_DISABLE_PROCESS` (8) | Reject the process provider at import. |
| `MEO_DISABLE_FILESYSTEM_CALLABLES` (16) | Reserved compatibility bit with no current consumer. Ordinary filesystem callables remain accepted. |
| `MEO_DISABLE_PROCESS_CHILDREN` (32) | Emit `MEO_NO_CHILDREN`. Keep startup arguments and process status. The child adapter selects its unsupported branch, also used on targets without child support. |

## 9.9.3 and 9.9.4 — Windows linking

Previously both executable command builders passed `-lws2_32` regardless
of the program. The DLL command omitted it. A linker request alone does
not prove that a PE image imports the DLL. The original direct and package
executables for empty, console and unused network cases already omitted
the Winsock import.

Production standalone and package builds compile generated C to COFF.
[The backend](../../../driver/host/windows/clang_backend.c)
uses the checked object's undefined external symbols and the bundled
GNU import archive's first linker index to decide whether to request
Winsock. Matching is exact and includes import-pointer symbols. The
one-step C command used by toolchain probes has no implicit socket flag.
The caller compiling emitted C independently still supplies its own
system libraries.

Opaque archives and independent native units can contribute references
outside the generated object. Executables with these inputs retain the
conservative request. An unavailable or unfamiliar index retains the
prior executable/DLL policy. An error reading an opened index aborts
publication. External-only DLL dependencies still require explicit
provider linkage. Existing symbol origin checks remain in force.

[Windows link tests](../../../tests/fixtures/windows_link_selection.py)
inspect the PE import directory. Empty, console and unused network cases
omit Winsock for direct executables, package applications and libraries.
A live listener imports it in both executable forms. Readiness owners
remain invalid in a scheduler-free exported library. A synchronous C
adapter calling WSAGetLastError links and imports Winsock in a DLL.

## 9.9.5 and 9.9.6 — Non-network factory

The [probe](../../../tests/harness/check_ready_factory.py) installs a temporary
signal provider without a socket dependency. The 9.8 compiler rejected
the opening parenthesis on all three hosts. The parser expected a native
symbol immediately after the factory name. Lowering further assumed a
string and an integer and the step record had only those argument slots.

[Typed opening operations](../../language/native-packages.md#typed-opening-factories-99)
extend the existing operations. The compiler keeps parameter descriptors
in its build arena, checks the positional types and emits a local tagged
argument array. The owner guard precedes argument evaluation. Counted
string temporaries stay tracked across retries. The original wait loop
retains the absolute deadline and withdraws a registration before final
release. No package-specific operation or type entered the compiler.

The fixture exercises a zero-argument constructor, a three-argument wait,
evaluation order, explicit and implicit close, partial acquisition errors,
timeout, task cancellation, a subsequent fresh owner and malformed
declarations. It rejects a discarded factory result and a wait in an
atomic block. The provider checks its active handle and registration at
each transition and at drain.

## 9.9.7 and 9.9.8 — Verification

All three hosts passed the seven cases below with
`tests/harness/run_runtime_cases.py --async-audit --test-case` and the
additional `tests/harness/check_ready_factory.py` probe. Each number is
the count of allocation positions tested twice, once with a single
failure and once with persistent failure.

| Case | Windows | Linux WSL | macOS |
| --- | ---: | ---: | ---: |
| tcp_flow | 189 | 194 | 231 |
| async_provider | 86 | 81 | 80 |
| async_capacity | 24 | 24 | 24 |
| async_stream | 121 | 121 | 121 |
| async_child | 58 | 56 | 56 |
| async_console | 66 | 65 | 65 |
| retained_callback | 46 | 46 | 46 |
| ready_signal | 100 | 100 | 100 |
| Total fault runs | 1,380 | 1,374 | 1,446 |

The 4,200 runs passed the runtime accounting and fixture checks for
cleanup, worker shutdown and retained resources. Separate WSL runs
instrumented the compiler and the generated signal program with ASan
and UBSan with leak detection enabled. Neither reported a leak or
sanitizer failure. ASan has limited support for makecontext and
swapcontext. The harness filters that specific warning.

All three hosts passed `stdlib_distribution.py`,
`package_independence_tests.py`, `process_tree_tests.py`,
`process_reactor_tests.py` and `console_input_tests.py`. These cover
feature masks, mixed providers, child teardown, reactor shutdown,
cancelled reads, partial output and worker reuse.

Windows passed the filesystem read, save, write, mutation, removal and
directory suites, including rollback during allocation failures.
Linux WSL and macOS each passed `run_linux_filesystem_tests.py` with
19 filesystem cases and sweeps of 56 directory and 416 save positions.
Use the Windows probes for wide paths and handle failures and the POSIX
probes for descriptor failures. Both must leave existing output intact
on pre-commit failure.

Windows also passed `windows_link_selection.py`, package builds and
C/C++ library exports. The native header suite passed all 13 rejection
cases, including isolated toolchain validation. The backend allocation probe exposed an archive
read failure that could publish output. The driver now aborts and
unwinds when reading an opened import library fails.
