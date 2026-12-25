# Phase 10.7 TCP native implementation

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Revision 48 pairs the compiler's [embedded inputs](../../../compiler/src/embedded_basic.h)
with the installed [std.net manifest](../../../stdlib/net/meo.toml). Rebuild using
[scripts/build.py](../../../scripts/build.py). Keep revision 47 as a complete
rollback pair. Existing [Meo declarations](../../../stdlib/net/src/net/ready.meo),
exception translation, scheduler and public C ABI are unchanged.

## 10.7.1–10.7.3 Inputs and ownership

The manifest orders eleven inputs per target. The CLI expands `{os}` for
its target. [Embedding](../../../scripts/embed_basic.py) emits target
conditions for the consuming C compiler. Supply the matching stdlib
include root. No compiler code knows a socket operation name.

| Input in order | Definitions, dependencies and owner |
| --- | --- |
| [common.h](../../../stdlib/net/native/common.h) | Ready result and address types, interest constants, error construction, validation counter and shared POSIX types and errors |
| `{os}/socket.h` | [Windows](../../../stdlib/net/native/windows/socket.h) defines Winsock types, error mappings and one startup flag. [Linux](../../../stdlib/net/native/linux/socket.h) uses atomic nonblocking close-on-exec creation and accept4. [macOS](../../../stdlib/net/native/macos/socket.h) uses socket and accept. Each supplies MEO_TCP_SOCKET and MEO_TCP_TAKE. |
| [lifetime.h](../../../stdlib/net/native/lifetime.h) | meoNetStartup serializes lazy Winsock startup. Both owners use meoNetRelease and meo_tcp_close_fd exactly once. Never retry a failed close. |
| [address.h](../../../stdlib/net/native/address.h) | meo_tcp_open checks numeric addresses and ports. meo_tcp_setup counts each acquired socket before fallible configuration. Publish the descriptor for cleanup even on failure. |
| [listener.h](../../../stdlib/net/native/listener.h) | meoNetListen and meoNetPort use meo_tcp_listen and meo_tcp_port. Preserve exclusive bind on Windows and separate IPv6 listeners. |
| [connect.h](../../../stdlib/net/native/connect.h) | meoNetConnect retains one created socket through target preparation, begin and finish. Arm FD_CONNECT before the Windows attempt. POSIX checks SO_ERROR. |
| [accept.h](../../../stdlib/net/native/accept.h) | meoNetAccept and meo_tcp_take publish an independent socket. The listener stays with its original owner. |
| [transfer.h](../../../stdlib/net/native/transfer.h) | meoNetRead and meoNetWrite share meoNetTransfer. Borrow only for one step. Cap receives at 64 KiB and advance writes only by confirmed bytes. |
| `{os}/reactor.h` | [Windows events](../../../stdlib/net/native/windows/reactor.h), [Linux epoll](../../../stdlib/net/native/linux/reactor.h) or [macOS kqueue](../../../stdlib/net/native/macos/reactor.h). The reactor owns its handles and thread. |
| [reactor.h](../../../stdlib/net/native/reactor.h) | Shared POSIX thread lifecycle and registration. All targets use meo_tcp_register, meo_tcp_unregister and meo_tcp_drain. |
| [provider.h](../../../stdlib/net/native/provider.h) | The single meoNet table binds errors, release, registration, withdrawal and drain after their definitions. |

Keep macro providers and cleanup reachable. `meo:auto` blocks select
operation callbacks and their transitive static helpers. Plain C target
guards remain at short API differences such as send flags, nonblocking
setup and connection completion. The manifest selects the socket and
reactor files. There is no runtime dispatch across operating systems.

## 10.7.4 Registration and shutdown

