# R3.1.1 · Native cancellation capability audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Recommendation.** Reuse the TCP readiness backends. Add cancellation for
specific operations whose providers can signal final completion. Keep a
bounded blocking fallback for everything else. No language, compiler,
runtime, standard package or public C ABI change is part of this audit.

## Evidence from the three hosts

These were standalone native probes using private pipes and temporary
files. They checked the installed OS capabilities independently of Meo.
They did not measure worst-case latency or exercise every driver, device,
filesystem or deployment policy.

| Host | Probe and observed result | Consequence for Meo |
| --- | --- | --- |
| Windows x86-64, build 26300 | Associated an overlapped named pipe with an IO completion port. Issued an empty-pipe read, then targeted its `OVERLAPPED` with `CancelIoEx`. The matching packet arrived with key 123 and `ERROR_OPERATION_ABORTED` (995). A second cancel returned `ERROR_NOT_FOUND`. A new read on that pipe succeeded. | Keep the original request and bytes through terminal completion. A later cancel can miss a completed request. The pipe test establishes no guarantee for synchronous files or console handles. [CancelIoEx](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex) and [pending I/O](https://learn.microsoft.com/en-us/windows/win32/fileio/canceling-pending-i-o-operations) |
| Linux WSL2 x86-64, 6.18.58.1-microsoft-standard-WSL2 | Removed a one-shot pipe watch, wrote a byte, saw no event during a 10 ms wait, then registered a new ID and received it. A regular temporary file returned `EPERM` on registration. Submitted an empty-pipe read tagged 41 and an `io_uring` cancellation tagged 42. The cancel completion returned 0 first. The original read then returned −125 (`ECANCELED`). | Use epoll for readiness. Probe ring and operation support at runtime. Keep both completion identities distinct and wait for the original result even after a successful cancel. Regular-file ring cancellation was not tested. [epoll_ctl](https://man7.org/linux/man-pages/man2/epoll_ctl.2.html) and [io_uring cancellation](https://man7.org/linux/man-pages/man3/io_uring_prep_cancel.3.html) |
| macOS 27.2.1 (26B131), arm64 | Deleted an `EVFILT_READ` pipe watch before writing. No event arrived during a 10 ms wait. A new watch returned the new ID. Submitted 32 one-byte temporary-file reads, each followed immediately by `aio_cancel`. 27 reported `AIO_CANCELED` and 5 reported `AIO_NOTCANCELED`. After checking `aio_error` and calling `aio_return` once per request, 27 had cancelled and 5 had read the byte. | Use kqueue for readiness. File cancellation is best effort. Keep the control block and buffer until terminal status and reap the result once. The observed split is timing-dependent. [kqueue](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/kqueue.2.html) and [aio_cancel](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/aio_cancel.2.html) |

## What the repository already does

| Path | Current cancellation boundary | Candidate work |
| --- | --- | --- |
| [Operation registry](../../../runtime/async/async_operation_runtime.h) | `meo_io_revoke_locked` disconnects delivery. A queued job removed under lock can retire immediately. For outstanding work, `meo_io_withdraw_locked` can invoke a provider cancel hook outside the lock using only its ID. Late publication retires the record. | Keep the existing ownership and acknowledgement paths. A native cancel request needs its own accounting if it can outlive the original completion. |
| [TCP](../../../runtime/async/readiness_runtime.h) and [network adapter](../../../stdlib/net/meo.toml) | Socket calls are nonblocking. Windows uses Winsock events, WSL uses epoll and macOS uses kqueue. `meo_ready_unwatch` unregisters before abandoning the operation. | Keep readiness withdrawal. Validate stale events against a unique request ID. An event already consumed or queued cannot be assumed absent. No blanket IOCP migration is needed. |
| [Child pipes](../../../stdlib/process/native/process.h) and [wait loop](../../../stdlib/process/src/process/api.meo) | Windows already requests targeted cancellation, waits for the event and checks the overlapped result during cleanup. POSIX uses nonblocking pipe ends, poll and waitpid. R6 added interruptible event waits with synchronous withdrawal. Process reaping can still block. | Cancelling a wait, closing a pipe and terminating a direct child are separate actions. |
| [Fixed workers](../../../runtime/async/async_library_runtime.h) and [stream workers](../../../runtime/async/async_stream_runtime.h) | Native code can check whether work is active between calls. Running jobs acknowledge final access on return. A timeout can end the wait before that return. | Preserve cooperative probes for portable C. Never terminate a foreign thread to recover a buffer. |
| [Filesystem](../../../stdlib/filesystem/native/filesystem.h) | `meoFsWorker` polls before a block. Opening, filling and closing can still block inside synchronous OS calls. Direct writes may already have external effects. | Evaluate overlapped file handles, ring reads and POSIX AIO independently. Preserve error priority, size limits, UTF-8 checks and close failures. Keep a fallback for unsupported targets. |
| [Retained callbacks](../../../runtime/concurrency/retained_callback_runtime.h) | Close stops delivery. The provider signals final access with `meo_callback_done`. | Preserve separate stop and acknowledgement steps. Use [process isolation](../../language/async-runtime.md#provider-isolation-l33) when the provider cannot guarantee final acknowledgement. |
| [Console](../../../stdlib/console/native/console.h) | L20 reuses interruptible workers and preserves uncommitted input for either read API. | Acknowledge each job before release and join the pool at shutdown. Synchronous calls and uninterruptible device I/O can still block. Output already sent remains observable. |

## Implementation follow-up

R3.1.2–4 established the [race contract](../../language/async-runtime.md#native-cancellation-contract-r312)
and [file read backends](../../architecture/filesystem-adapters.md#native-read-cancellation-r3134).
Windows uses a per-reader event because each worker already serializes
reads on its own handle. The IOCP probe above remains evidence from the
audit. TCP, child process and console responsibilities are unchanged.

## Input to R3.1.2

1. Specify who wins completion versus timeout, how a cancelled waiter leaves,
   and which event proves final native access. A successful cancel request
   alone is insufficient. Allow normal completion to win the race.
2. Keep one language owner. The runtime may retain only native operation
   state, staging, handle lifetimes and charges until final access. Deliver
   only on the original isolate after validating destination identity,
   epoch and bounds. Discard revoked output and release each handle once.
3. Cover rejection before submission, synchronous completion, cancellation
   before registration finishes, duplicate or stale notifications, owner
   destruction, shutdown and allocation failure. Never retry work through a
   fallback after a provider may have performed it.
4. Require backend-specific evidence before enabling a new path. Test
   cancellation and normal completion races with delayed acknowledgement,
   allocation and handle ledgers, and shutdown. A deadline cannot promise
   bounded physical release for arbitrary native code.

R3.2 must preserve failure-atomic output and prevent conflicting access to
leased storage. R3.3 must preserve immediate rejection for current callers.
Fair scheduling can govern queued work only while the runtime has control.
