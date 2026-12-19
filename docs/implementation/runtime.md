# Runtime and verification

This page contains the runtime memory and verification design. Current
implementation behavior must be checked against the runtime and tests.

## Implementation and evidence

- [Runtime fragments](../../compiler/runtime) are embedded in generated C.
- [Allocation probe](../../tests/fixtures/allocation_probe.c),
  [cleanup probes](../../tests/harness/run_probes.py), and
  [ASan runner](../../tests/harness/run_asan_tests.py) exercise failure and
  cleanup paths; they do not prove memory safety.
- Internal library-runtime groundwork groups ownership, exception, process,
  console and generated static state by runtime instance. Probes exercise
  independent instances, parallel execution, lifecycle exclusion, and fatal
  cleanup; the normal executable still uses one default instance. Experimental
  generated wrappers and headers have been exercised with separate C consumers
  on Linux, Windows, and an Android x86-64 emulator. Standalone library package
  builds are experimental and the ABI is not yet stable. A caller must prevent all future or racing use of a
  context pointer when destroying it; a busy result alone cannot make a
  destruction race or a stale pointer safe.

### Experimental coroutine-state groundwork

The generated runtime contains opt-in internal coroutine-state bookkeeping
under `VO4_INTERNAL_COROUTINE_STATE`; task programs enable it. It saves
and restores owner and exception pointers, tracks lifecycle transitions, and
registers suspended owners with the debug validator. Parking is rejected
while weak invalidation or pending expiration work is active. The caller must
serialize the isolate, retain the stack and state, switch immediately after
parking, and finish only after switching off the completed stack. The helper
does not independently verify the stack switch.

Each stack enters `vo_co_run` once. Cancellation can be requested for a
ready or suspended stack. Entry and the checkpoint immediately after a switch
back to that stack deliver the request before normal work. Control unwinds
use the existing frame chain without allocating an exception record. Typed
and catch-all handlers require a record; generated `finally` blocks still run.
An ordinary exception escaping a cleanup block is reported and dropped.
A fatal failure supersedes cancellation or a saved exception. Parking during
control unwind is rejected.

With this boundary active, a runtime fatal latches the isolate failure.
The caller must drain `vo_co_fatal_peer()` on each peer's own stack, finish
off-stack and retire every registered state before `vo_co_shutdown()` can
release statics. No forced interruption or stack disposal occurs during a
blocked native call. The [generated-stack probe](../../tests/harness/run_coroutine_state_probe.py)
supplies the switch backend and test scheduler. This is not arbitrary
preemption, production task scheduling or recovery from runtime corruption.
Without the boundary the old fatal exit path still applies. The experiment
rejects library-runtime builds; this is not a permanent library restriction.
See [platform evidence](platform-support.md#step-2-coroutine-state-groundwork).

### Single-isolate task scheduler

Programs using `Task<T>` include the [task runtime](../../compiler/runtime/task_runtime.h).
The executable entry runs as a root coroutine. One scheduler stack dispatches
an intrusive FIFO queue, giving cancellation priority. Explicit yield and
compiler polls at block boundaries, including loop iterations, switch stacks;
polling uses a counter and periodic CPU-clock checks. Waiting tasks are linked
only to their target until completion or cancellation. The scheduler retires
and frees stacks after switching away, including tasks cancelled before entry.

The public handle is an ordinary owned object. Its release cancels unfinished
work without freeing an active stack. Separate execution and delivery references
protect internal storage, not public liveness. A waiter pins storage with a
cleanup owner before parking. Completion commits pending deliveries before
requeueing waiters; owner loss before commitment instead wakes them cancelled.
The environment is a separate managed root until execution ends. Managed
results are dropped on last release; immutable exception records are shared
across repeated awaits. Fatal failure drains the isolate before static cleanup.

The current backends are Windows fibers, Linux `ucontext` and a non-arm64e
Apple Silicon switch. Stack reserve is 1 MiB per coroutine, with guard pages
on mapped stacks. `VO4_TASK_STACK_BUDGET_MIB` is a positive integer C build
define, default 256. It counts usable reservations including the root, not
guard pages, the scheduler's host stack, OS metadata or heap allocations.
The scheduler checks before launch and returns capacity only after freeing
the stack, independently of retained results. Exhaustion triggers fatal
unwind rather than waiting for another task.

Generated function entries check a real callee frame against the stack base
plus 64 KiB of cleanup headroom. Windows uses the fiber allocation base;
mapped stacks use the start of the writable region. Low space initiates
coordinated fatal cleanup. This is a soft check after the function prologue,
not recovery from a guard fault. Large individual frames, native calls and
runtime code can still exhaust the stack between checks.
Worker migration, async native I/O and C library contexts are
not enabled. See [language examples](../design/concurrency.md#using-tasks).

### Reentrant cleanup during weak invalidation

When a weak map entry expires, dropping its value can request destruction
of another subtree, for example when a stored struct owns a collection.
The [object runtime](../../compiler/runtime/object_runtime.h) uses a
per-runtime guard while weak invalidation walks the ownership links. A nested
destruction request uses the existing pending-expiration queue without
allocating, unlinking, or reclaiming the requested subtree during that walk.
After the walk finishes, cleanup drains the queued subtrees synchronously.
This is an internal ordering safeguard, not a change to the ownership rules
or a guarantee of general reentrancy. See the
[focused platform checks](platform-support.md#reentrant-weak-invalidation-cleanup).

## 14. Runtime memory and verification

- Independent logical heap/allocator state per isolate, stable addresses, no relocating compaction. Start system allocator; size-class pools, dedicated weak-block pool, large allocation bypass and bounded page caches later. Internal arenas permitted; no new user-visible arena mechanism approved in final design. Reclaim empty pages, enforce budgets, no allocation in mandatory cleanup.
- Heap class allocation first. Compiler may stack-allocate when proven safe, no new syntax; stable across suspension, weak metadata separate, invalidate before reuse, capacity checks, heap fallback for large/uncertain/deferred cases.
- Compact header target 16 bytes on 64-bit (type info pointer and weak block pointer), not finalized ABI. Compiler-generated ownership metadata via embedded fields/collection records; no universal parent/sibling pointers unless required. Partial init tracking and allocation-free destruction outrank header size.
- Built-in per-isolate memory stats, debug allocation tracking/stack traces, ownership and weak-count validation, memory poisoning, snapshots and leak assertions, allocation failure injection, randomized tests, sanitizer testing where supported, debug shutdown leak reporting. Release essential safety remains; optional expensive diagnostics.
- Distinguish live allocations, expired weak metadata, pending reclamation, native buffers/handles, coroutine stacks, channel snapshots, allocator cached/reserved pages. Quiescent leak tests account for intended survivors and pending native operations. Validate ownership tree, counts, exactly-once cleanup, no cross-isolate refs.
- Test failed allocations, partial construction, exceptions, cancellation, deep trees, self-destruction, weak expiry/reuse, channel commit races, shutdown. ASan/LSan/UBSan/TSan where supported; custom allocator hooks as needed. Tests do not constitute a proof of leak freedom.