The scheduler owns each watch. A successful arm installs an ID, never
a pointer to the stack watch. The Windows worker rechecks a slot under
the ready lock before publishing outside the lock. POSIX one-shot events
carry the ID. Withdrawal removes the OS subscription synchronously before
the runtime abandons the ID and frees or reuses owner storage. Drain wakes
and joins the worker before disposing the event array or queue and stop
handle. A failed thread start rolls back its queue or events. Validation
counts successful arms and completed withdrawals, rejects underflow and
requires zero live sockets, watches and running workers at drain.

## 10.7.5 and 10.7.6 Verification

Use the [10.6 tests](phase-10-tcp-source.md#reproduction-and-results) and
[hard memory gate](phase-10-readiness-implementation.md#1055-hard-memory-gate)
with revision 48. Repeat the full [package independence suite](../../../tests/fixtures/package_independence_tests.py)
for mixed units, target expansion, shared providers, conflicts, independent
renaming and locked output preservation. Run the resolver-free probe with
the mixed TCP caller and `--winsock` on Windows.

Run [check_tcp_split.py](../../../tests/harness/check_tcp_split.py) with
`--compiler NEW --reference OLD --cc CC`. Use the same ASan and UBSan
settings as 10.6 with `--sanitize` on POSIX, LSan on WSL and `--leaks`
on macOS. The harness removes inactive target files in a temporary copy,
then verifies a missing active reactor fails without replacing output.
It compares unchanged mixed-import and asynchronous callers and a
[64-round reuse program](../../../tests/fixtures/modules/tcp_reuse/main.meo)
in separate processes. Only the disposable stress C saves the prior ID
and descriptor, injects a late completion after the next arm and requires
MEO_IO_STALE. Each run must rearm the same descriptor at least 64 times,
balance every arm, release all 256 acquisitions and join the reactor.
Recycling a closed descriptor is observed separately from rearming it.

| Host | Recycled values | Arms and withdrawals | tcp | tcp_async | tcp_flow | Saved TCP |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 239 | 256 | 94 | 122 | 189 | 188 |
| Linux WSL x64 | 253 | 256 | 94 | 122 | 194 | 194 |
| macOS ARM64 | 253 | 378 | 96 | 121 | 230 | 256 |

First two columns record the revision 48 allocation probe run. Last four
columns count positions tested in each of the single and persistent fault
sweeps. Counts can vary with scheduling. All three platforms matched
revision 47 caller output, including host-specific error codes, passed
nine source/manifest emission comparisons and returned to zero tracked
allocations and resources. All passed 772 rejection checks, the 32-round synthetic readiness
stress test, compiler failure sweeps and intentional leak control.

For embedded selection, run [the compiler probe](../../../tests/harness/run_phase9_compiler_probe.py)
with Clang, `--run-generated` and `--positive tests/fixtures/modules/tcp_listener/main.meo`.
Add `--winsock` on Windows. Check the target's unoptimized LLVM definitions with
`--require-helper meoNetListen meoNetPort meoNetRelease meo_tcp_register meo_tcp_unregister meo_tcp_drain`
and `--omit-helper meoNetConnect meoNetAccept meoNetRead meoNetWrite meoNetTransfer`.
The installed path filters callback blocks during emission. Resolver-free
builds include the selected target headers and rely on the C compiler
to omit unused static helpers.

On Windows run [windows_link_selection.py](../../../tests/fixtures/windows_link_selection.py)
with `--compiler COMPILER --trace-links`. The test builds a disposable
compiler with a trace at the final link command. All 12 requests agreed
with PE imports. Empty, console and unused imports omitted Winsock in
direct, application and library builds. Both listener executables and
a synchronous socket DLL linked and imported Winsock. Readiness in an
exported library was rejected. Windows also passed package handle checks.

Both POSIX hosts passed ASan, UBSan and C/C++ export controls. WSL used
LSan. macOS reported zero leaked bytes with separate `leaks` runs.
Windows used allocation, socket, registration and handle checks.
ASan has limited support for context switches. The runs exercise specific
interleavings and do not prove leak freedom under all schedules.
